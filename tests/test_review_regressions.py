import copy
import json
import sys
import tempfile
import threading
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest.mock import patch
from urllib.request import Request, urlopen
from urllib.error import HTTPError

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from amw_tool.model import load_project, read_bundle, validate, loads, ModelError
from amw_tool.drafts import save_bundle
from amw_tool.paths import project_paths
from amw_tool.server import create_server
from amw_tool.generate import emit

class ReviewRegressions(unittest.TestCase):
    def setUp(self):self.bundle=load_project(ROOT/'examples/demo/project.cm.json')['bundle']

    def test_all_examples_have_unique_destinations(self):
        paths=[]
        for example in ('binary','demo','qos','someip'):
            model=load_project(ROOT/f'examples/{example}/project.cm.json')
            paths.append(project_paths(ROOT,model['bundle']['project']['project_id'])['output'])
        for example in ('someip/rpc.cm.json','amw1/project.cm.json'):
            model=load_project(ROOT/'examples'/example)
            paths.append(project_paths(ROOT,model['bundle']['project']['project_id'])['output'])
        self.assertEqual(len(paths),len(set(paths)))

    def test_missing_deployment_and_reserved_path_are_model_errors(self):
        b=copy.deepcopy(self.bundle)
        b['deployment']['instances']=[i for i in b['deployment']['instances'] if i['app']!='consumer']
        with self.assertRaisesRegex(ModelError,'deployment instance'):validate(b)
        for name in ('CON','Lpt1','aux'):
            b=copy.deepcopy(self.bundle);b['project']['project_id']=name
            with self.subTest(name=name),self.assertRaises(ModelError):validate(b)

    def test_nonfinite_json_and_failed_save_preserve_previous(self):
        for value in ('NaN','Infinity','-Infinity','1e400','-1e400'):
            with self.subTest(value=value),self.assertRaises(ModelError):loads('{"x":['+value+']}')
        with tempfile.TemporaryDirectory() as tmp:
            entry=save_bundle(tmp,self.bundle);previous=entry.read_bytes()
            bad=copy.deepcopy(self.bundle);bad['project']['extra']=float('inf')
            with self.assertRaises(ValueError):save_bundle(tmp,bad)
            self.assertEqual(entry.read_bytes(),previous)
            with patch('amw_tool.drafts.os.replace',side_effect=OSError('injected commit failure')):
                with self.assertRaises(OSError):save_bundle(tmp,self.bundle)
            self.assertEqual(read_bundle(entry),self.bundle)

    def test_concurrent_save_and_read_never_mix_revisions(self):
        with tempfile.TemporaryDirectory() as tmp:
            entry=save_bundle(tmp,self.bundle)
            def writer(number):
                b=copy.deepcopy(self.bundle)
                # Arbitrary incomplete draft markers must remain from one snapshot.
                for part in ('types','project','deployment'):
                    if part=='types':b[part]['types']=[]
                    else:b[part]['marker']=number
                save_bundle(tmp,b)
            with ThreadPoolExecutor(max_workers=8) as pool:
                futures=[pool.submit(writer,n) for n in range(50)]
                while not all(f.done() for f in futures):
                    b=read_bundle(entry)
                    self.assertEqual(b['project'].get('marker'),b['deployment'].get('marker'))
                for f in futures:f.result()
            b=read_bundle(entry);self.assertEqual(b['project']['marker'],b['deployment']['marker'])

    def test_effective_reliability_is_used_in_typed_policy(self):
        b=self.bundle
        b['deployment']['policies']['state']['dds']={'topic':{'reliability.kind':'reliable'}}
        with tempfile.TemporaryDirectory() as tmp:
            emit(validate(b),Path(tmp))
            code=(Path(tmp)/'generated/apps.cpp').read_text()
            self.assertIn('e.policy.reliable=true;',code)
            self.assertNotIn('e.policy.reliable=false;',code)

    def test_http_draft_token_validation_and_concurrent_save(self):
        with tempfile.TemporaryDirectory() as tmp,patch('amw_tool.server.ROOT',Path(tmp)):
            server=create_server(ROOT/'examples/demo/project.cm.json',{},0)
            thread=threading.Thread(target=server.serve_forever);thread.start()
            base=f'http://127.0.0.1:{server.server_port}'
            def post(path,data,token=None):
                req=Request(base+path,data=json.dumps(data).encode(),headers={'X-AMW-Token':token or server.editor_token})
                with urlopen(req,timeout=5) as response:return json.load(response)
            try:
                with self.assertRaises(HTTPError) as error:post('/api/save',self.bundle,'bad')
                self.assertEqual(error.exception.code,403)
                b=copy.deepcopy(self.bundle);b['deployment']['instances']=[]
                with self.assertRaises(HTTPError) as error:post('/api/validate',b)
                self.assertEqual(error.exception.code,422)
                self.assertIn('saved',post('/api/save',b))
                entry=Path(tmp)/'out/editor/demo/project.cm.json'
                self.assertEqual(read_bundle(entry),b)
                # Incomplete drafts must be reopenable by the editor.
                reopened=create_server(entry,{},0);reopened.server_close()
                with ThreadPoolExecutor(max_workers=5) as pool:
                    results=list(pool.map(lambda _:post('/api/save',self.bundle),range(10)))
                self.assertTrue(all('saved' in r for r in results))
                self.assertEqual(read_bundle(entry),self.bundle)
            finally:server.shutdown();thread.join();server.server_close()

if __name__=='__main__':unittest.main()
