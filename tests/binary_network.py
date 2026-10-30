"""Run the binary example as three independent loopback processes, restarting observer.

Usage: python3 tests/binary_network.py out/verification/binary/build-native/binary_peer
Requires permission to create DDS UDP sockets and SHM segments on the host.
"""
import subprocess
import sys
import time
import argparse
import json

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable')
    parser.add_argument('--isolated',action='store_true',help='Initialize a fresh unshare network namespace only')
    args=parser.parse_args()
    if args.isolated:
        links=json.loads(subprocess.check_output(['ip','-j','link'],text=True))
        if any(x['ifname'] not in ('lo','tunl0','sit0') or 'UP' in x['flags'] for x in links):
            raise RuntimeError('--isolated requires a fresh network namespace; refusing to change host network')
        subprocess.run(['ip','link','set','lo','up'],check=True)
        subprocess.run(['ip','route','add','224.0.0.0/4','dev','lo'],check=True)
    executable=args.executable
    processes=[]; collected=set()
    try:
        for role in ('platform','worker'):
            processes.append(subprocess.Popen([executable,role,'12','127.0.0.1'],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True))
        for _ in range(2):
            result=subprocess.run([executable,'observer','4','127.0.0.1'],capture_output=True,text=True,timeout=15)
            print(result.stdout,end='');print(result.stderr,end='')
            if result.returncode:raise RuntimeError('observer failed')
            time.sleep(.2)
        for process in processes:
            output=process.communicate(timeout=20)[0];print(output,end='')
            collected.add(process)
            if process.returncode:raise RuntimeError('peer failed')
    finally:
        for process in processes:
            if process in collected:continue
            if process.poll() is None:
                try:print(process.communicate(timeout=15)[0],end='')
                except subprocess.TimeoutExpired:
                    process.kill();print(process.communicate()[0],end='')
            else:
                print(process.communicate()[0],end='')
            print('peer exit:',process.returncode)

if __name__=='__main__':main()
