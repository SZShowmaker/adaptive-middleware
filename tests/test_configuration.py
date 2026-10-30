"""Public CLI configuration must resolve external SDK paths without a bundled host."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from amw_tool import cli


class ConfigurationTests(unittest.TestCase):
    def test_default_uses_checkout_local_config(self):
        with tempfile.TemporaryDirectory(prefix='amw config ') as directory:
            root = Path(directory)
            (root / 'config.local.json').write_text(json.dumps({
                'java': 'java', 'generator_jar': 'tools/gen.jar',
                'delivery_sdks': {'linux-x64': {'sdk_prefix': 'sdk/native'}},
            }))
            with patch.object(cli, 'ROOT', root):
                result = cli.configuration()
            self.assertEqual(result['java'], 'java')
            self.assertEqual(result['generator_jar'], str(root / 'tools/gen.jar'))
            self.assertEqual(result['delivery_sdks']['linux-x64']['sdk_prefix'],
                             str(root / 'sdk/native'))

    def test_explicit_config_resolves_against_its_own_directory(self):
        with tempfile.TemporaryDirectory(prefix='amw config ') as directory:
            root = Path(directory)
            path = root / 'profile.json'
            path.write_text(json.dumps({
                'java': 'jdk/bin/java', 'preprocessor': 'tools/preprocess',
                'vsomeip_delivery_sdks': {'linux-x64': {
                    'sdk_prefix': 'sdk/someip',
                    'extra_files': {'share/license': 'licenses/dependency.txt'},
                }},
            }))
            with patch.object(cli, 'ROOT', root / 'unconfigured-checkout'):
                result = cli.configuration(path)
            self.assertEqual(result['java'], str(root / 'jdk/bin/java'))
            self.assertEqual(result['preprocessor'], str(root / 'tools/preprocess'))
            profile = result['vsomeip_delivery_sdks']['linux-x64']
            self.assertEqual(profile['sdk_prefix'], str(root / 'sdk/someip'))
            self.assertEqual(profile['extra_files']['share/license'],
                             str(root / 'licenses/dependency.txt'))

    def test_missing_local_config_is_not_silently_replaced(self):
        with tempfile.TemporaryDirectory() as directory:
            with patch.object(cli, 'ROOT', Path(directory)):
                with self.assertRaises(FileNotFoundError):
                    cli.configuration()
