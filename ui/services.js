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
// Keep edits local until the shared validator accepts the complete deployment.
function servicePolicy(view){
 const body=el('div'),cfg=clone(view.deployment.ara||{});
 const limits=cfg.minimum_send_interval_ms||{},versions=cfg.provided_versions||{};
 const groups=Object.entries(cfg.discovery_groups||{}).map(([name,g])=>({name,...g}));
 const required=[];
 function input(parent,title,value,change){
  const row=el('label',title),field=el('input');
  field.value=value;field.setAttribute('aria-label',title);
  field.oninput=()=>change(field.value.trim());
  row.append(field);parent.append(row);return field;
 }
 const rules=el('details');rules.open=true;
 rules.append(el('summary','最小发送间隔（ms）'),el('p','留空或 0 关闭限制。仅作用于兼容接口。','muted'));
 const known=new Set();
 for(const s of view.project.service_interfaces){
  for(const e of notifications(s))known.add(s.id+'.'+e.name);
  for(const name of Object.keys(s.methods||{}))known.add(s.id+'.'+name);
  for(const f of s.fields||[]){
   known.add(s.id+'.'+f.name+'.get');
   if(f.setter)known.add(s.id+'.'+f.name+'.set');
  }
 }
 for(const key of new Set([...known,...Object.keys(limits)])){
  const field=input(rules,key+(known.has(key)?' 间隔':' 已移除，请清空'),limits[key]??'',v=>{
   if(v==='')delete limits[key];else limits[key]=Number(v);
  });
  field.type='number';field.min=0;field.max=3600000;field.placeholder='0';
 }
 const provided=el('details');provided.open=true;
 provided.append(el('summary','提供端部署版本'),el('p','留空继承绑定版本。SOME/IP 的第三段必须为 0。','muted'));
 const defaults=new Map();
 for(const i of view.deployment.instances){
  const app=view.project.apps.find(a=>a.id===i.app);
  for(const p of app?.provides||[]){
   const sip=view.deployment.binding==='vsomeip'&&view.deployment.someip?.services?.[p.interface.ref];
   defaults.set(i.id+'/'+p.id,sip?sip.major+'.'+sip.minor+'.0':p.interface.version);
  }
  if(view.deployment.binding!=='vsomeip'||!view.deployment.someip.instances[i.id]?.external)
   for(const p of app?.requires||[])required.push(i.id+'/'+p.id);
 }
 for(const port of new Set([...defaults.keys(),...Object.keys(versions)])){
  input(provided,port+' 部署版本',versions[port]??'',v=>{
   if(v)versions[port]=v;else delete versions[port];
  }).placeholder=defaults.get(port)||'端口已移除，请清空';
 }
 const list=el('div'),add=el('button','新增发现组');
 function drawGroups(){
  list.replaceChildren();
  groups.forEach((g,i)=>{
   const panel=el('details');panel.open=true;
   panel.append(el('summary','发现组 '+(i+1)));
   input(panel,'组路径',g.name,v=>g.name=v).placeholder='fleet/all';
   input(panel,'要求版本',g.required_version,v=>g.required_version=v);
   const match=select([['minimum','同主版本，至少达到要求版本'],['exact','精确版本'],['any_minor','同主版本，任意次版本']]);
   match.value=g.match||'minimum';match.onchange=()=>g.match=match.value;
   const row=el('label','匹配方式');row.append(match);panel.append(row);
   input(panel,'排除版本（逗号分隔）',(g.blocked_versions||[]).join(', '),v=>{
    if(v)g.blocked_versions=v.split(',').map(x=>x.trim());else delete g.blocked_versions;
   });
   panel.append(el('p','勾选同一接口的需求端口，每个提供实例只选一个端口。','muted'));
   for(const port of new Set([...required,...g.ports])){
    const check=el('input'),label=el('label');check.type='checkbox';check.checked=g.ports.includes(port);
    check.onchange=()=>{if(check.checked)g.ports.push(port);else g.ports=g.ports.filter(p=>p!==port)};
    label.append(check,el('span',port+(required.includes(port)?'':'（已移除）')));panel.append(label);
   }
   const remove=el('button','删除发现组');
   remove.onclick=()=>{groups.splice(i,1);drawGroups()};panel.append(remove);list.append(panel);
  });
 }
 add.onclick=()=>{groups.push({name:'',required_version:'1.0.0',ports:[]});drawGroups()};
 drawGroups();body.append(rules,provided,list,add);
 function apply(dep){
  const entries=groups.map(({name,...g})=>[name,g]);
  if(new Set(entries.map(([name])=>name)).size!==entries.length)throw Error('发现组路径重复');
  const policy={minimum_send_interval_ms:limits,provided_versions:versions,discovery_groups:Object.fromEntries(entries)};
  for(const key of Object.keys(policy))if(!Object.keys(policy[key]).length)delete policy[key];
  if(Object.keys(policy).length)dep.ara=policy;else delete dep.ara;
 }
 return {body,apply};
}
function showServiceModel(){
 const rev=revision,body=el('div'),toggle=el('input'),label=el('label'),summary=el('div'),error=el('p',undefined,'error');
 toggle.type='checkbox';toggle.id='araCom';toggle.checked=!!model.project.ara_com;
 label.append(toggle,el('strong','生成 ara::com 兼容接口'));
 body.append(label,el('p','保留原有 App API，额外生成服务级 Proxy 和 Skeleton。支持 Fast DDS typed、AMW1、PCB1 和 vSomeIP。方法与可读写属性仅限 vSomeIP。','muted'),summary,error);
 const view=clone(model);
 if(!view.project.ara_com)separateServices(view);
 const policy=servicePolicy(view);
 function draw(){
  summary.replaceChildren();error.textContent='';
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
  if(toggle.checked)summary.append(policy.body);
  else if(model.deployment.ara)summary.append(el('p','关闭后将清除发送间隔、部署版本和发现组。应用后可撤销。','error'));
 }
 toggle.onchange=draw;draw();
 modal('服务模型',body,async()=>{
  if(!toggle.checked&&!model.project.ara_com)return;
  const draft=clone(model);
  try{
   if(toggle.checked){
    if(!draft.project.ara_com)separateServices(draft);
    policy.apply(draft.deployment);
   }else{
    editServiceBindings(draft);
    delete draft.deployment.ara;
   }
   if(JSON.stringify(draft)===JSON.stringify(model))return;
   await api('validate',draft);
   if(rev!==revision)throw Error('工程已修改，请重新打开服务模型');
   change(()=>model=draft);
  }catch(e){error.textContent=e.message;throw e}
 });
}
$('serviceModel').onclick=showServiceModel;
