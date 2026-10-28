"""Build a lossless, local review gallery from actual D3D11 V3 audit captures.

Keeps the original PPMs in the capture directories; PNG RGB bytes are verified
identical before packaging. Pixel differences describe change, not art quality.
"""
from pathlib import Path
import argparse, csv, hashlib, html, json, shutil, zipfile
import numpy as np
from PIL import Image

GROUPS=('codex-before','codex-after','codex-store-fallback','codex-forest-fallback','tree-library-before','tree-library-after')
WORLD_KEYS=('view','lighting','quality','width','height','eye_x','eye_y','eye_z','yaw','pitch','forward_x','forward_y','forward_z','time_seconds','fov_radians','aspect_ratio','near_plane','far_plane')
TREE_KEYS=('species','variant','lod','width','height','eye_x','eye_y','eye_z','target_x','target_y','target_z','time','preset','tree_height','fov','aspect','near','far')

def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def write_json(path,data):path.write_text(json.dumps(data,indent=2,ensure_ascii=False)+'\n',encoding='utf-8')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',type=Path,default=Path('build/realism-v3'))
    parser.add_argument('--output',type=Path,default=Path('Docs/REALISM_PRODUCTION_V3'))
    parser.add_argument('--zip',action='store_true',help='Archive the complete evidence directory after report/QA files are added')
    args=parser.parse_args();out=args.output;out.mkdir(parents=True,exist_ok=True)
    if args.zip:
        target=out.parent/'AshValley-Realism-V3-Review.zip'
        with zipfile.ZipFile(target,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as archive:
            for path in sorted(out.rglob('*')):
                if path.is_file():archive.write(path,path.relative_to(out))
        with zipfile.ZipFile(target) as archive:
            assert archive.testzip() is None
        target.with_suffix('.zip.sha256').write_text(digest(target)+'  '+target.name+'\n')
        print(f'{target}: {target.stat().st_size:,} bytes; CRC verified');return
    rows={};provenance=[]
    for group in GROUPS:
        folder=args.root/group;dest=out/'images'/group;dest.mkdir(parents=True,exist_ok=True)
        with (folder/'captures.csv').open(newline='',encoding='utf-8-sig') as stream:
            rows[group]=list(csv.DictReader(stream))
        for row in rows[group]:
            source=folder/row['file'];png=dest/source.with_suffix('.png').name
            with Image.open(source) as original:
                rgb=original.convert('RGB');assert rgb.size==(1920,1080),source
                rgb.save(png)
                with Image.open(png) as check:assert check.convert('RGB').tobytes()==rgb.tobytes(),png
                pixel_hash=hashlib.sha256(rgb.tobytes()).hexdigest()
            provenance.append({'group':group,'original_ppm':str(source.resolve()),'original_ppm_sha256':digest(source),
                'png':png.relative_to(out).as_posix(),'png_sha256':digest(png),'rgb_sha256':pixel_hash,'metadata':row})
        for name in ['captures.csv','audit.log','runtime-hardware.log','invocation.log']:
            if (folder/name).exists():shutil.copy2(folder/name,dest/name)
    write_json(out/'capture-provenance.json',provenance)
    comparisons=[]
    def pair(before,after,kind):
        tree=kind=='tree-library'
        def key(row):return tuple(row[k] for k in ('species','variant','lod')) if tree else row['file']
        lookup={key(r):r for r in rows[after]}
        for old in rows[before]:
            new=lookup[key(old)]
            assert all(old[k]==new[k] for k in (TREE_KEYS if tree else WORLD_KEYS)),(before,key(old),'camera/state mismatch')
            a=out/'images'/before/Path(old['file']).with_suffix('.png');b=out/'images'/after/Path(new['file']).with_suffix('.png')
            aa=np.array(Image.open(a),dtype=np.int16);bb=np.array(Image.open(b),dtype=np.int16)
            diff=np.abs(aa-bb);maximum=diff.max(axis=2)
            comparisons.append({'kind':kind,'name':str(key(old)),'before':a.relative_to(out).as_posix(),'after':b.relative_to(out).as_posix(),
                'changed_pixels_percent':float(np.mean(maximum>0)*100),'changed_over_3_percent':float(np.mean(maximum>3)*100),
                'rgb_mean_absolute_difference_255':float(diff.mean()),'matching_camera_state':True,'before_metadata':old,'after_metadata':new})
    pair('codex-before','codex-after','world')
    pair('codex-store-fallback','codex-after','isolated-store')
    pair('codex-forest-fallback','codex-after','isolated-forest')
    pair('tree-library-before','tree-library-after','tree-library')
    write_json(out/'comparisons.json',comparisons)
    with (out/'pixel-comparisons.csv').open('w',newline='',encoding='utf-8') as stream:
        fields=[k for k in comparisons[0] if not k.endswith('_metadata')]
        writer=csv.DictWriter(stream,fieldnames=fields,extrasaction='ignore');writer.writeheader();writer.writerows(comparisons)
    sections=[]
    for item in comparisons:
        before,after=html.escape(item['before']),html.escape(item['after'])
        sections.append(f'<section data-kind="{item["kind"]}"><h2>{html.escape(item["kind"]+": "+item["name"])}</h2>'
            f'<p>Pixel modificati {item["changed_pixels_percent"]:.4f}% · delta RGB medio {item["rgb_mean_absolute_difference_255"]:.3f}/255. '
            'Camera, luce, tempo e qualità corrispondono. Questa percentuale non misura la qualità artistica.</p>'
            f'<div class="pair"><figure><figcaption>Prima / controllo procedurale</figcaption><a href="{before}"><img loading="lazy" src="{before}" alt="Prima"></a></figure>'
            f'<figure><figcaption>Dopo / asset Blender</figcaption><a href="{after}"><img loading="lazy" src="{after}" alt="Dopo"></a></figure></div></section>')
    page='''<!doctype html><html lang="it"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ash Valley — Realism V3, revisione GPU</title><style>body{margin:32px;background:#202723;color:#eee;font:16px/1.5 system-ui}a{color:#bce5c7}h1,h2{line-height:1.2}.pair{display:grid;grid-template-columns:1fr 1fr;gap:16px}figure{margin:0}img{width:100%;height:auto}section{padding:24px 0;border-top:1px solid #65776a}select{font:inherit;padding:8px}header{max-width:1000px}@media(max-width:900px){.pair{grid-template-columns:1fr}}</style>
<header><h1>Ash Valley — Realism Production V3</h1><p>Catture originali del renderer Direct3D 11 a 1920×1080. PNG senza perdita, con identità dei byte RGB verificata rispetto ai PPM originali conservati nel progetto. Nessun ritocco.</p>
<p>Il “prima” è il controllo procedurale eseguito dallo stesso binario finale, con camera e stato fissi. Non è un'immagine del vecchio modello Blender mal orientato. I confronti isolati cambiano un solo gruppo di contenuti. La libreria mostra un albero per volta, a 15 m di altezza normalizzata e LOD esplicito: non è la scena giocabile.</p>
<p><a href="REPORT.md">Report completo</a> · <a href="visual-inspection.md">Osservazioni visive</a> · <a href="comparisons.json">Parametri e differenze</a> · <a href="profiling/pooled-results.csv">Prestazioni</a></p>
<p>Nessun voto artistico o approvazione esterna attribuito. Seleziona una categoria; apri le immagini per i pixel originali.</p>
<label>Categoria <select id="filter"><option value="all">Tutte</option><option>world</option><option>isolated-store</option><option>isolated-forest</option><option>tree-library</option></select></label></header>'''+''.join(sections)+'''<script>document.getElementById('filter').onchange=e=>document.querySelectorAll('section').forEach(s=>s.hidden=e.target.value!='all'&&s.dataset.kind!=e.target.value)</script></html>'''
    (out/'index.html').write_text(page,encoding='utf-8')
    new_assets=sorted([*Path('Assets/Models/AshValley/forest_pilot').glob('*'),
        *Path('Assets/Models/AshValley/general_store').glob('general_store_v3.*'),
        *Path('Assets/Textures/AshValley/GeneralStore').glob('*.png'),*Path('Assets/Textures/AshValley/ForestPilot').glob('*.png')])
    deployment=[]
    for asset in new_assets:
        if not asset.is_file():continue
        value={'source':asset.as_posix(),'bytes':asset.stat().st_size,'sha256':digest(asset),'runtime':{}}
        for configuration in ['Debug','Release']:
            runtime=Path('build/vs2026/bin')/configuration/asset
            value['runtime'][configuration]=digest(runtime)
            assert value['runtime'][configuration]==value['sha256'],('stale runtime asset',runtime)
        deployment.append(value)
    write_json(out/'asset-deployment-sha256.json',deployment)
    binaries={str(p):digest(p) for c in ['Debug','Release'] for p in [Path('build/vs2026/bin')/c/'AshValley.exe',Path('build/vs2026/bin')/c/'AshValleyVisualAudit.exe',Path('build/vs2026/bin')/c/'AshValleyAuthoredAssetAudit.exe']}
    write_json(out/'binary-sha256.json',binaries)
    baseline=json.loads((args.root/'codex-baseline-manifest.json').read_text())
    changed=[];missing=[]
    for name,oldhash in baseline['files'].items():
        path=Path(name)
        if not path.exists():missing.append(name)
        elif digest(path)!=oldhash:changed.append(name)
    assert not missing,('baseline files disappeared',missing)
    current=[]
    for directory in ['Engine','Game','Tests','Tools','Assets','ArtSource']:
        current.extend(p for p in Path(directory).rglob('*') if p.is_file() and '__pycache__' not in p.parts)
    created=sorted(p.as_posix() for p in current if p.as_posix() not in baseline['files'])
    protected=[p for p in baseline['files'] if 'realistic_bridge/' in p or 'realistic_covered_bridge.blend' in p or 'realistic_general_store.blend' in p or p in ['Game/VisualSettings.cpp','Game/VegetationPlan.cpp','Game/PlayerController.cpp','Game/AshValleySave.cpp','Game/TownPlan.cpp']]
    protected_status={name: name not in changed for name in protected}
    assert all(protected_status.values()),('protected source changed',protected_status)
    write_json(out/'source-change-inventory.json',{'baseline_snapshot':baseline['archive'],'baseline_files':len(baseline['files']),
        'changed_since_snapshot':changed,'created_since_snapshot':created,'missing_baseline_files':missing,'protected_hashes_unchanged':protected_status,
        'note':'This inventory is relative to the preserved Claude working tree, not Git HEAD. Documentation outside baseline scope is listed in the report. The MCP client helper was created just before the snapshot.'})
    print(f'{len(provenance)} full-resolution images; {len(comparisons)} matched pairs; {len(deployment)} runtime files identical in Debug/Release.')

if __name__=='__main__':main()
