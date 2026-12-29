// The diagram shows logical App connections, not deployment instances or live traffic.
let selectedConnection=null,flowScale=1,flowSize=null,flowAutoFit=true;
const connectionKey=c=>JSON.stringify([c.from.app,c.from.provided,c.to.app,c.to.required]);
function svgEl(tag,attributes={},text){
 const node=document.createElementNS('http://www.w3.org/2000/svg',tag);
 for(const [key,value] of Object.entries(attributes))node.setAttribute(key,String(value));
 if(text!==undefined)node.textContent=text;
 return node;
}
function flowZoom(scale){
 flowScale=Math.max(.3,Math.min(2,scale));
 const svg=$('flowCanvas').querySelector('svg');
 if(svg&&flowSize){svg.style.width=flowSize.width*flowScale+'px';svg.style.height=flowSize.height*flowScale+'px';}
 $('flowZoomLabel').textContent=Math.round(flowScale*100)+'%';
}
function fitFlow(){
 flowAutoFit=true;
 const canvas=$('flowCanvas');
 if(flowSize&&canvas.clientWidth){
  flowZoom(Math.min(1,(canvas.clientWidth-12)/flowSize.width,(canvas.clientHeight-12)/flowSize.height));
 }
}
// Give each member of a feedback loop its own column. Route the returning
// connections around the nodes, leaving short forward links between peers.
function flowRanks(apps,connections){
 const links=new Map(apps.map(a=>[a.id,[]]));
 for(const c of connections)if(links.has(c.from.app)&&links.has(c.to.app))links.get(c.from.app).push(c.to.app);
 let next=0;const index=new Map(),low=new Map(),stack=[],active=new Set(),groups=[],group=new Map();
 function visit(id){
  index.set(id,next);low.set(id,next++);stack.push(id);active.add(id);
  for(const to of links.get(id)){
   if(!index.has(to)){visit(to);low.set(id,Math.min(low.get(id),low.get(to)));}
   else if(active.has(to))low.set(id,Math.min(low.get(id),index.get(to)));
  }
  if(low.get(id)===index.get(id)){
   const members=[];let node;
   do{node=stack.pop();active.delete(node);group.set(node,groups.length);members.push(node);}while(node!==id);
   groups.push(members);
  }
 }
 for(const id of links.keys())if(!index.has(id))visit(id);
 const edges=groups.map(()=>new Set()),indegree=groups.map(()=>0),ranks=groups.map(()=>0);
 for(const [from,targets] of links)for(const to of targets){
  const a=group.get(from),b=group.get(to);
  if(a!==b&&!edges[a].has(b)){edges[a].add(b);indegree[b]++;}
 }
 const ready=indegree.map((n,i)=>n===0?i:-1).filter(i=>i>=0);
 for(let i=0;i<ready.length;i++)for(const to of edges[ready[i]]){
  ranks[to]=Math.max(ranks[to],ranks[ready[i]]+groups[ready[i]].length);if(--indegree[to]===0)ready.push(to);
 }
 const columns=new Map();
 for(const app of apps)columns.set(app.id,ranks[group.get(app.id)]++);
 return columns;
}
function selectConnection(key){const canvas=$('flowCanvas'),left=canvas.scrollLeft,top=canvas.scrollTop;selectedConnection=key;renderConnections();canvas.scrollLeft=left;canvas.scrollTop=top;}
function renderConnections(){
 const apps=model.project.apps,connections=model.project.connections;
 const selected=connections.find(c=>connectionKey(c)===selectedConnection);
 if(!selected)selectedConnection=null;
 $('flowSummary').textContent=`${apps.length} 个 App · ${connections.length} 条连接 · 静态配置`;
 const detail=$('connectionDetail');detail.replaceChildren();
 if(selected){
  detail.append(el('strong',`${selected.from.app}.${selected.from.provided} → ${selected.to.app}.${selected.to.required}`));
  const target=apps.find(a=>a.id===selected.to.app)?.requires.find(p=>p.id===selected.to.required);
  const messages=target?(notifications(service(target.interface))).filter(e=>target.events.includes(e.id)):[];
  detail.append(el('p',messages.length?messages.map(e=>e.name+' · '+e.type.ref+' @'+e.type.version).join('；'):'输入端口或消息定义缺失，请校验模型','muted'));
  const remove=el('button','移除连接');remove.id='removeConnection';
  remove.onclick=()=>change(()=>{
   const c=model.project.connections.find(c=>connectionKey(c)===selectedConnection);
   if(!c)return;
   model.project.connections=model.project.connections.filter(x=>x!==c);
   const app=model.project.apps.find(a=>a.id===c.to.app);
   if(app)app.requires=app.requires.filter(p=>p.id!==c.to.required);
   for(const i of model.deployment.instances)if(i.app===c.to.app){delete i.requires[c.to.required];updateInputPolicies(i,c.to.required,null,[]);}
  });
  const actions=el('div',undefined,'row');
  if(target)actions.append(action('查看接收端',()=>selectApp(selected.to.app,'requires')));
  actions.append(action('返回总览',()=>selectConnection(null)),remove);
  detail.prepend(actions);
 }else{
  detail.append(el('p',connections.length?'点击应用查看消息，点击连线查看订阅详情。连线数字表示订阅消息数。':'为应用增加输出，再在接收方选择输入。','muted'));
 }
 const canvas=$('flowCanvas');canvas.replaceChildren();
 if(!apps.length){
  const start=el('div',undefined,'flow-empty');
  start.append(el('h2','还没有 App'),action('定义消息类型',()=>setWorkspaceView('types')),action('添加 App',()=>$('addApp').click(),'primary'));
  canvas.append(start);flowSize=null;return;
 }
 const ranks=flowRanks(apps,connections),width=250,gap=116;
 const returns=connections.filter(c=>ranks.get(c.from.app)>=ranks.get(c.to.app));
 const skips=connections.filter(c=>ranks.get(c.to.app)>ranks.get(c.from.app)+1);
 const top=32+skips.length*30,columns=new Map(),positions=new Map();
 for(const app of apps){
  const rank=ranks.get(app.id),y=columns.get(rank)||top;
  const missingInstance=!model.deployment.instances.some(i=>i.app===app.id);
  const missingInput=app.requires.some(port=>!connections.some(c=>c.to.app===app.id&&c.to.required===port.id));
  const warning=[missingInstance?'缺少实例':'',missingInput?'输入未连接':''].filter(Boolean).join(' · ');
  const height=(warning?106:80)+Math.max(1,app.requires.length+app.provides.length)*28;
  positions.set(app.id,{x:35+rank*(width+gap),y,height,app,warning});columns.set(rank,y+height+45);
 }
 const totalWidth=Math.max(...[...positions.values()].map(p=>p.x+width))+35;
 const totalHeight=Math.max(...columns.values())+returns.length*30;
 flowSize={width:totalWidth,height:totalHeight};
 const svg=svgEl('svg',{viewBox:`0 0 ${totalWidth} ${totalHeight}`,role:'group','aria-label':'App 数据流向图'});
 const defs=svgEl('defs');
 for(const [id,color] of [['flowArrow','#60a5fa'],['flowArrowSelected','#fbbf24']]){
  const marker=svgEl('marker',{id,viewBox:'0 0 10 10',refX:14,refY:5,markerWidth:10,markerHeight:10,orient:'auto',markerUnits:'userSpaceOnUse'});
  marker.append(svgEl('path',{d:'M 0 0 L 10 5 L 0 10 z',fill:color}));defs.append(marker);
 }svg.append(defs);
 const paths=svgEl('g'),nodes=svgEl('g'),badges=svgEl('g');svg.append(paths,nodes,badges);
 function portY(p,id,input){
  const list=input?p.app.requires:p.app.provides,index=list.findIndex(port=>port.id===id);
  return p.y+76+((input?0:p.app.requires.length)+Math.max(0,index))*28;
 }
 let missing=0;
 connections.forEach(c=>{
  const from=positions.get(c.from.app),to=positions.get(c.to.app);if(!from||!to){missing++;return;}
  const key=connectionKey(c),chosen=key===selectedConnection,x1=from.x+width,y1=portY(from,c.from.provided,false),x2=to.x,y2=portY(to,c.to.required,true);
  const target=to.app.requires.find(p=>p.id===c.to.required);
  const count=target?portMessages(target,true).length:0;
  let d,bx=x2-48,by=y2-10;
  if(returns.includes(c)||skips.includes(c)){
   const lane=returns.includes(c)?totalHeight-20-returns.indexOf(c)*30:20+skips.indexOf(c)*30;
   d=`M ${x1} ${y1} H ${x1+24} V ${lane} H ${x2-24} V ${y2} H ${x2}`;
   bx=(x1+x2)/2;by=lane;
  }else{
   d=`M ${x1} ${y1} C ${x1+gap*.5} ${y1}, ${x2-gap*.5} ${y2}, ${x2} ${y2}`;
   if(y1===y2){bx=(x1+x2)/2;by=y2;}
  }
  const description=`${c.from.app}.${c.from.provided} → ${c.to.app}.${c.to.required}`;
  const group=svgEl('g',{class:'flow-edge'+(chosen?' selected':''),'data-from':c.from.app,'data-to':c.to.app,'data-input':c.to.required,role:'button',tabindex:0,'aria-label':description,'aria-pressed':chosen});
  group.append(svgEl('title',description),svgEl('path',{d,class:'edge-hit'}),svgEl('path',{d,class:'edge-line','marker-end':`url(#${chosen?'flowArrowSelected':'flowArrow'})`}));
  const activate=()=>selectConnection(key);
  group.onclick=activate;group.onkeydown=e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();activate();$('flowCanvas').querySelector('.flow-edge.selected')?.focus({preventScroll:true});}};
  paths.append(group);
  const badge=svgEl('g',{class:'edge-badge'+(chosen?' selected':'')});
  badge.append(svgEl('rect',{x:bx-14,y:by-10,width:28,height:20,rx:8}),svgEl('text',{x:bx,y:by+4,'text-anchor':'middle'},String(count)),svgEl('title',description+' · '+count+' 条消息'));
  badge.onclick=activate;badges.append(badge);
 });
 for(const [id,p] of positions){
  const chosen=selected&&(selected.from.app===id||selected.to.app===id);
  const node=svgEl('g',{role:'button',tabindex:0,'aria-label':'打开应用 '+id,class:'flow-node'+(chosen?' highlighted':''),'data-app':id});
  node.append(svgEl('rect',{x:p.x,y:p.y,width,height:p.height,rx:12}),svgEl('title',id));
  const label=(text,x,y,cls)=>{const t=svgEl('text',{x,y,class:cls},text.length>25?text.slice(0,23)+'…':text);t.append(svgEl('title',text));node.append(t);};
  label(id,p.x+16,p.y+26,'node-title');
  label(`${p.app.requires.length} 个输入组 · ${p.app.provides.length} 个输出组`,p.x+16,p.y+48,'node-count');
  for(const port of p.app.requires){const y=portY(p,port.id,true);node.append(svgEl('circle',{cx:p.x,cy:y,r:4,class:'input-dot'}));label('输入  '+port.id,p.x+16,y+4,'input-label');}
  for(const port of p.app.provides){const y=portY(p,port.id,false);node.append(svgEl('circle',{cx:p.x+width,cy:y,r:4,class:'output-dot'}));label('输出  '+port.id,p.x+16,y+4,'output-label');}
  if(!p.app.requires.length&&!p.app.provides.length)label('尚未配置端口',p.x+16,p.y+80,'node-count');
  if(p.warning)label(p.warning,p.x+16,p.y+p.height-10,'node-warning');
  node.onclick=()=>selectApp(id);
  node.onkeydown=e=>{
   if(e.key==='Enter'||e.key===' '){e.preventDefault();selectApp(id);$('messageSearch').focus()}
  };
  nodes.append(node);
 }
 if(missing)detail.append(el('p',`${missing} 条连接引用了不存在的 App，无法绘制，请校验模型。`,'error'));
 canvas.append(svg);if(flowAutoFit)fitFlow();else flowZoom(flowScale);
}
const viewport=$('flowCanvas');
new ResizeObserver(()=>{if(flowAutoFit)fitFlow()}).observe(viewport);
let pan=null;
viewport.addEventListener('pointerdown',e=>{
 if(e.button!==0||e.target.closest('g[role=button],.edge-badge,button'))return;
 viewport.setPointerCapture(e.pointerId);
 pan={x:e.clientX+viewport.scrollLeft,y:e.clientY+viewport.scrollTop};
});
viewport.addEventListener('pointermove',e=>{
 if(pan&&viewport.hasPointerCapture(e.pointerId))viewport.scrollTo(pan.x-e.clientX,pan.y-e.clientY);
});
viewport.addEventListener('lostpointercapture',()=>pan=null);
$('flowFit').onclick=fitFlow;
$('flowZoomIn').onclick=()=>{flowAutoFit=false;flowZoom(flowScale+.15);};
$('flowZoomOut').onclick=()=>{flowAutoFit=false;flowZoom(flowScale-.15);};
