"""Endpoint-only generation for the common opaque Fast DDS envelope."""
from .jsonutil import dumps
import json
from .fastdds import settings
from .model import routes, ModelError

def emit(model, root):
    from .generate import write, emit_qos, emit_qos_metadata, emit_guide
    dep = model['bundle']['deployment']; transport = dep['transport']
    from . import codec
    codec.emit(model, root, settings(dep))
    limit = settings(dep)['max_payload_bytes']
    profile = settings(dep).get('codec','raw')
    ara=model['bundle']['project'].get('ara_com')
    argument=', std::string amw_port' if ara else ''
    selector=argument+' = {}' if ara else ''
    header = ['#pragma once', '#include <amw/cm/bytes.hpp>', '#include <stdexcept>',
              'namespace amw_generated {', f'inline constexpr uint32_t domain_id = {transport["domain"]};',
              f'inline constexpr size_t max_payload_bytes = {limit};']
    for aid, app in model['apps'].items():
        instances = {k:v for k,v in model['instances'].items() if v['app']==aid}
        if not instances:
            raise ModelError('each app needs at least one deployment instance')
        # Each App is a separate archive object; unused Apps/configuration do not link.
        # Keep the complete instance map available for input route resolution.
        emit_qos(model, root, only_app=aid)
        code = ['#include "apps.hpp"', f'#include "{aid}_qos.hpp"',
                '#include <amw/cm/fastdds_binding.hpp>', 'namespace amw_generated {', 'namespace {',
                'amw::cm::BindingFactory binding(const std::string& instance, amw::cm::NetworkOptions network) {',
                'return [instance,network]{ amw::cm::TransportConfig c;',
                f'c.domain={transport["domain"]}; c.shared_memory={str(transport["shared_memory"]).lower()};',
                f'c.interface_address={dumps(transport["interface_address"])};',
                *[f'c.peers.push_back({dumps(p)});' for p in transport['peers']],
                'c=amw::cm::apply_network_options(std::move(c),network);',
                f'return amw::cm::fastdds::create(c,amw::cm::fastdds::binary_registry({limit}),amw_generated_qos_{aid}::make(instance));',
                '}; } }',
                f'{aid}::{aid}(const std::string& instance, amw::cm::NetworkOptions network{argument}):runtime(binding(instance,std::move(network))) {{']
        header.append(f'class {aid} {{ public: explicit {aid}(const std::string& instance, amw::cm::NetworkOptions network = {{}}{selector}); amw::cm::Runtime runtime;')
        for index, iid in enumerate(instances):
            code.append(('if' if index==0 else 'else if')+f'(instance=={dumps(iid)}){{')
            for route in routes(model,iid):
                field=route['key'].replace('.','_'); policy=route['policy']
                if ara:code.append('if(amw_port.empty() || amw_port=='+dumps(route['port'])+')')
                code.extend(['{ amw::cm::Event e;', f'e.key={dumps(route["key"])};',
                             f'e.topic={dumps(route["topic"])};', f'amw::cm::configure_binary_event(e,{limit});'])
                for key in ('queue_samples','queue_bytes','history_depth','max_blocking_ms'):
                    code.append(f'e.policy.{key}={policy[key]};')
                code.append(f'e.policy.discard_oldest={str(policy["overflow"]=="discard_oldest").lower()};')
                code.append(f'e.policy.reliable={str(route["qos"]["reliability.kind"]=="reliable").lower()};')
                code.append(f'e.policy.transient_local={str(route["qos"]["durability.kind"]=="transient_local").lower()};')
                if route['direction']=='provides': code.append(f'this->{field}=amw::cm::BinaryPublisher(runtime.add_publisher(e),{limit});')
                else: code.append(f'runtime.expect_subscription(e.key); {field}_event_=std::move(e);')
                code.append('}')
            code.append('}')
        code.append('else throw std::invalid_argument("instance does not belong to app"); }')
        for direction in ('provides','requires'):
            for port in app[direction]:
                for event in model['services'][port['interface']['ref']]['events']:
                    if direction=='requires' and event['id'] not in port['events']:continue
                    field=port['id']+'_'+event['name']
                    if direction=='provides':header.append(f'amw::cm::BinaryPublisher {field};')
                    else:
                        header.append(f'void on_{field}(std::function<void(std::shared_ptr<const amw::cm::Bytes>,amw::cm::SampleInfo)> callback) {{ if(!callback) throw std::invalid_argument("empty callback"); runtime.add_subscription({field}_event_,[callback](amw::cm::Sample s,amw::cm::SampleInfo i){{callback(std::static_pointer_cast<const amw::cm::Bytes>(s),i);}}); }}')
                        header.append(f'private: amw::cm::Event {field}_event_; public:')
        header.append('};'); code.append('}')
        write(root/f'generated/endpoints/{aid}.cpp','\n'.join(code)+'\n')
    header.append('}')
    write(root/'generated/apps.hpp','\n'.join(header)+'\n')
    emit_qos_metadata(model,root)
    emit_guide(root)
    content=dumps(model['bundle'],ensure_ascii=False,indent=2)+'\n'
    write(root/(model['bundle']['project']['project_id']+'.amw.json'),content)
    write(root/'metadata/model.resolved.json',content)
    write(root/'metadata/routes.json',dumps({iid:routes(model,iid) for iid in model['instances']},ensure_ascii=False,indent=2)+'\n')
    write(root/'metadata/binary-contract.json',dumps({
        'wire_type':'amw::wire::BytesV1', 'representation':'xcdr1',
        'idl':'module amw { module wire { @final struct BytesV1 { sequence<octet> data; }; }; };',
        'max_payload_bytes':limit, 'codec':profile,
        'business_layout':'application-owned' if profile=='raw' else 'binary-layout.json',
        'data_sharing':False, 'type_objects':False,
    },indent=2)+'\n')
