import copy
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
        for key,value in [('data_sharing.kind','on'),('representation.kinds',['xcdr2'])]:
            bundle=copy.deepcopy(self.bundle)
            bundle['deployment']['policies']['state']['dds']={'writer':{key:value}}
            with self.assertRaises(ModelError):validate(bundle)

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
            self.assertNotIn('example_Payload',(output/'generated/types.hpp').read_text())
            self.assertIn('BinaryPublisher',(output/'generated/apps.hpp').read_text())
            self.assertEqual(len(list((output/'generated/endpoints').glob('*.cpp'))),3)
            for forbidden in ('runtime/src/log.cpp','runtime/src/time.cpp','config/logging.xml'):
                self.assertNotIn(forbidden,manifest['files'])
            self.assertIn('binary_registry',(output/'generated/endpoints/platform.cpp').read_text())

if __name__=='__main__':unittest.main()
