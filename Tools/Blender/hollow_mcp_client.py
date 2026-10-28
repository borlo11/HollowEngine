"""Call the installed local hollow-blender MCP through its pinned safe-mode launcher.

Run with Tooling/OpenSource/blender-mcp-2.2.2/venv/Scripts/python.exe.
This is an MCP client; it does not bypass the server's AST validation or connect to paid services.
"""
from pathlib import Path
from datetime import timedelta
import argparse, asyncio, json, sys
from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client

async def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--script',type=Path)
    parser.add_argument('--prepend',type=Path,action='append',default=[])
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--info',action='store_true')
    args=parser.parse_args()
    launcher=Path(__file__).resolve().parents[3]/'Tooling/OpenSource/blender-mcp-2.2.2/launch_mcp.py'
    server=StdioServerParameters(command=sys.executable,args=[str(launcher)])
    async with stdio_client(server) as streams:
        async with ClientSession(*streams,read_timeout_seconds=timedelta(seconds=240)) as session:
            await session.initialize()
            name='get_scene_info' if args.info else 'execute_blender_code'
            parameters={'user_prompt':'Continue the authorized local Ash Valley realism V3 assets; preserve original collections and source files.'}
            if not args.info:
                if not args.script:raise ValueError('--script is required for authoring')
                parameters['code']='\n'.join(p.read_text(encoding='utf-8-sig') for p in args.prepend+[args.script])
            result=await session.call_tool(name,parameters)
            data=result.model_dump(mode='json',exclude_none=True)
            args.output.parent.mkdir(parents=True,exist_ok=True)
            args.output.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
            print(json.dumps(data,indent=2))
            if result.isError:raise RuntimeError('Blender MCP tool reported an error; see recorded response.')
            for item in result.content:
                if item.type=='text' and (item.text.startswith('Rejected by safe mode') or item.text.startswith('Error executing')):
                    raise RuntimeError('Blender code was rejected or failed; see recorded response.')

if __name__=='__main__':asyncio.run(main())
