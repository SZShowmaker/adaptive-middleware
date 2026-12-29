// Workspace state is presentation-only: filtering, inspecting and switching
// views never mutate the model or its undo/save history.
let inspectedType=null;
const typeKey=t=>t.id+'@'+t.version;
function typeReferences(t){
 const refs=[];
 for(const f of t.fields||[]){let d=f.type;while(d&&typeof d==='object'&&['array','sequence'].includes(d.kind))d=d.element;if(d&&d.ref)refs.push(d.ref+'@'+d.version);}
 return [...new Set(refs)];
}
function outputTypeUses(){
 const uses=[];
 for(const app of model.project.apps)for(const port of app.provides)for(const event of notifications(service(port.interface)))uses.push({app:app.id,key:event.type.ref+'@'+event.type.version,label:app.id+'.'+port.id+'.'+event.name});
 return uses;
}
function renderTypeLibrary(){
 const list=$('types'),scroll=list.scrollTop,library=model.types.types,inspector=createTypeInspector(library),used=new Set(outputTypeUses().map(x=>x.key));
 const query=$('search').value.trim().toLowerCase(),words=query.split(/\s+/).filter(Boolean),filter=$('typeFilter').value;
 list.replaceChildren();let total=0;
 for(const [label,predicate] of [['用于消息输出',t=>used.has(typeKey(t))],['其他结构体',t=>t.kind==='struct'&&!used.has(typeKey(t))],['枚举',t=>t.kind==='enum'&&!used.has(typeKey(t))]]){
  const entries=[];
  for(const t of library){
   if(!predicate(t)||(filter==='used'&&!used.has(typeKey(t)))||(['struct','enum'].includes(filter)&&t.kind!==filter))continue;
   const paths=inspector.paths(t),text=[t.id,t.version,t.description,...paths,...(t.fields||[]).flatMap(f=>[f.description||'',f.unit||'']),...(t.enumerators||[])].join(' ').toLowerCase();
   if(!words.every(w=>text.includes(w)))continue;
   entries.push({type:t,paths});
  }
  if(!entries.length)continue;
  list.append(el('h3',label+' · '+entries.length,'library-group'));
  for(const {type:t,paths} of entries){
   const button=el('button',undefined,'library-type');button.dataset.type=typeKey(t);button.title=t.id+' @'+t.version;button.setAttribute('aria-label','查看类型 '+t.id+' @'+t.version);button.setAttribute('aria-pressed',String(inspectedType===typeKey(t)));
   button.append(el('strong',t.id),el('small',(t.kind==='enum'?'枚举 · '+t.enumerators.length+' 项':'结构体 · '+t.fields.length+' 个字段')+' · v'+t.version));
   if(query){const path=paths.find(p=>words.some(w=>p.toLowerCase().includes(w))),reason=path?'字段：'+path:'匹配名称、说明、单位或枚举项';const match=el('small',reason,'type-match');match.title=reason;button.append(match);}
   button.onclick=()=>openTypeDetail(typeKey(t));list.append(button);total++;
  }
 }
 $('typeCount').textContent=total+' / '+library.length;
 if(!total)list.append(el('p',library.length?'没有匹配类型。请调整搜索词或筛选条件。':'还没有消息类型。新建或导入类型 JSON 开始配置。','empty-state'));
 list.scrollTop=scroll;
}
function openTypeDetail(key){
 const library=model.types.types,t=library.find(t=>typeKey(t)===key);if(!t)return;
 inspectedType=key;renderTypeLibrary();const body=$('typeDetailBody'),inspector=createTypeInspector(library),map=new Map(library.map(t=>[typeKey(t),t]));
 $('typeDetailTitle').textContent=t.id+' @'+t.version;body.replaceChildren();
 const actions=el('div',undefined,'row'),edit=el('button','编辑结构'),remove=el('button','删除类型');
 edit.onclick=()=>{$('typeDetailDialog').close();editType(clone(t));};remove.onclick=()=>{$('typeDetailDialog').close();removeType(t);};actions.append(edit,remove);body.append(actions);
 if(t.description){const description=el('details');description.append(el('summary','类型说明'),el('p',t.description,'type-description'));body.append(description);}
 const shape=el('div',undefined,'type-shape');shape.append(el('h3',t.kind==='enum'?'枚举成员':'字段结构'));inspector.fields(t,shape,new Set());body.append(shape);
 function relation(title,keys){
  const section=el('section');section.append(el('h3',title));
  if(!keys.length)section.append(el('p','无','muted'));
  for(const ref of keys){const button=el('button',ref.replace('@',' @'),'reference-link');button.disabled=!map.has(ref);button.onclick=()=>openTypeDetail(ref);section.append(button);}
  body.append(section);
 }
 relation('直接依赖的类型',typeReferences(t));
 relation('直接引用它的类型',library.filter(x=>typeReferences(x).includes(key)).map(typeKey));
 function contains(root,target,seen=new Set()){
  if(root===target)return true;if(seen.has(root)||!map.has(root))return false;seen.add(root);
  return typeReferences(map.get(root)).some(ref=>contains(ref,target,seen));
 }
 const uses=outputTypeUses().filter(use=>contains(use.key,key)),section=el('section');section.id='typeOutputUses';section.append(el('h3','相关 App 输出'));
 if(!uses.length)section.append(el('p','尚未用于 App 输出','muted'));
 for(const use of uses){
  const label=use.label+(use.key===key?' · 直接输出':' · 嵌套于 '+use.key.replace('@',' @'));
  section.append(action(label,()=>selectApp(use.app,'provides'),'reference-link'));
 }
 body.append(section);
 const json=el('details');json.append(el('summary','查看类型 JSON'),el('pre',JSON.stringify(t,null,2)));body.append(json);
 if(!$('typeDetailDialog').open)$('typeDetailDialog').show();
 $('typeDetailDialog').scrollTop=0;
}
$('closeTypeDetail').onclick=()=>$('typeDetailDialog').close();
$('typeDetailDialog').addEventListener('close',()=>{const button=[...$('types').querySelectorAll('button')].find(b=>b.dataset.type===inspectedType);(button||$('search')).focus({preventScroll:true});});
$('typeFilter').onchange=()=>{$('types').scrollTop=0;renderTypeLibrary();};
const narrowScreen=matchMedia('(max-width:800px)');
const views=['apps','flow','types','instances'];
let activeView='flow', activeApp=null, direction='provides';

function collapseNav(collapsed){
 document.querySelector('.workbench').classList.toggle('collapsed',collapsed);
 $('toggleNav').setAttribute('aria-expanded',String(!collapsed));
}
$('toggleNav').onclick=()=>collapseNav($('toggleNav').getAttribute('aria-expanded')==='true');
narrowScreen.onchange=()=>collapseNav(narrowScreen.matches);
collapseNav(narrowScreen.matches);
function resizeNav(value){
 const width=Math.max(200,Math.min(420,value));
 document.documentElement.style.setProperty('--nav',width+'px');
 $('splitter').setAttribute('aria-valuenow',width);
}
$('splitter').onpointerdown=e=>$('splitter').setPointerCapture(e.pointerId);
$('splitter').onpointermove=e=>{if($('splitter').hasPointerCapture(e.pointerId))resizeNav(e.clientX)};
$('splitter').onkeydown=e=>{
 if(!['ArrowLeft','ArrowRight'].includes(e.key))return;
 e.preventDefault();
 resizeNav($('sidebar').offsetWidth+(e.key==='ArrowLeft'?-16:16));
};
function setWorkspaceView(view){
 activeView=view;
 for(const name of views){
  $(name+'View').hidden=name!==view;
  $(name+'Tab').setAttribute('aria-current',String(name===view&&!(name==='apps'&&activeApp)));
 }
 for(const button of $('appList').children)button.setAttribute('aria-current',String(view==='apps'&&button.dataset.app===activeApp));
 if(narrowScreen.matches)collapseNav(true);
 if(view==='flow')requestAnimationFrame(fitFlow);
}
for(const view of views)$(view+'Tab').onclick=()=>setWorkspaceView(view);
document.addEventListener('keydown',e=>{
 if(document.querySelector('dialog:modal')||e.defaultPrevented)return;
 if(e.key==='Escape'){
  if($('typeDetailDialog').open)$('typeDetailDialog').close();
  $('resultDetails').open=false;
  if(narrowScreen.matches)collapseNav(true);
 }
 if(!(e.ctrlKey||e.metaKey)||e.altKey||!model)return;
 const key=e.key.toLowerCase();
 if(key==='s'){e.preventDefault();$('save').click()}
 if(e.target.closest('input,select,textarea,[contenteditable]'))return;
 if(key==='z'||key==='y'){e.preventDefault();$(key==='y'||e.shiftKey?'redo':'undo').click()}
});
$('closeResult').onclick=()=>$('resultDetails').open=false;

function action(label,handler,cls){
 const button=el('button',label,cls);
 button.onclick=handler;
 return button;
}
function selectApp(id,side){
 const app=currentApp(id);
 activeApp=id;
 direction=side||(app.provides.length||!app.requires.length?'provides':'requires');
 setWorkspaceView('apps');
 renderApp();
}
function portMessages(port,input){
 return (notifications(service(port.interface))).filter(event=>!input||port.events.includes(event.id));
}
function messageCount(app,side){
 return app[side].reduce((n,port)=>n+portMessages(port,side==='requires').length,0);
}
function renderNavigation(){
 const apps=model.project.apps;
 if(!apps.some(a=>a.id===activeApp)){
  const first=apps[0];
  activeApp=first?.id;
  direction=first?.requires.length&&!first.provides.length?'requires':'provides';
 }
 $('typeTotal').textContent=model.types.types.length;
 $('appList').replaceChildren();
 for(const app of apps){
  const button=action(app.id,()=>selectApp(app.id));
  button.dataset.app=app.id;
  button.setAttribute('aria-label','查看应用 '+app.id);
  button.append(el('small','输出 '+messageCount(app,'provides')+'　·　输入 '+messageCount(app,'requires')));
  $('appList').append(button);
 }
 if($('typeDetailDialog').open)$('typeDetailDialog').close();
 setWorkspaceView(activeView);
 renderApp();
}
function renameApp(app){
 const name=prompt('新的 App ID（会更新连接与实例引用）',app.id);
 if(!name||name===app.id)return;
 if(model.project.apps.some(a=>a.id===name)){alert('App 已存在');return}
 change(()=>{
  const old=app.id;
  activeApp=app.id=name;
  for(const {from,to} of model.project.connections){
   if(from.app===old)from.app=name;
   if(to.app===old)to.app=name;
  }
  for(const instance of model.deployment.instances)if(instance.app===old)instance.app=name;
 });
}
function deleteApp(app){
 if(!confirm('删除 '+app.id+' 及相关连接、部署实例？受影响的其他实例输入需重新绑定。'))return;
 change(()=>{
  model.project.apps=model.project.apps.filter(a=>a!==app);
  model.project.connections=model.project.connections.filter(c=>c.from.app!==app.id&&c.to.app!==app.id);
  model.deployment.instances=model.deployment.instances.filter(i=>i.app!==app.id);
 });
}
function renderApp(){
 const pane=$('apps'),app=model.project.apps.find(a=>a.id===activeApp);
 pane.replaceChildren();
 if(!app){
  pane.append(startGuide());
  return;
 }
 const card=el('div',undefined,'app'),header=el('header'),title=el('div'),menu=el('details');
 const instances=model.deployment.instances.filter(i=>i.app===app.id);
 title.append(el('h1',app.id),el('small',instances.length?'部署实例　'+instances.map(i=>i.id).join('、'):'缺少部署实例'));
 menu.append(el('summary','更多'),action('重命名',()=>renameApp(app)),action('删除',()=>deleteApp(app),'error'));
 header.append(title,action('增加输出',()=>addOutput(app.id)),action('选择输入',()=>subscribe(app.id)),menu);
 const tabs=el('div',undefined,'direction'),search=el('input'),table=el('div',undefined,'messages');
 for(const [side,name] of [['provides','输出'],['requires','输入']]){
  const button=action(name+'　'+messageCount(app,side),()=>selectApp(app.id,side));
  button.setAttribute('aria-pressed',String(side===direction));
  button.dataset.direction=side;
  tabs.append(button);
 }
 search.type='search';search.placeholder='搜索消息、类型、分组或对端';search.id='messageSearch';
 search.setAttribute('aria-label','搜索应用消息');
 search.oninput=()=>drawMessages(table,app,instances,search.value.trim().toLowerCase());
 tabs.append(search);card.append(header,tabs,table);pane.append(card);
 drawMessages(table,app,instances,'');
}
function peers(app,port,event,input){
 const result=new Set();
 for(const {from,to} of model.project.connections){
  if(input){
   if(to.app===app.id&&to.required===port.id)result.add(from.app);
  }else if(from.app===app.id&&from.provided===port.id){
   const target=model.project.apps.find(a=>a.id===to.app)?.requires.find(p=>p.id===to.required);
   if(target?.events.includes(event.id))result.add(to.app);
  }
 }
 return [...result];
}
function drawMessages(table,app,instances,query){
 const input=direction==='requires';
 table.replaceChildren();
 for(const port of app[direction]){
  const rows=[];
  for(const event of portMessages(port,input)){
   const targets=peers(app,port,event,input);
   const key=port.id+'.'+event.name;
   const policies=[...new Set(instances.map(i=>i.event_policies?.[key]||i.policy))];
   if(![key,event.type.ref,...targets,...policies].join(' ').toLowerCase().includes(query))continue;
   const row=action(undefined,()=>inspectMessage(app,port,event,instances,targets,input),'port'+(input?' input':''));
   row.dataset.endpoint=key;
   row.append(el('span',event.name),el('span',event.type.ref,'message-type'),
    el('span',targets.join('、')||(input?'未连接':'暂无订阅'),'peer'),el('span',policies.join('、')||'—','tag'));
   rows.push(row);
  }
  if(query&&!rows.length)continue;
  const group=el('div',undefined,'row group');
  const edit=input?action('编辑订阅',()=>subscribe(app.id,port.id)):action('添加消息',()=>addOutput(app.id,port.id));
  edit.setAttribute('aria-label',edit.textContent+' '+port.id);
  group.append(el('strong',(input?'输入分组：':'输出分组：')+port.id),edit);
  const headings=el('div',undefined,'columns');
  for(const text of ['消息名称','数据类型',input?'来自':'发往','策略'])headings.append(el('span',text));
  table.append(group,headings,...rows);
  if(!rows.length)table.append(el('p','没有可显示的消息，请检查分组和接口定义。','muted'));
 }
 if(!table.children.length)table.append(el('p',query?'没有匹配的消息。':input?'还没有输入，请选择要订阅的消息。':'还没有输出，请增加一条消息。','empty-state'));
}
function inspectMessage(app,port,event,instances,targets,input){
 const box=$('messageBody'),drawer=$('messageDialog'),key=port.id+'.'+event.name;
 $('messageTitle').textContent=event.name;
 box.replaceChildren(el('p',app.id+' / '+key),el('h3','数据类型'));
 box.append(action(event.type.ref+' @'+event.type.version,()=>{
  drawer.close();setWorkspaceView('types');openTypeDetail(typeKey({id:event.type.ref,version:event.type.version}));
 }));
 box.append(el('h3',input?'发布端':'订阅端'));
 if(!targets.length)box.append(el('p',input?'未连接':'暂无订阅','muted'));
 for(const id of targets)if(model.project.apps.some(a=>a.id===id)){
  box.append(action(id,()=>{drawer.close();selectApp(id,input?'provides':'requires')}));
 }
 box.append(el('h3','实例与策略'));
 for(const i of instances){
  const policy=i.event_policies?.[key];
  box.append(action(i.id+' · '+(policy||i.policy)+(policy?'（端点覆盖）':'（继承实例）'),()=>{
   drawer.close();openCommunication(i.id,key);
  }));
 }
 drawer.showModal();
}
$('closeMessage').onclick=()=>$('messageDialog').close();
$('advancedTools').addEventListener('click',e=>{if(e.target.closest('button'))$('advancedTools').open=false;});
document.addEventListener('click',e=>{if(!$('advancedTools').contains(e.target))$('advancedTools').open=false;});
$('advancedTools').addEventListener('keydown',e=>{if(e.key==='Escape'){$('advancedTools').open=false;$('advancedTools').querySelector('summary').focus();}});
function showResult(value){
 $('result').textContent=JSON.stringify(value,null,2);
 const messages=value.error?[value.error]:value.warnings||[];
 if(messages.length){
  $('resultDetails').open=true;
  if(!value.error)$('status').textContent+=' · '+messages.length+' 条警告';
 }
 $('resultMessages').replaceChildren(...messages.map(message=>el('li',message)));$('resultMessages').hidden=!messages.length;
}

// Settings sections share a single draft and a single Apply/Cancel boundary.
function settingsSections(id,label,items,initial,redraw){
 const bar=el('div',undefined,'sections');
 bar.id=id;
 bar.setAttribute('role','group');
 bar.setAttribute('aria-label',label);
 bar.activate=value=>{
  bar.value=value;
  for(const button of bar.children)button.setAttribute('aria-pressed',String(button.dataset.view===value));
 };
 for(const [key,name] of items){
  const button=action(name,()=>{
   bar.activate(key);
   redraw();
   $('dialogBody').scrollTop=0;
  });
  button.dataset.view=key;
  bar.append(button);
 }
 bar.activate(initial);
 return bar;
}
function startGuide(){
 const box=el('section',undefined,'start-guide');
 box.append(el('h1','配置第一条通信连接'),el('p','工程采用 '+modeLabel(model.deployment)+'。可随时保存未完成的草稿。','muted'));
 const steps=[
  ['准备消息类型','新建结构体，或导入一个或多个类型 JSON。',action('查看消息类型',()=>setWorkspaceView('types'))],
  ['添加应用','分别创建发送方和接收方，默认部署实例会自动建立。',action('添加 App',()=>$('addApp').click(),'primary')],
  ['连接输入与输出','在发送方增加输出，再到接收方选择输入，最后校验工程。']
 ];
 for(const [index,[title,description,next]] of steps.entries()){
  const row=el('div',undefined,'guide-step'),copy=el('div');
  copy.append(el('strong',title),el('p',description,'muted'));
  row.append(el('span',String(index+1)),copy);
  if(next)row.append(next);
  box.append(row);
 }
 return box;
}
function resetProjectView(){
 $('search').value='';
 $('typeFilter').value='all';
 $('types').scrollTop=0;
 inspectedType=null;
 selectedConnection=null;
 activeApp=null;
}
function describeError(text){
 const [path]=text.split(':');
 const link=(message,label,handler)=>({message,label,handler});
 if(path==='$.deployment.instances'&&!model.deployment.instances.length){
  return link('缺少部署实例，添加 App 后会自动创建默认实例。','添加 App',()=>$('addApp').click());
 }
 if(path==='instances'||text.includes('deployment ports must match app')||text.includes('unknown source instance')){
  return link('请核对部署实例和应用端口的对应关系。','查看部署实例',()=>setWorkspaceView('instances'));
 }
 if(path==='connections'||path.startsWith('$.project.connections')){
  return link('请检查消息来源和接收端口是否匹配。','查看数据流',()=>setWorkspaceView('flow'));
 }
 if(path.startsWith('$.types')||path==='types'){
  return link('消息类型不完整或引用无效。','查看消息类型',()=>setWorkspaceView('types'));
 }
 if(model.deployment.binding==='fastdds'){
  if(path==='transport'||path.startsWith('$.deployment.transport')){
   return link('请核对 DDS 域、网卡和发现地址。','检查网络',()=>openQos(null,'network'));
  }
  if(path.startsWith('policies.')||path.startsWith('$.deployment.policies')){
   return link('消息策略校验失败，请检查参数和生效范围。','检查策略',()=>openQos());
  }
 }
}
