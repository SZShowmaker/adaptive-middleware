// Backend-specific forms share the same model validation and generation API.
function pruneSomeip(){
 const s=model.deployment.someip;if(!s)return;
 for(const id of Object.keys(s.services||{})){
  const service=model.project.service_interfaces.find(x=>x.id===id);
  if(!service){delete s.services[id];continue}
  for(const eid of Object.keys(s.services[id].events||{}))if(!notifications(service).some(e=>String(e.id)===eid))delete s.services[id].events[eid];
 }
 for(const id of Object.keys(s.instances||{})){
  const instance=model.deployment.instances.find(i=>i.id===id);
  if(!instance){delete s.instances[id];for(const h of Object.values(s.hosts||{}))if(h.routing===id)h.routing='';continue}
  for(const port of Object.keys(s.instances[id].ports||{}))if(!(port in instance.provides))delete s.instances[id].ports[port];
 }
}
async function openCommunication(instance=null,endpoint=''){if(model.deployment.binding==='vsomeip')return openSomeip(instance);return openQos(instance,'policies',endpoint)}
$('deployment').onclick=()=>openCommunication();
$('binding').onchange=async()=>{
 const next=$('binding').value;if(next===model.deployment.binding)return;
 const current=model.deployment,target={...current,binding:next};
 const apiChange=usesBinary(current)!==usesBinary(target)
  ?'应用收发接口将在 Bytes 和业务类型之间切换，请适配发布和回调代码。'
  :'两种模式都使用业务类型，通信协议和编码会改变。';
 const configChange=next==='vsomeip'
  ?'将清除 DDS 专用 QoS，保留公共队列和 Fast DDS 载荷、网络设置。'
  :'将保留 SOME/IP 配置，切回 vSomeIP 时生效。';
 if(!confirm([modeLabel(current)+' → '+modeLabel(target),apiChange,configChange,'切换后请校验工程、重新生成并编译所有应用。可撤销恢复。'].join('\n'))){$('binding').value=current.binding;return}
 try{
  const draft=clone(model),rev=revision;
  if(next==='fastdds' && draft.project.ara_com && draft.project.service_interfaces.some(s=>s.fields?.length||Object.keys(s.methods||{}).length)){
   throw Error('请先在服务模型中关闭 ara::com 接口，再切换到 Fast DDS。方法和属性部署将保留在 SOME/IP 配置中。');
  }
  draft.deployment.binding=next;
  if(next==='vsomeip'){
   delete draft.deployment.qos;draft.deployment.instances.forEach(i=>delete i.qos);
   for(const p of Object.values(draft.deployment.policies))for(const k of Object.keys(p))if(!['queue_samples','queue_bytes','overflow'].includes(k))delete p[k];
   const normalized=await api('someip-defaults',draft);
   if(normalized.project.ara_com)separateServices(normalized);
   if(revision!==rev)throw Error('工程已修改，请重新切换');change(()=>model=normalized);await openSomeip();
  }else change(()=>model=draft);
 }catch(e){render();report(e.message,true)}
};
let someipCataloguePromise;
async function openSomeip(initialInstance=null){
 try{
  const rev=revision;
  someipCataloguePromise??=fetch('/api/someip-catalog').then(r=>r.json()).catch(e=>{someipCataloguePromise=null;throw e});
  const [catalog,draft]=await Promise.all([someipCataloguePromise,api('someip-defaults',model)]);
  if(rev!==revision)throw Error('工程已修改，请重新打开配置');
  const ara=!!draft.project.ara_com;
  editServiceBindings(draft);
  const s=draft.deployment.someip,props=catalog.schema.properties;
  const body=el('div'),tabs=settingsSections('someipView','SOME/IP 配置范围',[['outputs','输出与外部接口'],['rpc','Method 与 Field'],['hosts','部署节点'],['instances','实例与服务端口'],['serialization','载荷编码'],['network','服务发现与资源'],['queues','公共队列策略']],initialInstance?'instances':'outputs',draw),area=el('div'),error=el('p',undefined,'error');
  tabs.classList.add('settings-head');error.id='someipError';error.setAttribute('role','alert');
  body.append(el('p','所有字段已填默认值，按需修改。输出可分别选择 UDP 或 TCP；输入继承来源输出。外部应用必须与 ID、版本和消息编码一致。'),tabs,area,error);
  const labels={byte_order:'数值字节序',struct_length_bytes:'结构体长度前缀（字节，0 关闭）',array_length_bytes:'定长数组长度前缀（字节，0 关闭）',sequence_length_bytes:'动态数组长度前缀（字节）',string_length_bytes:'字符串长度前缀（字节）',enum_bytes:'无符号枚举宽度（字节）',getter_id:'Getter ID',setter_id:'Setter ID',method_id:'Method ID',multicast:'SD IPv4 组播地址',port:'SD UDP 端口',initial_delay_min:'首次发送最小延迟（ms）',initial_delay_max:'首次发送最大延迟（ms）',repetitions_base_delay:'重发基础间隔（ms）',repetitions_max:'重发次数',ttl:'服务 / 订阅 TTL（秒）',cyclic_offer_delay:'周期 Offer 间隔（ms）',request_response_delay:'SD 响应延迟（ms）',service_id:'Service ID',major:'Major 版本',minor:'Minor 版本',event_id:'Event ID',eventgroup_id:'Eventgroup ID',transport:'业务传输',cycle_ms:'重复发送周期（ms，0 仅主动发布）',address:'节点 IPv4 地址',routing:'路由宿主（空为生成器优先选择提供者）',host:'部署节点',client_id:'Client ID',external:'外部应用（仅声明契约，不生成可运行实例）',instance_id:'Instance ID',udp_port:'UDP 服务端口',tcp_port:'TCP 服务端口',network:'本机路由命名空间',log_level:'vSomeIP 日志级别',max_payload_bytes:'消息体上限（字节）',endpoint_queue_bytes:'通信发送队列上限（字节）',startup_timeout_ms:'启动超时（ms）',queue_samples:'CM 队列样本上限',queue_bytes:'CM 队列字节上限',overflow:'CM 队列溢出策略'};
  function fields(parent,schema,value,prefix,exclude=[]){
   for(const [key,child] of Object.entries(schema.properties)){
    if(exclude.includes(key))continue;
    let selected=child;
    if(key==='host')selected={enum:Object.keys(s.hosts)};
    if(key==='routing')selected={enum:['',...draft.deployment.instances.filter(i=>s.instances[i.id].host===prefix&&!s.instances[i.id].external).map(i=>i.id)]};
    const row=el('label',labels[key]||key);row.append(qosControl(selected,value[key],v=>value[key]=v,prefix+'.'+key));parent.append(row);
   }
  }
  function section(title){const d=el('details');d.open=true;d.append(el('summary',title));area.append(d);return d}
  function rpcForm(service){
   const spec=s.services[service.id],box=section(service.id),schema=props.services.additionalProperties.properties;
   const types=draft.types.types.filter(t=>t.kind==='struct');
   function nextID(){
    const ids=new Set([...Object.values(spec.methods||{}).map(m=>m.method_id),
     ...Object.values(spec.events).flatMap(e=>[e.getter_id,e.setter_id])]);
    let id=1;while(ids.has(id))id++;return id;
   }
   for(const event of service.events){
    const config=spec.events[event.id],prefix=service.id+'.'+event.name;
    const row=el('div',undefined,'qos-field'),mode=select([['event','Event'],['read','Field · 只读'],['write','Field · 可写']]);
    mode.value=config.setter_id?'write':config.getter_id?'read':'event';
    mode.setAttribute('aria-label',prefix+' 模式');
    mode.onchange=()=>{
     if(mode.value==='event')delete config.getter_id;else config.getter_id??=nextID();
     if(mode.value==='write')config.setter_id??=nextID();else delete config.setter_id;
     draw();
    };
    row.append(el('strong',event.name+' · '+event.type.ref),mode);
    for(const k of ['getter_id','setter_id'])if(k in config){
     const label=el('label',labels[k]);
     label.append(qosControl(schema.events.additionalProperties.properties[k],config[k],v=>config[k]=v,prefix+'.'+k));row.append(label);
    }
    box.append(row);
   }
   for(const [name,m] of Object.entries(spec.methods||{})){
    const row=el('div',undefined,'qos-field'),prefix=service.id+'.'+name;
    row.append(el('strong','Method · '+name));
    fields(row,schema.methods.additionalProperties,m,prefix,['request','response']);
    for(const key of ['request','response']){
     const selector=select(types.map(t=>[t.id+'@'+t.version,t.id+' @'+t.version]));
     selector.setAttribute('aria-label',prefix+'.'+key);selector.value=m[key].ref+'@'+m[key].version;
     selector.onchange=()=>{const [ref,version]=selector.value.split('@');m[key]={ref,version}};
     const label=el('label',key==='request'?'请求类型':'响应类型');label.append(selector);row.append(label);
    }
    const remove=el('button','删除方法');remove.onclick=()=>{delete spec.methods[name];draw()};row.append(remove);box.append(row);
   }
   const input=el('input'),add=el('button','新增方法');
   input.placeholder='方法名';input.setAttribute('aria-label',service.id+' 方法名');
   add.onclick=()=>{
    const name=input.value.trim();
    if(!/^[A-Za-z][A-Za-z0-9_]*$/.test(name)||name.includes('__')||Object.hasOwn(spec.methods||{},name)||service.events.some(e=>e.name===name)){
     error.textContent='请使用唯一的英文方法名，以字母开头，可包含数字和单个下划线';return;
    }
    if(!types.length){error.textContent='请先添加结构体类型';return}
    const type={ref:types[0].id,version:types[0].version};
    spec.methods??={};spec.methods[name]={method_id:nextID(),transport:'tcp',request:type,response:clone(type)};draw();
   };
   box.append(input,add);
  }
  function draw(){
   area.replaceChildren();error.textContent='';
   if(tabs.value==='outputs'){
    area.append(el('p','默认一条输出对应一个事件组。ID 使用十进制输入，生成的互通清单同时提供数值。UDP 最大消息体 1392 字节；大消息请选择 TCP（当前不提供 SOME/IP-TP）。','muted'));
    for(const service of draft.project.service_interfaces){
     const v=s.services[service.id],box=section(service.id);fields(box,props.services.additionalProperties,v,service.id,['events','methods']);
     for(const event of service.events){const row=el('div',undefined,'qos-field');row.append(el('strong',event.name+' → '+event.type.ref));fields(row,props.services.additionalProperties.properties.events.additionalProperties,v.events[String(event.id)],service.id+'.'+event.name,['getter_id','setter_id']);box.append(row)}
    }
   }else if(tabs.value==='rpc'){
    area.append(el('p','同一服务的 Method、Getter、Setter 共用 1–32767 的编号。方法对连接该服务的所有输入端口开放。Field 复用原事件的传输与通知，服务端启动前须设置初值。','muted'));
    for(const service of draft.project.service_interfaces)rpcForm(service);
   }else if(tabs.value==='hosts'){
    area.append(el('p','同一设备的进程选择同一节点；跨设备建立不同节点，并填写各自真实网卡 IPv4。空路由宿主由生成器优先选择本机提供者；运行时请先启动所选宿主。配置快照中可查看实际选择。','muted'));
    for(const [id,h]of Object.entries(s.hosts)){
     const box=section(id);fields(box,props.hosts.additionalProperties,h,id);
     const remove=el('button','删除节点');remove.disabled=Object.values(s.instances).some(i=>i.host===id);remove.onclick=()=>{delete s.hosts[id];draw()};box.append(remove);
    }
    const id=el('input'),add=el('button','新增部署节点');id.placeholder='唯一节点 ID';id.setAttribute('aria-label','新节点 ID');add.onclick=()=>{if(!/^[A-Za-z][A-Za-z0-9_]{0,23}$/.test(id.value)||s.hosts[id.value]){error.textContent='节点 ID 需唯一，使用字母开头的字母、数字和下划线（最多 24 字符）';return}s.hosts[id.value]=clone(catalog.defaults.hosts.local);draw()};area.append(id,add);
   }else if(tabs.value==='instances'){
    for(const i of draft.deployment.instances){
     const v=s.instances[i.id],box=section(i.id+' · '+i.app);if(initialInstance)box.open=i.id===initialInstance;
     fields(box,props.instances.additionalProperties,v,i.id,['ports']);
     for(const [port,value]of Object.entries(v.ports)){const row=el('div',undefined,'qos-field');row.append(el('strong','服务输出组：'+port));fields(row,props.instances.additionalProperties.properties.ports.additionalProperties,value,i.id+'.'+port);box.append(row)}
     const assigned=select(Object.keys(draft.deployment.policies).map(p=>[p,p]));assigned.value=i.policy;assigned.setAttribute('aria-label',i.id+' 默认队列策略');assigned.onchange=()=>i.policy=assigned.value;box.append(el('label','默认队列策略'),assigned);
     const app=draft.project.apps.find(a=>a.id===i.app);
     for(const direction of ['provides','requires'])for(const port of app[direction]){
      const service=draft.project.service_interfaces.find(s=>s.id===port.interface.ref);
      for(const event of service.events.filter(e=>direction==='provides'||port.events.includes(e.id))){const key=port.id+'.'+event.name,picker=select([['','继承实例默认'],...Object.keys(draft.deployment.policies).map(p=>[p,p])]);picker.value=i.event_policies?.[key]||'';picker.setAttribute('aria-label',i.id+'.'+key+' 队列策略');picker.onchange=()=>{i.event_policies??={};if(picker.value)i.event_policies[key]=picker.value;else delete i.event_policies[key]};box.append(el('label',(direction==='provides'?'输出 ':'输入 ')+key),picker)}
     }
    }
   }else if(tabs.value==='serialization'){
    area.append(el('p','同一工程的所有服务使用同一编码。长度字段始终为大端，计量单位为字节。修改后请同步更新通信双方。'));
    fields(section('SOME/IP 序列化'),props.serialization,s.serialization,'serialization');
   }else if(tabs.value==='network'){
    fields(area,catalog.schema,s,'someip',['services','instances','hosts','sd','serialization']);const box=section('服务发现（SD）');fields(box,props.sd,s.sd,'sd');
   }else{
    const schema={properties:{queue_samples:{type:'integer',minimum:1,maximum:65536},queue_bytes:{type:'integer',minimum:1,maximum:1073741824},overflow:{enum:['discard_oldest','reject']}}};
    for(const [id,p]of Object.entries(draft.deployment.policies)){for(const [k,v]of Object.entries({queue_samples:16,queue_bytes:4194304,overflow:'discard_oldest'}))p[k]??=v;fields(section(id),schema,p,id)}
    const id=el('input'),add=el('button','新增默认队列策略');id.setAttribute('aria-label','新队列策略 ID');add.onclick=()=>{if(!/^[A-Za-z][A-Za-z0-9_]*$/.test(id.value)||draft.deployment.policies[id.value]){error.textContent='请输入唯一策略 ID';return}draft.deployment.policies[id.value]={};draw()};area.append(id,add);
   }
  }
  draw();
  modal('SOME/IP 通信配置',body,async()=>{
   if(rev!==revision)throw Error('工程已修改，请重新打开配置');
   const next=clone(draft);
   if(ara)separateServices(next);
   try{await api('validate',next)}catch(e){error.textContent=e.message;throw e}
   if(rev!==revision)throw Error('工程已修改，请重新打开配置');
   if(JSON.stringify(next)!==JSON.stringify(model))change(()=>model=next);
   report('SOME/IP 配置已应用；保存工程后重新生成 AmwKit');
  });
 }catch(e){report(e.message,true)}
}
