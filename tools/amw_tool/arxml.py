"""R25-11 single-file service exchange profile. Runtime does not read XML."""
import copy
from decimal import Decimal
import xml.etree.ElementTree as ET

from .jsonutil import dumps
from .model import ModelError, PRIMITIVES, loads, validate
from .service_model import describe

NS = 'http://autosar.org/schema/r4.0'
XSI = 'http://www.w3.org/2001/XMLSchema-instance'
SCHEMA = NS + ' AUTOSAR_00054.xsd'
TYPE = 'STD-CPP-IMPLEMENTATION-DATA-TYPE'
SERVICE = 'SERVICE-INTERFACE'
DEPLOY = 'SOMEIP-SERVICE-INTERFACE-DEPLOYMENT'
EVENT = 'VARIABLE-DATA-PROTOTYPE'
METHOD = 'CLIENT-SERVER-OPERATION'
PROPS = 'AP-SOMEIP-TRANSFORMATION-PROPS'
WIDTHS = {'STRING': 'string_length_bytes',
          'STRUCT': 'struct_length_bytes'}
ORDERS = {'big': 'MOST-SIGNIFICANT-BYTE-FIRST', 'little': 'MOST-SIGNIFICANT-BYTE-LAST'}
LIMIT = 8 * 1024 * 1024


def add(parent, tag, value=None, **attrs):
    node = ET.SubElement(parent, tag, attrs)
    if value is not None:
        node.text = str(value)
    return node


def named(parent, tag, name, category=None, **extra):
    node = add(parent, tag)
    add(node, 'SHORT-NAME', name)
    if category:
        add(node, 'CATEGORY', category)
    if extra:
        group = add(add(add(node, 'ADMIN-DATA'), 'SDGS'), 'SDG', GID='AMW-1')
        for key, value in extra.items():
            add(group, 'SD', dumps(value), GID=key)
    return node


def namespaces(node, identity):
    parts = identity.split('.')[:-1]
    if parts:
        ns = add(node, 'NAMESPACES')
        for i, part in enumerate(parts):
            add(named(ns, 'SYMBOL-PROPS', 'Ns'+str(i)), 'SYMBOL', part)


def subset(obj, *keys):
    return {key: obj[key] for key in keys if key in obj}


def type_props(node, base):
    props = add(add(add(node, 'SW-DATA-DEF-PROPS'), 'SW-DATA-DEF-PROPS-VARIANTS'),
                'SW-DATA-DEF-PROPS-CONDITIONAL')
    add(props, 'BASE-TYPE-REF', '/Base/'+base, DEST='SW-BASE-TYPE')
    return props


def write_types(groups, packages, library, profile):
    bases, helpers, scales = (packages[k] for k in ('Base','Containers','Scales'))
    paths = {t['id']: f"/Type{i}/"+t['id'].split('.')[-1] for i,t in enumerate(library)}
    for key, (cpp, _) in PRIMITIVES.items():
        base = named(bases, 'SW-BASE-TYPE', key, 'FIXED_LENGTH')
        add(base, 'BASE-TYPE-SIZE', 8 if key == 'bool' else ''.join(c for c in key if c.isdigit()))
        encoding = 'BOOLEAN' if key == 'bool' else 'IEEE754' if key.startswith('float') else '2C' if key.startswith('int') else 'NONE'
        add(base, 'BASE-TYPE-ENCODING', encoding)
        add(base, 'NATIVE-DECLARATION', cpp)
        type_props(named(helpers, TYPE, key, 'VALUE'), key)

    def path(desc):
        if isinstance(desc, str):
            return '/Containers/'+desc
        if 'ref' in desc:
            return paths[desc['ref']]
        name = 'Container'+str(len(helpers))
        category = {'sequence':'VECTOR', 'array':'ARRAY', 'string':'STRING'}[desc['kind']]
        node = named(helpers, TYPE, name, category, **subset(desc, 'max_length'))
        if 'length' in desc:
            add(node, 'ARRAY-SIZE', desc['length'])
        if 'element' in desc:
            arg = add(add(node, 'TEMPLATE-ARGUMENTS'), 'CPP-TEMPLATE-ARGUMENT')
            add(arg, 'TEMPLATE-TYPE-REF', path(desc['element']), DEST=TYPE)
        return '/Containers/'+name

    for t in library:
        _, package, name = paths[t['id']].split('/')
        values = add(named(groups, 'AR-PACKAGE', package), 'ELEMENTS')
        enum = t['kind'] == 'enum'
        node = named(values, TYPE, name, 'VALUE' if enum else 'STRUCTURE',
                     **subset(t, 'version', 'description'))
        if enum:
            props = type_props(node, 'uint'+str(profile['enum_bytes']*8))
            table_name = t['id'].replace('.', '_')
            add(props, 'COMPU-METHOD-REF', '/Scales/'+table_name, DEST='COMPU-METHOD')
            table = named(scales, 'COMPU-METHOD', table_name, 'TEXTTABLE')
            rows = add(add(table, 'COMPU-INTERNAL-TO-PHYS'), 'COMPU-SCALES')
            for index, label in enumerate(t['enumerators']):
                row = add(rows, 'COMPU-SCALE')
                add(row, 'LOWER-LIMIT', index)
                add(row, 'UPPER-LIMIT', index)
                add(add(row, 'COMPU-CONST'), 'VT', label)
        namespaces(node, t['id'])
        if not enum:
            elements = add(node, 'SUB-ELEMENTS')
            for field in t['fields']:
                member = named(elements, 'CPP-IMPLEMENTATION-DATA-TYPE-ELEMENT', field['name'],
                               **subset(field, 'id', 'unit', 'description'))
                add(add(member, 'TYPE-REFERENCE'), 'TYPE-REFERENCE-REF', path(field['type']), DEST=TYPE)
    return path


def write_interface(elements, service, type_path):
    sid = service['id']
    major, minor, patch = service['version'].split('.')
    node = named(elements, SERVICE, sid.split('.')[-1], patch=patch,
                 **subset(service, 'description'))
    namespaces(node, sid)
    add(node, 'MAJOR-VERSION', major)
    add(node, 'MINOR-VERSION', minor)
    for kind, tag in [('events', EVENT), ('fields', 'FIELD')]:
        if service.get(kind):
            items = add(node, kind.upper())
            for e in service[kind]:
                item = named(items, tag, e['name'], **subset(e, 'id', 'description'))
                add(item, 'TYPE-TREF', type_path(e['type']), DEST=TYPE)
                if kind == 'fields':
                    add(item, 'HAS-GETTER', 'true')
                    add(item, 'HAS-NOTIFIER', 'true')
                    add(item, 'HAS-SETTER', str(e['setter']).lower())
    if service.get('methods'):
        methods = add(node, 'METHODS')
        for name, sig in service['methods'].items():
            args = add(named(methods, METHOD, name), 'ARGUMENTS')
            for arg, direction in [('request','IN'), ('response','OUT')]:
                item = named(args, 'ARGUMENT-DATA-PROTOTYPE', arg)
                add(item, 'TYPE-TREF', type_path(sig[arg]), DEST=TYPE)
                add(item, 'DIRECTION', direction)


def write_profile(elements, profile):
    settings = named(elements, 'TRANSFORMATION-PROPS-SET', 'Encoding')
    # TPS_MANI_03103 has one default for fixed and dynamic arrays.
    # Do not advertise a common default when the two formats differ.
    common = profile['array_length_bytes'] == profile['sequence_length_bytes']
    widths = {} if common else subset(profile, 'array_length_bytes', 'sequence_length_bytes')
    props = named(add(settings, 'TRANSFORMATION-PROPSS'), PROPS, 'Payload',
                  enum_bytes=profile['enum_bytes'], **widths)
    add(props, 'ALIGNMENT', 8)
    add(props, 'BYTE-ORDER', ORDERS[profile['byte_order']])
    if common:
        add(props, 'SIZE-OF-ARRAY-LENGTH-FIELD', profile['array_length_bytes'])
    for kind, key in WIDTHS.items():
        add(props, 'SIZE-OF-'+kind+'-LENGTH-FIELD', profile[key])
    add(props, 'STRING-ENCODING', 'UTF-8')


def map_profile(elements, service, path, index):
    mapping = named(elements, 'TRANSFORMATION-PROPS-TO-SERVICE-INTERFACE-ELEMENT-MAPPING', 'Mapping'+str(index))
    for kind, tag, dest in [('events','EVENT',EVENT), ('fields','FIELD','FIELD'),
                            ('methods','METHOD-CALL',METHOD), ('methods','METHOD-RETURN',METHOD)]:
        if service.get(kind):
            refs = add(mapping, tag+'-REFS')
            names = service[kind] if dest == METHOD else [e['name'] for e in service[kind]]
            for name in names:
                add(refs, tag+'-REF', path+'/'+name, DEST=dest)
    add(mapping, 'TRANSFORMATION-PROPS-REF', '/Bindings/Encoding/Payload', DEST=PROPS)


def write_deployment(elements, name, path, service, config, version, intervals):
    node = named(elements, DEPLOY, name)
    groups = {}

    def member(parent, tag, short, entry, key, target=None):
        elem = named(parent, tag, short)
        interval = intervals.get(service['id']+'.'+key)
        if interval is not None:
            add(elem, 'MINIMUM-SEND-INTERVAL', format(Decimal(interval)/1000, 'f'))
        notify = tag in ('SOMEIP-EVENT-DEPLOYMENT','NOTIFIER')
        kind = 'EVENT' if notify else 'METHOD'
        if target:
            add(elem, kind+'-REF', path+'/'+key, DEST=target)
        if notify:
            add(elem, 'EVENT-ID', entry['event_id']-0x8000)
            suffix = key+('/Notifier' if tag == 'NOTIFIER' else '')
            groups.setdefault(entry['eventgroup_id'], []).append(suffix)
        else:
            field = {'GET':'getter_id','SET':'setter_id'}.get(tag, 'method_id')
            add(elem, 'METHOD-ID', entry[field])
        add(elem, 'TRANSPORT-PROTOCOL', entry['transport'].upper())

    if service['events']:
        items = add(node, 'EVENT-DEPLOYMENTS')
        for e in service['events']:
            member(items, 'SOMEIP-EVENT-DEPLOYMENT', e['name'], config['events'][str(e['id'])], e['name'], EVENT)
    if service.get('fields'):
        items = add(node, 'FIELD-DEPLOYMENTS')
        for f in service['fields']:
            key = f['name']
            field = named(items, 'SOMEIP-FIELD-DEPLOYMENT', key)
            add(field, 'FIELD-REF', path+'/'+key, DEST='FIELD')
            entry = config['events'][str(f['id'])]
            member(field, 'GET', 'Get', entry, key+'.get')
            member(field, 'NOTIFIER', 'Notifier', entry, key)
            if f['setter']:
                member(field, 'SET', 'Set', entry, key+'.set')
    if service.get('methods'):
        items = add(node, 'METHOD-DEPLOYMENTS')
        for method, entry in config['methods'].items():
            member(items, 'SOMEIP-METHOD-DEPLOYMENT', method, entry, method, METHOD)
    add(node, 'SERVICE-INTERFACE-REF', path, DEST=SERVICE)
    items = add(node, 'EVENT-GROUPS')
    used = {e['name'] for e in service['events']+service.get('fields', [])} | set(service.get('methods', {}))
    for gid, entries in sorted(groups.items()):
        group_name = 'Group'+str(gid)
        while group_name in used:
            group_name += 'G'
        group = named(items, 'SOMEIP-EVENT-GROUP', group_name)
        add(group, 'EVENT-GROUP-ID', gid)
        refs = add(group, 'EVENT-REFS')
        for suffix in entries:
            add(refs, 'EVENT-REF', '/Bindings/'+name+'/'+suffix, DEST='SOMEIP-EVENT-DEPLOYMENT')
    add(node, 'SERVICE-INTERFACE-ID', config['service_id'])
    ver = add(node, 'SERVICE-INTERFACE-VERSION')
    add(ver, 'MAJOR-VERSION', version[0])
    add(ver, 'MINOR-VERSION', version[1])


def write_instances(elements, contract, sip, deployments):
    for direction, prefix in [('provided_instances','PROVIDED'), ('required_instances','REQUIRED')]:
        for i, item in enumerate(contract[direction]):
            source = item.get('source', item['specifier'])
            iid, port = source.split('/')
            instance = sip['instances'][iid]['ports'][port]['instance_id']
            name = prefix+str(i)
            tag = prefix+'-SOMEIP-SERVICE-INSTANCE'
            node = named(elements, tag, name, specifier=item['specifier'])
            version = tuple(map(int, item['deployed_version'].split('.')[:2]))
            ref = deployments[item['interface']['ref'], version]
            add(node, 'SERVICE-INTERFACE-DEPLOYMENT-REF', ref, DEST=DEPLOY)
            if prefix == 'REQUIRED':
                add(node, 'REQUIRED-MINOR-VERSION', version[1])
                add(node, 'REQUIRED-SERVICE-INSTANCE-ID', instance)
            else:
                add(node, 'SERVICE-INSTANCE-ID', instance)
            mapping = named(elements, 'SERVICE-INSTANCE-TO-PORT-PROTOTYPE-MAPPING', name+'Mapping')
            target = '/Apps/'+item['app']+'/'+item['specifier'].split('/')[1]
            add(add(mapping, 'PORT-PROTOTYPE-IREF'), 'TARGET-PORT-PROTOTYPE-REF', target,
                DEST=prefix[0]+'-PORT-PROTOTYPE')
            add(mapping, 'SERVICE-INSTANCE-REF', '/Instances/'+name, DEST=tag)


def tree(model):
    bundle = model['bundle']
    project = bundle['project']
    if not project.get('ara_com') or bundle['deployment']['binding'] != 'vsomeip':
        raise ModelError('ARXML requires project.ara_com and vsomeip')
    dep = copy.deepcopy(bundle['deployment'])
    sip = dep['someip']
    profile = sip.pop('serialization')
    services = sip.pop('services')
    intervals = dep.get('ara', {}).pop('minimum_send_interval_ms', None)
    overrides = dep.get('ara', {}).pop('provided_versions', None)
    for cfg in sip['instances'].values():
        for port in cfg['ports'].values():
            del port['instance_id']
    root = ET.Element('AUTOSAR')
    groups = add(root, 'AR-PACKAGES')
    packages = {}
    for key in ('Base','Containers','Scales','Bindings','Apps','Instances'):
        # Keep only runtime-specific settings and source annotations in SDGs.
        data = dict(project_id=project['project_id'], connections=project['connections'], runtime=dep,
                    intervals=intervals is not None, overrides=list(overrides) if overrides is not None else None) if key == 'Bindings' else {}
        packages[key] = add(named(groups, 'AR-PACKAGE', key, **data), 'ELEMENTS')
    type_path = write_types(groups, packages, bundle['types']['types'], profile)
    bindings = packages['Bindings']
    write_profile(bindings, profile)
    contract = describe(model)
    paths, deployments = {}, {}
    for i, service in enumerate(project['service_interfaces']):
        sid = service['id']
        cfg = services[sid]
        package = 'Interface'+str(i)
        path = paths[sid] = '/'+package+'/'+sid.split('.')[-1]
        cycles = {k:v['cycle_ms'] for k,v in cfg['events'].items()}
        elements = add(named(groups, 'AR-PACKAGE', package, cycles=cycles,
                             fields='fields' in service, methods='methods' in service,
                             method_ids='methods' in cfg), 'ELEMENTS')
        write_interface(elements, service, type_path)
        map_profile(bindings, service, path, i)
        versions = [(cfg['major'], cfg['minor'])]
        for item in contract['provided_instances']:
            if item['interface']['ref'] == sid:
                version = tuple(map(int, item['deployed_version'].split('.')[:2]))
                if version not in versions:
                    versions.append(version)
        for ver in versions:
            name = 'Deployment'+str(len(deployments))
            deployments[sid, ver] = '/Bindings/'+name
            write_deployment(bindings, name, path, service, cfg, ver, intervals or {})
    for app in project['apps']:
        ports = add(named(packages['Apps'], 'ADAPTIVE-APPLICATION-SW-COMPONENT-TYPE', app['id']), 'PORTS')
        for kind, prefix in [('provides','PROVIDED'), ('requires','REQUIRED')]:
            for port in app[kind]:
                item = named(ports, prefix[0]+'-PORT-PROTOTYPE', port['id'], **subset(port,'events'))
                add(item, prefix+'-INTERFACE-TREF', paths[port['interface']['ref']], DEST=SERVICE)
    write_instances(packages['Instances'], contract, model['someip'], deployments)
    for group in list(groups):
        if not len(group.find('ELEMENTS')):
            groups.remove(group)
    return root


def export(model):
    root = tree(model)
    root.attrib.update({'xmlns':NS, 'xmlns:xsi':XSI, 'xsi:schemaLocation':SCHEMA})
    ET.indent(root)
    data = '<?xml version="1.0" encoding="UTF-8"?>\n'+ET.tostring(root, encoding='unicode')+'\n'
    if len(data.encode()) > LIMIT:
        raise ModelError('ARXML exceeds 8 MiB')
    return data


def extra(node):
    return {sd.attrib['GID']: loads(sd.text) for sd in node.findall('ADMIN-DATA/SDGS/SDG/SD')}


def value(node, path='SHORT-NAME'):
    result = node.findtext(path)
    if not result:
        raise ModelError(f'ARXML missing {node.tag}/{path}')
    return result.strip()


def identity(node):
    ns = [value(n, 'SYMBOL') for n in node.findall('NAMESPACES/SYMBOL-PROPS')]
    return '.'.join(ns+[value(node)])


def read_types(root, index):
    def descriptor(path, depth=0):
        if depth > 64:
            raise ModelError('ARXML recursive or deeply nested container')
        node = index[path]
        if path.startswith('/Type'):
            return dict(ref=identity(node), version=extra(node)['version'])
        category = value(node, 'CATEGORY')
        if category == 'VALUE':
            return value(node)
        kind = {'ARRAY':'array', 'VECTOR':'sequence', 'STRING':'string'}[category]
        desc = dict(kind=kind, **extra(node))
        if kind == 'array':
            desc['length'] = int(value(node, 'ARRAY-SIZE'))
        if kind != 'string':
            target = value(node, 'TEMPLATE-ARGUMENTS/CPP-TEMPLATE-ARGUMENT/TEMPLATE-TYPE-REF')
            desc['element'] = descriptor(target, depth+1)
        return desc

    types = []
    for package in root.findall('AR-PACKAGES/AR-PACKAGE'):
        if not value(package).startswith('Type'):
            continue
        node = package.find('ELEMENTS/'+TYPE)
        t = dict(id=identity(node), **extra(node))
        if value(node, 'CATEGORY') == 'STRUCTURE':
            t.update(kind='struct', fields=[])
            for field in node.findall('SUB-ELEMENTS/CPP-IMPLEMENTATION-DATA-TYPE-ELEMENT'):
                ref = value(field, 'TYPE-REFERENCE/TYPE-REFERENCE-REF')
                t['fields'].append(dict(name=value(field), type=descriptor(ref), **extra(field)))
        else:
            scales = index[value(node, './/COMPU-METHOD-REF')]
            t.update(kind='enum', enumerators=[value(row, 'COMPU-CONST/VT') for row in scales.findall('.//COMPU-SCALE')])
        types.append(t)
    return types, descriptor


def read_interface(package, descriptor):
    options = extra(package)
    node = package.find('ELEMENTS/'+SERVICE)
    info = extra(node)
    version = '.'.join([value(node,'MAJOR-VERSION'),value(node,'MINOR-VERSION'),info.pop('patch')])
    service = dict(id=identity(node), version=version, events=[], **info)
    for kind in ('events','fields'):
        if kind == 'fields' and not options['fields']:
            continue
        service[kind] = []
        for item in node.findall(kind.upper()+'/*'):
            member = dict(name=value(item), type=descriptor(value(item, 'TYPE-TREF')), **extra(item))
            if kind == 'fields':
                member['setter'] = value(item, 'HAS-SETTER') == 'true'
            service[kind].append(member)
    if options['methods']:
        service['methods'] = {}
        for op in node.findall('METHODS/'+METHOD):
            service['methods'][value(op)] = {value(arg):descriptor(value(arg, 'TYPE-TREF'))
                                             for arg in op.findall('ARGUMENTS/ARGUMENT-DATA-PROTOTYPE')}
    return service


def deployed_version(node):
    return tuple(int(value(node,'SERVICE-INTERFACE-VERSION/'+part+'-VERSION')) for part in ('MAJOR','MINOR'))


def read_deployment(node, service, options, intervals):
    groups = {}
    for group in node.findall('EVENT-GROUPS/SOMEIP-EVENT-GROUP'):
        for ref in group.findall('EVENT-REFS/EVENT-REF'):
            groups[ref.text] = int(value(group, 'EVENT-GROUP-ID'))
    major, minor = deployed_version(node)
    config = dict(service_id=int(value(node, 'SERVICE-INTERFACE-ID')), major=major, minor=minor, events={})
    members = {e['name']:str(e['id']) for e in service['events']+service.get('fields', [])}

    def read_interval(elem, key):
        seconds = elem.findtext('MINIMUM-SEND-INTERVAL')
        if seconds is not None:
            duration = Decimal(seconds)*1000
            if not 0 <= duration <= 3600000 or duration != int(duration):
                raise ModelError('ARXML interval must be a whole number of milliseconds in 0..3600000')
            intervals[service['id']+'.'+key] = int(duration)

    for elem in node.findall('EVENT-DEPLOYMENTS/*')+node.findall('FIELD-DEPLOYMENTS/*'):
        name = value(elem)
        key = members[name]
        suffix = '/Bindings/'+value(node)+'/'+name
        entry = config['events'][key] = dict(cycle_ms=options['cycles'][key])
        if elem.tag == 'SOMEIP-FIELD-DEPLOYMENT':
            for tag, field in [('GET','getter_id'), ('SET','setter_id')]:
                accessor = elem.find(tag)
                if accessor is not None:
                    entry[field] = int(value(accessor,'METHOD-ID'))
                    read_interval(accessor, name+'.'+tag.lower())
            elem = elem.find('NOTIFIER')
            suffix += '/'+value(elem)
        read_interval(elem, name)
        entry.update(event_id=0x8000+int(value(elem,'EVENT-ID')), eventgroup_id=groups[suffix],
                     transport=value(elem,'TRANSPORT-PROTOCOL').lower())
    if options['method_ids']:
        config['methods'] = {}
        for method in node.findall('METHOD-DEPLOYMENTS/*'):
            read_interval(method, value(method))
            config['methods'][value(method)] = dict(method_id=int(value(method,'METHOD-ID')),
                                                    transport=value(method,'TRANSPORT-PROTOCOL').lower())
    return config


def unpack(root, index):
    options = extra(index['/Bindings'])
    dep = options['runtime']
    sip = dep['someip']
    props = index['/Bindings/Encoding/Payload']
    order = {v:k for k,v in ORDERS.items()}[value(props, 'BYTE-ORDER')]
    profile = sip['serialization'] = dict(byte_order=order, **extra(props))
    if props.find('SIZE-OF-ARRAY-LENGTH-FIELD') is not None:
        width = int(value(props, 'SIZE-OF-ARRAY-LENGTH-FIELD'))
        profile.update(array_length_bytes=width, sequence_length_bytes=width)
    for kind, key in WIDTHS.items():
        profile[key] = int(value(props, 'SIZE-OF-'+kind+'-LENGTH-FIELD'))
    types, descriptor = read_types(root, index)
    interfaces, intervals = {}, {}
    sip['services'] = {}
    for package in root.findall('AR-PACKAGES/AR-PACKAGE'):
        node = package.find('ELEMENTS/'+SERVICE)
        if node is None:
            continue
        path = '/'+value(package)+'/'+value(node)
        s = interfaces[path] = read_interface(package, descriptor)
        deployment = next(d for d in index['/Bindings'].findall('ELEMENTS/'+DEPLOY)
                          if value(d, 'SERVICE-INTERFACE-REF') == path)
        sip['services'][s['id']] = read_deployment(deployment, s, extra(package), intervals)
    if intervals or options['intervals']:
        dep.setdefault('ara', {})['minimum_send_interval_ms'] = intervals
    apps = []
    for node in index['/Apps'].findall('ELEMENTS/ADAPTIVE-APPLICATION-SW-COMPONENT-TYPE'):
        app = dict(id=value(node), provides=[], requires=[])
        for kind, prefix in [('provides','PROVIDED'), ('requires','REQUIRED')]:
            for port in node.findall('PORTS/'+prefix[0]+'-PORT-PROTOTYPE'):
                s = interfaces[value(port, prefix+'-INTERFACE-TREF')]
                ref = dict(ref=s['id'], version=s['version'])
                app[kind].append(dict(id=value(port), interface=ref, **extra(port)))
        apps.append(app)
    overrides = {}
    for provider in index['/Instances'].findall('ELEMENTS/PROVIDED-SOMEIP-SERVICE-INSTANCE'):
        path = extra(provider)['specifier']
        iid, port = path.split('/')
        sip['instances'][iid]['ports'][port]['instance_id'] = int(value(provider,'SERVICE-INSTANCE-ID'))
        if path in (options['overrides'] or []):
            major, minor = deployed_version(index[value(provider, 'SERVICE-INTERFACE-DEPLOYMENT-REF')])
            overrides[path] = f'{major}.{minor}.0'
    if options['overrides'] is not None:
        dep.setdefault('ara', {})['provided_versions'] = overrides
    project = dict(format_version=1, project_id=options['project_id'], ara_com=True,
                   service_interfaces=list(interfaces.values()), apps=apps, connections=options['connections'])
    return dict(types=dict(format_version=1, types=types), deployment=dep, project=project)


def compare(node, expected, path=''):
    # A second projection checks redundant references, version-specific copies,
    # port mappings, multiplicities and unsupported content with no silent loss.
    if node.find('SHORT-NAME') is not None:
        path += '/'+value(node)
    if (node.tag != expected.tag or node.attrib != expected.attrib or len(node) != len(expected)
            or (node.text or '').strip() != (expected.text or '').strip() or (node.tail or '').strip()):
        raise ModelError(f'ARXML inconsistent or unsupported {node.tag} at {path or "/"}')
    for a, b in zip(node, expected):
        compare(a, b, path)


def parse(text):
    if not isinstance(text, str):
        raise ModelError('ARXML expects UTF-8 XML text')
    if len(text.encode()) > LIMIT or '\x00' in text or '<!DOCTYPE' in text or '<!ENTITY' in text:
        raise ModelError('ARXML exceeds 8 MiB or contains a forbidden declaration')
    try:
        root = ET.fromstring(text)
        if root.tag != '{'+NS+'}AUTOSAR' or root.attrib.pop('{'+XSI+'}schemaLocation', '') != SCHEMA:
            raise ModelError('ARXML requires AUTOSAR_00054.xsd (R25-11)')
        index = {}

        def collect(node, path, depth):
            if depth > 64 or not node.tag.startswith('{'+NS+'}'):
                raise ModelError('ARXML invalid namespace or nesting')
            node.tag = node.tag[len(NS)+2:]
            short = node.findtext('{'+NS+'}SHORT-NAME')
            if short is not None:
                path += '/'+short
                if path in index or '/' in short:
                    raise ModelError('ARXML duplicate or invalid path '+path)
                index[path] = node
            for child in node:
                collect(child, path, depth+1)

        collect(root, '', 0)
        for ref in root.iter():
            if 'DEST' in ref.attrib:
                target = index.get(ref.text)
                if target is None or ref.attrib['DEST'] != ('SOMEIP-EVENT-DEPLOYMENT' if target.tag=='NOTIFIER' else target.tag):
                    raise ModelError(f'ARXML unresolved reference or wrong DEST at {ref.text}')
        if '/Bindings' not in index or 'runtime' not in extra(index['/Bindings']):
            raise ModelError('ARXML requires the AMW-1 service exchange profile')
        model = validate(unpack(root, index))
        compare(root, tree(model))
        return model['bundle']
    except ModelError:
        raise
    except (ET.ParseError, KeyError, TypeError, AttributeError, ValueError, ArithmeticError,
            RecursionError, StopIteration, IndexError) as exc:
        raise ModelError(f'Invalid or unsupported ARXML element: {exc}') from exc


def read_file(path):
    with path.open('rb') as stream:
        return parse(stream.read(LIMIT+1).decode('utf-8-sig'))
