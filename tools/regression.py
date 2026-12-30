#!/usr/bin/env python3
"""Run the Linux maintenance gate; --network also runs real-binding CTests.

Use python3 tools/regression.py with configured external SDKs in config.local.json.
--config overrides generation only; Python integration tests use config.local.json.
Evidence stays under out/verification/regression.
"""
import argparse
import hashlib
import json
import subprocess
import sys
import time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from amw_tool.jsonutil import dumps
from amw_tool.versions import VERSIONS


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--network',action='store_true',help='run network-labelled CTests on an approved test host')
    parser.add_argument('--output',type=Path,default=ROOT/'out/verification/regression',help='dedicated evidence/build directory')
    parser.add_argument('--config',type=Path,help='SDK configuration for generation (unit tests use config.local.json)')
    parser.add_argument('--jobs',type=int,default=4)
    args=parser.parse_args()
    if args.jobs<1:parser.error('--jobs must be positive')
    output=args.output.resolve();output.mkdir(parents=True,exist_ok=True)
    report={'commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip(),
            'worktree':subprocess.check_output(['git','status','--porcelain'],cwd=ROOT,text=True),
            'versions':VERSIONS,'sdk_config_sha256':{
                role:hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None
                for role,path in [('tests',ROOT/'config.local.json'),
                                  ('generation',args.config.resolve() if args.config else ROOT/'config.local.json')]},
            'network':args.network,'steps':[],'passed':False}
    def run(label,command):
        logfile=output/(label+'.log');start=time.monotonic()
        print(label,flush=True)
        with logfile.open('w') as log:
            result=subprocess.run([str(x) for x in command],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT)
        report['steps'].append({'name':label,'command':[str(x) for x in command],
                                'seconds':round(time.monotonic()-start,3),'exit_code':result.returncode,'log':str(logfile)})
        if result.returncode:
            print(logfile.read_text()[-12000:],file=sys.stderr)
            raise RuntimeError(label+' failed; '+str(logfile))
    try:
        run('python',[sys.executable,'-m','unittest','discover','-s','tests','-p','test_*.py'])
        run('docs',[sys.executable,'tools/check_docs.py'])
        run('schemas',[sys.executable,'tools/update_qos_schema.py','--check'])
        for mode,example in [('binary','binary'),('typed','demo'),('someip','someip'),('rpc','someip'),('ara','someip'),('ara_dds','demo'),('qos','qos')]:
            source=ROOT/'examples'/example/('ara.cm.json' if mode=='ara_dds' else mode+'.cm.json' if mode in ('rpc','ara') else 'project.cm.json');kit=output/mode/'AmwKit';build=output/('build-'+mode)
            run('validate-'+mode,[sys.executable,ROOT/'amw','validate','--project',source])
            cmd=[sys.executable,ROOT/'amw','generate','--project',source,'--output',kit]
            if args.config:cmd+=['--config',args.config.resolve()]
            run('generate-'+mode,cmd)
            run('configure-'+mode,['cmake','-S',ROOT/'tests/qos-client' if mode=='qos' else ROOT,'-B',build,
                                  '-DAMW_GENERATED_DIR='+str(kit),'-DCMAKE_BUILD_TYPE=Release',
                                  '-DAMW_BUILD_ARA_EXAMPLE='+('ON' if mode in ('ara','ara_dds') else 'OFF'),
                                  '-DAMW_BUILD_RPC_EXAMPLE='+('ON' if mode=='rpc' else 'OFF'),
                                  '-DAMW_BUILD_DEMO='+('ON' if mode in ('typed','someip') else 'OFF')])
            run('build-'+mode,['cmake','--build',build,'--parallel',args.jobs])
            test=['ctest','--test-dir',build,'--output-on-failure','--no-tests=error']
            if not args.network:test+=['-LE','network']
            # QoS is entirely a network test; its build remains mandatory.
            if mode!='qos' or args.network:run('ctest-'+mode,test)
            if mode!='qos':
                guide=output/('guide-'+mode)
                run('configure-guide-'+mode,['cmake','-S',kit/'guide/examples','-B',guide,'-DAMW_GENERATED_DIR='+str(kit),'-DCMAKE_BUILD_TYPE=Release'])
                run('build-guide-'+mode,['cmake','--build',guide,'--parallel',args.jobs])
        report['passed']=True
        return 0
    except (OSError,RuntimeError) as error:
        report['error']=str(error);print(error,file=sys.stderr);return 1
    finally:
        (output/'summary.json').write_text(dumps(report,ensure_ascii=False,indent=2)+'\n')
        print('PASS' if report['passed'] else 'FAIL',output/'summary.json',flush=True)

if __name__=='__main__':sys.exit(main())
