"""Opt-in deployment policy for generated service interfaces."""
import re
from .model import fail, integer, object_

VERSION = r'(?:0|[1-9][0-9]{0,9})'
VERSION = rf'{VERSION}\.{VERSION}\.{VERSION}'
PATH = r'[A-Za-z][A-Za-z0-9_]*/[A-Za-z][A-Za-z0-9_]*'
version = {'type': 'string', 'pattern': '^'+VERSION+'$'}
path = {'type': 'string', 'pattern': '^'+PATH+'$'}
SCHEMA = {'type': 'object', 'additionalProperties': False, 'properties': {
    'minimum_send_interval_ms': {'type': 'object', 'additionalProperties':
                                 {'type': 'integer', 'minimum': 0, 'maximum': 3600000}},
    'provided_versions': {'type': 'object', 'propertyNames': path, 'additionalProperties': version},
    'discovery_groups': {'type': 'object', 'propertyNames': path, 'additionalProperties': {
        'type': 'object', 'additionalProperties': False, 'required': ['ports','required_version'],
        'properties': {
            'ports': {'type': 'array', 'items': path, 'uniqueItems': True, 'minItems': 1},
            'required_version': version,
            'match': {'enum': ['minimum','exact','any_minor']},
            'blocked_versions': {'type': 'array', 'items': version, 'uniqueItems': True}
        }}}
}}


def parts(value, sip, where):
    if not isinstance(value, str) or not re.fullmatch(VERSION, value):
        fail(where, 'expected major.minor.patch')
    v = tuple(map(int, value.split('.')))
    if sip and (v[0] > 254 or v[1] > 4294967294 or v[2]):
        fail(where, 'SOME/IP requires major 0..254, minor 0..4294967294 and patch 0')
    return v


def check_options(bundle):
    dep = bundle['deployment']
    if 'ara' not in dep:
        return
    if not bundle['project'].get('ara_com'):
        fail('deployment.ara','requires project.ara_com')
    cfg = dep['ara']
    object_(cfg, [], SCHEMA['properties'], 'deployment.ara')
    for key, mapping in cfg.items():
        if not isinstance(mapping, dict):
            fail(key, 'expected object')
    allowed = set()
    for s in bundle['project']['service_interfaces']:
        prefix = s['id']+'.'
        allowed.update(prefix+n for n in s.get('methods', {}))
        allowed.update(prefix+e['name'] for e in s['events'])
        for f in s.get('fields', []):
            item = prefix+f['name']
            allowed.update([item, item+'.get'])
            if f['setter']:
                allowed.add(item+'.set')
    for key, ms in cfg.get('minimum_send_interval_ms', {}).items():
        if key not in allowed:
            fail(key,'unknown service element or accessor')
        integer(ms, 0, 3600000, key)
    for key, value in cfg.get('provided_versions', {}).items():
        parts(value, dep['binding']=='vsomeip', key)


def annotate(contract, dep):
    cfg = dep.get('ara', {})
    sip = dep['binding']=='vsomeip'
    providers = {p['specifier']:p for p in contract['provided_instances']}
    clients = {p['specifier']:p for p in contract['required_instances']}
    versions = cfg.get('provided_versions', {})
    if versions.keys()-providers.keys():
        fail('provided_versions','unknown provided port')
    for key,p in providers.items():
        interface = p['interface']
        sid = interface['ref']
        if sip:
            service = dep['someip']['services'][sid]
            default = f"{service['major']}.{service['minor']}.0"
            iid,port = key.split('/')
            address = dep['someip']['instances'][iid]['ports'][port]
            identity = ['vsomeip',dep['someip']['network'],service['service_id'],address['instance_id']]
        else:
            default = interface['version']
            identity = ['fastdds',dep['transport']['domain'],sid,p['identifier']]
        v = versions.get(key, default)
        if key in versions and parts(v,sip,key)[0] != parts(default,sip,key)[0]:
            fail(key,'cannot change the major version of a deployed contract')
        p['deployed_version'] = v
        p['offer_key'] = '/'.join(map(str, identity+[v.split('.')[0]]))
    for p in clients.values():
        p['deployed_version'] = providers[p['source']]['deployed_version']
    contract['minimum_send_interval_ms'] = cfg.get('minimum_send_interval_ms', {})
    groups = contract['discovery_groups'] = {}
    for key,group in cfg.get('discovery_groups', {}).items():
        if not re.fullmatch(PATH,key) or key in providers or key in clients:
            fail(key,'expected unique group specifier context/name')
        object_(group,['ports','required_version'],['match','blocked_versions'],key)
        required = parts(group['required_version'],sip,key)
        match = group.get('match','minimum')
        if match not in ('minimum','exact','any_minor'):
            fail(key,'invalid version match')
        blocked = group.get('blocked_versions',[])
        if not isinstance(blocked,list):
            fail(key,'expected blocked_versions array')
        excluded = {parts(x,sip,key) for x in blocked}
        if len(excluded)!=len(blocked):
            fail(key,'duplicate blocked version')
        if not isinstance(group['ports'],list) or not group['ports']:
            fail(key,'expected nonempty ports array')
        selected, rejected, seen, apps = [], [], set(), set()
        sid = None
        for port in group['ports']:
            if not isinstance(port,str) or port not in clients or clients[port]['external']:
                fail(key,'expected local required port')
            p = clients[port]
            sid = sid or p['interface']['ref']
            iid = port.split('/')[0]
            if (p['interface']['ref']!=sid or p['identifier'] in seen or (sip and iid in apps)):
                fail(key,'expected one interface, distinct providers and distinct vSomeIP clients')
            seen.add(p['identifier'])
            apps.add(iid)
            actual = parts(p['deployed_version'],sip,key)
            eligible = actual[0]==required[0] and actual not in excluded and (
                match=='any_minor' or (actual==required if match=='exact' else actual>=required))
            (selected if eligible else rejected).append(port)
        groups[key] = dict(group, interface=sid, selected=selected, rejected=rejected)
    return contract
