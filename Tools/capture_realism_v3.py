"""Reproduce V3 GPU comparison captures and benchmarks using built audit binaries.

No image generation, renderer approximation or asset authoring occurs here.
Run from the repository root after building/deploying the requested configuration.
"""
import argparse
from pathlib import Path
import subprocess

WORLD = 'main-street,commercial-storefront,general-store-front,general-store-entry,general-store-three-quarter,forest-near,forest-mid,forest-elevated-panorama,tree-closeup'
STORE = 'main-street,commercial-storefront,general-store-front,general-store-entry,general-store-three-quarter'
FOREST = 'forest-near,forest-mid,forest-elevated-panorama,tree-closeup'

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root',type=Path,default=Path('build/realism-v3'))
    parser.add_argument('--configuration',choices=['Debug','Release'],default='Debug')
    parser.add_argument('--benchmarks',action='store_true')
    parser.add_argument('--paced',action='store_true',help='Additional offscreen 240 Hz comparison, kept separate')
    args=parser.parse_args()
    binary=Path('build/vs2026/bin')/args.configuration
    audit=binary/'AshValleyVisualAudit.exe'
    def run(executable,output,arguments):
        output.mkdir(parents=True,exist_ok=True)
        with (output/'invocation.log').open('w',encoding='utf-8') as log:
            command=[str(executable.resolve()),'--output',str(output.resolve()),*arguments]
            log.write(repr(command)+'\n');log.flush()
            subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)
        print(output,flush=True)
    if args.benchmarks:
        if args.configuration!='Release':parser.error('Final performance evidence requires Release')
        base=['--benchmark-only','--quality','high','--frames','600','--warmup','120','--vsync','off']
        if args.paced:
            for repeat in range(1,4):
                for mode in (['before','after'] if repeat%2 else ['after','before']):
                    run(audit,args.root/'benchmarks'/f'{mode}-paced-repeat-{repeat}',base+['--mode','offscreen','--cap-hz','240']+(['--legacy-content'] if mode=='before' else []))
        else:
            for repeat in range(1,4):
                for mode in (['before','after'] if repeat%2 else ['after','before']):
                    run(audit,args.root/'benchmarks'/f'{mode}-repeat-{repeat}',base+['--mode','presented']+(['--legacy-content'] if mode=='before' else []))
    else:
        for folder,views,override in [('codex-before',WORLD,['--legacy-content']),('codex-after',WORLD,[]),
                ('codex-store-fallback',STORE,['--procedural-store']),('codex-forest-fallback',FOREST,['--procedural-forest'])]:
            run(audit,args.root/folder,['--capture-only','--views',views,*override])
        for mode in ['before','after']:
            run(binary/'AshValleyAuthoredAssetAudit.exe',args.root/f'tree-library-{mode}',['--legacy'] if mode=='before' else [])

if __name__=='__main__':main()
