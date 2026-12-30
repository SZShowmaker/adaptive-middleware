"""Keep the scope, implementation and test references of the R25-11 matrix linked."""
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


class TraceabilityTest(unittest.TestCase):
    def test_clause_evidence(self):
        matrix = json.loads((ROOT/'docs/development/CM_TRACEABILITY.json').read_text(encoding='utf-8'))
        self.assertEqual(matrix['release'], 'R25-11')
        seen = set()
        for record in matrix['records']:
            with self.subTest(scope=record['scope']):
                self.assertIn(record['stage'], ('P4', 'P5', 'P6', 'P7'))
                self.assertIn(record['status'], ('partial', 'subset', 'deferred'))
                self.assertTrue(record['limitation'] and record['binding'] and record['clauses'])
                for code in record['clauses']:
                    self.assertRegex(code, r'^(?:SWS_(?:CM|CORE)|PRS_SOMEIP|TPS_MANI)_[0-9]{5}$')
                    self.assertIn(code.split('_')[1], matrix['specifications'])
                    self.assertNotIn(code, seen)
                    seen.add(code)
                if record['status'] != 'deferred':
                    self.assertTrue(record['implementation'] and record['tests'])
                for source in record['implementation']:
                    self.assertTrue((ROOT/source).is_file(), source)
                for evidence in record['tests']:
                    path, marker = evidence.split('#', 1)
                    self.assertTrue(marker and marker in (ROOT/path).read_text(encoding='utf-8'), evidence)
        self.assertEqual({r['stage'] for r in matrix['records']}, {'P4','P5','P6','P7'})
        for code in ('PRS_SOMEIP_00759','SWS_CM_10291','TPS_MANI_03041','TPS_MANI_03101','TPS_MANI_03000'):
            self.assertIn(code, seen)
        for code in ('10432','10411','00138','00143','00822','00824','00826','00118','00124','00102','10202'):
            self.assertIn('SWS_CM_'+code, seen)
