import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from amw_tool import monitor_generate
from amw_tool.model import read_bundle, validate


class MonitorTests(unittest.TestCase):
    def test_catalog_and_read_only_sources(self):
        for project, mode in [('binary','raw'), ('amw1','amw1'), ('demo','typed'), ('someip','someip')]:
            with self.subTest(project=project), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                bundle = read_bundle(ROOT / 'examples' / project / 'project.cm.json')
                path = root / 'example.amw.json'
                path.write_text(json.dumps(bundle))
                model = validate(read_bundle(path))
                monitor_generate.emit(model,root)
                info = json.loads((root / 'metadata/monitor.json').read_text())
                self.assertEqual(info['mode'],mode)
                self.assertTrue(info['routes'])
                self.assertEqual(len(info['routes']),len({r['key'] for r in info['routes']}))
                source = (root / 'monitor/main.cpp').read_text()
                self.assertNotIn('add_publisher',source)
                self.assertEqual('decode_shared' in source,mode=='amw1')
                if project in ('demo','someip'):
                    self.assertEqual(info['routes'][0]['targets'],['monitor','recorder'])
                if mode=='someip':
                    self.assertEqual(info['hosts'],['local'])
                    self.assertIn('event_id',info['routes'][0]['someip'])
