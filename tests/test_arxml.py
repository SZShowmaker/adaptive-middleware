"""The R25-11 projection is both readable and authoritative for native data."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from amw_tool import arxml
from amw_tool.generate import emit
from amw_tool.model import ModelError, load_project, validate


def extended():
    b = load_project(ROOT/'examples/someip/ara.cm.json')['bundle']
    b['types']['types'].extend([
        dict(id='demo.Mode', version='1.1.0', kind='enum', enumerators=['Cold','Hot']),
        dict(id='demo.Meta', version='1.0.0', kind='struct', description='状态 & 名称', fields=[
            dict(id=1, name='mode', type=dict(ref='demo.Mode', version='1.1.0')),
            dict(id=2, name='labels', type=dict(kind='array', length=2,
                 element=dict(kind='string', max_length=30)))])])
    b['deployment']['someip']['services']['demo.Perception']['events']['2'].update(transport='tcp', eventgroup_id=1)
    return validate(b)


class ArxmlTest(unittest.TestCase):
    def setUp(self):
        self.model = load_project(ROOT/'examples/someip/ara.cm.json')
        self.xml = arxml.export(self.model)

    def test_roundtrip_and_generated_artifact(self):
        for model in (self.model, extended()):
            with tempfile.TemporaryDirectory() as folder:
                emit(model, Path(folder))
                file = Path(folder)/'metadata/service-model.arxml'
                self.assertEqual(file.read_text(), arxml.export(model))
                again = load_project(file)
                self.assertEqual(model['bundle'], again['bundle'])
                self.assertEqual(file.read_text(), arxml.export(again))
                second = Path(folder)/'reloaded'
                emit(again, second)
                for subdir in ('generated','config'):
                    first = Path(folder)/subdir
                    def snapshot(directory):
                        return {f.relative_to(directory):f.read_bytes() for f in directory.rglob('*') if f.is_file()}
                    self.assertEqual(snapshot(first), snapshot(second/subdir))
                self.assertNotIn('"service_interfaces"', file.read_text())
        for path in ('demo/ara.cm.json', 'someip/rpc.cm.json'):
            with self.assertRaisesRegex(ModelError, 'vsomeip'):
                arxml.export(load_project(ROOT/'examples'/path))

    def test_native_service_and_wire_edits(self):
        self.assertIn('<EVENT-ID>1</EVENT-ID>', self.xml)
        xml = self.xml.replace('<EVENT-ID>1<','<EVENT-ID>0<').replace('<METHOD-ID>1<','<METHOD-ID>7<')
        xml = xml.replace('<SERVICE-INTERFACE-ID>20419<','<SERVICE-INTERFACE-ID>20420<')
        xml = xml.replace('MOST-SIGNIFICANT-BYTE-LAST','MOST-SIGNIFICANT-BYTE-FIRST')
        xml = xml.replace('>0.12</MINIMUM-SEND-INTERVAL>', '>0.15</MINIMUM-SEND-INTERVAL>')
        xml = xml.replace('>50252<','>50256<')
        dep = arxml.parse(xml)['deployment']
        sip = dep['someip']
        cfg = sip['services']['demo.Perception']
        self.assertEqual(cfg['events']['1']['event_id'], 32768)
        self.assertEqual(cfg['service_id'], 20420)
        self.assertEqual(cfg['methods']['check']['method_id'], 7)
        self.assertEqual(sip['serialization']['byte_order'], 'big')
        self.assertEqual(sip['instances']['camera_front']['ports']['perception']['instance_id'], 50256)
        self.assertEqual(dep['ara']['minimum_send_interval_ms']['demo.Perception.frame'], 150)

    def test_event_only_and_no_policy(self):
        b = load_project(ROOT/'examples/someip/project.cm.json')['bundle']
        b['project']['ara_com'] = True
        self.assertEqual(arxml.parse(arxml.export(validate(b))), b)

    def test_reject_inconsistent_exchange(self):
        for token, replacement in [
            ('AUTOSAR_00054','AUTOSAR_00053'), ('/Type1/Frame','/Type1/Missing'),
            ('DEST="FIELD"', 'DEST="SERVICE-INTERFACE"'),
            ('<EVENT-ID>1<','<EVENT-ID>32769<'), ('<EVENT-ID>1<','<EVENT-ID>2<'),
            ('<METHOD-ID>1<','<METHOD-ID>6<'), ('<HAS-GETTER>true','<HAS-GETTER>false'),
            ('<SHORT-NAME>Deployment1','<SHORT-NAME>Deployment0'),
            ('<REQUIRED-SERVICE-INSTANCE-ID>50252','<REQUIRED-SERVICE-INSTANCE-ID>1'),
            ('<ALIGNMENT>8','<ALIGNMENT>16'), ('>0.12</MINIMUM','>0.1234</MINIMUM'),
            ('<AUTOSAR ', '<!DOCTYPE AUTOSAR [<!ENTITY test "x">]><AUTOSAR '),
            ('<AR-PACKAGES>', '<AR-PACKAGES><UNSUPPORTED/>'), ('</AUTOSAR>', '')]:
            with self.subTest(token=token):
                self.assertIn(token, self.xml)
                with self.assertRaises(ModelError):
                    arxml.parse(self.xml.replace(token, replacement, 1))
