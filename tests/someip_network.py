"""Isolated UDP/TCP verification (Linux user/network namespace).
From repository root:
  python3 tests/someip_network.py --prepare
  unshare --user --map-root-user --net python3 tests/someip_network.py --run
Requires iproute2 and a kernel allowing unprivileged user/network namespaces.
Never changes the host network. Logs/packages stay in ignored out/verification.
"""
import argparse,json,os,socket,subprocess,sys,threading,time
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from amw_tool.model import load_project,validate
from amw_tool.cli import save_bundle,configuration
from amw_tool.generate import generate
OUT=ROOT/'out/verification/someip-network';BUILD=OUT/'build';DELIVERY=OUT/'src-gen'
def prepare():
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/'prepare-netns').write_text(os.readlink('/proc/self/ns/net'))
    b=load_project(ROOT/'examples/someip/project.cm.json')['bundle'];s=b['deployment']['someip']
    s['network']='amw_network_test';s['hosts']={'provider':{'address':'10.251.0.1','routing':'camera_front'},'consumer':{'address':'10.251.0.2','routing':'monitor'}}
    for i in b['deployment']['instances']:s['instances'][i['id']]['host']='provider' if i['app']=='producer' else 'consumer'
    save_bundle(OUT/'project',b);generate(validate(b),DELIVERY,configuration(ROOT/'config.local.json'))
    subprocess.run(['cmake','-S',str(ROOT),'-B',str(BUILD),'-DAMW_GENERATED_DIR='+str(DELIVERY),'-DAMW_BUILD_DEMO=ON','-DCMAKE_BUILD_TYPE=Debug'],check=True)
    subprocess.run(['cmake','--build',str(BUILD),'--parallel','4'],check=True)
def run():
    if os.readlink('/proc/self/ns/net')==(OUT/'prepare-netns').read_text():raise RuntimeError('Run only inside a disposable network namespace using unshare')
    links=json.loads(subprocess.check_output(['ip','-j','link'],text=True))
    if any(x['ifname'] not in ('lo','tunl0','sit0') or 'UP' in x['flags'] for x in links):raise RuntimeError('Expected a fresh namespace with only inactive kernel default interfaces')
    def ip(*args):subprocess.run(['ip',*args],check=True)
    ip('link','set','lo','up')
    peer_namespace=subprocess.Popen(['unshare','--net','sleep','120'])
    try:
        for _ in range(100):
            if peer_namespace.poll() is not None:raise RuntimeError('Cannot create peer namespace')
            if os.readlink('/proc/'+str(peer_namespace.pid)+'/ns/net')!=os.readlink('/proc/self/ns/net'):break
            time.sleep(.01)
        else:raise RuntimeError('Peer network namespace did not become ready')
        peer=['nsenter','--target',str(peer_namespace.pid),'--net','--']
        ip('link','add','amw_provider','type','veth','peer','name','amw_consumer')
        ip('link','set','amw_consumer','netns',str(peer_namespace.pid))
        ip('addr','add','10.251.0.1/24','dev','amw_provider');ip('link','set','amw_provider','up');ip('route','add','224.0.0.0/4','dev','amw_provider')
        for command in [('link','set','lo','up'),('addr','add','10.251.0.2/24','dev','amw_consumer'),('link','set','amw_consumer','up'),('route','add','224.0.0.0/4','dev','amw_consumer')]:subprocess.run([*peer,'ip',*command],check=True)
    except BaseException:
        peer_namespace.terminate();peer_namespace.wait(timeout=5)
        raise
    captured=set();done=threading.Event();sock=socket.socket(socket.AF_PACKET,socket.SOCK_RAW,socket.htons(3));sock.settimeout(.2)
    def capture():
        while not done.is_set():
            try:p=sock.recv(65536)
            except socket.timeout:continue
            if len(p)<54 or p[12:14]!=b'\x08\x00':continue
            ihl=(p[14]&15)*4;start=14+ihl;proto=p[23]
            if proto==17:payload=p[start+8:]
            elif proto==6:payload=p[start+(p[start+12]>>4)*4:]
            else:continue
            for event in (1,2):
                marker=bytes([0x4f,0xc3,0x80,event]);pos=payload.find(marker)
                if pos>=0 and len(payload)>=pos+16 and payload[pos+12]==1 and payload[pos+14]==2:captured.add((proto,event))
    thread=threading.Thread(target=capture);thread.start()
    env=os.environ.copy();env['LD_LIBRARY_PATH']=str(DELIVERY/'dependencies/linux-x64/lib')+os.pathsep+env.get('LD_LIBRARY_PATH','')
    def pair(label,producer,consumer):
        processes=[];files=[]
        try:
            for index,args in enumerate([consumer,producer]):
                f=(OUT/(label+str(len(files))+'.log')).open('w');files.append(f)
                processes.append(subprocess.Popen([*(peer if index==0 else []),str(BUILD/args[0]),*map(str,args[1:])],stdout=f,stderr=f,env=env,cwd=OUT));time.sleep(.3)
            for p in processes:
                if p.wait(20)!=0:raise RuntimeError(label+' failed; inspect logs in '+str(OUT))
        finally:
            for p in processes:
                if p.poll() is None:p.kill();p.wait()
            for f in files:f.close()
        print(label,'passed',flush=True)
    try:
        pair('generated',['amw_producer','camera_front','150'],['amw_consumer','monitor','4'])
        pair('independent-consumer',['amw_producer','camera_front','150'],['someip_peer','consumer',DELIVERY/'config/someip/monitor.json'])
        pair('independent-provider',['someip_peer','provider',DELIVERY/'config/someip/camera_front.json'],['amw_consumer','monitor','4'])
        assert (6,1) in captured and (17,2) in captured,captured
        result={'passed':True,'notification_protocols':sorted(captured),'environment':'isolated Linux network namespace, virtual nodes; not physical hardware'}
        (OUT/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
    finally:
        done.set();thread.join();sock.close();peer_namespace.terminate();peer_namespace.wait(timeout=5)
if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);mode=parser.add_mutually_exclusive_group(required=True);mode.add_argument('--prepare',action='store_true');mode.add_argument('--run',action='store_true');a=parser.parse_args();prepare() if a.prepare else run()
