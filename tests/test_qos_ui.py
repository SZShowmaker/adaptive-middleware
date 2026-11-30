"""Compare the editor's catalogue-driven preview against Python for every scope."""
import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import unittest
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from amw_tool import qos

class QosPreviewTests(unittest.TestCase):
    @unittest.skipUnless(shutil.which('node'),'Node.js is required for UI preview parity')
    def test_all_scopes_and_binary_overrides(self):
        js=(ROOT/'ui/qos.js').read_text()
        function=js[js.index('function qosEffective('):js.index('async function openQos(')]
        cases=[];expected=[]
        for mode in ('typed','binary'):
            deployment={'binding':'fastdds','fastdds':{'payload_mode':mode}}
            for policy in ({},{'history_depth':4,'max_blocking_ms':1234},
                           {'dds':{'topic':{'durability.kind':'transient_local','transport_priority.value':4}}},
                           {'dds':{'reader':{'endpoint.history_memory_policy':'preallocated_with_realloc'}}}):
                for scope in qos.SCOPES:
                    p=policy if scope in qos.ENDPOINT_SCOPES else None
                    cases.append({'scope':scope,'policy':p,'deployment':deployment})
                    expected.append(qos.endpoint_effective(scope,deployment,p) if scope in ('writer','reader') else qos.effective(scope,policy=p))
        program='const fs=require("fs"); const input=JSON.parse(fs.readFileSync(0,"utf8")); const clone=x=>JSON.parse(JSON.stringify(x));\n'+function+'\nconsole.log(JSON.stringify(input.cases.map(c=>qosEffective(input.catalog,c.scope,c.policy,undefined,c.deployment))));'
        result=subprocess.run(['node','-e',program],input=json.dumps({'catalog':qos.catalogue(),'cases':cases}),text=True,capture_output=True,check=True)
        self.assertEqual(json.loads(result.stdout),expected)
