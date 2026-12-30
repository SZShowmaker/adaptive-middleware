"""Generate an explicit SOME/IP payload profile, never native struct memory."""
from .jsonutil import dumps
import json
from .model import public_typename,PRIMITIVES,routes
from .someip import SERIALIZATION,configuration,max_size,methods

def codec(d,expr,encode,profile,stream='s',depth=0):
    little=dumps(profile['byte_order']=='little')
    sw=profile['string_length_bytes']
    aw=profile['sequence_length_bytes']
    if isinstance(d,str):return [f'{stream}.scalar<{PRIMITIVES[d][0]}>({expr},{little});' if encode else f'{expr}={stream}.scalar<{PRIMITIVES[d][0]}>({little});']
    if 'ref' in d:return [f'{"encode" if encode else "decode"}({stream},{expr});']
    if d['kind']=='string':return [f'{stream}.string({expr},{d["max_length"]},{sw});' if encode else f'{expr}={stream}.string({d["max_length"]},{sw});']
    item='item'+str(depth);out=[]
    if d['kind']=='sequence':
        if encode:out=[f'{{auto mark={stream}.begin_length({aw});for(const auto& {item}:{expr}){{']+codec(d['element'],item,True,profile,stream,depth+1)+[f'}}{stream}.end_length(mark,{aw});}}']
        else:
            from .generate import cpp
            sub='sub'+str(depth)
            out=[f'{{auto {sub}={stream}.block({aw});{expr}.clear();while({sub}.remaining()){{if({expr}.size()>={d["max_length"]})throw std::invalid_argument("sequence bound exceeded");{cpp(d["element"])} {item}{{}};']+codec(d['element'],item,False,profile,sub,depth+1)+[f'{expr}.push_back(std::move({item}));}}}}']
    else:
        width=profile['array_length_bytes']
        body=stream
        if width:
            if encode:
                out.append(f'{{auto mark={stream}.begin_length({width});')
            else:
                body='sub'+str(depth)
                out.append(f'{{auto {body}={stream}.block({width});')
        out+=[f'for({"const " if encode else ""}auto& {item}:{expr}){{']
        out+=codec(d['element'],item,encode,profile,body,depth+1)+['}']
        if width:
            out.append(f'{stream}.end_length(mark,{width});}}' if encode else f'{body}.finish();}}')
    return out

def glue(model,root):
    from .generate import write
    types=model['types'];code=['#include "apps.hpp"','#include "someip_wire.hpp"','#include <amw/cm/vsomeip_binding.hpp>','#include <utility>','#include <stdexcept>','namespace amw_generated {']
    header=['#pragma once','#include "types.hpp"','#include <amw/cm/someip_codec.hpp>','namespace amw_generated {','namespace sw=amw::cm::someip::wire;']
    profile=model['someip']['serialization']
    little=dumps(profile['byte_order']=='little')
    width=profile['struct_length_bytes']
    enum_type=f'uint{8*profile["enum_bytes"]}_t'
    for k in model['order']:
        n=public_typename({'ref':k[0],'version':k[1]});t=types[k]
        if t['kind']=='enum':
            header += [f'inline void encode(sw::Encoder& s,{n} v){{if(!valid(v))throw std::invalid_argument("invalid enum");s.scalar<{enum_type}>(static_cast<{enum_type}>(v),{little});}}',f'inline void decode(sw::Decoder& s,{n}& v){{v=static_cast<{n}>(s.scalar<{enum_type}>({little}));if(!valid(v))throw std::invalid_argument("invalid enum");}}']
        else:
            for enc in [True,False]:
                header.append(f'inline void {"encode" if enc else "decode"}(sw::{"Encoder" if enc else "Decoder"}& s,{"const " if enc else ""}{n}& v){{')
                if width:
                    header.append(f'auto mark=s.begin_length({width});' if enc else f'auto body=s.block({width});')
                for f in t['fields']:
                    header+=codec(f['type'],'v.'+f['name'],enc,profile,'body' if width and not enc else 's')
                if width:
                    header.append(f's.end_length(mark,{width});' if enc else 'body.finish();')
                header.append('}')
    header.append('}')
    write(root/'generated/someip_wire.hpp','\n'.join(header)+'\n')
    code.append('amw::cm::someip::TypeRegistry registry(){amw::cm::someip::TypeRegistry r;')
    for k in model['order']:
        if types[k]['kind']!='struct':continue
        n=public_typename({'ref':k[0],'version':k[1]});tid=k[0]+'@'+k[1]
        code.append(f'r[{dumps(tid)}]={{[](const void* p,size_t limit){{const auto& v=*static_cast<const {n}*>(p);if(!valid(v))throw std::invalid_argument("invalid sample");sw::Encoder s(limit);encode(s,v);return s.data;}},[](const uint8_t* data,size_t size)->amw::cm::Sample{{sw::Decoder s(data,size);auto v=std::make_shared<{n}>();decode(s,*v);s.finish();if(!valid(*v))throw std::invalid_argument("invalid sample");return v;}}}};')
        code.append(f'{{auto& c=r.at({dumps(tid)});c.pack=[enc=c.encode](const std::any& v,size_t limit){{return enc(&std::any_cast<const {n}&>(v),limit);}};c.unpack=[dec=c.decode](const uint8_t* data,size_t size)->std::any{{return *std::static_pointer_cast<const {n}>(dec(data,size));}};}}')
    code.append('return r;}')
    ara=model['bundle']['project'].get('ara_com')
    parameter=',std::string amw_port' if ara else ''
    capture=',amw_port' if ara else ''
    code.append('amw::cm::BindingFactory binding(const std::string& instance,amw::cm::NetworkOptions network'+parameter+'){return [instance,network'+capture+']{amw::cm::someip::Config c;')
    configs={};contract={}
    for idx,(iid,i) in enumerate(model['instances'].items()):
        code.append(('if' if idx==0 else 'else if')+'(instance=='+dumps(iid)+'){')
        settings=model['someip']['instances'][iid]
        contract[iid]=[{'endpoint':r['key'],'direction':r['direction'],'type':r['event']['type'],'max_payload_bytes':max_size(r['event']['type'],types,profile),'external':settings['external'],**r['someip']} for r in routes(model,iid)]
        if settings['external']:
            code.append('throw std::invalid_argument("external instance is a contract placeholder, not a generated runtime");}')
            continue
        cfg=configuration(model,iid);configs[iid]=cfg
        write(root/'config/someip'/f'{iid}.json',dumps(cfg,indent=2)+'\n')
        cfg=dict(cfg,unicast='@AMW_LOCAL_ADDRESS@')
        code.append('c.application='+dumps(iid)+';c.address='+dumps(model['someip']['hosts'][settings['host']]['address'])+';')
        code.append('c.json='+dumps(dumps(cfg,indent=2))+';')
        code.append(f'c.max_payload_bytes={model["someip"]["max_payload_bytes"]};c.startup_timeout_ms={model["someip"]["startup_timeout_ms"]};')
        for r in routes(model,iid):
            q=r['someip'];typ=r['event']['type']
            if ara:code.append('if(amw_port.empty() || amw_port=='+dumps(r['port'])+')')
            code.append('c.routes.push_back({'+','.join([dumps(r['key']),dumps(typ['ref']+'@'+typ['version']),str(q['service_id']),str(q['instance_id']),str(q['event_id']),str(q['eventgroup_id']),str(q['major']),str(q['minor']),str(r['direction']=='provides').lower(),str(q['transport']=='tcp').lower(),str(q['cycle_ms']),str(q.get('getter_id',0)),str(q.get('setter_id',0))])+'});')

        code.append(f'c.rpc_queue_bytes={model["someip"]["endpoint_queue_bytes"]};')
        for method in methods(model,iid):
            args=[dumps(method['endpoint'])]
            args.extend(dumps(method[k]['ref']+'@'+method[k]['version']) for k in ('request','response'))
            args.extend(str(method[k]) for k in ('service_id','instance_id','method_id','major'))
            args.extend([dumps(method['direction']=='provides'),dumps(method['transport']=='tcp')])
            if ara:code.append('if(amw_port.empty() || amw_port=='+dumps(method['endpoint'].split('.')[0])+')')
            code.append('c.methods.push_back({'+','.join(args)+'});')
        code.append('}')
    code += [('else ' if model['instances'] else '')+'throw std::invalid_argument("unknown SOME/IP instance");','return amw::cm::someip::create(std::move(c),registry(),network);};}']
    write(root/'metadata/someip.effective.json',dumps(model['someip'],indent=2)+'\n')
    write(root/'metadata/someip-contract.json',dumps({'profile':'someip-be-v1' if profile==SERIALIZATION else 'someip-configured-v1',**profile,'length_byte_order':'big','alignment':1,'sequence_length_unit':'bytes','string_encoding':'UTF-8 BOM + NUL','struct_field_order':'JSON fields array order','types':model['bundle']['types'],'instances':contract,'methods':{iid:list(methods(model,iid)) for iid in model['instances']}},ensure_ascii=False,indent=2)+'\n')
    return code

def rpc_api(model,port,provider):
    service=model['someip']['services'][port['interface']['ref']]
    prefix=port['id']
    def typename(ref):return '::amw_generated::'+public_typename(ref)
    def invoke(name,key,request,response):
        param=f'const {request}& input,' if request else ''
        arg='input' if request else 'std::any{}'
        return (f'amw::cm::Result {name}({param}{response}& output,std::chrono::milliseconds timeout){{'
                f'std::any reply;auto result=runtime.call("{key}",{arg},reply,timeout);'
                f'if(result)output=std::any_cast<{response}>(std::move(reply));return result;}}')
    for name,m in service.get('methods',{}).items():
        key=prefix+'.'+name
        request,response=typename(m['request']),typename(m['response'])
        if provider:
            yield (f'void handle_{prefix}_{name}(std::function<{response}(const {request}&)> fn){{'
                   f'if(!fn)throw std::invalid_argument("empty method handler");'
                   f'runtime.set_handler("{key}",[fn=std::move(fn)](const std::any& x)->std::any{{'
                   f'return fn(std::any_cast<const {request}&>(x));}});}}')
        else:yield invoke('call_'+prefix+'_'+name,key,request,response)
    for event in model['services'][port['interface']['ref']]['events']:
        if not provider and event['id'] not in port['events']:continue
        cfg=service['events'][str(event['id'])]
        if 'getter_id' not in cfg:continue
        key=prefix+'.'+event['name']
        member=prefix+'_'+event['name']
        value=typename(event['type'])
        if provider:
            yield (f'void init_{member}({value} value){{runtime.set_handler("{key}.init",'
                   f'[v=std::move(value)](const std::any&)->std::any{{return v;}});}}')
        else:
            yield invoke('get_'+member,key+'.get',None,value)
            if 'setter_id' in cfg:yield invoke('set_'+member,key+'.set',value,value)
