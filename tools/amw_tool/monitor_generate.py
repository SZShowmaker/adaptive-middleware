"""Generate a subscriber-only executable from the validated deployment."""
from . import fastdds, someip, qos
from .jsonutil import dumps
from .model import public_typename, routes, digest


def outputs(model):
    for iid in model['instances']:
        for route in routes(model, iid):
            if route['direction'] == 'provides':
                yield iid, route


def catalog(model):
    dep = model['bundle']['deployment']
    mode = 'someip' if dep['binding'] == 'vsomeip' else 'typed'
    if fastdds.binary(dep):
        mode = fastdds.settings(dep).get('codec', 'raw')
    entries = []
    targets = {}
    for iid, instance in model['instances'].items():
        for r in routes(model, iid):
            if r['direction'] == 'requires':
                source = instance['requires'][r['port']]
                key = (source['instance'], source['provided'], r['event']['id'])
                targets.setdefault(key, []).append(iid)
    for iid, r in outputs(model):
        event = r['event']
        entries.append(dict(key=iid+'.'+r['key'], source=iid, name=event['name'], type=event['type']['ref'],
                            targets=targets.get((iid, r['port'], event['id']), []),
                            topic=r.get('topic'), someip=r.get('someip'), policy=r['policy_name']))
    hosts = list(dict.fromkeys(v['host'] for v in model.get('someip', {}).get('instances', {}).values()
                                if not v['external']))
    return dict(project=model['bundle']['project']['project_id'], digest=digest(model['bundle']),
                mode=mode, hosts=hosts, domain=dep['transport']['domain'], routes=entries)


def field_code(d, expr, path, level=0):
    if isinstance(d, str) or d.get('kind') == 'string':
        value = f'bool({expr})' if d == 'bool' else expr
        return [f'f.add({path},{value});']
    if 'ref' in d:
        return [f'fields(f,{path},{expr});']
    i = 'i'+str(level)
    return [f'for(size_t {i}=0; {i}<{expr}.size() && !f.full(); ++{i}) {{',
            *field_code(d['element'], f'{expr}[{i}]', f'{path}+"["+std::to_string({i})+"]"', level+1), '}']


def renderers(model):
    code = []
    for k in model['order']:
        t = model['types'][k]
        name = 'amw_generated::'+public_typename({'ref': k[0]})
        code.append(f'void fields(Fields& f,const std::string& path,const {name}& v) {{')
        if t['kind'] == 'enum':
            code.append('switch(v) {')
            for label in t['enumerators']:
                code.append(f'case {name}::{label}: f.add(path,std::string("{label}")); break;')
            code.append('default: f.add(path,static_cast<int32_t>(v)); }')
        else:
            code.append('const std::string prefix=path.empty()?"":path+".";')
            for field in t['fields']:
                code.extend(field_code(field['type'], 'v.'+field['name'], 'prefix+'+dumps(field['name'])))
        code.append('}')
    return code


def someip_setup(model, hosts):
    settings = model['someip']
    used = {entry['client_id'] for entry in settings['instances'].values()}
    client = next(i for i in range(0xfffe, 0, -1) if i not in used)
    name = 'amw_observer'
    while name in settings['instances']:
        name += '_1'
    lines = [f'amw::cm::someip::Config c; c.application={dumps(name)};',
             f'c.max_payload_bytes={settings["max_payload_bytes"]}; c.startup_timeout_ms={settings["startup_timeout_ms"]};']
    for index, host in enumerate(hosts):
        iid = next(i for i, entry in settings['instances'].items() if entry['host']==host and not entry['external'])
        cfg = someip.configuration(model, iid)
        cfg['applications'].append(dict(name=name, id=client))
        address = cfg['unicast']
        cfg['unicast'] = '@AMW_LOCAL_ADDRESS@'
        default = 'o.host.empty() || ' if len(hosts)==1 else ''
        lines += [('else ' if index else '')+f'if({default}o.host=={dumps(host)}) {{',
                  f'c.json={dumps(dumps(cfg))}; c.address={dumps(address)};', '}']
    lines.append(('else ' if hosts else '')+'throw std::invalid_argument("select a configured local --host and start its routing manager");')
    return lines


def emit(model, root):
    from .generate import write
    meta = catalog(model)
    write(root/'metadata/monitor.json', dumps(meta, ensure_ascii=False, indent=2)+'\n')
    dep = model['bundle']['deployment']
    binary = fastdds.binary(dep)
    sip = meta['mode'] == 'someip'
    limit = fastdds.settings(dep)['max_payload_bytes']
    lines = ['#include "core.hpp"', '#include "apps.hpp"']
    if binary and meta['mode'] != 'raw':
        lines.append('#include "binary_codec.hpp"')
    backend = 'someip' if sip else 'fastdds'
    lines.append(f'#include <amw/cm/{dep["binding"]}_binding.hpp>')
    if not binary:
        lines.append(f'namespace amw_generated {{ amw::cm::{backend}::TypeRegistry registry(); }}')
    lines.append('namespace observer {')
    if meta['mode'] != 'raw':
        lines += renderers(model)
    lines += ['BindingFactory configure(const Options& o, Streams& streams) {']
    if sip:
        lines += someip_setup(model, meta['hosts'])
    else:
        net = dep['transport']
        lines += ['namespace dds=eprosima::fastdds::dds;',
                  'namespace rtps=eprosima::fastdds::rtps;',
                  'TransportConfig c; fastdds::QosConfig q; std::set<std::string> partitions;',
                  f'c.domain={net["domain"]}; c.shared_memory={dumps(net["shared_memory"])};',
                  f'c.interface_address={dumps(net["interface_address"])};',
                  *[f'c.peers.push_back({dumps(p)});' for p in net['peers']],
                  'c=apply_network_options(std::move(c),o.network);']
    for iid, route in outputs(model):
        key = dumps(iid+'.'+route['key'])
        ref = route['event']['type']
        obj = 'amw_generated::'+public_typename(ref)
        type_id = dumps(ref['ref']+'@'+ref['version'])
        lines += [f'if(o.selected({key})) {{',
                  'auto s=std::make_unique<Stream>(); auto& e=s->event;',
                  f'e.key={key}; e.policy.queue_samples=4; e.policy.discard_oldest=true;',
                  f'e.policy.queue_bytes={max(4194304, 2*limit+1024) if binary else 67108864};']
        if binary:
            lines += [f'configure_binary_event(e,{limit});',
                      's->length=[](Sample v){return static_cast<const Bytes*>(v.get())->size();};',
                      's->hex=[](Sample v){const auto& b=*static_cast<const Bytes*>(v.get()); std::ostringstream out;',
                      'for(size_t i=0;i<std::min<size_t>(4096,b.size());++i) out<<std::hex<<std::setfill(\'0\')<<std::setw(2)<<unsigned(b[i]);return out.str();};']
            if meta['mode'] != 'raw':
                lines.append(f's->decode=[](Sample v){{return amw_binary::decode_shared<{obj}>(*static_cast<const Bytes*>(v.get()));}};')
        else:
            lines += [f'e.type_id={type_id};',
                      f'e.validate=[](const void* v){{return amw_generated::valid(*static_cast<const {obj}*>(v));}};',
                      f'e.size=[](const void* v){{return amw_generated::bytes(*static_cast<const {obj}*>(v));}};',
                      's->decode=[](Sample v){return v;};']
        if meta['mode'] != 'raw':
            lines.append(f's->render=[](Fields& f,Sample v){{fields(f,"",*static_cast<const {obj}*>(v.get()));}};')
        if sip:
            cfg = route['someip']
            args = [key,type_id]+[str(cfg[k]) for k in ('service_id','instance_id','event_id','eventgroup_id','major','minor')]
            args += ['false',dumps(cfg['transport']=='tcp'),'0',str(cfg.get('getter_id',0))]
            lines.append('c.routes.push_back({'+','.join(args)+'});')
        else:
            lines += [f'e.topic={dumps(route["topic"])};', 'q.topics[e.key];']
            for partition in model['qos'][iid]['publisher']['partition.names'] or ['']:
                lines.append(f'partitions.insert({qos.cpp_string(partition)});')
            # Do not request reliable delivery or historical samples from business writers.
            reader = qos.endpoint_effective('reader',dep,{})
            reader.update({k:route['qos'][k] for k in ('ownership.kind','representation.kinds')})
            reader.update({'reliability.kind':'best_effort','durability.kind':'volatile','data_sharing.kind':'off'})
            lines += qos.emit_values('reader',reader,'q.readers[e.key]')
        lines += ['streams.push_back(std::move(s));', '}']
    if sip:
        lines.append('return [c, o]{return someip::create(c,amw_generated::registry(),o.network);};')
    else:
        reg = f'fastdds::binary_registry({limit})' if binary else 'amw_generated::registry()'
        lines += ['for(const auto& p:partitions) q.subscriber.partition().push_back(p.c_str());',
                  f'return [c,q]{{return fastdds::create(c,{reg},q);}};']
    lines += ['}', '}']
    write(root/'monitor/main.cpp', '\n'.join(lines)+'\n')
