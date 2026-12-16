import copy
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from amw_tool.model import load_project,validate,ModelError
from amw_tool.generate import generate
from amw_tool.cli import configuration

class BinaryTests(unittest.TestCase):
    def setUp(self):
        self.bundle=load_project(ROOT/'examples/binary/project.cm.json')['bundle']

    def test_defaults_and_reliable_queue_contract(self):
        del self.bundle['deployment']['fastdds']
        validate(self.bundle)
        self.bundle['deployment']['policies']['command']['overflow']='discard_oldest'
        with self.assertRaisesRegex(ModelError,'overflow=reject'):validate(self.bundle)

    def test_unsupported_qos_rejected(self):
        for scope,key,value in [('writer','data_sharing.kind','auto'),
                                ('writer','data_sharing.kind','on'),
                                ('reader','type_consistency.force_type_validation',True),
                                ('topic','representation.kinds',['xcdr2']),
                                ('writer','representation.kinds',['xcdr2'])]:
            with self.subTest(scope=scope,key=key,value=value):
                bundle=copy.deepcopy(self.bundle)
                bundle['deployment']['policies']['state']['dds']={scope:{key:value}}
                with self.assertRaisesRegex(ModelError,key):validate(bundle)

    def test_bounds(self):
        for value in (0,16777217,True):
            self.bundle['deployment']['fastdds']['max_payload_bytes']=value
            with self.assertRaises(ModelError):validate(self.bundle)

    def test_generated_constant_name_collision(self):
        self.bundle['project']['apps'][0]['id']='max_payload_bytes'
        with self.assertRaisesRegex(ModelError,'name collision'):validate(self.bundle)

    def test_generation_without_java_and_without_business_serializers(self):
        config=configuration();config['java']='/does/not/exist';config['generator_jar']='/missing.jar'
        with tempfile.TemporaryDirectory() as directory:
            output=Path(directory)/'AmwKit'
            manifest=generate(validate(self.bundle),output,config)
            self.assertEqual(manifest['payload_mode'],'binary')
            self.assertNotIn('generator_sha256',manifest)
            self.assertFalse((output/'generated/wire').exists())
            for name in ('types.hpp','apps.cpp','qos.hpp'):
                self.assertFalse((output/'generated'/name).exists())
                self.assertNotIn('generated/'+name,manifest['files'])
            self.assertIn('#include <amw/cm/bytes.hpp>',(output/'generated/apps.hpp').read_text())
            self.assertIn('BinaryPublisher',(output/'generated/apps.hpp').read_text())
            self.assertEqual(len(list((output/'generated/endpoints').glob('*.cpp'))),3)
            for forbidden in ('runtime/src/log.cpp','runtime/src/time.cpp','config/logging.xml'):
                self.assertNotIn(forbidden,manifest['files'])
            self.assertIn('binary_registry',(output/'generated/endpoints/platform.cpp').read_text())

    def test_package_upgrade_and_mode_switch_remove_obsolete_files(self):
        config=configuration()
        model=validate(self.bundle)
        with tempfile.TemporaryDirectory() as directory:
            output=Path(directory)/'AmwKit'
            manifest=generate(model,output,config)
            # Simulate a clean package from the layout with placeholder entry files.
            placeholders={
                'apps.cpp':'// Endpoint implementations are compiled separately from endpoints/.\n',
                'qos.hpp':'// Private per-App QoS definitions are in endpoints/*_qos.hpp.\n',
                'types.hpp':'#pragma once\n#include <amw/cm/bytes.hpp>\n',
            }
            for name,content in placeholders.items():
                (output/'generated'/name).write_text(content)
                manifest['files']['generated/'+name]=hashlib.sha256(content.encode()).hexdigest()
            (output/'generation-manifest.json').write_text(json.dumps(manifest))
            edited=output/'generated/apps.cpp'
            edited.write_text('// application customization\n')
            with self.assertRaisesRegex(ModelError,'was edited: generated/apps.cpp'):
                generate(model,output,config)
            self.assertEqual(edited.read_text(),'// application customization\n')
            edited.write_text(placeholders['apps.cpp'])
            generate(model,output,config)
            for name in placeholders:self.assertFalse((output/'generated'/name).exists())
            typed=load_project(ROOT/'examples/demo/project.cm.json')
            generate(typed,output,config)
            for name in placeholders:self.assertTrue((output/'generated'/name).is_file())
            manifest=generate(model,output,config)
            for name in placeholders:
                self.assertFalse((output/'generated'/name).exists())
                self.assertNotIn('generated/'+name,manifest['files'])
            self.assertFalse((output/'generated/wire').exists())

if __name__=='__main__':unittest.main()
