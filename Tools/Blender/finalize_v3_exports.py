"""Validate authored exports and serialize MTL using Hollow's supported subset.

Run after the actual Blender MCP exporter. Geometry is never synthesized here.
Unsupported Blender MTL properties are omitted at export, not hidden in the importer.
"""
from pathlib import Path
import argparse,hashlib,json,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from validate_ash_obj_assets import finalize_export,inspect_export

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('paths',type=Path,nargs='+')
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();reports=[]
    for path in args.paths:
        candidates=[path] if path.suffix=='.obj' else sorted(path.glob('*.obj'))
        for obj in candidates:
            if obj.name=='general_store.obj':continue # Original source/export is preserved.
            report=finalize_export(obj)
            obj_text=obj.read_text(encoding='utf-8')
            obj.write_text(obj_text.replace('__HollowMTL',''),encoding='utf-8',newline='\n')
            mtl=obj.with_suffix('.mtl')
            if mtl.exists():
                lines=['# Blender-authored V3 export; Hollow Engine supported MTL subset.']
                for line in mtl.read_text(encoding='utf-8').splitlines():
                    keyword=line.split(maxsplit=1)[0] if line.strip() else ''
                    if keyword in ['newmtl','Kd']:lines.append(line.replace('__HollowMTL',''))
                mtl.write_text('\n'.join(lines)+'\n',encoding='utf-8',newline='\n')
            report['obj_sha256']=hashlib.sha256(obj.read_bytes()).hexdigest()
            report['after']=inspect_export(obj)[0]
            reports.append(report)
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_text(json.dumps(reports,indent=2)+'\n')
    print(f'{len(reports)} actual Blender exports finalized and validated.')
if __name__=='__main__':main()
