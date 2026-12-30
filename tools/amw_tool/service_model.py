"""ServiceInterface contracts and their deployment projections for the ara::com profile."""
import copy
from . import fastdds, ara_policy
from .model import fail, name, project_name

# Model the notifier as a normal route only inside the existing Event backend.
def project_bindings(bundle):
    ara_policy.check_options(bundle)
    if not bundle['project'].get('ara_com', False):
        for service in bundle['project']['service_interfaces']:
            if 'methods' in service or 'fields' in service:
                fail(service['id'], 'separate methods/fields require project.ara_com')
        return bundle

    # Only the projected service and binding definitions are modified. Keep
    # the public snapshot and its type library independent of normalization.
    b = dict(bundle, project=copy.deepcopy(bundle['project']), deployment=copy.deepcopy(bundle['deployment']))
    dep = b['deployment']
    paths = set()
    namespaces = set()
    for service in b['project']['service_interfaces']:
        sid = service['id']
        parts = sid.split('.')
        for part in parts:
            name(part, sid)
            project_name(part)
            if part.lower() in ('ara','amw','amw_generated','amw_objects','proxy','skeleton','detail',
                                'generated','endpoints','wire','std','amw_binary'):
                fail(sid,'reserved ara::com namespace or service')
        path = sid.lower()
        if path in paths:fail(sid,'case-insensitive service path collision')
        paths.add(path)
        for i in range(1,len(parts)):
            namespaces.add('.'.join(parts[:i]).lower())
        methods = service.pop('methods',{})
        fields = service.pop('fields',[])
        if dep['binding']!='vsomeip' and (methods or fields):
            fail(sid,'Method and Field require the vSomeIP binding')
        if not service['events'] and not fields:
            fail(sid,'service requires an event or field notification')
        if dep['binding']=='vsomeip':
            profile=dep['someip']['services'][sid]
            bindings=profile.get('methods',{})
            if set(bindings)!=set(methods):
                fail(sid,'method deployments must match the service model')
            for key, spec in bindings.items():
                if 'request' in spec or 'response' in spec:
                    fail(sid,'declare request and response only in service_interfaces.methods')
                spec.update(methods[key])
            for event in service['events']:
                cfg=profile['events'][str(event['id'])]
                if 'getter_id' in cfg or 'setter_id' in cfg:
                    fail(sid,'declare field notifications in service_interfaces.fields')
            for field in fields:
                cfg=profile['events'][str(field['id'])]
                writable=field.pop('setter')
                if 'getter_id' not in cfg or writable!=('setter_id' in cfg):
                    fail(sid+'.'+field['name'],'getter_id and setter_id must match field access')
                service['events'].append(field)
        reserved={'FindService','StartFindService','StopFindService','OfferService','StopOfferService',
                  'ProcessNextMethodCall','GetServiceState','SetServiceStateChangeHandler','UnsetServiceStateChangeHandler',
                  'ServiceStatus','Provider','offer','clear','invoke','route_','HandleType','GetHandle','Session','Handle','Find','Start','Bind','Open',
                  parts[-1]+'Proxy',parts[-1]+'Skeleton'}
        reserved.update(method+'Output' for method in methods)
        for symbol in [e['name'] for e in service['events']]+list(methods):
            if symbol in reserved or symbol.startswith('amw_'):
                fail(sid,'ara::com member collision: '+symbol)
    if namespaces & paths:
        fail('service_interfaces','service name is also a namespace')
    if fastdds.binary(dep) and fastdds.settings(dep).get('codec','raw')=='raw':
        fail('project.ara_com','Raw has no typed payload; choose amw1, pcb1 or typed')
    return b


def describe(model):
    """One interface per contract, independent of the number of ports or instances."""
    b=model['bundle']
    provided=[]
    required=[]
    for iid,instance in model['instances'].items():
        app=model['apps'][instance['app']]
        for direction in ('provides','requires'):
            for p in app[direction]:
                port=p['id']
                path=iid+'/'+port
                external=model.get('someip',{}).get('instances',{}).get(iid,{}).get('external',False)
                entry=dict(interface=p['interface'],specifier=path,app=app['id'],external=external)
                if direction=='provides':
                    provided.append(dict(entry,identifier=instance['provides'][port]))
                else:
                    target=instance['requires'][port]
                    remote=model['instances'][target['instance']]
                    required.append(dict(entry,identifier=remote['provides'][target['provided']],
                                         notifications=p['events'],source=target['instance']+'/'+target['provided']))
    return ara_policy.annotate(dict(profile='amw-ara-com-r25-11-subset',interfaces=b['project']['service_interfaces'],
                provided_instances=provided,required_instances=required), b['deployment'])
