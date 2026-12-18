import io
from pathlib import Path
import sys
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from amw_tool.live import Session, options
from amw_tool.model import read_bundle


class LiveTests(unittest.TestCase):
    def test_merge_and_validate(self):
        observer = Session({})
        meta = observer.request('catalog', {'bundle':read_bundle(ROOT/'examples/amw1/project.cm.json')})
        key = meta['routes'][0]['key']
        for data in ({'only':[]}, {'only':['unknown']}, {'only':[key], 'peer':'not-an-address'}):
            with self.assertRaises(ValueError):
                options(meta,data)
        self.assertEqual(options(meta, {'only':[key]}), ['--stdin','--only',key])
        observer.rows = {}
        observer.consume(io.StringIO('log\n{"key":"a","received":1,"fields":{"v":2}}\n'
                                     '{"key":"a","received":1,"hz":0}\n'), {'a'})
        self.assertEqual(observer.rows['a']['fields'],{'v':2})
        observer.consume(io.StringIO('{"key":"a","received":2,"fields":{},"invalid":1}\n'), {'a'})
        self.assertEqual(observer.rows['a']['fields'],{})

    def test_session_ownership_and_close(self):
        observer = Session({})
        data = {'bundle':read_bundle(ROOT/'examples/amw1/project.cm.json')}
        data['only'] = [observer.request('catalog',data)['routes'][0]['key']]
        entered = threading.Event()
        def prepare(*_):
            entered.set()
            observer.cancel.wait(5)
        with patch.object(observer, 'prepare', prepare):
            token = observer.request('start', data)
            self.assertTrue(entered.wait(2))
            with self.assertRaises(ValueError):
                observer.request('start',data)
            with self.assertRaises(ValueError):
                observer.request('stop',{'session':'obsolete'})
            self.assertFalse(observer.cancel.is_set())
            observer.close()
            self.assertEqual(observer.request('state',token)['status'],'stopped')
