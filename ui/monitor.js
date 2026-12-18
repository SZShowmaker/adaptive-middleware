'use strict';
const $ = id => document.getElementById(id);
const headers = {'Content-Type':'application/json','X-AMW-Token':document.querySelector('meta[name=token]').content};
const names = {amw1:'Fast DDS · AMW Binary V1',pcb1:'Fast DDS · PCB1',raw:'Fast DDS · Raw',typed:'Fast DDS · Typed',someip:'vSomeIP'};
let bundle, meta, session, current, paused = false, rows = {};
const entries = new Map(), watches = new Map();
function node(tag, text) {
    const el = document.createElement(tag);
    if (text !== undefined) el.textContent = text;
    return el;
}
async function post(action, data) {
    const res = await fetch('/api/monitor/'+action,{method:'POST',headers,body:JSON.stringify(data)});
    const value = await res.json();
    if (!res.ok) throw Error(value.error);
    return value;
}
function status(state, text) {
    $('status').dataset.state = state;
    $('status').textContent = text;
}
function controls(active) {
    for (const id of ['refresh','host','interface','peer','all','none']) $(id).disabled = active;
    for (const entry of entries.values()) entry.box.disabled = active;
    $('toggle').classList.toggle('active',active);
    $('toggle').textContent = active ? '停止监控' : '开始监控';
    $('toggle').disabled = active ? !session : !entries.size;
    $('pause').disabled = !active;
}
function filter() {
    const term = $('filter').value.trim().toLowerCase();
    for (const entry of entries.values()) entry.el.hidden = !entry.search.includes(term);
}
function addRoute(route) {
    const el = node('div'), box = node('input'), btn = node('button'), line = node('b', route.name);
    const value = node('i'), counts = node('span');
    el.className = 'route';
    box.type = 'checkbox';
    box.setAttribute('aria-label','订阅 '+route.key);
    box.checked = true;
    box.onchange = overview;
    line.append(value);
    btn.append(line,node('span',route.key),counts);
    btn.onclick = () => {current = route; $('find').value = ''; render();};
    el.append(box,btn);
    $('routes').append(el);
    entries.set(route.key,{el,box,value,counts,search:JSON.stringify(route).toLowerCase()});
}
async function load() {
    entries.clear();
    watches.clear();
    for (const id of ['routes','numbers','fields','path','contract','project','mode','age','problem','count','stats','plots','hex']) $(id).replaceChildren();
    $('title').textContent='选择消息';
    $('raw').hidden=true;
    current = meta = null;
    rows = {};
    controls(false);
    $('refresh').disabled = true;
    try {
        bundle = window.opener?.monitorSnapshot?.() ?? await (await fetch('/api/model')).json();
        meta = await post('catalog',{bundle});
        const sip = meta.mode === 'someip';
        $('project').textContent = meta.project+' · '+meta.digest.slice(0,8);
        $('mode').textContent = names[meta.mode]+(sip?'':' · Domain '+meta.domain);
        $('node').hidden = !sip;
        $('peerLabel').hidden = sip;
        $('host').replaceChildren(...meta.hosts.map(h=>node('option',h)));
        meta.routes.forEach(addRoute);
        current = meta.routes[0];
        status('ready',current ? (sip?'请先启动所选主机的路由管理器':'只读订阅 · 选择要监控的消息') : '工程中没有可订阅的输出消息');
        filter();
        render();
    } catch(e) {status('error',e.message);}
    finally {controls(false);}
}
function overview() {
    let selected = 0, seen = 0;
    for (const [key,e] of entries) {
        const r = rows[key];
        if (e.box.checked) selected++;
        if (r?.received) seen++;
        e.el.classList.toggle('selected',current?.key===key);
        e.value.textContent = !r ? '—' : r.received ? r.hz.toFixed(1)+' Hz' : r.matched ? '已匹配' : '等待中';
        e.value.className = r?.error ? 'bad' : r?.hz ? 'live' : '';
        e.counts.textContent = r ? '收到 '+r.received+' · 异常 '+(r.errors+r.invalid)+' · 丢弃 '+r.discarded : '';
    }
    $('stats').textContent = session ? seen+'/'+selected+' 已收到' : selected+'/'+entries.size+' 已选';
}
function details() {
    if (!current) return;
    const r = rows[current.key] || {};
    $('title').textContent = current.name;
    $('path').replaceChildren(node('b',current.source),'→',node('b',current.targets.join('、') || '未配置接收端'));
    const s = current.someip;
    const wire = s ? ['service_id','instance_id','event_id','eventgroup_id'].map(k=>k.replace('_id','')+' 0x'+s[k].toString(16)).join(' · ')+' · '+s.transport : current.topic;
    $('contract').textContent = current.type+' · '+current.policy+' · '+wire;
    $('age').textContent = r.received ? '距上次接收 '+r.age_ms+' ms' : '';
    const metrics = {匹配:r.matched,收到:r.received,Hz:r.hz?.toFixed(1),解码失败:r.invalid,接收错误:r.errors,队列丢弃:r.discarded};
    if (r.bytes_per_second !== undefined) metrics['KiB/s'] = (r.bytes_per_second/1024).toFixed(1);
    $('numbers').replaceChildren(...Object.entries(metrics).map(([k,v])=>{
        const cell = node('div');
        cell.append(node('span',k),node('b',v ?? '—'));
        return cell;
    }));
    $('problem').textContent = r.error || '';
    $('raw').hidden = r.hex === undefined;
    $('length').textContent = r.hex === undefined ? '' : r.bytes+' B'+(r.bytes>4096?' · 前 4096 B':'');
    $('hex').textContent = r.hex?.match(/../g)?.join(' ') || '';
    const term = $('find').value.toLowerCase();
    const fields = Object.entries(r.fields || {}).filter(([k])=>k.toLowerCase().includes(term));
    $('count').textContent = fields.length+' 个字段'+(r.truncated?' · 显示已截断':'');
    const list = $('fields');
    // Reuse rows so polling does not interrupt selection, focus or clicks.
    let i = 0;
    for (const [k,v] of fields) {
        const id = current.key+'/'+k;
        let row = list.children[i++];
        if (!row) {
            row = node('div');
            row.append(node('code'),node('b'),node('button'));
            list.append(row);
        }
        const [key,val,btn] = row.children;
        if (key.textContent !== k) key.textContent = k;
        if (val.textContent !== String(v)) val.textContent = String(v);
        btn.hidden = typeof v !== 'number' && !(typeof v==='string' && /^-?\d+$/.test(v) && Number.isSafeInteger(Number(v)));
        if (btn.dataset.id===id && btn.getAttribute('aria-pressed')===String(watches.has(id))) continue;
        btn.dataset.id=id;
        btn.textContent = watches.has(id) ? '已选' : '趋势';
        btn.setAttribute('aria-pressed',watches.has(id));
        btn.onclick = () => {
            if (watches.has(id)) watches.delete(id);
            else if (watches.size < 8) watches.set(id,{key:current.key,field:k,points:[]});
            else return alert('最多同时观察 8 个字段');
            render();
        };
    }
    while (list.children.length>i) list.lastChild.remove();
    if (list.firstChild?.nodeType===Node.TEXT_NODE) list.firstChild.remove();
    if (!i) list.textContent = meta.mode==='raw'?'Raw 模式仅展示字节，请展开二进制原文。':!r.received?'等待消息':r.error?'样本不可用':'没有匹配的字段';
}
function trends(sample) {
    const area = $('plots');
    if (!watches.size) {area.textContent='在最新样本中选择数值字段，最多同时观察 8 条曲线。';return;}
    if (area.firstChild?.nodeType===Node.TEXT_NODE) area.replaceChildren();
    for (const child of [...area.children]) if (!watches.has(child.dataset.id)) child.remove();
    for (const [id,w] of watches) {
        const row = rows[w.key], value = row?.fields?.[w.field];
        if (sample) {
            w.points.push(value==null || w.last===row.received ? null : Number(value));
            w.last = row?.received;
            if (w.points.length>120) w.points.shift();
        }
        if (!w.figure) {
            const figure = w.figure = node('figure'), close = node('button','×');
            close.onclick = ()=>{watches.delete(id);render();};
            figure.dataset.id = id;
            figure.append(close,node('b',w.field),node('span',w.key),node('canvas'),node('span'));
            area.append(figure);
        }
        const canvas = w.figure.querySelector('canvas'), ctx = canvas.getContext('2d');
        canvas.width = 480; canvas.height = 184;
        const numbers = w.points.filter(Number.isFinite);
        if (!numbers.length) {w.figure.lastChild.textContent='等待新数据';continue;}
        const lo = Math.min(...numbers), hi = Math.max(...numbers);
        w.figure.lastChild.textContent = '最小 '+lo+' · 最大 '+hi+' · 当前 '+(value??'—');
        ctx.strokeStyle='#dce6ee';
        for (let y=12;y<=172;y+=40) {ctx.beginPath();ctx.moveTo(0,y);ctx.lineTo(480,y);ctx.stroke();}
        ctx.strokeStyle=ctx.fillStyle='#08796b'; ctx.lineWidth=3; ctx.beginPath();
        let gap=true;
        w.points.forEach((v,i)=>{
            if (!Number.isFinite(v)) {gap=true;return;}
            const x=2+476*i/Math.max(1,w.points.length-1), y=hi===lo?92:172-160*(v-lo)/(hi-lo);
            if (gap) {ctx.moveTo(x,y);ctx.fillRect(x-2,y-2,4,4);} else ctx.lineTo(x,y);
            gap=false;
        });
        ctx.stroke();
    }
}
function render(sample=false) {overview();details();trends(sample);}
async function poll() {
    try {
        const state = await post('state',{session});
        const active = ['building','starting','running'].includes(state.status);
        status(state.status,state.detail);
        if (!paused || !active) {rows=state.rows;render(state.status==='running');}
        if (active) return setTimeout(poll,350);
    } catch(e) {status('error',e.message);}
    session=null;
    $('pause').textContent='暂停显示';
    controls(false);
}
$('toggle').onclick = async()=>{
    $('toggle').disabled=true;
    try {
        if (session) {await post('stop',{session});return;}
        const only = [...entries].filter(([,e])=>e.box.checked).map(([k])=>k);
        controls(true);
        const result = await post('start',{bundle,only,host:$('host').value,interface:$('interface').value,peer:meta.mode==='someip'?'':$('peer').value});
        session=result.session;
        paused=false;
        $('pause').textContent='暂停显示';
        rows={};
        for (const w of watches.values()) {w.points=[];w.last=0;}
        render();
        controls(true);
        poll();
    } catch(e) {status('error',e.message);controls(!!session);}
};
$('pause').onclick=()=>{paused=!paused;$('pause').textContent=paused?'恢复显示':'暂停显示';};
$('refresh').onclick=load;
$('filter').oninput=filter;
$('find').oninput=details;
for (const action of ['all','none']) $(action).onclick=()=>{
    for (const e of entries.values()) if (!e.el.hidden) e.box.checked=action==='all';
    overview();
};
window.addEventListener('pagehide',()=>{
    if (session) fetch('/api/monitor/stop',{method:'POST',headers,body:JSON.stringify({session}),keepalive:true});
});
load();
