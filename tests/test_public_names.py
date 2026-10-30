"""Public aliases must survive a version change without changing the wire contract."""
import copy
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from amw_tool.generate import emit
from amw_tool.model import ModelError, load_project, validate, validate_types


def bump(value):
    if isinstance(value, dict):
        return {k: ('2.3.4' if k == 'version' else bump(v)) for k, v in value.items()}
    if isinstance(value, list):
        return [bump(v) for v in value]
    return value


class PublicNamesTests(unittest.TestCase):
    def test_single_version_required_before_apps_and_for_every_binding(self):
        for project in ('demo', 'someip', 'binary'):
            bundle = load_project(ROOT / f'examples/{project}/project.cm.json')['bundle']
            duplicate = copy.deepcopy(bundle['types']['types'][0])
            duplicate['version'] = '2.0.0'
            bundle['types']['types'].append(duplicate)
            for check, value in ((validate_types, bundle['types']), (validate, bundle)):
                with self.subTest(project=project, validator=check.__name__):
                    with self.assertRaisesRegex(ModelError, 'multiple versions.*keep one version'):
                        check(value)

    def test_alias_collisions(self):
        for ids in [('a.B', 'a_B'), ('a.B', 'a_b'), ('a.B', 'a.B_v1_0_0'), ('valid',), ('sw',), ('domain_id',)]:
            library = {'format_version': 1, 'types': [
                {'id': name, 'version': '1.0.0', 'kind': 'enum', 'enumerators': ['Ready']}
                for name in ids]}
            with self.subTest(ids=ids), self.assertRaisesRegex(ModelError, 'name collision'):
                validate_types(library)
        bundle = load_project(ROOT / 'examples/demo/project.cm.json')['bundle']
        bundle['project']['apps'][0]['id'] = 'demo_Frame'
        with self.assertRaisesRegex(ModelError, 'name collision'):
            validate(bundle)

    def test_aliases_compile_and_app_signatures_survive_version_upgrade(self):
        for project in ('demo', 'someip'):
            bundle = load_project(ROOT / f'examples/{project}/project.cm.json')['bundle']
            bundle['types']['types'] += [
                {'id': 'sample.Mode', 'version': '1.0.0', 'kind': 'enum', 'enumerators': ['Ready']},
                {'id': 'sample.Nested', 'version': '1.0.0', 'kind': 'struct', 'fields': [
                    {'id': 1, 'name': 'sample_Mode', 'type': {'ref': 'sample.Mode', 'version': '1.0.0'}},
                    {'id': 2, 'name': 'modes', 'type': {'kind': 'array', 'length': 2, 'element': {'ref': 'sample.Mode', 'version': '1.0.0'}}},
                    {'id': 3, 'name': 'objects', 'type': {'kind': 'sequence', 'max_length': 2, 'element': {'ref': 'demo.Object', 'version': '1.0.0'}}}]}]
            with self.subTest(project=project), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                headers = []
                for index, source in enumerate((bundle, bump(bundle))):
                    output = root / str(index)
                    emit(validate(source), output)
                    headers.append((output / 'generated/apps.hpp').read_text())
                    self.assertNotRegex(headers[-1], r'_v\d+_\d+_\d+')
                    types = (output / 'generated/types.hpp').read_text()
                    version = ('1_0_0', '2_3_4')[index]
                    self.assertIn(f'using demo_Frame = demo_Frame_v{version};', types)
                    self.assertIn('::amw_generated::sample_Mode sample_Mode', types)
                    probe = output / 'probe.cpp'
                    probe.write_text('''#include "apps.hpp"
#include <type_traits>
using namespace amw_generated;
static_assert(std::is_same_v<demo_Frame, demo_Frame_vVERSION>);
static_assert(std::is_same_v<sample_Mode, sample_Mode_vVERSION>);
static_assert(std::is_same_v<decltype(producer::perception_frame), amw::cm::Publisher<demo_Frame>>);
void consume(consumer& app) {
    app.on_perception_frame([](std::shared_ptr<const demo_Frame>, amw::cm::SampleInfo){});
}
int main() {
    sample_Nested n; n.sample_Mode = sample_Mode::Ready;
    n.modes[0] = sample_Mode::Ready; n.objects.push_back({7, 12.5f});
    return valid(n) && bytes(n) > 0 ? 0 : 1;
}
'''.replace('VERSION', version))
                    subprocess.run(['c++', '-std=c++17', '-fsyntax-only', '-I'+str(ROOT/'include'),
                                    '-I'+str(output/'generated'), str(probe)], check=True, capture_output=True)
                self.assertEqual(headers[0], headers[1])

    def test_public_type_can_share_name_with_endpoint_member(self):
        bundle = load_project(ROOT / 'examples/demo/project.cm.json')['bundle']
        frame = copy.deepcopy(next(t for t in bundle['types']['types'] if t['id'] == 'demo.Frame'))
        frame['id'] = 'perception.frame'
        bundle['types']['types'].append(frame)
        for service in bundle['project']['service_interfaces']:
            for event in service['events']:
                if event['type']['ref'] == 'demo.Frame':
                    event['type']['ref'] = 'perception.frame'
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp)
            emit(validate(bundle), output)
            probe = output / 'probe.cpp'
            probe.write_text('''#include "apps.hpp"
void use(amw_generated::producer& producer, amw_generated::consumer& consumer) {
    amw_generated::perception_frame frame;
    producer.perception_frame.try_publish(frame);
    consumer.on_perception_frame([](std::shared_ptr<const amw_generated::perception_frame>, auto){});
}
''')
            subprocess.run(['c++', '-std=c++17', '-fsyntax-only', '-I'+str(ROOT/'include'),
                            '-I'+str(output/'generated'), str(probe)], check=True, capture_output=True)
