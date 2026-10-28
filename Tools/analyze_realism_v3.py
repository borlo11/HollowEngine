"""Reconcile Realism V3 raw GPU evidence and compare pooled, matched content runs.

Read-only input. Paced runs remain separate. GPU timestamps measure elapsed GPU
 timeline, not physical GPU busy time; CPU work includes Present, excludes explicit waits.
"""
from __future__ import annotations
import argparse
import csv
import json
import math
from collections import Counter, defaultdict
from pathlib import Path
from analyze_gpu_qa import rows, quantile

METRICS = {'gpu_ms': 'gpu', 'cpu_ms': 'cpu', 'cpu_frame_ms': 'cpu_frame',
           'present_ms': 'present', 'gpu_shadow_ms': 'gpu_shadow',
           'gpu_scene_ms': 'gpu_scene', 'gpu_post_ms': 'gpu_post',
           'cpu_draw_ms': 'draw', 'cpu_interval_ms': 'cpu_interval',
           'gpu_wait_ms': 'wait', 'pace_wait_ms': 'pace'}
COUNTERS = ('color_calls', 'shadow_calls', 'color_triangles', 'shadow_triangles')
TELEMETRY = ('attempted', 'query_submitted', 'query_completed', 'query_consumed',
             'skipped_no_slot', 'disjoint', 'invalid', 'query_errors', 'queue_overflow',
             'pending_after_drain', 'queued_after_drain', 'measured_missing',
             'unassociated', 'duplicate_samples', 'invalid_phases')
KEY = ('view', 'quality', 'mode', 'empty', 'vsync', 'cap_hz')


def distribution(values):
    if not values:
        return {'count': 0, 'mean': None, 'median': None, 'p95': None, 'p99': None, 'min': None, 'max': None}
    return {'count': len(values), 'mean': sum(values)/len(values),
            'median': quantile(values, .5), 'p95': quantile(values, .95),
            'p99': quantile(values, .99), 'min': min(values), 'max': max(values)}


def numeric(records, field):
    result = [float(r[field]) for r in records if r.get(field, '') != '']
    if not all(math.isfinite(x) and x >= 0 for x in result):
        raise ValueError('Nonfinite/negative values: ' + field)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=Path('build/realism-v3/benchmarks'))
    parser.add_argument('--output', type=Path, default=Path('build/realism-v3/benchmark-analysis'))
    args = parser.parse_args()
    errors, cases, pooled = [], [], defaultdict(list)
    expected = [f'{content}-repeat-{i}' for content in ('before', 'after') for i in range(1, 4)]
    paced_repeats = [f'{content}-paced-repeat-{i}' for content in ('before', 'after') for i in range(1, 4)]
    paced_expected = paced_repeats if any((args.root/r).exists() for r in paced_repeats) else []
    runs = expected + paced_expected + [r for r in ('before-paced', 'after-paced') if (args.root/r).exists()]
    def check(condition, context):
        if not condition:
            errors.append(context)
    for run in runs:
        folder = args.root/run
        try:
            summaries = rows(folder/'benchmark-summary.csv')
            frames_all = rows(folder/'benchmark-frames.csv')
            raw_all = rows(folder/'gpu-samples.csv')
        except (OSError, AssertionError, ValueError) as exc:
            errors.append(f'{run}: unreadable/malformed input: {exc}')
            continue
        seen = set()
        for summary in summaries:
            label = run + '/' + '/'.join(summary.get(k, '?') for k in KEY)
            start_errors = len(errors)
            try:
                key = tuple(summary[k] for k in KEY)
                check(key not in seen, label + ': duplicate summary case')
                seen.add(key)
                frames = [r for r in frames_all if tuple(r[k] for k in KEY) == key]
                raw = [r for r in raw_all if (r['view'], r['quality'], r['mode']) == key[:3]]
                frame_ids = [int(r['source_frame_id']) for r in frames]
                check(len(set(frame_ids)) == len(frame_ids), label + ': duplicate CPU source IDs')
                raw_ids = [int(r['source_frame_id']) for r in raw]
                check(len(set(raw_ids)) == len(raw_ids), label + ': duplicate raw source IDs')
                raw_by_id = {int(r['source_frame_id']): r for r in raw}
                for sample in raw:
                    ticks = [int(sample[k]) for k in ('tick_start', 'tick_shadow_end', 'tick_scene_end', 'tick_post_end')]
                    freq = int(sample['frequency'])
                    check(freq > 0 and ticks == sorted(ticks), label + ': invalid timestamp/frequency')
                    check(int(sample['completed_at_cpu_frame']) >= int(sample['source_frame_id']), label + ': completion precedes source')
                    if freq > 0:
                        for field, a, b in [('gpu_ms', 0, 3), ('shadow_ms', 0, 1), ('scene_ms', 1, 2), ('post_ms', 2, 3)]:
                            check(abs((ticks[b]-ticks[a])*1000/freq-float(sample[field])) <= 1.1e-6, label + ': tick conversion ' + field)
                    check(abs(sum(float(sample[k]) for k in ('shadow_ms', 'scene_ms', 'post_ms'))-float(sample['gpu_ms'])) <= 2.1e-6, label + ': phase sum')
                    check(sample['phase'] == ('measured' if int(sample['source_frame_id']) in frame_ids else 'warmup'), label + ': raw sample phase/source mismatch')
                associated = [r for r in frames if r['gpu_frame_id']]
                for row in associated:
                    ident = int(row['source_frame_id'])
                    check(int(row['gpu_frame_id']) == ident and ident in raw_by_id, label + ': wrong CPU/GPU association')
                    if ident in raw_by_id:
                        raw_row = raw_by_id[ident]
                        for a, b in [('gpu_ms', 'gpu_ms'), ('gpu_shadow_ms', 'shadow_ms'), ('gpu_scene_ms', 'scene_ms'), ('gpu_post_ms', 'post_ms')]:
                            check(abs(float(row[a])-float(raw_row[b])) <= 1e-6, label + ': raw/associated mismatch ' + a)
                        check(row['gpu_completed_at'] == raw_row['completed_at_cpu_frame'], label + ': completion ID mismatch')
                        check(int(row['query_latency_frames']) == int(row['gpu_completed_at'])-ident, label + ': latency mismatch')
                check(len(frames) == int(summary['cpu_samples']), label + ': CPU sample count')
                check(len(associated) == int(summary['gpu_samples']), label + ': GPU sample count')
                check(len(frames)-len(associated) == int(summary['measured_missing']), label + ': missing count')
                check({int(r['source_frame_id']) for r in associated} == {int(r['source_frame_id']) for r in raw if r['phase'] == 'measured'}, label + ': measured raw coverage')
                telemetry = {k: int(summary[k]) for k in TELEMETRY}
                t = telemetry
                check(t['attempted'] == len(frames)+int(summary['warmup_frames']), label + ': attempted/warmup reconciliation')
                check(t['query_submitted']+t['skipped_no_slot'] == t['attempted'], label + ': submissions reconciliation')
                check(sum(t[k] for k in ('query_completed', 'disjoint', 'invalid', 'query_errors', 'pending_after_drain')) == t['query_submitted'], label + ': outcomes reconciliation')
                check(t['query_consumed']+t['queued_after_drain']+t['queue_overflow'] == t['query_completed'], label + ': queue reconciliation')
                check(len(raw) == t['query_consumed'], label + ': consumed/raw count')
                check(all(t[k] == 0 for k in ('query_errors', 'invalid', 'queue_overflow', 'pending_after_drain', 'unassociated', 'duplicate_samples', 'invalid_phases')), label + ': diagnostic failure (see full telemetry)')
                metrics = {}
                for field, prefix in METRICS.items():
                    values = numeric(frames, field)
                    metrics[field] = distribution(values)
                    if values:
                        for stat in ('mean', 'median', 'p95'):
                            check(abs(float(summary[f'{prefix}_{stat}_ms'])-metrics[field][stat]) < 2e-6, label + ': summary mismatch ' + prefix + '/' + stat)
                counters = {k: distribution(numeric(frames, k)) for k in COUNTERS}
                for k in COUNTERS:
                    check(counters[k]['mean'] is not None and abs(counters[k]['mean']-float(summary[k+'_mean'])) < 2e-6, label + ': counter summary ' + k)
                case = {'run': run, 'settings': dict(zip(KEY, key)), 'width': int(summary['width']), 'height': int(summary['height']),
                        'requested': len(frames), 'valid': len(associated), 'telemetry': telemetry,
                        'metrics': metrics, 'counters': counters, 'original_summary': summary,
                        'validation_errors': errors[start_errors:]}
                cases.append(case)
                content = run.split('-')[0]
                family = 'paced' if '-paced-repeat-' in run else 'paced-single' if run.endswith('-paced') else 'repeat'
                if family == 'paced':
                    check(key[2] == 'offscreen' and key[4] == '0' and key[5] == '240', label + ': paced repeats require offscreen/vsync-off/cap-240')
                pooled[(family, content, *key)].append((case, frames))
            except (KeyError, ValueError, TypeError, ZeroDivisionError) as exc:
                errors.append(label + ': malformed case: ' + str(exc))
        check(bool(summaries), run + ': empty summary')
        check(all(tuple(r[k] for k in KEY) in seen for r in frames_all), run + ': orphan frame case')
        check(all(any((r['view'], r['quality'], r['mode']) == k[:3] for k in seen) for r in raw_all), run + ': orphan raw case')
    results = []
    for key, members in sorted(pooled.items()):
        family, content, *settings = key
        expected_count = 3 if family in ('repeat', 'paced') else 1
        check(len(members) == expected_count, '/'.join(key) + ': incomplete repeat coverage')
        # Compare content repeats, never demand before/after geometry equality.
        layouts = {tuple((c['counters'][k]['min'], c['counters'][k]['max'], c['counters'][k]['mean']) for k in COUNTERS) for c, _ in members}
        check(len(layouts) == 1, '/'.join(key) + ': draw/triangle counters differ across same-content repeats')
        check(len({(c['width'], c['height']) for c, _ in members}) == 1, '/'.join(key) + ': resolution mismatch')
        frames = [r for _, group in members for r in group]
        values = numeric(frames, 'gpu_ms')
        bins = Counter(math.floor(v/.1) for v in values)
        item = {'family': family, 'content': content, **dict(zip(KEY, settings)),
                'runs': [c['run'] for c, _ in members], 'width': members[0][0]['width'], 'height': members[0][0]['height'],
                'requested': len(frames), 'valid': len(values), 'missing': len(frames)-len(values),
                'metrics': {field: distribution(numeric(frames, field)) for field in METRICS},
                'counters': {k: distribution(numeric(frames, k)) for k in COUNTERS},
                'telemetry': {k: sum(c['telemetry'][k] for c, _ in members) for k in TELEMETRY},
                'gpu_histogram_0_1ms': {f'{k*.1:.1f}-{(k+1)*.1:.1f}': n for k, n in sorted(bins.items())},
                'gpu_threshold_counts': {f'at_least_{threshold:g}_ms': sum(v >= threshold for v in values) for threshold in (2, 3.8, 4.16, 4.6, 8.33, 16.67)},
                'gpu_largest_20_ms': sorted(values, reverse=True)[:20]}
        results.append(item)
    comparisons = []
    matched = defaultdict(dict)
    for item in results:
        matched[(item['family'], *(item[k] for k in KEY))][item['content']] = item
    for key, pair in sorted(matched.items()):
        if set(pair) != {'before', 'after'}:
            errors.append('/'.join(key) + ': missing before/after comparison'); continue
        before, after = pair['before'], pair['after']
        check((before['width'], before['height']) == (after['width'], after['height']), '/'.join(key) + ': before/after resolution mismatch')
        delta = {}
        for metric in METRICS:
            delta[metric] = {}
            for stat in ('median', 'p95', 'p99', 'mean'):
                a, b = before['metrics'][metric][stat], after['metrics'][metric][stat]
                delta[metric][stat] = {'before': a, 'after': b, 'delta_ms': None if a is None or b is None else b-a,
                                       'delta_percent': None if not a or b is None else (b-a)/a*100}
        comparisons.append({'family': key[0], **dict(zip(KEY, key[1:])), 'before_valid_requested': [before['valid'], before['requested']],
                            'after_valid_requested': [after['valid'], after['requested']], 'metrics': delta,
                            'counter_delta': {k: after['counters'][k]['mean']-before['counters'][k]['mean'] for k in COUNTERS}})
    check(bool(results), 'No measured cases found')
    args.output.mkdir(parents=True, exist_ok=True)
    report = {'valid': not errors, 'errors': errors, 'expected_runs': expected + paced_expected, 'cases': cases,
              'pooled': results, 'comparisons': comparisons,
              'interpretation_notes': ['Presented before-repeat-2 is retained intact. Its approximately 4.16 ms regime and elevated Present time confound causal before/after P95 claims; do not claim content speedup from pooled presented P95.', 'Paced triple repeats require offscreen, vsync off, cap 240; optional old single paced runs remain in the distinct paced-single family.'],
              'scope': 'GPU elapsed timeline, not physical busy time. Pooled raw-frame percentiles; no tail trimming. Paced runs separate. Invalid evidence retained but marked invalid.'}
    (args.output/'analysis.json').write_text(json.dumps(report, indent=2, allow_nan=False)+'\n', encoding='utf-8')
    flat = []
    for item in results:
        row = {k: item[k] for k in ('family', 'content', *KEY, 'width', 'height', 'requested', 'valid', 'missing')}
        for field in ('metrics', 'counters'):
            for metric, stats in item[field].items():
                row.update({metric+'_'+stat: value for stat, value in stats.items()})
        row.update(item['telemetry']); row.update(item['gpu_threshold_counts']); flat.append(row)
    with (args.output/'pooled-results.csv').open('w', newline='', encoding='utf-8') as stream:
        if flat:
            writer=csv.DictWriter(stream, fieldnames=list(flat[0]));writer.writeheader();writer.writerows(flat)
    flat_delta=[]
    for comparison in comparisons:
        row={k: comparison[k] for k in ('family', *KEY)}
        for metric, stats in comparison['metrics'].items():
            for stat, values in stats.items():
                row.update({metric+'_'+stat+'_'+name: value for name, value in values.items()})
        row.update({k+'_delta': v for k, v in comparison['counter_delta'].items()});flat_delta.append(row)
    with (args.output/'before-after-deltas.csv').open('w', newline='', encoding='utf-8') as stream:
        if flat_delta:
            writer=csv.DictWriter(stream, fieldnames=list(flat_delta[0]));writer.writeheader();writer.writerows(flat_delta)
    print(f'{len(cases)} cases; {len(results)} pooled groups; {len(errors)} validation errors. Evidence: {args.output}')
    return 0 if not errors else 1

if __name__ == '__main__':
    raise SystemExit(main())
