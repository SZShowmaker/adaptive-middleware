"""Generate a fixed interoperable SOME/IP payload profile, never native struct memory."""
import json
from .model import public_typename,PRIMITIVES,routes
from .someip import configuration,max_size

def codec(d,expr,encode,stream='s',depth=0):
    if isinstance(d,str):return [f'{stream}.scalar<{PRIMITIVES[d][0]}>({expr});' if encode else f'{expr}={stream}.scalar<{PRIMITIVES[d][0]}>();']
    if 'ref' in d:return [f'{"encode" if encode else "decode"}({stream},{expr});']
    if d['kind']=='string':return [f'{stream}.string({expr},{d["max_length"]});' if encode else f'{expr}={stream}.string({d["max_length"]});']
    item='item'+str(depth);out=[]
    if d['kind']=='sequence':
        if encode:out=[f'{{auto mark={stream}.begin_length();for(const auto& {item}:{expr}){{']+codec(d['element'],item,True,stream,depth+1)+[f'}}{stream}.end_length(mark);}}']
        else:
            from .generate import cpp
            sub='sub'+str(depth)
            out=[f'{{auto {sub}={stream}.block();{expr}.clear();while({sub}.remaining()){{if({expr}.size()>={d["max_length"]})throw std::invalid_argument("sequence bound exceeded");{cpp(d["element"])} {item}{{}};']+codec(d['element'],item,False,sub,depth+1)+[f'{expr}.push_back(std::move({item}));}}}}']
    else:out=[f'for({"const " if encode else ""}auto& {item}:{expr}){{']+codec(d['element'],item,encode,stream,depth+1)+['}']
    return out

def glue(model,root):
    from .generate import write
    types=model['types'];code=['#include "apps.hpp"','#include "someip_wire.hpp"','#include <amw/cm/vsomeip_binding.hpp>','#include <utility>','#include <stdexcept>','namespace amw_generated {']
    header=['#pragma once','#include "types.hpp"','#include <amw/cm/someip_codec.hpp>','namespace amw_generated {','namespace sw=amw::cm::someip::wire;']
    for k in model['order']:
        n=public_typename({'ref':k[0],'version':k[1]});t=types[k]
        if t['kind']=='enum':
            header += [f'inline void encode(sw::Encoder& s,{n} v){{s.scalar<int32_t>(static_cast<int32_t>(v));}}',f'inline void decode(sw::Decoder& s,{n}& v){{v=static_cast<{n}>(s.scalar<int32_t>());if(!valid(v))throw std::invalid_argument("invalid enum");}}']
        else:
            for enc in [True,False]:
                header.append(f'inline void {"encode" if enc else "decode"}(sw::{"Encoder" if enc else "Decoder"}& s,{"const " if enc else ""}{n}& v){{')
                for f in t['fields']:header+=codec(f['type'],'v.'+f['name'],enc)
                header.append('}')
    header.append('}')
    write(root/'generated/someip_wire.hpp','\n'.join(header)+'\n')
    code.append('amw::cm::someip::TypeRegistry registry(){amw::cm::someip::TypeRegistry r;')
    for k in model['order']:
        if types[k]['kind']!='struct':continue
        n=public_typename({'ref':k[0],'version':k[1]});tid=k[0]+'@'+k[1]
        code.append(f'r[{json.dumps(tid)}]={{[](const void* p,size_t limit){{const auto& v=*static_cast<const {n}*>(p);if(!valid(v))throw std::invalid_argument("invalid sample");sw::Encoder s(limit);encode(s,v);return s.data;}},[](const uint8_t* data,size_t size)->amw::cm::Sample{{sw::Decoder s(data,size);auto v=std::make_shared<{n}>();decode(s,*v);s.finish();if(!valid(*v))throw std::invalid_argument("invalid sample");return v;}}}};')
    code.append('return r;}')
    code.append('amw::cm::BindingFactory binding(const std::string& instance,amw::cm::NetworkOptions network){return [instance,network]{amw::cm::someip::Config c;')
    configs={};contract={}
    for idx,(iid,i) in enumerate(model['instances'].items()):
        code.append(('if' if idx==0 else 'else if')+'(instance=='+json.dumps(iid)+'){')
        settings=model['someip']['instances'][iid]
        contract[iid]=[{'endpoint':r['key'],'direction':r['direction'],'type':r['event']['type'],'max_payload_bytes':max_size(r['event']['type'],types),'external':settings['external'],**r['someip']} for r in routes(model,iid)]
        if settings['external']:
            code.append('throw std::invalid_argument("external instance is a contract placeholder, not a generated runtime");}')
            continue
        cfg=configuration(model,iid);configs[iid]=cfg
        write(root/'config/someip'/f'{iid}.json',json.dumps(cfg,indent=2)+'\n')
        cfg=dict(cfg,unicast='@AMW_LOCAL_ADDRESS@')
        code.append('c.application='+json.dumps(iid)+';c.address='+json.dumps(model['someip']['hosts'][settings['host']]['address'])+';')
        code.append('c.json='+json.dumps(json.dumps(cfg,indent=2))+';')
        code.append(f'c.max_payload_bytes={model["someip"]["max_payload_bytes"]};c.startup_timeout_ms={model["someip"]["startup_timeout_ms"]};')
        for r in routes(model,iid):
            q=r['someip'];typ=r['event']['type']
            code.append('c.routes.push_back({'+','.join([json.dumps(r['key']),json.dumps(typ['ref']+'@'+typ['version']),str(q['service_id']),str(q['instance_id']),str(q['event_id']),str(q['eventgroup_id']),str(q['major']),str(q['minor']),str(r['direction']=='provides').lower(),str(q['transport']=='tcp').lower(),str(q['cycle_ms'])])+'});')

        code.append('}')
    code += [('else ' if model['instances'] else '')+'throw std::invalid_argument("unknown SOME/IP instance");','return amw::cm::someip::create(std::move(c),registry(),network);};}']
    write(root/'metadata/someip.effective.json',json.dumps(model['someip'],indent=2)+'\n')
    write(root/'metadata/someip-contract.json',json.dumps({'profile':'someip-be-v1','byte_order':'big','alignment':1,'enum_bytes':4,'struct_length_bytes':0,'sequence_length_bytes':4,'sequence_length_unit':'bytes','string_length_bytes':4,'string_encoding':'UTF-8 BOM + NUL','struct_field_order':'JSON fields array order','types':model['bundle']['types'],'instances':contract},ensure_ascii=False,indent=2)+'\n')
    return code
