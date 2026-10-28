"""Independently reconcile query IDs/ticks, CSV statistics and controlled GPU QA runs."""
from __future__ import annotations
import argparse
import csv
import json
import math
from collections import Counter, defaultdict
from pathlib import Path

def rows(path: Path):
    with path.open(newline='', encoding='utf-8-sig') as stream:
        result = list(csv.DictReader(stream))
    assert all(None not in row and all(v is not None for v in row.values()) for row in result), path
    return result

def quantile(values, fraction):
    data = sorted(values); at = (len(data)-1)*fraction
    lo, hi = math.floor(at), math.ceil(at)
    return data[lo]+(data[hi]-data[lo])*(at-lo)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', type=Path, default=Path('build/gpu-qa-investigation/measurements'))
    parser.add_argument('--output', type=Path, default=Path('Docs/GPU_VISUAL_QA_1.04/profiling'))
    args = parser.parse_args(); args.output.mkdir(parents=True, exist_ok=True)
    combined, validation, histograms = [], [], {}
    equivalents = defaultdict(set)
    for summary_path in sorted(args.root.glob('*/benchmark-summary.csv')):
        run = summary_path.parent.name
        frame_rows = rows(summary_path.parent/'benchmark-frames.csv')
        raw_rows = rows(summary_path.parent/'gpu-samples.csv')
        for summary in rows(summary_path):
            key = (summary['view'], summary['quality'])
            frames = [r for r in frame_rows if (r['view'],r['quality']) == key]
            raw = [r for r in raw_rows if (r['view'],r['quality']) == key]
            ids = [int(r['source_frame_id']) for r in raw]
            assert len(set(ids)) == len(ids), (run, key, 'duplicate raw sample')
            for sample in raw:
                ticks = [int(sample[k]) for k in ['tick_start','tick_shadow_end','tick_scene_end','tick_post_end']]
                frequency = int(sample['frequency'])
                assert frequency > 0 and ticks == sorted(ticks), (run, key, sample)
                assert abs((ticks[3]-ticks[0])*1000/frequency-float(sample['gpu_ms'])) <= 0.0000011
                assert abs(sum(float(sample[k]) for k in ['shadow_ms','scene_ms','post_ms'])-float(sample['gpu_ms'])) <= 0.0000021
            gpu_frames = [r for r in frames if r['gpu_frame_id']]
            assert all(r['gpu_frame_id'] == r['source_frame_id'] for r in gpu_frames), (run, key, 'wrong CPU/GPU association')
            assert len(frames) == int(summary['cpu_samples'])
            assert len(gpu_frames) == int(summary['gpu_samples'])
            for source, prefix in [('cpu_ms','cpu'),('gpu_ms','gpu')]:
                data = [float(r[source]) for r in frames if r[source]]
                if not data: continue
                for field, value in [('mean',sum(data)/len(data)),('median',quantile(data,.5)),('p95',quantile(data,.95))]:
                    assert abs(float(summary[f'{prefix}_{field}_ms'])-value) < 0.000002, (run,key,source,field)
            assert int(summary['query_submitted'])+int(summary['skipped_no_slot']) == int(summary['attempted'])
            assert int(summary['query_completed'])+int(summary['disjoint'])+int(summary['invalid'])+int(summary['query_errors'])+int(summary['pending_after_drain']) == int(summary['query_submitted'])
            assert int(summary['query_consumed'])+int(summary['queued_after_drain'])+int(summary['queue_overflow']) == int(summary['query_completed'])
            values = [float(r['gpu_ms']) for r in gpu_frames]
            label = '/'.join((run,*key))
            bins = Counter(math.floor(v/.1) for v in values)
            histograms[label] = {f'{k*.1:.1f}–{(k+1)*.1:.1f}':n for k,n in sorted(bins.items())}
            item = {'run':run,**summary,
                'gpu_below_2_ms':sum(v<2 for v in values),
                'gpu_2_to_3_8_ms':sum(2<=v<3.8 for v in values),
                'gpu_3_8_to_4_6_ms':sum(3.8<=v<4.6 for v in values),
                'gpu_at_least_4_6_ms':sum(v>=4.6 for v in values)}
            combined.append(item)
            validation.append({'case':label,'raw_tick_conversion_valid':True,'source_id_association_valid':True,
                'telemetry_reconciles':True,'measured_samples':len(gpu_frames),'requested_samples':len(frames),
                'missing':int(summary['measured_missing']),'pending':int(summary['pending_after_drain']),
                'errors':int(summary['query_errors']),'invalid':int(summary['invalid']),'disjoint':int(summary['disjoint']),
                'overflow':int(summary['queue_overflow'])})
            if summary['empty']=='0':
                equivalents[key].add(tuple(summary[k] for k in ['color_calls_mean','shadow_calls_mean','color_triangles_mean','shadow_triangles_mean']))
    if not combined: raise SystemExit('No measured cases found.')
    for key, layouts in equivalents.items():
        assert len(layouts)==1, ('Non-equivalent draw/triangle counts',key,layouts)
    with (args.output/'all-results.csv').open('w',newline='',encoding='utf-8') as stream:
        writer=csv.DictWriter(stream,fieldnames=list(combined[0]));writer.writeheader();writer.writerows(combined)
    (args.output/'validation.json').write_text(json.dumps({'cases':validation,'equal_geometry_by_view_quality':True,
        'scope':'Elapsed GPU timeline, not physical GPU busy time; CPU diagnostic waits reported separately.'},indent=2)+'\n')
    (args.output/'histograms-0.1ms.json').write_text(json.dumps(histograms,indent=2)+'\n')
    print(f'Validated {len(validation)} measured cases, {sum(v["measured_samples"] for v in validation)} associated GPU samples.')
    for item in combined:
        if item['quality']=='High':
            print(item['run'],item['view'],'GPUmedian/p95',item['gpu_median_ms'],item['gpu_p95_ms'],
                'CPUmedian/p95',item['cpu_median_ms'],item['cpu_p95_ms'],'valid',item['gpu_samples']+'/'+item['cpu_samples'])

if __name__=='__main__': main()
