"""Generate service-level C++17 interfaces over the existing port-specific CM."""
from pathlib import Path
from .fastdds import binary
from .generate import write
from .jsonutil import dumps
from .model import public_typename, routes
from .service_model import describe


def dto(ref):
    return '::amw_generated::'+public_typename(ref)


def table(ports, selected=None):
    entries={p['specifier']:'{"%s","%s",%d,"%s"}' % (p['specifier'],p['identifier'],i,p.get('offer_key',''))
             for i,p in enumerate(ports)}
    return '{'+','.join(entries.values() if selected is None else (entries[k] for k in selected))+'}'


def proxy_lookup(service,ports,contract):
    lines=['    static std::vector<::ara::com::detail::Route> Find(::ara::core::InstanceSpecifier i) {']
    for spec,group in contract['discovery_groups'].items():
        if group['interface']==service['id']:
            lines.append('        if (i.ToString()=="%s") return %s;'%(spec,table(ports,group['selected'])))
    return lines+['        return {::ara::com::detail::resolve('+table(ports)+', i.ToString(), false)};',
                  '    }',
                  '    static std::vector<::ara::com::detail::Route> Find(::ara::com::InstanceIdentifier i) {',
                  '        return {::ara::com::detail::resolve('+table(ports)+', i.ToString(), true)};',
                  '    }']


def emit_proxy(model,service,ports,app_ns,header,contract):
    n=service['id'].split('.')[-1]+'Proxy'
    methods=service.get('methods',{})
    fields=service.get('fields',[])
    members=service['events']+fields
    sip=model['bundle']['deployment']['binding']=='vsomeip'
    lines=[f'#include "{header}"',f'class {n} final : public ::ara::com::detail::Discovery<{n}>, public ::ara::com::detail::ServiceStatus {{',
           f'    friend class ::ara::com::detail::Discovery<{n}>;',
           '    using Session = ::ara::com::detail::Session;',
           '    HandleType amw_handle_;',
           *proxy_lookup(service,ports,contract),
           '    static std::shared_ptr<Session> Open(::std::size_t index) {',
           '        auto s = std::make_shared<Session>();',
           '        switch (index) {']
    for i,p in enumerate(ports):
        iid,port=p['specifier'].split('/')
        app=app_ns+p['app']
        by_key={r['key']:r for r in routes(model,iid)}
        lines += [f'        case {i}: {{',
                  f'            auto app = std::make_shared<{app}>("{iid}", ::amw::cm::NetworkOptions{{}}, "{port}");',
                  '            s->runtime = std::shared_ptr<::amw::cm::Runtime>(app, &app->runtime);',
                  f'            s->port = "{port}"; s->someip = {dumps(sip)};']
        for key,ms in sorted(contract['minimum_send_interval_ms'].items()):
            if key.startswith(service['id']+'.') and ms:
                operation=key[len(service['id'])+1:]
                if operation in methods or operation.endswith(('.get','.set')):
                    lines.append(f'            s->intervals["{port}.{operation}"] = std::chrono::milliseconds({ms});')
        for e in members:
            if e['id'] not in p['notifications']:continue
            key=port+'.'+e['name']
            limit=by_key[key]['policy']['queue_samples']
            lines += [f'            app->on_{port}_{e["name"]}(::ara::com::detail::listener<{dto(e["type"])}>(*s, "{key}", {dumps(e in fields)}, {limit}));']
        lines += ['            return s;','        }']
    lines+=['        default: throw std::invalid_argument("unknown required port");','        }','    }','  public:']
    for e in service['events']:
        lines += [f'    ::ara::com::detail::Event<{dto(e["type"])}> {e["name"]};']
    for f in fields:
        lines += [f'    ::ara::com::detail::Field<{dto(f["type"])}, {dumps(f["setter"])}> {f["name"]};']
    for name,m in methods.items():
        lines += [f'    ::ara::com::detail::Method<{dto(m["request"])}, {dto(m["response"])}> {name};']
    lines += [f'    explicit {n}(const HandleType& handle) : amw_handle_(handle) {{',
              '        auto s = handle.session;',
              '        if (!s) throw std::invalid_argument("empty service handle");',
              '        std::vector<std::function<void()>> pumps;',
              '        pumps.emplace_back(this->amw_status_pump(s));']
    for name in [e['name'] for e in members]+list(methods):
        lines += [f'        this->{name}.bind(s, s->port+".{name}");']
        if name not in methods:lines += [f'        pumps.emplace_back(this->{name}.pump());']
    lines += ['        amw_watch_.start([pumps=std::move(pumps)] { for (auto& pump : pumps) pump(); });',
              '    }', '    HandleType GetHandle() const noexcept { return amw_handle_; }',
              '  private:', '    ::ara::com::detail::Watch amw_watch_;', '};']
    return lines


def emit_skeleton(service,ports,app_ns,header,contract):
    n=service['id'].split('.')[-1]+'Skeleton'
    methods=service.get('methods',{})
    fields=service.get('fields',[])
    lines=[f'#include "{header}"',f'class {n} : public ::ara::com::detail::Provider {{','  public:',
           f'    explicit {n}(::ara::core::InstanceSpecifier i, ::ara::com::MethodCallProcessingMode mode=::ara::com::MethodCallProcessingMode::kEvent) : Provider(::ara::com::detail::resolve({table(ports)}, i.ToString(), false), mode) {{}}',
           f'    explicit {n}(::ara::com::InstanceIdentifier i, ::ara::com::MethodCallProcessingMode mode=::ara::com::MethodCallProcessingMode::kEvent) : Provider(::ara::com::detail::resolve({table(ports)}, i.ToString(), true), mode) {{}}',
           f'    virtual ~{n}() {{ StopOfferService(); }}']
    for e in service['events']:
        lines += [f'    ::ara::com::detail::Output<{dto(e["type"])}> {e["name"]};']
    for f in fields:
        lines += [f'    ::ara::com::detail::OutputField<{dto(f["type"])}, {dumps(f["setter"])}> {f["name"]};']
    for name,m in methods.items():
        lines += [f'    using {name}Output = {dto(m["response"])};',
                  f'    virtual ::ara::core::Future<{name}Output> {name}(const {dto(m["request"])}& request) = 0;']
    lines += ['    ::ara::core::Result<void> OfferService() {',
              '        return this->offer([this]() -> std::shared_ptr<::amw::cm::Runtime> {',
              '            switch (this->route_.index) {']
    for i,p in enumerate(ports):
        iid,port=p['specifier'].split('/')
        app=app_ns+p['app']
        lines += [f'            case {i}: {{',
                  f'                auto app = std::make_shared<{app}>("{iid}", ::amw::cm::NetworkOptions{{}}, "{port}");']
        for e in service['events']+fields:
            name=e['name']
            key=port+'_'+name
            init=f'[&](const auto& v) {{ app->init_{key}(v); }}, ' if e in fields else ''
            ms=contract['minimum_send_interval_ms'].get(service['id']+'.'+name,0)
            lines += [f'                this->{name}.bind({init}::ara::com::detail::sender(app, &{app}::{key}), std::shared_ptr<::amw::cm::Runtime>(app, &app->runtime), {ms});']
        for field in fields:
            name=field['name']
            lines.append(f'                app->runtime.set_handler("{port}.{name}.get", [this](const auto&) {{ return this->invoke([&] {{ return this->{name}.read(); }}); }});')
            if field['setter']:
                lines.append(f'                app->runtime.set_handler("{port}.{name}.set", [this](const auto& v) {{ return this->invoke([&] {{ return this->{name}.write(v); }}); }});')
        for name in methods:
            lines += [f'                app->handle_{port}_{name}([this](const auto& v) {{ return this->invoke([&] {{ return this->{name}(v).get(); }}); }});']
        lines += ['                return std::shared_ptr<::amw::cm::Runtime>(app, &app->runtime);','            }']
    return lines+['            default: throw std::invalid_argument("unknown provided port");',
                  '            }','        });','    }','};']


def emit(model,root):
    contract=describe(model)
    dep=model['bundle']['deployment']
    app_ns='::amw_objects::' if binary(dep) else '::amw_generated::'
    header='objects.hpp' if binary(dep) else 'apps.hpp'
    base=root/'generated'
    write(root/'metadata/service-model.json',dumps(contract,indent=2,ensure_ascii=False)+'\n')
    write(base/'ara/com/detail.h',Path(__file__).with_name('templates').joinpath('ara_runtime.h').read_text())
    for group,headers in [('com/service',('instance_identifier','find_service_handle','sample_ptr','sample_allocatee_ptr','subscription_state','service_handle_container')),
                          ('com',('com_error_domain','com_fwd','instance_specifier','types','instance_identifier','sample_ptr','sample_allocatee_ptr','subscription_state','find_service_handle','service_handle_container')),
                          ('core',('error_domain','exception','instance_specifier','result','error_code','future','promise'))]:
        for name in headers:
            write(base/f'ara/{group}/{name}.h','#pragma once\n#include <ara/com/runtime.h>\n')
    mapping=['#pragma once','#include <ara/com/detail.h>','namespace ara::com::runtime {',
             'inline core::Result<InstanceIdentifierContainer> ResolveInstanceIDs(core::InstanceSpecifier instance) noexcept {']
    for p in contract['provided_instances']+contract['required_instances']:
        if not p['external']:
            mapping.append('    if (instance.ToString()=="%s") return InstanceIdentifierContainer{InstanceIdentifier("%s")};'%(p['specifier'],p['identifier']))
    identifiers={p['specifier']:p['identifier'] for p in contract['required_instances']}
    for spec,group in contract['discovery_groups'].items():
        values=','.join('InstanceIdentifier("%s")'%identifiers[port] for port in group['selected'])
        mapping.append('    if (instance.ToString()=="%s") return InstanceIdentifierContainer{%s};'%(spec,values))
    mapping+=['    return detail::fail<InstanceIdentifierContainer>("unknown port specifier",ComErrc::kInstanceIDNotResolvable);','}','}','namespace ara::com { using runtime::ResolveInstanceIDs; }']
    write(base/'ara/com/runtime.h','\n'.join(mapping)+'\n')
    for service in contract['interfaces']:
        sid=service['id']
        prefix=sid.lower().replace('.','/')
        for role,kind in [('proxy','required_instances'),('skeleton','provided_instances')]:
            entries=[p for p in contract[kind] if p['interface']['ref']==sid and not p['external']]
            ns='::'.join(sid.split('.')[:-1]+[role])
            lines=emit_proxy(model,service,entries,app_ns,header,contract) if role=='proxy' else emit_skeleton(service,entries,app_ns,header,contract)
            text=['#pragma once','#include <ara/com/instance_specifier.h>',lines[0],f'namespace {ns} {{',*lines[1:],'}']
            write(base/(prefix+'_'+role+'.h'),'\n'.join(text)+'\n')
