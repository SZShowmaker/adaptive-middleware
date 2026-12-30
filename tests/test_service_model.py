import copy
import json
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from amw_tool.generate import emit
from amw_tool.model import ModelError, load_project, validate
from amw_tool.service_model import describe


class ServiceModelTest(unittest.TestCase):
    def setUp(self):
        self.bundle = load_project(ROOT / 'examples/someip/ara.cm.json')['bundle']

    def test_round_trip_and_backwards_compatibility(self):
        original = copy.deepcopy(self.bundle)
        model = validate(self.bundle)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            emit(model, root)
            contract = json.loads((root / 'metadata/service-model.json').read_text())
            self.assertEqual(contract['interfaces'], original['project']['service_interfaces'])
            self.assertEqual(load_project(root / 'ara_demo.amw.json')['bundle'], original)
            self.assertIn('call_perception_check', (root / 'generated/apps.hpp').read_text())
            self.assertIn('checkOutput', (root / 'generated/demo/perception_skeleton.h').read_text())
            self.assertNotIn('request', original['deployment']['someip']['services']['demo.Perception']['methods']['check'])
        self.assertEqual(self.bundle, original)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            emit(load_project(ROOT / 'examples/someip/rpc.cm.json'), root)
            self.assertFalse((root / 'generated/ara').exists())
            self.assertFalse((root / 'metadata/service-model.json').exists())

    def test_malformed_contracts(self):
        for change in [
            lambda s, d: s['fields'][0].update(id=1),
            lambda s, d: s['fields'][0].update(name='frame'),
            lambda s, d: s['fields'][0].update(name='checkOutput'),
            lambda s, d: s['fields'][0].update(setter=False),
            lambda s, d: s['methods']['check']['response'].update(version='9.0.0'),
            lambda s, d: s['methods']['check'].pop('request'),
            lambda s, d: s['events'][0].update(name='FindService'),
            lambda s, d: d.pop('methods'),
            lambda s, d: d['methods']['check'].update(s['methods']['check']),
            lambda s, d: d['events']['1'].update(getter_id=10),
            lambda s, d: d['events']['2'].pop('getter_id'),
            lambda s, d: s.pop('fields'),
        ]:
            b = copy.deepcopy(self.bundle)
            change(b['project']['service_interfaces'][0], b['deployment']['someip']['services']['demo.Perception'])
            with self.subTest(line=change.__code__.co_firstlineno), self.assertRaises(ModelError):
                validate(b)
        self.bundle['project']['ara_com'] = False
        with self.assertRaisesRegex(ModelError, 'ara_com'):
            validate(self.bundle)

    def test_read_only_field_only(self):
        self.bundle['deployment'].pop('ara')
        s = self.bundle['project']['service_interfaces'][0]
        d = self.bundle['deployment']['someip']['services']['demo.Perception']
        s['events'].clear()
        s['fields'][0]['setter'] = False
        d['events'].pop('1')
        d['events']['2'].pop('setter_id')
        self.bundle['project']['apps'][1]['requires'][0]['events'] = [2]
        model = validate(self.bundle)
        self.assertEqual(model['services']['demo.Perception']['events'][0]['name'], 'health')
        self.assertEqual(describe(model)['interfaces'][0]['events'], [])

    def test_mapping(self):
        self.bundle['deployment']['someip']['instances']['camera_front']['external'] = True
        model = validate(self.bundle)
        contract = describe(model)
        ids = {x['specifier']: x['identifier'] for x in contract['required_instances']}
        self.assertEqual(ids, {'monitor/perception': 'front', 'recorder/perception': 'front',
                               'rear_monitor/perception': 'rear'})
        with tempfile.TemporaryDirectory() as tmp:
            emit(model, Path(tmp))
            header = (Path(tmp) / 'generated/demo/perception_skeleton.h').read_text()
            self.assertIn('camera_rear/perception', header)
            self.assertNotIn('camera_front/perception', header)

    def test_dds_profiles(self):
        b = load_project(ROOT / 'examples/demo/project.cm.json')['bundle']
        b['project']['ara_com'] = True
        for settings in [dict(payload_mode='typed'), dict(payload_mode='binary', codec='amw1'),
                         dict(payload_mode='binary', codec='pcb1')]:
            b['deployment']['fastdds'] = settings
            self.assertTrue(describe(validate(b))['required_instances'])
        b['deployment']['fastdds'] = dict(payload_mode='binary', codec='raw')
        with self.assertRaisesRegex(ModelError, 'Raw'):
            validate(b)
        b['project']['service_interfaces'][0]['methods'] = self.bundle['project']['service_interfaces'][0]['methods']
        with self.assertRaisesRegex(ModelError, 'vSomeIP'):
            validate(b)

    def test_version_filter(self):
        from amw_tool.model import routes
        from amw_tool.someip import methods
        for binding in ('someip', 'demo'):
            bundle = load_project(ROOT / f'examples/{binding}/ara.cm.json')['bundle']
            policy = bundle['deployment']['ara']
            group = policy['discovery_groups']['fleet/all']
            group['ports'].reverse()
            for match, requested, expected in [
                ('minimum','1.1.0',['rear_monitor/perception']),
                ('minimum','2.0.0',[]),
                ('exact','1.0.0',['monitor/perception']),
                ('any_minor','1.7.0',group['ports']),
                ('any_minor','0.0.0',[]),
            ]:
                group.update(match=match, required_version=requested)
                model = validate(bundle)
                contract = describe(model)
                self.assertEqual(contract['discovery_groups']['fleet/all']['selected'], expected)
                self.assertEqual(contract['discovery_groups']['fleet/blocked']['selected'], [])
            for iid in ('camera_rear', 'rear_monitor'):
                for route in routes(model, iid):
                    if binding == 'demo':
                        self.assertIn('/1.2.0/rear/', route['topic'])
                    else:
                        self.assertEqual(route['someip']['minor'], 2)
                        self.assertEqual(next(methods(model, iid))['minor'], 2)

    def test_deployment_rejections(self):
        for change in (
            lambda cfg: cfg.update(minimum_send_interval_ms={'demo.Perception.health.get': -1}),
            lambda cfg: cfg.update(minimum_send_interval_ms={'demo.Perception.check': True}),
            lambda cfg: cfg.update(minimum_send_interval_ms={'demo.Perception.frame.set': 10}),
            lambda cfg: cfg.update(provided_versions={'monitor/perception':'1.0.0'}),
            lambda cfg: cfg.update(provided_versions={'camera_front/perception':'2.0.0'}),
            lambda cfg: cfg.update(provided_versions={'camera_front/perception':'1.0.1'}),
            lambda cfg: cfg['discovery_groups']['fleet/all'].update(ports=['missing/port']),
            lambda cfg: cfg['discovery_groups']['fleet/all'].update(ports=['monitor/perception','recorder/perception']),
            lambda cfg: cfg['discovery_groups']['fleet/all'].update(match='invalid'),
            lambda cfg: cfg['discovery_groups']['fleet/all'].update(blocked_versions=['1.4294967295.0']),
            lambda cfg: cfg['discovery_groups'].update({'monitor/perception':cfg['discovery_groups']['fleet/all']}),
            lambda cfg: cfg['discovery_groups'].update({'a/b"':cfg['discovery_groups']['fleet/all']}),
        ):
            b = copy.deepcopy(self.bundle)
            change(b['deployment']['ara'])
            with self.subTest(line=change.__code__.co_firstlineno), self.assertRaises(ModelError):
                validate(b)

    def test_opt_in_only(self):
        from amw_tool.model import routes
        bundle = load_project(ROOT / 'examples/demo/ara.cm.json')['bundle']
        bundle['project'].pop('ara_com')
        with self.assertRaisesRegex(ModelError, 'ara_com'):
            validate(bundle)
        bundle['deployment'].pop('ara')
        baseline = validate(bundle)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            emit(baseline, root)
            self.assertFalse((root/'generated/ara').exists())
            self.assertFalse((root/'metadata/service-model.json').exists())
        bundle['project']['ara_com'] = True
        model = validate(bundle)
        self.assertEqual(describe(model)['minimum_send_interval_ms'], {})
        self.assertEqual(describe(model)['discovery_groups'], {})
        for iid in model['instances']:
            self.assertEqual(routes(model,iid), routes(baseline,iid))
