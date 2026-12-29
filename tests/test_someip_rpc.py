import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from amw_tool.generate import emit
from amw_tool.model import ModelError, load_project, validate
from amw_tool.someip import configuration, methods


class RpcModelTest(unittest.TestCase):
    def setUp(self):
        self.bundle = load_project(ROOT/'examples/someip/rpc.cm.json')['bundle']
        self.service = self.bundle['deployment']['someip']['services']['demo.Perception']

    def test_invalid_method_and_field(self):
        changes = [
            lambda m, e: m.update(method_id=0),
            lambda m, e: m.update(method_id=3),
            lambda m, e: m.update(method_id=1.0),
            lambda m, e: m.update(method_id=32768),
            lambda m, e: m['request'].update(version='1.0.1'),
            lambda m, e: m['response'].update(ref='missing'),
            lambda m, e: m.pop('request'),
            lambda m, e: e.pop('getter_id'),
            lambda m, e: e.update(setter_id=2),
            lambda m, e: e.update(getter_id=32769),
            lambda m, e: m.update(transport='udp',request={'ref':'demo.Frame','version':'1.0.0'}),
        ]
        self.bundle['types']['types'][1]['fields'][2]['type']['max_length'] = 512
        for index, change in enumerate(changes):
            with self.subTest(index=index):
                bundle = copy.deepcopy(self.bundle)
                service = bundle['deployment']['someip']['services']['demo.Perception']
                change(service['methods']['check'], service['events']['2'])
                with self.assertRaises(ModelError):
                    validate(bundle)

    def test_invalid_name(self):
        for method in ('class', 'health', 'invalid-name'):
            with self.subTest(method=method):
                self.service['methods'] = {method: next(iter(self.service['methods'].values()))}
                with self.assertRaises(ModelError):
                    validate(self.bundle)

    def test_contract_and_read_only_field(self):
        self.service['events']['2'].pop('setter_id')
        model = validate(self.bundle)
        front = next(methods(model, 'monitor'))
        rear = next(methods(model, 'rear_monitor'))
        self.assertNotEqual(front['instance_id'], rear['instance_id'])
        self.assertTrue(configuration(model,'monitor')['services'][0]['events'][1]['is_field'])
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            emit(model,root)
            api = (root/'generated/apps.hpp').read_text()
            self.assertIn('get_perception_health',api)
            self.assertNotIn('set_perception_health',api)
            self.assertIn('handle_perception_check',api)
            self.assertIn('call_perception_check',api)
            contract = json.loads((root/'metadata/someip-contract.json').read_text())
            self.assertEqual(contract['methods']['monitor'],[front])
            self.assertEqual(contract['instances']['monitor'][1]['getter_id'],2)

    def test_method_only_transport(self):
        self.service['events']['1']['transport'] = 'udp'
        model = validate(self.bundle)
        service = configuration(model,'camera_front')['services'][0]
        self.assertIn('reliable', service)
        self.assertIn('unreliable', service)
