// Structured controls are driven by the server's versioned QoS catalogue.
let qosCataloguePromise;
const qosScopeNames={participant:'通信实例 · Participant',publisher:'发布组 · Publisher',subscriber:'订阅组 · Subscriber',topic:'Topic 默认策略',writer:'输出 · DataWriter',reader:'输入 · DataReader'};
const qosEnumLabels={best_effort:'尽力传输',reliable:'可靠传输',volatile:'不保留给晚加入者',transient_local:'保留本地历史',keep_last:'保留最近样本',keep_all:'保留全部（受资源限制）',shared:'共享所有权',exclusive:'独占所有权',automatic:'自动',synchronous:'同步',asynchronous:'异步',off:'关闭',auto:'自动选择',on:'启用',discard_oldest:'丢弃最旧样本',reject:'拒绝新样本'};
const qosEqual=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
function qosInitial(schema){
 if('default' in schema)return clone(schema.default);
 if('const' in schema)return schema.const;
 if(schema.enum)return schema.enum[0];
 if(schema.oneOf)return qosInitial(schema.oneOf[0]);
 if(schema.type==='object')return Object.fromEntries(Object.entries(schema.properties).map(([k,v])=>[k,qosInitial(v)]));
 if(schema.type==='array')return [];
 if(schema.type==='boolean')return false;
 if(schema.type==='integer')return Math.max(0,schema.minimum||0);
 return '';
}
function qosControl(schema,value,onChange,label){
 const node=el('div',undefined,'qos-control');
 if(schema.oneOf){
  const regular=schema.oneOf.find(s=>!('const' in s)),special=schema.oneOf.find(s=>'const' in s);
  const choice=select([['value','指定值'],['special',special.const==='infinite'?'无限时间':'无限容量']]);choice.setAttribute('aria-label',label+' 模式');
  let current=value,remembered=value===special.const?qosInitial(regular):clone(value);
  const detail=el('div');
  function draw(){detail.replaceChildren();choice.value=current===special.const?'special':'value';if(choice.value==='value')detail.append(qosControl(regular,current,v=>{current=v;remembered=clone(v);onChange(v)},label));}
  choice.onchange=()=>{current=choice.value==='special'?special.const:clone(remembered);onChange(current);draw()};
  node.append(choice,detail);draw();return node;
 }
 if(schema.type==='object'){
  const current=clone(value);
  for(const [key,child]of Object.entries(schema.properties)){
   const row=el('label',({seconds:'秒',nanoseconds:'纳秒',initial:'初始容量',maximum:'最大容量',increment:'增长步长',address:'IPv4 地址',port:'端口',name:'名称',value:'值',propagate:'传播给对端',scheduler:'调度策略',period_ms:'周期（毫秒）',max_bytes_per_period:'每周期最大字节数（0 为无限）',sender_thread:'发送线程',scheduling_policy:'调度策略（-1 为系统默认）',priority:'优先级（-2147483648 为系统默认）',affinity:'CPU 亲和掩码（十进制，0 为默认）',stack_size:'栈大小（字节，-1 为系统默认）'})[key]||key);
   row.append(qosControl(child,current[key],v=>{current[key]=v;onChange(clone(current))},label+'.'+key));node.append(row);
  }return node;
 }
 if(schema.type==='array'){
  const items=clone(value),rows=el('div'),add=el('button','增加一项');add.type='button';add.setAttribute('aria-label',label+' 增加一项');
  function draw(){rows.replaceChildren();items.forEach((item,index)=>{
   const row=el('div',undefined,'qos-array-row'),remove=el('button','移除');remove.type='button';remove.setAttribute('aria-label',label+' 移除第 '+(index+1)+' 项');
   row.append(qosControl(schema.items,item,v=>{items[index]=v;onChange(clone(items))},label+'['+index+']'),remove);
   remove.onclick=()=>{items.splice(index,1);onChange(clone(items));draw()};rows.append(row);
  });add.disabled=items.length>=(schema.maxItems||256)}
  add.onclick=()=>{let item=qosInitial(schema.items);if(item&&typeof item==='object'&&'period_ms'in item){item.period_ms=100;item.name='controller'+(items.length+1);item.sender_thread={scheduling_policy:-1,priority:-2147483648,affinity:'0',stack_size:-1}}items.push(item);onChange(clone(items));draw()};
  node.append(rows,add);draw();return node;
 }
 let control;
 if(schema.enum||'const'in schema){const choices=schema.enum||[schema.const];control=select(choices.map(v=>[String(v),qosEnumLabels[v]?qosEnumLabels[v]+' · '+v:String(v)]));control.value=String(value);control.disabled='const'in schema;control.onchange=()=>onChange(choices.find(v=>String(v)===control.value));}
 else if(schema.type==='boolean'){control=el('input');control.type='checkbox';control.checked=value;control.onchange=()=>onChange(control.checked);}
 else{control=el('input');control.type=schema.type==='integer'?'number':'text';control.value=value;if(schema.minimum!==undefined)control.min=schema.minimum;if(schema.maximum!==undefined)control.max=schema.maximum;if(schema.maxLength)control.maxLength=schema.maxLength;if(control.type==='number')control.step='1';control.oninput=()=>onChange(control.type==='number'?(control.value===''?null:Number(control.value)):control.value);}
 control.setAttribute('aria-label',label);node.append(control);return node;
}
function qosEffective(catalog,scope,policy,overrides,deployment=model.deployment){
 const values=Object.fromEntries(catalog.fields.filter(f=>f.scopes.includes(scope)).map(f=>[f.key,clone(f.default)]));
 if(policy){
  const p={...catalog.legacy_defaults,...policy};
  for(const [key,rule] of Object.entries(catalog.legacy_projection))if(key in values){
   const value=rule.source?p[rule.source]:rule.value;
   values[key]=rule.transform==='milliseconds'?{seconds:Math.floor(value/1000),nanoseconds:(value%1000)*1000000}:clone(value);
  }
  for(const [k,v]of Object.entries(policy.dds?.topic||{}))if(k in values)values[k]=clone(v);
  Object.assign(values,policy.dds?.[scope]||{});
 }
 if(deployment.binding==='fastdds'&&(deployment.fastdds?.payload_mode??catalog.fastdds_defaults.payload_mode)==='binary'&&['writer','reader'].includes(scope)){
  for(const [key,value]of Object.entries(catalog.binary_defaults))if(key in values&&!Object.hasOwn(policy?.dds?.[scope]||{},key))values[key]=clone(value);
 }
 return Object.assign(values,overrides||{});
}
function instanceEndpoints(instance){
 const app=model.project.apps.find(a=>a.id===instance.app),endpoints=[];
 for(const direction of ['provides','requires']){
  for(const port of app?.[direction]||[]){
   for(const event of notifications(service(port.interface))){
    if(direction==='provides'||port.events.includes(event.id))endpoints.push({key:port.id+'.'+event.name,direction});
   }
  }
 }
 return endpoints;
}
// Only the directions assigned to this template determine its queue requirements.
function binaryPolicyRules(catalog,draft){
 const scopes=new Map(),fixes=[],reliable=new Set();
 for(const instance of draft.instances){
  for(const {key,direction} of instanceEndpoints(instance)){
   const id=instance.event_policies?.[key]||instance.policy;
   if(!scopes.has(id))scopes.set(id,new Set());
   scopes.get(id).add(direction==='provides'?'writer':'reader');
  }
 }
 for(const [id,policy] of Object.entries(draft.policies)){
  const directions=scopes.get(id)||['writer','reader'];
  for(const sc of ['topic',...directions]){
   const overrides=policy.dds?.[sc];
   for(const [key,value] of Object.entries(catalog.binary_fixed)){
    if(Object.hasOwn(overrides||{},key)&&!qosEqual(overrides[key],value)){
     fixes.push({label:id+' · '+qosScopeNames[sc]+' · '+key+' → '+value,apply:()=>delete overrides[key]});
    }
   }
   if(sc!=='topic'&&qosEffective(catalog,sc,policy,undefined,draft)['reliability.kind']==='reliable')reliable.add(id);
  }
  const required=catalog.binary_reliable_overflow;
  if(reliable.has(id)&&(policy.overflow??catalog.legacy_defaults.overflow)!==required){
   fixes.push({label:id+' · 可靠端点的队列溢出策略 → '+required,apply:()=>policy.overflow=required});
  }
 }
 return {fixes,reliable};
}
async function openQos(initialInstance=null,initialView='policies',initialEndpoint=''){
 try{
  qosCataloguePromise??=fetch('/api/qos-catalog').then(r=>{if(!r.ok)throw Error('无法加载 QoS 参数说明');return r.json()}).catch(e=>{qosCataloguePromise=null;throw e});
  const startedRevision=revision;
  const catalog=await qosCataloguePromise;
  if(startedRevision!==revision)return;
  const draft=clone(model.deployment);
  const body=el('div'),toolbar=el('div',undefined,'row'),area=el('div'),error=el('p',undefined,'error');error.id='qosError';error.setAttribute('role','alert');
  const view=settingsSections('qosView','QoS 配置范围',[
   ['global','载荷模式'],['network','网络与发现'],['defaults','工程默认 QoS'],
   ['policies','消息策略模板'],['instances','实例与消息策略分配']
  ],initialInstance?'instances':initialView,draw);
  const name=select(Object.keys(draft.policies).map(x=>[x,x]));name.id='qosPolicy';name.setAttribute('aria-label','策略模板');
  const scope=select(Object.entries(qosScopeNames));scope.id='qosScope';scope.setAttribute('aria-label','DDS 实体');scope.value='writer';
  const search=el('input');search.placeholder='搜索参数名称 / DDS 名称';search.setAttribute('aria-label','搜索 QoS 参数');
  let selectedInstance=initialInstance||draft.instances[0]?.id,selectedEndpoint=initialEndpoint,filter='';
  const mode=el('strong',undefined,'mode-note'),conflict=el('div',undefined,'mode-conflict');
  conflict.setAttribute('role','status');
  const level=select([['common','常用参数'],['all','全部参数'],['changed','仅看自定义']]);
  level.id='qosLevel';
  level.setAttribute('aria-label','QoS 显示范围');
  level.onchange=()=>{filter=search.value='';applyFilter()};
  const common=new Set(['reliability.kind','durability.kind','history.kind','history.depth',
   'partition.names','entity_factory.autoenable_created_entities','discovery.lease_duration','discovery.announcement_period']);
  const matches=el('small');
  matches.setAttribute('role','status');
  search.type='search';
  const filters=el('div',undefined,'row filters');
  filters.append(scope,level,search,matches);
  toolbar.classList.add('settings-head');
  toolbar.append(view,mode);body.append(toolbar,area,error,conflict);
  function updateRules(){
   mode.textContent=modeLabel(draft);
   const binary=usesBinary(draft);
   const {fixes,reliable}=binary?binaryPolicyRules(catalog,draft):{fixes:[],reliable:new Set()};
   const overflow=area.querySelector('[aria-label="overflow"]');
   if(overflow){
    const required=reliable.has(name.value);
    for(const option of overflow.options)option.disabled=required&&option.value!==catalog.binary_reliable_overflow;
    area.querySelector('#resetOverflow').disabled=required;
    area.querySelector('#overflowHint').hidden=!required;
   }
   conflict.replaceChildren();conflict.hidden=!fixes.length;
   $('apply').disabled=!!fixes.length;
   if(!fixes.length)return;
   const list=el('ul'),repair=el('button','按 binary 要求修正');
   for(const fix of fixes)list.append(el('li',fix.label));
   repair.onclick=()=>{for(const fix of fixes)fix.apply();draw()};
   conflict.append(el('strong','以下策略与 binary 冲突，请调整或修正后再应用'),list,repair);
  }
  function scopedEditor(parent,sc,store,inherited){
   const fields=catalog.fields.filter(f=>f.scopes.includes(sc)),groups=new Map();
   const controls=[];
   function live(){return {...inherited,...store}}
   function refresh(){
    const values=live();
    for(const {f,inputs,badge,row}of controls){
     row.dataset.custom=String(Object.hasOwn(store,f.key));
     const fixed=usesBinary(draft)&&Object.hasOwn(catalog.binary_fixed,f.key);
     const sharing=f.key.startsWith('data_sharing.')||f.key==='thread.data_sharing_listener';
     const inactive=(usesBinary(draft)&&sharing)||(f.active_when&&Object.entries(f.active_when).some(([k,v])=>values[k]!==v));
     inputs.disabled=fixed||!!inactive;
     const reason=fixed?'binary 仅支持 '+catalog.binary_fixed[f.key]:inactive?'当前模式不使用此项':'';
     badge.textContent=(f.key in store?'已自定义':'继承默认值')+(reason?' · '+reason:'');
    }
   }
   for(const f of fields){
    const category={standard:'DDS 标准 QoS',extension:'Fast DDS 扩展',xtypes:'DDS 类型扩展'}[f.category];
    if(!groups.has(category)){const d=el('details'),sum=el('summary',category);d.open=true;d.append(sum);parent.append(d);groups.set(category,d);d.className='field-group'}
    const row=el('div',undefined,'qos-field');row.dataset.qosKey=f.key;row.dataset.qosScope=sc;row.dataset.search=(f.label+' '+f.key+' '+category).toLowerCase();
    const title=el('div',undefined,'row'),badge=el('small'),reset=el('button','恢复继承');reset.type='button';reset.setAttribute('aria-label',f.key+' 恢复继承');
    const inputs=el('fieldset');inputs.className='qos-inputs';
    function drawControl(){inputs.replaceChildren(qosControl(f.schema,live()[f.key],v=>{store[f.key]=v;refresh();applyFilter();if(f.key==='reliability.kind')updateRules()},f.key));}
    reset.onclick=()=>{delete store[f.key];drawControl();refresh();applyFilter();updateRules()};
    title.append(el('strong',f.label),badge,reset);row.append(title,el('small',f.key),inputs);
    if(f.help)row.append(el('p',f.help,'muted'));
    const base=el('small','继承值：'+JSON.stringify(inherited[f.key]),'inherited');row.append(base);groups.get(category).append(row);controls.push({f,inputs,badge,row});drawControl();
   }
   const unsupported=el('details',undefined,'field-group unsupported');unsupported.append(el('summary','不支持的策略 / 选项（查看原因）'));
   for(const item of catalog.unavailable.filter(x=>x.scopes.includes(sc))){const row=el('div',undefined,'qos-field qos-unavailable');row.dataset.search=(item.key+' '+item.reason).toLowerCase();row.append(el('strong',item.key),el('p',item.reason));unsupported.append(row)}
   parent.append(unsupported);refresh();applyFilter();
  }
  function applyFilter(){
   let visible=0,total=0;
   for(const group of area.querySelectorAll('.field-group')){
    let shown=0;
    for(const row of group.querySelectorAll('[data-search]')){
     const key=row.dataset.qosKey;
     const include=level.value==='all'||(level.value==='changed'?row.dataset.custom==='true':common.has(key)||filter);
     row.hidden=!include||!row.dataset.search.includes(filter);
     if(key)total++;
     if(!row.hidden){shown++;if(key)visible++}
    }
    group.hidden=!shown;
    if(filter&&shown)group.open=true;
   }
   matches.textContent=visible+' / '+total+' 项';
  }
  search.oninput=()=>{filter=search.value.trim().toLowerCase();applyFilter()};
  function drawPolicy(){
   const policy=draft.policies[name.value];if(!policy)return;
   const actions=el('div',undefined,'row'),id=el('input'),add=el('button','新建默认策略'),copy=el('button','复制当前策略'),remove=el('button','删除策略'),reset=el('button','整份策略恢复默认');
   id.placeholder='新策略 ID';id.setAttribute('aria-label','新策略 ID');
   function insert(value){if(!/^[A-Za-z][A-Za-z0-9_]*$/.test(id.value)||draft.policies[id.value]){error.textContent='策略 ID 需唯一，使用字母开头的字母、数字或下划线';return}draft.policies[id.value]=value;name.append(new Option(id.value,id.value));name.value=id.value;draw()}
   add.onclick=()=>insert({});copy.onclick=()=>insert(clone(policy));
   remove.onclick=()=>{if(Object.keys(draft.policies).length===1||draft.instances.some(i=>i.policy===name.value||Object.values(i.event_policies||{}).includes(name.value))){error.textContent='仍在使用的策略或最后一份策略不能删除';return}delete draft.policies[name.value];name.selectedOptions[0].remove();draw()};
   reset.onclick=()=>{draft.policies[name.value]={};draw()};actions.append(id,add,copy,remove,reset);
   const queue=el('details');queue.append(el('summary','中间件队列（与 DDS 历史缓存独立）'));
   for(const [key,label,schema]of [['queue_samples','队列样本上限',{type:'integer',minimum:1,maximum:65536}],['queue_bytes','队列字节上限',{type:'integer',minimum:1,maximum:1073741824}],['overflow','队列溢出策略',{enum:['discard_oldest','reject']}]]){
    const row=el('label',label),reset=el('button','恢复默认');reset.onclick=()=>{delete policy[key];draw()};
    row.append(qosControl(schema,policy[key]??catalog.legacy_defaults[key],v=>{policy[key]=v;if(key==='overflow')updateRules()},key),reset);queue.append(row);
    if(key==='overflow'){
     reset.id='resetOverflow';
     const hint=el('small','binary 可靠端点必须拒绝新样本（reject），避免丢弃已入队的消息。');
     hint.id='overflowHint';queue.append(hint);
    }
   }
   // Old policy fields remain readable, but new changes use explicit entity scopes.
   scope.replaceChildren(...['topic','writer','reader'].map(s=>new Option(qosScopeNames[s],s)));scope.value=scope.dataset.lastEndpoint||'writer';scope.onchange=()=>{scope.dataset.lastEndpoint=scope.value;draw()};
   const policyRow=el('div',undefined,'row');
   const manage=el('details',undefined,'policy-actions');
   manage.append(el('summary','管理策略'),actions);
   policyRow.append(el('label','策略模板'),name,manage);
   area.append(policyRow,queue,filters);
   policy.dds??={};policy.dds[scope.value]??={};
   const without=clone(policy);delete without.dds[scope.value];
   scopedEditor(area,scope.value,policy.dds[scope.value],qosEffective(catalog,scope.value,without,undefined,draft));
  }
  function groupEditor(parent,store,inheritedStore){
   scope.replaceChildren(...['participant','publisher','subscriber'].map(s=>new Option(qosScopeNames[s],s)));scope.value=scope.dataset.lastGroup||'participant';scope.onchange=()=>{scope.dataset.lastGroup=scope.value;draw()};parent.append(filters);
   const sc=scope.value;store[sc]??={};scopedEditor(parent,sc,store[sc],qosEffective(catalog,sc,null,inheritedStore?.[sc],draft));
  }
  function drawGlobal(){
   const payload=el('details');payload.open=true;payload.append(el('summary','Fast DDS 载荷与单条消息上限'));
   const defaults=catalog.fastdds_defaults,fields=catalog.fastdds_schema.properties;
   const selector=el('label','载荷模式');
   selector.append(qosControl(fields.payload_mode,draft.fastdds?.payload_mode??defaults.payload_mode,v=>{
    const limit=payload.querySelector('input');
    if(limit&&!limit.reportValidity()){
     selector.querySelector('select').value='binary';
     return;
    }
    draft.fastdds={...draft.fastdds,payload_mode:v};draw();
   },'fastdds.payload_mode'));
   payload.append(selector,el('p','切换字节和业务类型接口后，请重新生成、适配并编译所有应用。','muted'));
   if(usesBinary(draft)){
    const codec=el('label','二进制编码');
    const encoding=select([['amw1','AMW Binary V1'],['pcb1','PCB1 兼容'],['raw','Raw · 原始字节']]);
    encoding.setAttribute('aria-label','fastdds.codec');
    encoding.value=draft.fastdds?.codec??'raw';
    encoding.onchange=()=>{draft.fastdds={...draft.fastdds,codec:encoding.value};draw()};
    codec.append(encoding);
    payload.append(codec,el('p',encoding.value==='raw'?'应用自行编解码，监控显示原始字节。':'生成结构体和字节两套接口。结构体方式包含 8 字节协议头，通信双方需要使用相同的编码与类型签名。','muted'));
    const limit=el('label','单条消息上限（字节）');
    limit.append(qosControl(fields.max_payload_bytes,draft.fastdds?.max_payload_bytes??defaults.max_payload_bytes,v=>{
     draft.fastdds={...draft.fastdds,max_payload_bytes:v};mode.textContent=modeLabel(draft);
    },'fastdds.max_payload_bytes'));
    limit.querySelector('input').required=true;
    payload.append(limit,el('p','仅支持 XCDR1，可启用普通 SHM。Data-sharing 和强制类型验证关闭，可靠端点要求队列选择 reject。','muted'));
   }else payload.append(el('p','按类型库生成业务 DTO 和编码。单条消息字节上限仅在 binary 下生效。','muted'));
   area.append(payload);
  }
  function drawNetwork(){
   const network=el('details');network.append(el('summary','网络与发现地址'));network.open=true;
   const schema=catalog.transport_schema;
   network.append(el('p','domain：DDS 域；shared_memory：启用普通共享内存传输；interface_address：本机 IPv4，空值不限制网卡；peers：初始发现对端 IPv4。','muted'),qosControl(schema,draft.transport,v=>draft.transport=v,'transport'));area.append(network);
  }
  function drawDefaults(){
   draft.qos??={};groupEditor(area,draft.qos,{});
  }
  function drawInstances(){
   if(!draft.instances.length){area.append(el('p','先添加 App，工具会建立默认实例。'));return}
   const picker=select(draft.instances.map(i=>[i.id,i.id+' · '+i.app]));picker.id='qosInstance';picker.setAttribute('aria-label','部署实例');picker.value=selectedInstance;
   if(!picker.value)picker.selectedIndex=0;selectedInstance=picker.value;picker.onchange=()=>{selectedInstance=picker.value;selectedEndpoint='';draw()};
   const instance=draft.instances.find(i=>i.id===selectedInstance);
   const assigned=select(Object.keys(draft.policies).map(p=>[p,p]));assigned.setAttribute('aria-label','实例默认策略');assigned.value=instance.policy;assigned.onchange=()=>{instance.policy=assigned.value;draw()};
   area.append(el('label','部署实例'),picker,el('label','实例默认消息策略'),assigned);
   const endpoints=instanceEndpoints(instance);
   const endpointPicker=select([['','实例分组 QoS'],...endpoints.map(e=>[e.key,(e.direction==='provides'?'输出 ':'输入 ')+e.key])]);endpointPicker.id='qosEndpoint';endpointPicker.setAttribute('aria-label','实例消息端点');endpointPicker.value=selectedEndpoint;endpointPicker.onchange=()=>{selectedEndpoint=endpointPicker.value;draw()};area.append(el('label','端点策略覆盖 / 实例 QoS'),endpointPicker);
   if(selectedEndpoint&&!endpointPicker.value)selectedEndpoint='';
   if(selectedEndpoint){
    const override=select([['','继承实例默认策略：'+instance.policy],...Object.keys(draft.policies).map(p=>[p,p])]);override.setAttribute('aria-label','端点策略覆盖');override.value=instance.event_policies?.[selectedEndpoint]||'';
    override.onchange=()=>{instance.event_policies??={};if(override.value)instance.event_policies[selectedEndpoint]=override.value;else delete instance.event_policies[selectedEndpoint];draw()};area.append(override);
    const p=instance.event_policies?.[selectedEndpoint]||instance.policy,edit=el('button','编辑所用策略：'+p);edit.onclick=()=>{name.value=p;view.activate('policies');scope.dataset.lastEndpoint=endpoints.find(e=>e.key===selectedEndpoint)?.direction==='provides'?'writer':'reader';draw()};area.append(edit,el('p','策略模板可被多个实例复用。仅修改此端点时，先复制策略，再在这里选择。','muted'));
    const sc=endpoints.find(e=>e.key===selectedEndpoint)?.direction==='provides'?'writer':'reader';const values=qosEffective(catalog,sc,draft.policies[p],undefined,draft);
    area.append(el('h3','生效参数 · '+qosScopeNames[sc]));
    for(const key of Object.keys(values).filter(key=>common.has(key))){
     const row=el('div',undefined,'effective');
     row.append(el('span',key),el('code',JSON.stringify(values[key])));
     area.append(row);
    }
    const full=el('details');
    full.append(el('summary','全部生效参数'),el('pre',JSON.stringify(values,null,2)));
    area.append(full);
    return;
   }
   instance.qos??={};groupEditor(area,instance.qos,draft.qos||{});
  }
  function draw(){
   area.replaceChildren();error.textContent='';
   const pages={policies:drawPolicy,global:drawGlobal,network:drawNetwork,defaults:drawDefaults,instances:drawInstances};
   pages[view.value]();
   updateRules();
  }
  name.onchange=draw;draw();
  modal('QoS、默认策略与网络配置',body,async()=>{
   error.textContent='';
   try{await api('qos',draft)}catch(e){error.textContent=e.message;const first=[...area.querySelectorAll('[data-qos-key]')].find(x=>e.message.includes(x.dataset.qosKey));if(first){
    level.value='all';search.value=filter='';applyFilter();
    first.closest('details').open=true;
    first.scrollIntoView({block:'center'});
   }throw e}
   if(revision!==startedRevision)throw Error('工程已修改，请重新打开配置窗口，避免覆盖新的编辑');
   // Remove empty scope objects created for viewing; viewing alone does not dirty a project.
   function prune(store){if(!store)return;for(const key of Object.keys(store))if(Object.keys(store[key]).length===0)delete store[key]}
   for(const p of Object.values(draft.policies)){prune(p.dds);if(p.dds&&Object.keys(p.dds).length===0)delete p.dds}
   prune(draft.qos);if(draft.qos&&Object.keys(draft.qos).length===0)delete draft.qos;
   for(const i of draft.instances){prune(i.qos);if(i.qos&&Object.keys(i.qos).length===0)delete i.qos;if(i.event_policies&&Object.keys(i.event_policies).length===0)delete i.event_policies}
   if(!qosEqual(draft,model.deployment))change(()=>model.deployment=draft);
   report('QoS 配置已应用；生成前请校验完整工程');
  },()=>conflict.hidden);
 }catch(e){report(e.message,true)}
}
