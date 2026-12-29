// The transport editor works on a temporary combined view. Persist a single type
// declaration in the ServiceInterface when ara::com generation is selected.
function notifications(s){return [...(s?.events||[]),...(s?.fields||[])]}
function editServiceBindings(draft){
 if(!draft.project.ara_com)return;
 for(const service of draft.project.service_interfaces){
  const config=draft.deployment.someip?.services?.[service.id];
  for(const [name,signature] of Object.entries(service.methods||{})){
   if(!config?.methods?.[name])throw Error(service.id+'.'+name+' 缺少 SOME/IP 部署');
   Object.assign(config.methods[name],signature);
  }
  service.events=notifications(service).map(({setter,...event})=>event);
  delete service.methods;delete service.fields;
 }
 delete draft.project.ara_com;
}
function separateServices(draft){
 draft.project.ara_com=true;
 if(draft.deployment.binding!=='vsomeip')return;
 for(const service of draft.project.service_interfaces){
  const config=draft.deployment.someip?.services?.[service.id];
  if(!config)continue;
  const signatures=Object.entries(config.methods||{}).map(([name,spec])=>{
   const {request,response}=spec;
   delete spec.request;delete spec.response;
   return [name,{request,response}];
  });
  if(signatures.length)service.methods=Object.fromEntries(signatures);
  const fields=[];
  service.events=service.events.filter(event=>{
   const deployment=config.events?.[event.id];
   if(!deployment?.getter_id)return true;
   fields.push({...event,setter:!!deployment.setter_id});
   return false;
  });
  if(fields.length)service.fields=fields;
 }
}
function showServiceModel(){
 const rev=revision,body=el('div'),toggle=el('input'),label=el('label'),summary=el('div'),error=el('p',undefined,'error');
 toggle.type='checkbox';toggle.id='araCom';toggle.checked=!!model.project.ara_com;
 label.append(toggle,el('strong','生成 ara::com 兼容接口'));
 body.append(label,el('p','保留原有 App API，额外生成服务级 Proxy 和 Skeleton。支持 Fast DDS typed、AMW1、PCB1 和 vSomeIP。方法与可读写属性仅限 vSomeIP。','muted'),summary,error);
 function draw(){
  summary.replaceChildren();error.textContent='';
  const view=clone(model);
  if(!view.project.ara_com)separateServices(view);
  for(const s of view.project.service_interfaces){
   const card=el('details');card.open=true;
   card.append(el('summary',s.id+' · v'+s.version));
   if(toggle.checked){
    const path=s.id.toLowerCase().replaceAll('.','/');
    card.append(el('p',path+'_proxy.h  ·  '+path+'_skeleton.h','muted'));
   }
   for(const e of s.events)card.append(el('p','Event　'+e.name+' · '+e.type.ref));
   for(const f of s.fields||[])card.append(el('p','Field　'+f.name+' · '+f.type.ref+(f.setter?' · 读写':' · 只读')));
   for(const [name,m]of Object.entries(s.methods||{}))card.append(el('p','Method　'+name+' · '+m.request?.ref+' → '+m.response?.ref));
   for(const i of view.deployment.instances){
    const app=view.project.apps.find(a=>a.id===i.app);
    for(const p of app?.provides||[])if(p.interface.ref===s.id)card.append(el('p','提供　'+i.id+'/'+p.id+' → '+(i.provides[p.id]||'未配置')));
    for(const p of app?.requires||[])if(p.interface.ref===s.id){
     const target=i.requires[p.id];
     card.append(el('p','使用　'+i.id+'/'+p.id+' ← '+(target?target.instance+'/'+target.provided:'未配置')));
    }
   }
   summary.append(card);
  }
 }
 toggle.onchange=draw;draw();
 modal('服务模型',body,async()=>{
  if(toggle.checked===!!model.project.ara_com)return;
  const draft=clone(model);
  try{
   if(toggle.checked)separateServices(draft);else editServiceBindings(draft);
   await api('validate',draft);
   if(rev!==revision)throw Error('工程已修改，请重新打开服务模型');
   change(()=>model=draft);
  }catch(e){error.textContent=e.message;throw e}
 });
}
$('serviceModel').onclick=showServiceModel;
