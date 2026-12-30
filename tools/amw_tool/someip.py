"""SOME/IP deployment defaults, validation, and explicit external wire contract."""
import copy
import hashlib
import ipaddress
import re

SD = {'multicast':'224.244.224.245', 'port':30490, 'initial_delay_min':10,
      'initial_delay_max':100, 'repetitions_base_delay':200, 'repetitions_max':3,
      'ttl':3, 'cyclic_offer_delay':1000, 'request_response_delay':10}
SERIALIZATION = {'byte_order':'big', 'struct_length_bytes':0, 'array_length_bytes':0, 'sequence_length_bytes':4,
                 'string_length_bytes':4, 'enum_bytes':4}
DEFAULTS = {'serialization':SERIALIZATION, 'network':'amw', 'log_level':'warning', 'max_payload_bytes':1048576,
            'endpoint_queue_bytes':4194304, 'startup_timeout_ms':5000, 'sd':SD,
            'hosts':{'local':{'address':'127.0.0.1','routing':''}},
            'services':{}, 'instances':{}}

def number(lo,hi,default):return {'type':'integer','minimum':lo,'maximum':hi,'default':default}
def obj(properties):return {'type':'object','properties':properties,'additionalProperties':False}
def mapping(value):return {'type':'object','additionalProperties':value}
TYPE_REF={**obj({'ref':{'type':'string'},'version':{'type':'string'}}),'required':['ref','version']}
METHOD_SCHEMA={**obj({'method_id':number(1,32767,1),'request':TYPE_REF,'response':TYPE_REF,
                     'transport':{'enum':['udp','tcp'],'default':'tcp'}}),
               'required':['method_id','transport'],
               'dependencies':{'request':['response'],'response':['request']}}
EVENT_SCHEMA=obj({'getter_id':number(1,32767,1),'setter_id':number(1,32767,2),'event_id':number(32768,65534,32769),'eventgroup_id':number(1,65534,1),
                  'transport':{'enum':['udp','tcp'],'default':'udp'},'cycle_ms':number(0,3600000,0)})
PORT_SCHEMA=obj({'instance_id':number(1,65534,1),'udp_port':number(1024,65535,30500),'tcp_port':number(1024,65535,30500)})
SCHEMA=obj({'serialization':obj({
    key: {'type':'string' if key=='byte_order' else 'integer', 'enum': (['big','little'] if key=='byte_order' else
                   [0,1,2,4] if key in ('struct_length_bytes','array_length_bytes') else [1,2,4]), 'default': value}
    for key,value in SERIALIZATION.items()}),
 'network':{'type':'string','pattern':'^[A-Za-z][A-Za-z0-9_]{0,39}$','default':'amw'},
 'log_level':{'enum':['trace','debug','info','warning','error','fatal'],'default':'warning'},
 'max_payload_bytes':number(16,16777216,1048576),'endpoint_queue_bytes':number(1024,1073741824,4194304),
 'startup_timeout_ms':number(100,60000,5000),
 'sd':obj({k:({'type':'string','default':v} if isinstance(v,str) else number(0 if k not in ('port','ttl','cyclic_offer_delay','repetitions_base_delay') else 1, 65535 if k=='port' else (10 if k=='repetitions_max' else 16777215),v)) for k,v in SD.items()}),
 'hosts':mapping(obj({'address':{'type':'string','default':'127.0.0.1'},'routing':{'type':'string','default':''}})),
 'services':mapping(obj({'service_id':number(1,65534,1),'major':number(0,254,1),'minor':number(0,4294967294,0),'events':mapping(EVENT_SCHEMA),'methods':mapping(METHOD_SCHEMA)})),
 'instances':mapping(obj({'host':{'type':'string','default':'local'},'client_id':number(1,65534,1), 'external':{'type':'boolean','default':False},'ports':mapping(PORT_SCHEMA)}))})

def stable(name,low,span):return low+int.from_bytes(hashlib.sha256(name.encode()).digest()[:4],'big')%span

def normalize(bundle):
    """Fill missing settings without changing explicit IDs; callers persist the returned bundle."""
    b=copy.deepcopy(bundle);dep=b['deployment'];s=dep.setdefault('someip',{})
    s.setdefault('network','amw_'+hashlib.sha256(b['project']['project_id'].encode()).hexdigest()[:12])
    for key,value in DEFAULTS.items():s.setdefault(key,copy.deepcopy(value))
    for key,value in SERIALIZATION.items():s["serialization"].setdefault(key,value)
    for key,value in SD.items():s['sd'].setdefault(key,value)
    for h in s['hosts'].values():
        for key,value in DEFAULTS['hosts']['local'].items():h.setdefault(key,value)
    for service in b['project']['service_interfaces']:
        sid=service['id'];v=s['services'].setdefault(sid,{})
        v.setdefault('service_id',stable(sid,1,65534));v.setdefault('major',1);v.setdefault('minor',0);v.setdefault('events',{})
        for e in service['events']+service.get('fields',[]):
            x=v['events'].setdefault(str(e['id']),{})
            for k,val in {'event_id':32768+e['id'] if e['id']<32767 else stable(e['name'],32768,32767), 'eventgroup_id':min(e['id'],65534),'transport':'udp','cycle_ms':0}.items():x.setdefault(k,val)
    for i in dep['instances']:
        v=s['instances'].setdefault(i['id'],{})
        for k,val in {'host':'local','client_id':stable(i['id'],1,65534),'external':False,'ports':{}}.items():v.setdefault(k,val)
        for port,logical in i['provides'].items():
            x=v['ports'].setdefault(port,{})
            for k,val in {'instance_id':stable(logical,1,65534),'udp_port':stable(logical,32000,20000),'tcp_port':stable(logical,32000,20000)}.items():x.setdefault(k,val)
    return b

def validate(model,fail):
    s=model['bundle']['deployment']['someip'];model['someip']=s
    profile=s['serialization']
    for key,value in profile.items():
        if type(value)!=type(SERIALIZATION[key]):fail('serialization.'+key,'invalid encoding parameter type')
    for ref,version in model['order']:
        max_size({'ref':ref,'version':version},model['types'],profile)
    sd=s['sd']
    try:
        if not ipaddress.IPv4Address(sd['multicast']).is_multicast:raise ValueError()
    except ValueError:fail('someip.sd.multicast','expected IPv4 multicast address')
    if sd['initial_delay_min']>sd['initial_delay_max']:fail('someip.sd','initial delay minimum exceeds maximum')
    if sd['cyclic_offer_delay']>=sd['ttl']*1000:fail('someip.sd','cyclic offer delay must be smaller than TTL')
    if s['endpoint_queue_bytes']<s['max_payload_bytes']+16:fail('someip.endpoint_queue_bytes','must fit a complete message including 16-byte header')
    def unique(value,seen,path):
        if value in seen:fail(path,'duplicate ID/port; choose a different explicit value')
        seen.add(value)
    hosts=set();used_ports=set();clients=set();services=set();instances=set()
    for hid,h in s['hosts'].items():
        if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_]{0,23}',hid):fail('someip.hosts','invalid host identifier (1..24 ASCII characters)')
        try:
            addr=ipaddress.IPv4Address(h['address'])
            if addr.is_multicast or addr.is_unspecified or int(addr)==0xffffffff:raise ValueError()
        except ValueError:fail('someip.hosts.'+hid,'expected concrete local IPv4 address')
        unique(h['address'],hosts,'someip.hosts.'+hid)
        used_ports.add((h['address'],'udp',sd['port']))
        if h['routing'] and (h['routing'] not in s['instances'] or s['instances'][h['routing']]['host']!=hid or s['instances'][h['routing']]['external']):fail('someip.hosts.'+hid,'routing must name a local instance on this host, or be empty for automatic selection')
    if set(s['services'])-set(model['services']):fail('someip.services','unknown service')
    if set(s['instances'])-set(model['instances']):fail('someip.instances','unknown instance')
    for sid,v in s['services'].items():
        unique(v['service_id'],services,'someip.services.'+sid)
        events={str(e['id']):e for e in model['services'][sid]['events']}
        if set(v['events'])!=set(events):fail(sid,'SOME/IP event configuration must match the service events')
        from .model import name, typekey, integer
        ids=set();groups={}
        for method, spec in v.get('methods',{}).items():
            path=sid+'.'+method
            if 'request' not in spec or 'response' not in spec:fail(path,'missing method request/response')
            name(method,path)
            if method in {e['name'] for e in events.values()}:fail(path,'method name conflicts with event')
            integer(spec['method_id'],1,32767,path)
            unique(spec['method_id'],ids,path)
            for part in ('request','response'):
                ref=spec[part]
                if model['types'].get(typekey(ref),{}).get('kind')!='struct':
                    fail(path+'.'+part,'expected a known struct type and version')
                limit=min(s['max_payload_bytes'],1392) if spec['transport']=='udp' else s['max_payload_bytes']
                if max_size(ref,model['types'],profile)>limit:fail(path+'.'+part,'RPC payload exceeds limit; choose TCP or reduce bounds')
        for eid,e in v['events'].items():
            unique(e['event_id'],ids,sid+'.'+eid)
            if 'setter_id' in e and 'getter_id' not in e:fail(sid+'.'+eid,'setter requires getter_id')
            for key in ('getter_id','setter_id'):
                if key in e:
                    integer(e[key],1,32767,sid+'.'+eid+'.'+key)
                    unique(e[key],ids,sid+'.'+eid+'.'+key)
            group=e['eventgroup_id']
            if groups.setdefault(group,e['transport'])!=e['transport']:
                fail(sid+'.'+eid+'.eventgroup_id','duplicate group with mixed transports')
            size=max_size(events[eid]['type'],model['types'],profile)
            limit=1392 if e['transport']=='udp' else s['max_payload_bytes']
            if size>min(limit,s['max_payload_bytes']):fail(sid+'.'+eid,f'maximum encoded payload {size} exceeds {min(limit,s["max_payload_bytes"])} bytes; choose TCP or reduce type bounds (SOME/IP-TP is not enabled)')
    for iid,v in s['instances'].items():
        if v['host'] not in s['hosts']:fail(iid,'unknown SOME/IP host')
        unique(v['client_id'],clients,iid+'.client_id')
        if set(v['ports'])!=set(model['instances'][iid]['provides']):fail(iid,'SOME/IP ports must match provided groups')
        for p,settings in v['ports'].items():
            port=next(p0 for p0 in model['apps'][model['instances'][iid]['app']]['provides'] if p0['id']==p)
            service=s['services'][port['interface']['ref']]
            unique((service['service_id'],settings['instance_id']),instances,iid+'.'+p)
            for transport in {e['transport'] for e in [*service['events'].values(),*service.get('methods',{}).values()]}:
                if transport=='tcp' and 31490<=settings['tcp_port']<=31999:fail(iid+'.'+p,'TCP ports 31490..31999 are reserved for Windows local routing IPC')
                unique((s['hosts'][v['host']]['address'],transport,settings[transport+'_port']),used_ports,iid+'.'+p)
    for hid,host in s['hosts'].items():
        candidates=sorted((i for i,v in s['instances'].items() if v['host']==hid and not v['external']),key=lambda i:(not bool(model['instances'][i]['provides']),i))
        routing=host['routing'] or (candidates[0] if candidates else '')
        if routing:
            for target in model['instances'][routing]['requires'].values():
                if target['instance']!=routing and s['instances'][target['instance']]['host']==hid and not s['instances'][target['instance']]['external']:
                    model['warnings'].append('someip.hosts.'+hid+': routing host subscribes to another local provider; this topology is not supported on Windows by the current SDK integration')
                    break
    for iid in model['instances']:
        # Duplicate subscriptions to the same remote event cannot silently overwrite handlers.
        seen=set()
        for method in methods(model,iid):
            unique((method['service_id'],method['instance_id'],method['method_id']),seen,iid+'.'+method['endpoint'])
        for r in model_routes(model,iid):
            cfg=r['someip']
            for k in ('getter_id','setter_id'):
                if k in cfg:unique((cfg['service_id'],cfg['instance_id'],cfg[k]),seen,iid+'.'+r['key'])
            if r['direction']=='requires':unique((r['someip']['service_id'],r['someip']['instance_id'],r['someip']['event_id']),seen,iid+'.'+r['key'])
    return model

def max_size(d, types, profile=SERIALIZATION):
    """Bound the complete payload and each individual length prefix."""
    from .model import fail
    def prefixed(key, size, path):
        width=profile[key]
        if width and size >= 1 << (8*width):
            fail(path, f'{size} bytes do not fit {key}={width}')
        return size+width
    if isinstance(d,str):
        return {'bool':1,'uint8':1,'int8':1,'uint16':2,'int16':2,'uint32':4,'int32':4,
                'uint64':8,'int64':8,'float32':4,'float64':8}[d]
    if 'ref' in d:
        t=types[(d['ref'],d['version'])]
        if t['kind']=='enum':
            if len(t['enumerators']) > 1 << (8*profile['enum_bytes']):
                fail(d['ref'],'enum does not fit enum_bytes')
            return profile['enum_bytes']
        size=sum(max_size(f['type'],types,profile) for f in t['fields'])
        return prefixed('struct_length_bytes',size,d['ref'])
    if d['kind']=='string':
        return prefixed('string_length_bytes',4+d['max_length'],'UTF-8 string')
    item=max_size(d['element'],types,profile)
    if d['kind']=='sequence':
        return prefixed('sequence_length_bytes',d['max_length']*item,'sequence')
    return prefixed('array_length_bytes',d['length']*item,'array')

def deployed_service(model,service,target):
    result={k:service[k] for k in ('service_id','major','minor')}
    spec=target['instance']+'/'+target['provided']
    version=model['bundle']['deployment'].get('ara',{}).get('provided_versions',{}).get(spec)
    if version:
        result['major'],result['minor'],_=map(int,version.split('.'))
    return result

def route_config(model,iid,port,event,direction):
    s=model['bundle']['deployment']['someip'];i=model['instances'][iid]
    target={'instance':iid,'provided':port['id']} if direction=='provides' else i['requires'][port['id']]
    service=s['services'][port['interface']['ref']];settings=s['instances'][target['instance']]['ports'][target['provided']]
    return {**deployed_service(model,service,target),**settings,**service['events'][str(event['id'])]}

def model_routes(model,iid):
    from .model import routes
    return routes(model,iid)

def configuration(model,iid):
    s=model['someip'];current=s['instances'][iid];host=s['hosts'][current['host']]
    apps=[{'name':i,'id':v['client_id']} for i,v in s['instances'].items() if v['host']==current['host'] and not v['external']]
    # A complete per-host service list works regardless of which local app hosts routing.
    services=[]
    for i in apps:
        grouped={}
        ports={p['id']:s['services'][p['interface']['ref']] for p in model['apps'][model['instances'][i['name']]['app']]['provides']}
        for r in model_routes(model,i['name']):
            if r['direction']!='provides':continue
            c=r['someip'];key=(c['service_id'],c['instance_id'])
            x=grouped.setdefault(key,{'service':key[0],'instance':key[1],'events':[],'eventgroups':[]})
            x['reliable' if c['transport']=='tcp' else 'unreliable']=c[c['transport']+'_port']
            for m in ports[r['port']].get('methods',{}).values():
                x['reliable' if m['transport']=='tcp' else 'unreliable']=c[m['transport']+'_port']
            x['events'].append({'event':c['event_id'],'is_field':'getter_id' in c,'is_reliable':c['transport']=='tcp'})
            group=next((g for g in x['eventgroups'] if g['eventgroup']==c['eventgroup_id']),None)
            if group is None:
                group={'eventgroup':c['eventgroup_id'],'events':[]}
                x['eventgroups'].append(group)
            group['events'].append(c['event_id'])
        services.extend(grouped.values())
    # Preserve the SDK platform defaults: Unix-domain sockets on Linux,
    # local TCP on Windows. Forcing TCP IPC on Linux breaks routing-host subscriptions.
    candidates=sorted(apps,key=lambda a:(not bool(model['instances'][a['name']]['provides']),a['name']))
    routing=host['routing'] or (candidates[0]['name'] if candidates else '')
    return {'unicast':host['address'],'network':s['network']+'_'+current['host'], 'routing':routing,
            'applications':apps,'services':services,'service-discovery':{'enable':True,'protocol':'udp',**s['sd']},
            'logging':{'level':s['log_level'],'console':True,'dlt':False,'file':{'enable':False}},
            'max-payload-size-reliable':s['max_payload_bytes'],'max-payload-size-local':s['max_payload_bytes'],
            'endpoint-queue-limit-external':s['endpoint_queue_bytes'],'endpoint-queue-limit-local':s['endpoint_queue_bytes']}


def methods(model,iid):
    instance=model['instances'][iid]
    app=model['apps'][instance['app']]
    settings=model['someip']
    for direction in ('provides','requires'):
        for port in app[direction]:
            service=settings['services'][port['interface']['ref']]
            target={'instance':iid,'provided':port['id']} if direction=='provides' else instance['requires'][port['id']]
            address=settings['instances'][target['instance']]['ports'][target['provided']]
            for name,method in service.get('methods',{}).items():
                yield {'endpoint':port['id']+'.'+name,'direction':direction,**method,**address,
                       **deployed_service(model,service,target)}
