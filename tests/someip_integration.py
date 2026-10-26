"""Explicit local-network test; not part of sandboxed/default unit tests.
Usage: python3 tests/someip_integration.py BUILD SRC_GEN [RESULT_DIR]
Covers local IPC, both start orders, and an independently encoded vSomeIP peer.
It does not certify a third-party SOME/IP stack or cross-device UDP/TCP transport.
"""
import json,os,re,subprocess,sys,time
from pathlib import Path
build=Path(sys.argv[1]).resolve();delivery=Path(sys.argv[2]).resolve()
output=Path(sys.argv[3] if len(sys.argv)>3 else 'out/verification/someip-integration').resolve();output.mkdir(parents=True,exist_ok=True)
windows=os.name=='nt';suffix='.exe' if windows else '';env=os.environ.copy()
key='PATH' if windows else 'LD_LIBRARY_PATH';platform='windows-x64' if windows else 'linux-x64'
env[key]=str(delivery/'dependencies'/platform/('bin' if windows else 'lib'))+os.pathsep+env.get(key,'')
config=json.loads((delivery/'config/someip/camera_front.json').read_text())
config['applications'] += [{'name':'independent_provider','id':61001},{'name':'independent_consumer','id':61002}]
config_path=output/'independent.json';config_path.write_text(json.dumps(config))
def pair(label,first,second):
    processes=[];logs=[]
    try:
        for index,args in enumerate([first,second]):
            f=(output/(label+str(index)+'.log')).open('w');logs.append(f)
            processes.append(subprocess.Popen([str(build/(args[0]+suffix)),*map(str,args[1:])],stdout=f,stderr=f,env=env,cwd=output))
            if index==0:time.sleep(.3)
        for p in processes:
            if p.wait(timeout=20)!=0:raise RuntimeError(label+' failed; inspect '+str(output))
    finally:
        for p in processes:
            if p.poll() is None:p.kill();p.wait()
        for f in logs:f.close()
    reports=[]
    for index in range(2):
        text=(output/(label+str(index)+'.log')).read_text(errors='replace')
        reports.extend(re.findall(r'(?:frames=\d+ health=\d+ invalid=\d+|sent=\d+ failures=\d+ matches=\d+)',text))
    print(label,':','; '.join(reports),flush=True)
pair('consumer-first',['amw_consumer','monitor','4'],['amw_producer','camera_front','100'])
pair('producer-first',['amw_producer','camera_front','200'],['amw_consumer','monitor','3'])
pair('independent-consumer',['someip_peer','consumer',config_path],['amw_producer','camera_front','200'])
pair('independent-provider',['someip_peer','provider',config_path],['amw_consumer','monitor','3'])
print('SOME/IP integration passed')
