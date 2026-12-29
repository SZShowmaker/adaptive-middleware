"""Binary contracts shared by semantic validation, the generator and the inspector."""
import hashlib
import json
from pathlib import Path

from .model import public_typename, typename, typekey, fail


def layout(types, order, profile):
    fixed, minimum, signatures, dependencies = {}, {}, {}, {}

    def size(d, variable):
        if isinstance(d, str):
            return 1 if d == 'bool' else int(''.join(c for c in d if c.isdigit())) // 8
        if 'ref' in d:
            return (minimum if variable else fixed)[typekey(d)]
        if d['kind'] == 'array':
            return d['length'] * size(d['element'], variable)
        return 4 if variable else 0

    for k in order:
        t = types[k]
        fields = t.get('fields', [])
        closure = {k}
        for f in fields:
            d = f['type']
            while isinstance(d, dict) and 'element' in d:
                d = d['element']
            if isinstance(d, dict) and 'ref' in d:
                closure.update(dependencies[typekey(d)])
        dependencies[k] = closure
        sizes = [size(f['type'], False) for f in fields]
        fixed[k] = (sum(sizes) if all(sizes) else 0) if fields else 4
        minimum[k] = sum(size(f['type'], True) for f in fields) if fields else 4
        # PCB1 includes annotations. AMW1 hashes only the structural type closure.
        def structural(obj):
            if isinstance(obj, dict):
                return {name: structural(v) for name, v in obj.items() if name not in ('description', 'unit')}
            if isinstance(obj, list):
                return [structural(v) for v in obj]
            return obj
        contract = [types[ref] for ref in sorted(closure)]
        if profile == 'amw1':
            contract = structural(contract)
        data = json.dumps(contract, sort_keys=True, separators=(',', ':')).encode()
        signatures[k[0]] = int.from_bytes(hashlib.sha256(data).digest()[:4], 'little')
    return fixed, minimum, signatures


def check(types, order, services, settings):
    profile = settings.get('codec', 'raw')
    if profile == 'raw':
        return
    _, minimum, signatures = layout(types, order, profile)
    if len(set(signatures.values())) != len(signatures):
        fail('types', 'binary schema signature collision')
    for service in services.values():
        for event in service['events']:
            if minimum[typekey(event['type'])] + 8 > settings['max_payload_bytes']:
                fail(event['name'], 'minimum encoded payload including 8-byte header exceeds max_payload_bytes')


def bounds(d):
    result = ''
    while isinstance(d, dict):
        if 'max_length' in d:
            result += ', ' + str(d['max_length'])
        d = d.get('element')
    return result


def emit(model, root, settings):
    from .generate import cpp, write
    profile = settings.get('codec', 'raw')
    if profile == 'raw':
        return
    types = model['types']
    fixed, _, signatures = layout(types, model['order'], profile)
    magic = profile.upper()
    limit = settings['max_payload_bytes']
    header = ['#pragma once', '#include <array>', '#include <cstdint>', '#include <cstddef>',
              '#include <string>', '#include <vector>', 'namespace amw_generated {']
    traits = ['namespace amw_binary {', 'template<class T> struct Signature;',
              'template<class T> struct FixedPayloadSize;']
    for key in model['order']:
        t = types[key]
        ref = {'ref': key[0], 'version': key[1]}
        n, alias = typename(ref), public_typename(ref)
        if t['kind'] == 'enum':
            header.append(f'enum class {n} : int32_t {{' + ', '.join(t['enumerators']) + '};')
        else:
            header.append(f'struct {n} {{')
            for field in t['fields']:
                header.append(f'    {cpp(field["type"])} {field["name"]}{{}};')
            header.append('};')
        header.append(f'using {alias} = {n};')
        q = '::amw_generated::' + alias
        traits += [f'template<> struct Signature<{q}> {{ static constexpr uint32_t value={signatures[key[0]]}u; }};',
                   f'template<> struct FixedPayloadSize<{q}> {{ static constexpr std::size_t value={fixed[key]}; }};']
        if t['kind'] == 'enum':
            traits.append(f'inline bool known({q} v) {{ return static_cast<uint32_t>(v) < {len(t["enumerators"])}u; }}')
            continue
        for const in ('', 'const '):
            traits.append(f'template<class Archive> void visit(Archive& a, {const}{q}& v) {{')
            for field in t['fields']:
                traits.append(f'    a(v.{field["name"]}{bounds(field["type"])});')
            traits.append('}')
    write(root/'generated/types.hpp', '\n'.join(header + ['}'] + traits + ['}'])+'\n')
    source = Path(__file__).with_name('templates').joinpath('binary_codec.hpp').read_text()
    write(root/'generated/binary_codec.hpp', source.replace('@MAGIC@', str(int.from_bytes(magic.encode(), 'little')))
          .replace('@LIMIT@', str(limit)))
    write(root/'metadata/binary-layout.json', json.dumps({
        'profile': profile, 'envelope': magic+' + uint32 schema signature + payload',
        'byte_order': 'little', 'padding': False, 'string_and_sequence_length': 'uint32, then bounded bytes/items',
        'signatures': signatures, 'fixed_payload_bytes': {key[0]: size for key, size in fixed.items()}
    }, indent=2)+'\n')

    # Separate facade preserves existing raw member names, callbacks and construction.
    lines = ['#pragma once', '#include "apps.hpp"', '#include "binary_codec.hpp"', 'namespace amw_objects {']
    ara=model['bundle']['project'].get('ara_com')
    selector=', std::string amw_port={}' if ara else ''
    for aid, app in model['apps'].items():
        lines += [f'class {aid} {{', f'    ::amw_generated::{aid} raw_;', 'public:', '    ::amw::cm::Runtime& runtime;']
        init = ['raw_(instance, std::move(network),amw_port)' if ara else 'raw_(instance, std::move(network))', 'runtime(raw_.runtime)']
        for direction in ('provides', 'requires'):
            for port in app[direction]:
                for e in model['services'][port['interface']['ref']]['events']:
                    if direction == 'requires' and e['id'] not in port['events']:
                        continue
                    field = port['id']+'_'+e['name']
                    type_name = '::amw_generated::'+public_typename(e['type'])
                    if direction == 'provides':
                        lines.append(f'    ::amw_binary::Publisher<{type_name}> {field};')
                        init.append(f'{field}(raw_.{field})')
                    else:
                        lines += [f'    void on_{field}(std::function<void(std::shared_ptr<const {type_name}>, ::amw::cm::SampleInfo)> cb) {{',
                                  f'        raw_.on_{field}(::amw_binary::receiver<{type_name}>(std::move(cb)));', '    }']
        lines += [f'    explicit {aid}(const std::string& instance, ::amw::cm::NetworkOptions network={{}}{selector})',
                  '        : '+', '.join(init)+' {}', '};']
    write(root/'generated/objects.hpp', '\n'.join(lines+['}'])+'\n')
