"""Golden binary contract and rejection tests, independent of DDS."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
from amw_tool.generate import emit
from amw_tool.model import read_bundle, validate, ModelError
from amw_tool.codec import layout


class BinaryCodecTests(unittest.TestCase):
    def setUp(self):
        self.bundle = read_bundle(ROOT/'examples/amw1/project.cm.json')

    def test_signature_scope(self):
        def signature(codec):
            model = validate(self.bundle)
            return layout(model['types'], model['order'], codec)[2]['example.Payload']
        amw, pcb = signature('amw1'), signature('pcb1')
        self.assertEqual(amw, 3810435728)
        mode = self.bundle['types']['types'][0]
        mode['description'] = 'Revised documentation'
        self.assertEqual(amw, signature('amw1'))
        self.assertNotEqual(pcb, signature('pcb1'))
        mode['enumerators'].append('Standby')
        self.assertNotEqual(amw, signature('amw1'))

    def test_header_limit_and_unknown_profile(self):
        settings = self.bundle['deployment']['fastdds']
        settings['max_payload_bytes'] = 35
        with self.assertRaisesRegex(ModelError, '8-byte header'):
            validate(self.bundle)
        settings['codec'] = 'raw'
        validate(self.bundle)
        settings['codec'] = 'unrecognized'
        with self.assertRaises(ModelError):
            validate(self.bundle)

    def test_cpp_profiles(self):
        for profile in ('amw1', 'pcb1'):
            with self.subTest(profile=profile), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                self.bundle['deployment']['fastdds']['codec'] = profile
                emit(validate(self.bundle), root)
                contract = json.loads((root/'metadata/binary-layout.json').read_text())
                self.assertEqual(contract['profile'], profile)
                subprocess.run(['c++', '-std=c++17', '-I', root/'generated', '-I', ROOT/'include',
                                ROOT/'tests/codec.cpp', '-o', root/'check'], check=True)
                subprocess.run([root/'check', profile.upper()], check=True)
