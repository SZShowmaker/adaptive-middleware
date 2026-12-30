import argparse
import json
import subprocess
import sys
from pathlib import Path
from .model import load_project, validate, read, ModelError
from .generate import generate
from .package import profiles
from .jsonutil import dumps
from .versions import GENERATOR, VSOMEIP
from .drafts import save_bundle
from .paths import project_paths
ROOT=Path(__file__).resolve().parents[2]
def configuration(path=None):
    p=Path(path or ROOT/'config.local.json').resolve();c=read(p)
    def resolve(value):
        x=Path(value).expanduser()
        return str(x if x.is_absolute() else (p.parent/x).resolve())
    for key in ('sdk_prefix','generator_jar','java','preprocessor'):
        if key in c and c[key] and (key!='java' or '/' in c[key] or '\\' in c[key]):
            c[key]=resolve(c[key])
    for entry in list(c.get('delivery_sdks',{}).values()) + list(c.get('vsomeip_delivery_sdks',{}).values()):
        for key in ('sdk_prefix',):
            entry[key]=resolve(entry[key])
        for key,value in entry.get('extra_files',{}).items():
            entry['extra_files'][key]=resolve(value)
    return c

def main(argv=None):
    parser=argparse.ArgumentParser(prog='amw');sub=parser.add_subparsers(dest='command',required=True)
    for command in ('validate','generate','gui','build','doctor'):
        p=sub.add_parser(command);p.add_argument('--config',default=str(ROOT/'config.local.json'),help='local SDK/tool configuration (default: config.local.json)')
        if command=='doctor':p.add_argument('--binding',choices=['fastdds','vsomeip'],default='fastdds')
        if command!='doctor':p.add_argument('--project',default=str(ROOT/'examples/demo/project.cm.json'))
        if command in ('generate','build'):p.add_argument('--output',help='output directory (default: out/delivery/<project_id>/AmwKit)')
        if command=='build':
            p.add_argument('--build-dir',default=str(ROOT/'out/build/native'));p.add_argument('--toolchain');p.add_argument('--build-type',choices=['Debug','Release','RelWithDebInfo'],default='Debug');p.add_argument('--demo',action='store_true')
        if command=='gui':p.add_argument('--port',type=int,default=8765)
    for command in ('export-arxml','import-arxml'):
        p=sub.add_parser(command,help='R25-11 SOME/IP service exchange (AMW-1)')
        p.add_argument('--project' if command=='export-arxml' else '--input',required=True)
        p.add_argument('--output',required=True,help='new .arxml or .amw.json file')
    args=parser.parse_args(argv)
    try:
        if args.command=='validate':m=load_project(args.project);print(dumps({'valid':True,'types':len(m['types']),'apps':len(m['apps']),'instances':len(m['instances']),'warnings':m['warnings']},ensure_ascii=False));return 0
        if args.command in ('export-arxml','import-arxml'):
            from .arxml import export,read_file
            output=Path(args.output)
            exporting=args.command=='export-arxml'
            suffix='.arxml' if exporting else '.amw.json'
            if not output.name.lower().endswith(suffix):
                raise ModelError('expected output ending in '+suffix)
            data=export(load_project(args.project)) if exporting else dumps(read_file(Path(args.input)),indent=2,ensure_ascii=False)+'\n'
            output.parent.mkdir(parents=True,exist_ok=True)
            with output.open('x',encoding='utf-8') as stream:stream.write(data)
            print(output)
            return 0
        c=configuration(args.config)
        if args.command=='doctor':
            selected=profiles(c,args.binding)
            if args.binding=='vsomeip':
                print(dumps({'binding':'vsomeip','version':VSOMEIP,'delivery_sdks':{p:str(v[0]) for p,v in selected.items()}},indent=2));return 0
            result=subprocess.run([c.get('java','java'),'-jar',c['generator_jar'],'-version'],capture_output=True,text=True,check=True)
            if GENERATOR not in result.stdout:raise ModelError('generator version mismatch')
            print(dumps({'delivery_sdks':{p:str(v[0]) for p,v in selected.items()},'generator':result.stdout.strip(),'binding':'fastdds'},indent=2));return 0
        if args.command=='gui':
            from .server import serve
            serve(Path(args.project),c,args.port);return 0
        m=load_project(args.project)
        if args.output is None:args.output=project_paths(ROOT,m['bundle']['project']['project_id'])['output']
        manifest=generate(m,args.output,c);print('Generated',Path(args.output).resolve(),manifest['model_sha256'])
        if args.command=='build':
            command=['cmake','-S',str(ROOT),'-B',str(Path(args.build_dir).resolve()),'-DAMW_GENERATED_DIR='+str(Path(args.output).resolve()),'-DCMAKE_BUILD_TYPE='+args.build_type,'-DAMW_BUILD_DEMO='+('ON' if args.demo else 'OFF')]
            if args.toolchain:command+=['-DCMAKE_TOOLCHAIN_FILE='+str(Path(args.toolchain).resolve()),'-DBUILD_TESTING=OFF']
            subprocess.run(command,check=True);subprocess.run(['cmake','--build',args.build_dir,'--parallel','4'],check=True)
        return 0
    except (ModelError,ValueError,KeyError,AssertionError,OSError,subprocess.CalledProcessError) as e:print(str(e),file=sys.stderr);return 2
