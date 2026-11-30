// 作者 Liangjie · 2026-11-27
'use strict';
const $ = id => document.getElementById(id);
const esc = x => String(x ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const clone = x => JSON.parse(JSON.stringify(x));
const title = '继电器智能校验装置';
const modes = {RATED:'24V额定电压综合测试',AGING:'老化测试',STEP_UP:'步进升压测试'};
const modeNames = {RATED:'额定电压综合测试',AGING:'老化测试',STEP_UP:'步进升压测试'};
const defs = {
 power:['线圈功率','W'], resistance:['线圈阻抗','Ω'], contact:['接触电阻','mΩ'],
 pickup:['吸合时间','ms'], pickupOpen:['吸合断开时间','ms'], pickupBounce:['吸合回跳时间','ms'],
 release:['释放时间','ms'], releaseOpen:['释放断开时间','ms'], releaseBounce:['释放回跳时间','ms'],
 pickupV:['吸合电压','V'], holdV:['保持电压','V'], releaseV:['释放电压','V']
};
const ratedKeys = ['power','resistance','contact','pickup','pickupOpen','pickupBounce','release','releaseOpen','releaseBounce'];
const stepKeys = ['pickupV','holdV','releaseV'];
const baseCases = Object.keys(modes).map((mode,i)=>({id:i+1,mode,name:modeNames[mode],version:'1.0',
 desc:['额定电压下测量线圈、触点及吸合与释放时序','额定电压下循环吸合与释放','步进升压测量吸合电压，降压测量保持及释放电压'][i],
 scope:'55.34.9.024.0040,MY4N-02-DC24',enabled:true,voltage:24000,count:mode==='AGING'?10:1,delay:3000,start:10000,max:29000,step:500}));
const makeRules = (power, min, max) => Object.fromEntries(Object.keys(defs).map(key => {
 const bounds = {power:['',power],resistance:[min,max],pickupBounce:['',2],releaseBounce:['',4],holdV:[2.4,26.4]}[key] || ['',''];
 return [key,{enabled:true,required:['pickupBounce','releaseBounce','holdV'].includes(key),min:bounds[0],max:bounds[1]}];
}));
const defaults = {models:[
 {id:1,code:'55.34.9.024.0040',name:'Finder 55.34.9.024.0040',brand:'Finder',voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:makeRules(.96,600,600),cases:[1,2,3]},
 {id:2,code:'MY4N-02-DC24',name:'OMRON MY4N-02 DC24',brand:'OMRON',voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:makeRules(.9,540,731),cases:[1,2,3]}
],cases:baseCases,reports:[],users:[{id:1,name:'admin',display:'administrator',role:'管理员'},{id:2,name:'operator',display:'操作员',role:'操作员'}],
 settings:{port:6000,com:'COM9',baud:'9600',tolerance:.05,timeout:10000,poll:200,samples:3,db:'data/relay.db',templates:'data/templates',reports:'reports',theme:'dark_industrial',language:'zh_CN',lock:0,maximized:true,w:1280,h:768,pageSize:20,autoLogin:false},
 stations:Array.from({length:8},(_,i)=>({n:i+1,online:[0,1,2,4,5,6].includes(i),model:i<4?1:2,caseId:i%3+1,serial:'DUT-20261127-'+String(i+1).padStart(2,'0')}))};
const storageKey='jdqjy-v2-html-prototype-1';
let data=clone(defaults);
try {const saved=JSON.parse(localStorage.getItem(storageKey)); if(saved) data={...data,...saved};} catch {}
function save(){try{localStorage.setItem(storageKey,JSON.stringify(data));}catch{notify('当前浏览器限制了本地存储，本次修改仅在当前页面有效。');}}
let account = '';
try{account=sessionStorage.getItem('jdqjy-prototype-account')||'';}catch{}
let page='login',slot=1,mode='single', modelId=null, modelTab='metrics', modelDraft=null;
let caseId=null, caseDraft=null, reportId=null, reportBack='reports', settingsTab='run', userDraft=null, configDraft=null;
let logTab='packets', selectedLog=null, follow=true, noticeTimer;
const filters={models:{q:'',voltage:'',pairs:''},cases:{q:'',enabled:''},reports:{q:'',batch:'',model:'',outcome:'',from:'',to:''}};
const runs=new Map(), packets=[], events=[];
let logSequence=0;
const clock=()=>new Date().toLocaleTimeString('zh-CN',{hour12:false});
const stamp=()=>new Date().toLocaleString('zh-CN',{hour12:false});
function notify(message){$('notice').textContent=message;clearTimeout(noticeTimer);noticeTimer=setTimeout(()=>$('notice').textContent='',4100);}
const extraIcons={
 'action-add':'M12 5v14M5 12h14',
 'action-search':'M16 16l4 4M18 11a7 7 0 1 1-14 0 7 7 0 0 1 14 0z',
 'action-play':'M8 5l12 7-12 7z',
 'action-stop':'M7 7h10v10H7z',
 'action-close':'m6 6 12 12M18 6 6 18',
 'action-reset':'M4 11a8 8 0 1 1 2 6m-2-6V5m0 6h6',
 'action-import':'M12 4v11m-4-4 4 4 4-4M5 16v4h14v-4',
 'action-send':'m3 4 18 8-18 8 4-8-4-8Zm4 8h14',
 'action-folder':'M3 7a2 2 0 0 1 2-2h5l2 2h7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z',
 'device-network':'M9 3h6v5H9zM3 16h6v5H3zM15 16h6v5h-6zM12 8v4m-6 4v-4h12v4',
 'device-power':'M12 3v9M7 5a9 9 0 1 0 10 0',
 'comm-log':'M4 6h16M4 12h10m-10 6h16M17 10l3 2-3 2'
};
const buttonIcons={
 '查询':'action-search','新增型号':'action-add','新增案例':'action-add','添加用户':'action-add',
 '开始试验':'action-play','停止试验':'action-stop','关闭':'action-close','取消':'action-close',
 '重置':'action-reset','重新加载':'action-reset','导入 XML':'action-import','选择 XML':'action-import',
 '登录':'check','保存':'check','保存设置':'check','发送':'action-send','浏览':'action-folder'
};
function icon(name){
 const path=extraIcons[name];
 const shape=path?'<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="'+path+'"/></svg>':ICONS[name];
 return shape?'<span class="icon" aria-hidden="true">'+shape+'</span>':'';
}
function button(label,action,value='',opts={}) {
 const {tone='',glyph=buttonIcons[label],disabled=false,only=false,submit=false}=opts;
 return '<button type="'+(submit?'submit':'button')+'" class="'+esc(tone+(only?' icon-only':''))+'" '+(action?'data-action="'+esc(action)+'" data-value="'+esc(value)+'" ':'')+
 (only?'title="'+esc(label)+'" aria-label="'+esc(label)+'" ':'')+(disabled?' disabled':'')+'>'+icon(glyph)+(only?'':esc(label))+'</button>';
}
function badge(label,tone='idle'){return '<span class="badge '+tone+'">'+esc(label)+'</span>';}
function field(label,name,value='',opts={}) {
 const {type='text',required=false,min,max,step,placeholder='',compact=false}=opts;
 let attr=(required?' required':'')+(min!==undefined?' min="'+min+'"':'')+(max!==undefined?' max="'+max+'"':'')+(step!==undefined?' step="'+step+'"':'');
 return '<label class="field">'+(compact?'<span class="model-sr">'+esc(label)+'</span>':esc(label))+'<input name="'+esc(name)+'" type="'+type+'" value="'+esc(value)+'" placeholder="'+esc(placeholder)+'"'+attr+'></label>';
}
function select(label,name,value,options){return '<label class="field">'+esc(label)+'<select name="'+esc(name)+'">'+options.map(([v,t])=>'<option value="'+esc(v)+'"'+(String(v)===String(value)?' selected':'')+'>'+esc(t)+'</option>').join('')+'</select></label>';}
function check(label,name,checked,compact=false){return '<label class="row nowrap"><input type="checkbox" name="'+esc(name)+'"'+(checked?' checked':'')+'>'+(compact?'<span class="model-sr">'+esc(label)+'</span>':esc(label))+'</label>';}
const panel=(title,body,cls='')=>'<section class="panel '+cls+'">'+(title?'<h3 class="subtitle">'+esc(title)+'</h3>':'')+body+'</section>';
const table=(headers,rows,cls='')=>'<div class="table-scroll '+cls+'"><table><thead><tr>'+headers.map(h=>'<th scope="col">'+esc(h)+'</th>').join('')+'</tr></thead><tbody>'+rows.join('')+'</tbody></table></div>';
const tr=(cells,cls='')=>'<tr class="'+cls+'">'+cells.map(c=>'<td>'+c+'</td>').join('')+'</tr>';
const kv=entries=>'<dl class="kv">'+entries.map(([k,v])=>'<dt>'+esc(k)+'</dt><dd>'+esc(v||'—')+'</dd>').join('')+'</dl>';
const empty=message=>'<div class="empty">'+esc(message)+'</div>';
const row=(body,cls='')=>'<div class="row '+cls+'">'+body+'</div>';
const byId=(group,id)=>data[group].find(x=>x.id===Number(id));
const station=n=>data.stations.find(x=>x.n===Number(n));
const two=n=>String(n).padStart(2,'0');
const active=r=>r&&['准备中','执行中'].includes(r.state);
const eligible=s=>{const m=byId('models',s.model),c=byId('cases',s.caseId);return s.online&&m&&c?.enabled&&m.cases.includes(c.id)&&metricKeys(m,c).length&&s.serial.trim()&&!active(runs.get(s.n));};
const tabs=(items,current,action)=>row(items.map(([v,t])=>button(t,action,v,{tone:v===current?'selected':''})).join(''),'tab-row');
const options=(group)=>data[group].map(x=>[x.id,x.code||x.name]);
function state(s){const r=runs.get(s.n);if(!s.online)return ['离线','idle'];if(r)return [r.state,active(r)?'live':r.state==='已完成'?'pass':'fail'];return ['就绪','pass'];}
function parameter(c){if(!c)return '—';if(c.mode==='STEP_UP')return (c.start/1000).toFixed(3)+' → '+(c.max/1000).toFixed(3)+' V · 步长 '+(c.step/1000).toFixed(3)+' V';return (c.voltage/1000).toFixed(3)+' V'+(c.mode==='AGING'?' · '+c.count+' 轮 · 间隔 '+c.delay+' ms':'');}
function route(target){if(account&&target==='login') target='home';location.hash=target;if(page!==target) openRoute();}
const pageNames={login:'登录系统',home:title,workbench:'实验工作台',config:'工位配置',measurement:'测量详情',reports:'校验报告',models:'型号管理',cases:'测试案例',settings:'系统设置',logs:'通信日志'};
function openRoute(){const next=location.hash.slice(1);page=account&&pageNames[next]&&next!=='login'?next:account?'home':'login';if(page==='models'&&!byId('models',modelId))modelId=data.models[0]?.id;render();}
function render(){document.body.dataset.page=page;document.body.classList.toggle('light',data.settings.theme==='light');
 $('header').innerHTML=(page!=='login'&&page!=='home'?button('返回首页','route','home',{glyph:'nav-home'}):'')+'<h1>'+esc(pageNames[page])+'</h1>'+badge('模拟数据','live')+(account?button(account+' · 退出','logout','',{glyph:'logout'}):'');
 updateStatus();
 paint();
}
function updateStatus(){
 const running=[...runs.values()].find(active);
 const selected=account?byId('cases',station(slot)?.caseId):null;
 const testType=running?modes[running.c.mode]:selected?modes[selected.mode]:'—';
 const online=data.stations.filter(s=>s.online).length;
 $('status').innerHTML='<span>当前试验类型 <strong>'+esc(testType)+'</strong></span>'+
 '<span>系统时间 <time>'+esc(stamp())+'</time></span>'+
 '<span>在线设备 <strong class="'+(online?'pass':'idle')+'">'+online+'/'+data.stations.length+'</strong></span>';
}
function paint(){const content=({login,home,workbench,config,measurement,reports,models,cases,settings,logs})[page]();$('screen').innerHTML=content;}
function login(){let username='admin';try{username=localStorage.getItem('jdqjy-remember-account')||username;}catch{}return '<section class="panel login"><div class="login-logo">'+icon('tab-relay')+'</div><h2>'+title+'</h2><form class="stack" data-form="login">'+field('账号','name',username,{required:true})+field('密码','password','admin123',{type:'password',required:true})+check('记住账号','remember',true)+button('登录','','',{tone:'primary',submit:true})+'<p class="error" aria-live="polite"></p></form></section>';}
function home(){const entries=[
 ['workbench','home-lab','配置试验参数，执行继电器','校验并采集测量数据'],
 ['reports','tab-report','查看、管理与导出','校验结果报告'],
 ['models','home-layers','查找继电器型号库，','管理型号参数与校验项目'],
 ['cases','tab-testcase','管理典型测试案例，','快速复用试验配置'],
 ['settings','home-gear','配置系统参数、设备通信','与运行策略']];
 return panel('工位状态','<div class="grid work-state">'+data.stations.map(s=>'<div class="card station-state"><strong>'+two(s.n)+'</strong>'+badge(...state(s))+'</div>').join('')+'</div>','home-states')+
 '<section class="grid home-grid gap">'+entries.map(([p,g,t,second])=>'<button class="tile" data-action="route" data-value="'+p+'">'+icon(g)+'<strong>'+pageNames[p]+'</strong><small>'+t+'<br>'+second+'</small><span class="arrow">'+icon('home-arrow')+'</span></button>').join('')+'</section>'+row(button('通信日志','route','logs',{glyph:'comm-log'}),'end gap');}
function sketch(s,m){const pairs=m?.pairs||4;const joined=s.online&&Boolean(m);const engaged=active(runs.get(s.n))&&Boolean(runs.get(s.n).stage%2);
 const contacts=Array.from({length:pairs},(_,i)=>{const x=15+(i%4)*145,y=9+Math.floor(i/4)*89;return '<g transform="translate('+x+','+y+')"><rect width="135" height="80" rx="7" fill="none" stroke="var(--line)"/><text x="10" y="17">G'+(i+1)+'</text><text x="8" y="52">COM</text><text x="105" y="34">NC</text><text x="105" y="65">NO</text><circle cx="47" cy="48" r="3"/><circle cx="98" cy="30" r="3"/><circle cx="98" cy="61" r="3"/><path d="M47 48L'+(joined?(engaged?'98 61':'98 30'):'88 45')+'" stroke="'+(joined?'var(--pass)':'var(--muted)')+'" stroke-width="2"/></g>';}).join('');
 return '<svg class="sketch" role="img" aria-label="'+(joined?(engaged?'吸合位置，COM 接 NO':'释放位置，COM 接 NC'):'工位未连接，灰色触点')+'" viewBox="0 0 600 '+(18+Math.ceil(pairs/4)*89)+'" fill="'+(joined?'var(--text)':'var(--muted)')+'" font-size="11">'+contacts+'</svg>';}
function stationCard(s,large=false){const m=byId('models',s.model),c=byId('cases',s.caseId),r=runs.get(s.n),[st,tone]=state(s);
 const ops=row(button('配置','config',s.n,{glyph:'nav-config',disabled:active(r)})+button('测量详情','measure',s.n,{glyph:'action-view',disabled:!r}),'end');
 const meta=kv([['型号',m?.name],['DUT SN',s.serial],['测试案例',c?.name],['执行参数',parameter(c)]]);
 const title=row('<h3>工位 '+two(s.n)+'</h3>'+badge(st,tone),'spread');
 if(!large)return '<article class="card stack '+(s.n===slot?'active':'')+'">'+title+meta+sketch(s,m)+ops+'</article>';
 const progress=r?(r.completed+'/'+r.total+' · '+Math.round(r.completed/r.total*100)+'%'):'—';
 return '<article class="panel stack">'+title+'<div class="grid bench"><div class="stack">'+panel(m?.code||'未配置',meta)+panel('校验进度',row(esc(progress))+ '<progress class="progress" max="'+(r?.total||1)+'" value="'+(r?.completed||0)+'"></progress>')+
 (r?.state==='异常'?panel('异常',esc(r.failure)):r?.failed?panel('超限项',esc(r.failed+' 项')):'')+'</div>'+panel('继电器触点示意',sketch(s,m))+'</div>'+ops+'</article>';}
function workbench(){const s=station(slot),r=runs.get(slot);
 const batchActive=[...runs.values()].some(active);
 return panel('',row(button(active(r)&&mode==='single'?'停止试验':'开始试验',active(r)&&mode==='single'?'stop':'start','',{tone:'primary'})+
 button('单台','bench-mode','single',{tone:mode==='single'?'selected':''})+button('多工位','bench-mode','multi',{tone:mode==='multi'?'selected':''})+
 (mode==='single'?select('工位','work-slot',slot,data.stations.map(s=>[s.n,'工位 '+two(s.n)])):'')+
 button('模拟故障','fault',slot,{disabled:!active(r)})+button(s.online?'模拟断开':'模拟连接','online',slot)+(batchActive?badge('批次执行中','live'):''),'toolbar'))+
 '<div class="gap">'+(mode==='single'?stationCard(s,true):'<div class="grid stations">'+data.stations.map(s=>stationCard(s)).join('')+'</div>')+'</div>';}
function config(){const s=configDraft||station(slot),m=byId('models',s.model),choices=data.cases.filter(c=>c.enabled&&m?.cases.includes(c.id)),c=byId('cases',s.caseId);
 return '<form class="stack" data-form="config"><h2>工位配置 #'+two(s.n)+'</h2><div class="grid two">'+panel('试验配置','<div class="stack">'+select('继电器型号','station-model',s.model,[[0,'请选择型号'],...options('models')])+select('测试案例','station-case',s.caseId,[[0,'请选择测试案例'],...choices.map(c=>[c.id,c.name])])+field('DUT 序列号','serial',s.serial,{required:true,placeholder:'扫码或输入 DUT 序列号'})+'</div>')+
 panel('配置预览',kv([['工位编号','#'+two(s.n)],['继电器型号',m?.name],['测试案例',c?.name],['DUT 序列号',s.serial],['额定参数',m?m.voltage+' · '+m.pairs+' 对触点':''],['执行方式',parameter(c)],['启用指标',m&&c?metricKeys(m,c).map(k=>defs[k][0]).join('、'):'']]))+'</div><div class="actions savebar">'+button('取消','route','workbench')+button('保存','','',{tone:'primary',glyph:'check',submit:true})+'</div></form>';}
function metricKeys(m,c){return (c.mode==='STEP_UP'?stepKeys:ratedKeys).filter(k=>m.rules[k]?.enabled);}

function appendLog(direction,slot,summary,hex){const item={id:String(++logSequence),time:clock(),direction,slot,summary,hex};packets.push(item);if(packets.length>1000)packets.shift();if(follow||!packets.some(p=>p.id===selectedLog))selectedLog=item.id;}
const sampleHex=['BA 01 20 01 00 00 01 00 00 00 00 00 0C 00 00 00 34 12 00 00 00 00 22 44','BA 01 21 01 00 02 01 00 00 00 00 00 02 00 00 00 98 71','BA 01 25 01 00 00 02 00 00 00 00 00 12 00 00 00 00 90 5D 00 00 AB 00 00 00 B8 40 00 00 64 00 00 00 B3 21'];
function simLog(direction,slot,label,index=0){appendLog(direction,slot,label,sampleHex[index]);}
function start(){
 if([...runs.values()].some(active))return notify('已有试验批次正在准备或执行。');
 const slots=mode==='single'?[station(slot)]:data.stations;
 const chosen=slots.filter(eligible);if(!chosen.length)return notify('没有在线且已完成配置的可执行工位。');
 const plan=c=>JSON.stringify(c.mode==='STEP_UP'?[c.mode,c.start,c.max,c.step]:c.mode==='AGING'?[c.mode,c.voltage,c.count,c.delay]:[c.mode,c.voltage]);
 const firstPlan=plan(byId('cases',chosen[0].caseId));
 if(chosen.some(s=>plan(byId('cases',s.caseId))!==firstPlan))return notify('共享电源批次须使用相同模式、电压、时序和执行计划。');
 const batch='BAT-'+Date.now();
 for(const s of chosen){
  const m=clone(byId('models',s.model)),c=clone(byId('cases',s.caseId));
  const r={slot:s.n,serial:s.serial,m,c,batch,started:stamp(),epoch:Date.now(),total:c.mode==='AGING'?c.count:1,state:'准备中',completed:0,rounds:[],stage:0,failed:0,voltage:0,failure:''};
  runs.set(s.n,r);simLog('TX',s.n,'启动试验 · 模拟');
 }
 paint();notify('已启动 '+chosen.length+' 个工位的模拟试验。');
}
function simulateRound(r){return Object.fromEntries(metricKeys(r.m,r.c).map(k=>[k,[]]));}
function sample(r,k,i){
 const v={power:.956,resistance:r.m.brand==='Finder'?600.684:636.357,contact:41+(i%4),pickup:11.16,pickupOpen:8.57,pickupBounce:1.52,release:4.32,releaseOpen:3.45,releaseBounce:3.12,pickupV:17.8,holdV:8.6,releaseV:2.1}[k];
 return +(v+(i%4)*(['power','resistance','contact'].includes(k)?0:.022)+(r.completed%4)*(['power','pickupV','holdV','releaseV'].includes(k)?0:.017)+(k==='pickupBounce'&&r.completed%4===3?.52:0)).toFixed(3);
}
function groupCount(m,k){return k==='contact'?m.pairs*(m.type.includes('CO')?2:1):['pickup','pickupOpen','pickupBounce','release','releaseOpen','releaseBounce'].includes(k)?m.pairs:1;}
function violates(value,rule){return (rule.min!==''&&value<Number(rule.min))||(rule.max!==''&&value>Number(rule.max));}
function finish(r,failure=''){
 if(!active(r))return;
 r.state=failure?'异常':'已完成';r.failure=failure;r.ended=stamp();
 const results=r.rounds.flatMap(round=>Object.entries(round));
 r.failed=results.reduce((sum,[k,values])=>sum+values.filter(x=>violates(x,r.m.rules[k])).length,0);
 const requiredFail=results.some(([k,values])=>r.m.rules[k].required&&values.some(x=>violates(x,r.m.rules[k])));
 const id=Date.now()*10+r.slot;
 data.reports.unshift({...clone(r),id,outcome:failure?'异常':requiredFail?'不通过':'通过'});
 simLog('RX',r.slot,failure?'试验异常 · '+failure:'试验完成 · '+(requiredFail?'不通过':'通过'),1);save();
}
function stopBatch(r,reason){
 if(!active(r))return;
 for(const other of runs.values())if(other.batch===r.batch)finish(other,other===r?reason:'同批次停止：'+reason);
}
function tick(){
 let changed=false;
 for(const r of runs.values()){
  if(!active(r))continue;
  changed=true;
  if(r.state==='准备中'){r.state='执行中';simLog('RX',r.slot,'启动确认 · 模拟',1);continue;}
  if(r.cooldown){r.cooldown--;continue;}
  let round=r.rounds[r.completed];
  if(!round){round=simulateRound(r);r.rounds.push(round);}
  const keys=Object.keys(round),pending=keys.filter(k=>!round[k].length);
  if(r.c.mode==='STEP_UP'){
   const {start,max,step}=r.c;
   const sampleMv=Math.round(sample(r,pending[0]||'releaseV',0)*1000);
   r.voltage=(pending[0]==='pickupV'?Math.min(max,start+Math.ceil(Math.max(0,sampleMv-start)/step)*step):Math.min(max,sampleMv))/1000;
  }
  else r.voltage=r.c.voltage/1000;
  const chunk=r.c.mode==='STEP_UP'?1:3;
  pending.slice(0,chunk).forEach(k=>{round[k]=Array.from({length:groupCount(r.m,k)},(_,i)=>sample(r,k,i));});
  r.stage++;
  if(pending.length)simLog('RX',r.slot,'测量上报 · '+pending.slice(0,chunk).map(k=>defs[k][0]).join('、'),2);
  if(pending.length<=chunk){r.completed++;if(r.completed>=r.total)finish(r);else r.cooldown=Math.min(2,Math.floor(r.c.delay/1000));}
 }
 if(!changed)return;
 if(page==='measurement'&&!reportId){paint();const list=$('round-list');if(list)list.scrollTop=list.scrollHeight;}
 if(page==='logs'&&follow&&!$('log-input')?.matches(':focus-within'))paint();
 if(page==='workbench'&&document.activeElement?.tagName!=='SELECT')paint();
 if(page==='home')paint();
}
function limit(k,rule){const {min,max}=rule;const u=defs[k][1];if(min===''&&max==='')return '—';if(min!==''&&max!=='')return min===max?min+' '+u:min+' ～ '+max+' '+u;return (min!==''?'≥ '+min:'≤ '+max)+' '+u;}
function valueCell(r,round,k,i){const v=round[k]?.[i];if(v===undefined)return '<span class="muted">—</span>';const bad=violates(v,r.m.rules[k]);return '<span class="'+(bad?'fail':'pass')+'" title="'+esc(limit(k,r.m.rules[k]))+'" aria-label="'+esc(v.toFixed(3)+' '+defs[k][1]+(bad?' 超限':' 正常'))+'">'+v.toFixed(3)+'</span>';}
function roundGrid(r,round){
 const keys=metricKeys(r.m,r.c),groups=Array.from({length:r.m.pairs},(_,i)=>'G'+(i+1));
 const measures=(heading,prefix)=>{const ks=keys.filter(k=>k.startsWith(prefix));return ks.length?panel(heading,table(['指标',...groups],ks.map(k=>tr([esc(defs[k][0]),...groups.map((_,i)=>valueCell(r,round,k,i))])),'metrics')):'';};
 const coil=keys.filter(k=>['power','resistance'].includes(k));
 const contacts=r.m.type.includes('CO')?['NC','NO']:r.m.type.includes('NC')?['NC']:['NO'];
 return '<div class="grid two measure-grid">'+(coil.length?panel('线圈',table(['指标','实测值','标准范围'],coil.map(k=>tr([esc(defs[k][0]),valueCell(r,round,k,0)+' '+defs[k][1],esc(limit(k,r.m.rules[k]))])),'metrics')):'')+
 (keys.includes('contact')?panel('接触电阻（mΩ）',table(['触点',...groups],contacts.map((key,j)=>tr([key,...groups.map((_,i)=>valueCell(r,round,'contact',j*r.m.pairs+i))])),'metrics')):'')+measures('吸合时序（ms）','pickup')+measures('释放时序（ms）','release')+'</div>';
}
function stepDetails(r){const round=r.rounds[0]||{}, keys=metricKeys(r.m,r.c);
 return '<div class="grid three">'+keys.map(k=>panel(defs[k][0],'<div class="voltage"><div class="big">'+valueCell(r,round,k,0)+' V</div><small>'+esc(limit(k,r.m.rules[k]))+'</small></div>')).join('')+'</div>'+
 panel('步进执行',table(['指标','实测值（V）','标准范围'],keys.map(k=>tr([esc(defs[k][0]),valueCell(r,round,k,0),esc(limit(k,r.m.rules[k]))])),'metrics')+
 kv([['扫描参数',parameter(r.c)],['当前模拟电压',r.voltage.toFixed(3)+' V']]),'gap');
}
function measurement(){const r=reportId?byId('reports',reportId):runs.get(slot);if(!r)return empty('暂无测量记录。');
 const aging=r.c.mode==='AGING',rounds=r.rounds.length?r.rounds:[{}];
 return '<div class="stack">'+panel('',row('<h2>工位 '+two(r.slot)+' · '+esc(r.m.name)+' · '+esc(modes[r.c.mode])+'</h2>'+badge(reportId?r.outcome:r.state,active(r)?'live':r.failure?'fail':'pass'),'spread')+
 row('<small>DUT '+esc(r.serial)+'</small>'+(active(r)?badge('实时更新','live'):'')+(r.failure?'<span class="fail">'+esc(r.failure)+'</span>':'')))+
 (aging?panel('',row('<strong>已完成 '+r.completed+' / '+r.total+' 轮</strong><span class="muted">'+(active(r)?'第 '+Math.min(r.completed+1,r.total)+' 轮进行中':'')+'</span>','spread')+'<progress class="progress" value="'+r.completed+'" max="'+r.total+'"></progress>'):'')+
 (r.c.mode==='STEP_UP'?stepDetails(r):'<div class="round-list" id="round-list">'+rounds.map((round,i)=>'<article class="panel round-card '+(aging&&active(r)&&i===r.completed?'active':'')+'">'+(aging?'<h3>第 '+(i+1)+' 轮'+(i===r.completed&&active(r)?' · 进行中':'')+'</h3>':'')+roundGrid(r,round)+'</article>').join('')+'</div>')+
 '<div class="actions savebar">'+(reportId?button('打印 / 保存 PDF','print','',{glyph:'action-export'}):button('校验报告','route','reports',{glyph:'tab-report'}))+button('关闭','close-measure')+'</div></div>';
}
function reports(){const f=filters.reports;
 const matches=data.reports.filter(r=>(!f.q||String(r.id).includes(f.q)||r.serial.includes(f.q))&&(!f.batch||r.batch.includes(f.batch))&&(!f.model||r.m.id===Number(f.model))&&(!f.outcome||r.outcome===f.outcome)&&(!f.from||f.from<=localDate(r.epoch))&&(!f.to||f.to>=localDate(r.epoch)));
 return '<div class="grid split">'+panel('报告查询','<form class="stack" data-form="report-filter">'+field('报告编号 / DUT','q',f.q)+field('批次号','batch',f.batch)+select('型号','model',f.model,[['','全部型号'],...options('models')])+select('结果','outcome',f.outcome,[['','全部结果'],...['通过','不通过','异常'].map(x=>[x,x])])+
 '<div class="field-row">'+field('起始日期','from',f.from,{type:'date'})+field('结束日期','to',f.to,{type:'date'})+'</div>'+row(button('查询','','',{submit:true,tone:'primary'})+button('重置','filter-reset','reports'))+'</form>')+
 panel('报告列表（'+matches.length+' 条）',matches.length?'<div class="stack">'+matches.map(r=>'<article class="card">'+row('<h3>报告编号 '+r.id+'</h3>'+badge(r.outcome,r.outcome==='通过'?'pass':'fail'),'spread')+
 kv([['批次',r.batch],['型号 / 案例',r.m.code+' / '+r.c.name],['DUT SN',r.serial],['校验时间',r.started+'　→　'+r.ended],['执行记录',r.c.mode==='AGING'?r.completed+' / '+r.total+' 轮':r.state]])+
 '<div class="actions gap">'+button('详情','report',r.id,{glyph:'action-view'})+button('PDF','report-print',r.id,{glyph:'action-export'})+button('删除','report-delete',r.id,{glyph:'action-delete',tone:'danger'})+'</div></article>').join('')+'</div>':empty('暂无符合条件的报告，完成模拟试验后将自动生成。'))+'</div>';
}
function localDate(time){const d=new Date(time);return d.getFullYear()+'-'+two(d.getMonth()+1)+'-'+two(d.getDate());}

function models(){
 const f=filters.models, list=data.models.filter(m=>(!f.q||(m.code+' '+m.name+' '+m.brand).toLowerCase().includes(f.q.toLowerCase()))&&(!f.voltage||m.voltage===f.voltage)&&(!f.pairs||m.pairs===Number(f.pairs)));
 if(!modelDraft&&!list.some(m=>m.id===modelId))modelId=list[0]?.id;
 const m=modelDraft||byId('models',modelId), voltages=[...new Set(['DC24V','DC48V','DC110V','DC220V','AC24V','AC110V','AC220V',...data.models.map(m=>m.voltage)])];
 const controls='<form class="model-filter" data-form="model-filter">'+field('型号','q',f.q,{placeholder:'搜索型号',compact:true})+'<div class="model-filter-options">'+select('额定电压','voltage',f.voltage,[['','全部电压'],...voltages.map(x=>[x,x])])+select('触点','pairs',f.pairs,[['','全部触点'],...Array.from({length:8},(_,i)=>[i+1,(i+1)+' 对'])])+
 button('查询','','',{submit:true})+'</div></form>';
 const listUI=list.map(x=>'<article class="card model-entry '+(x.id===modelId?'active':'')+'"><button class="model-pick" data-action="model-select" data-value="'+x.id+'" aria-pressed="'+(x.id===modelId)+'"><strong>'+esc(x.code)+'</strong><small>'+esc(x.brand+' · '+x.voltage+' · '+x.pairs+' 对触点')+'</small></button>'+
 row(button('编辑型号','model-edit',x.id,{glyph:'action-edit',only:true})+button('删除型号','model-delete',x.id,{glyph:'action-delete',only:true,tone:'danger'}),'end')+'</article>').join('');
 let details=empty('暂无可预览型号');
 if(m)details=modelEditor(m,voltages,Boolean(modelDraft));
 return '<div class="grid model-layout">'+panel('',row('<h2>型号列表 <small>（'+list.length+' 条）</small></h2>'+button('新增型号','model-new'),'spread model-list-heading')+controls+'<div class="model-entries">'+(listUI||empty('暂无匹配型号'))+'</div>','model-list')+details+'</div>';
}
function modelEditor(m,voltages,editing){
 let content;
 if(modelTab==='basic')content='<div class="field-row">'+field('型号','code',m.code,{required:true})+field('显示名称','name',m.name,{required:true})+field('制造商','brand',m.brand)+select('额定电压','voltage',m.voltage,voltages.map(v=>[v,v]))+select('触点对数','pairs',m.pairs,Array.from({length:8},(_,i)=>[i+1,(i+1)+' 对']))+select('触点类型','type',m.type,['转换触点（CO）','常开（NO）','常闭（NC）'].map(v=>[v,v]))+'</div><label class="field gap">备注<textarea name="notes">'+esc(m.notes)+'</textarea></label>';
 else if(modelTab==='metrics')content=table(['指标','单位','下限','上限','启用','必测'],[...ratedKeys,...stepKeys].map(k=>{
  const r=m.rules[k],name=defs[k][0];return tr([name,defs[k][1],field(name+'下限','min-'+k,r.min,{type:'number',step:'any',placeholder:'—',compact:true}),field(name+'上限','max-'+k,r.max,{type:'number',step:'any',placeholder:'—',compact:true}),check(name+'启用','en-'+k,r.enabled,true),check(name+'必测','req-'+k,r.required,true)]);
 }),'model-metric-table');
 else content='<div class="stack">'+(data.cases.map(c=>check(c.name+' · '+c.version,'link-'+c.id,m.cases.includes(c.id))).join('')||empty('暂无测试案例'))+'</div>';
 const actions=editing?button('取消','model-cancel')+button('保存','','',{tone:'primary',glyph:'check',submit:true}):button('编辑型号','model-edit',m.id,{glyph:'action-edit',tone:'primary'});
 return panel(m.id?(editing?'编辑型号 · ':'型号预览 · ')+m.code:'新增型号',tabs([['basic','基本信息'],['metrics','测试项目'],['links','关联案例']],modelTab,'model-tab')+
 '<form'+(editing?' data-form="model"':'')+'><fieldset class="model-fields"'+(editing?'':' disabled')+' aria-label="'+(editing?'型号编辑字段':'型号只读字段')+'">'+content+'</fieldset><div class="actions savebar">'+actions+'</div></form>','model-details');
}
function captureModel(form){const f=new FormData(form),m=modelDraft;
 if(modelTab==='basic')Object.assign(m,{code:f.get('code').trim(),name:f.get('name').trim(),brand:f.get('brand').trim(),voltage:f.get('voltage'),pairs:Number(f.get('pairs')),type:f.get('type'),notes:f.get('notes')});
 if(modelTab==='metrics')for(const [k,r] of Object.entries(m.rules)){const min=f.get('min-'+k),max=f.get('max-'+k);Object.assign(r,{min:min===''?'':Number(min),max:max===''?'':Number(max),enabled:f.has('en-'+k),required:f.has('en-'+k)&&f.has('req-'+k)});}
 if(modelTab==='links')m.cases=data.cases.filter(c=>f.has('link-'+c.id)).map(c=>c.id);
}
function cases(){
 const f=filters.cases, list=data.cases.filter(c=>(!f.q||(c.name+' '+c.desc).includes(f.q))&&(f.enabled===''||c.enabled===(f.enabled==='1')));
 if(!caseDraft&&!list.some(c=>c.id===caseId))caseId=list[0]?.id;
 const selected=caseDraft||byId('cases',caseId);
 const items=list.map(c=>{
  const linked=data.models.filter(m=>m.cases.includes(c.id)).map(m=>m.code).join('、');
  const current=c.id===caseId;
  const version=/^v/i.test(c.version)?c.version:'v'+c.version;
  return '<article class="card model-entry '+(current?'active':'')+'"><button type="button" class="model-pick" data-action="case-detail" data-value="'+c.id+'" aria-pressed="'+current+'"><strong>'+esc(c.name)+'</strong><small>'+esc(version+' · '+(linked||'未关联型号'))+'</small>'+badge(c.enabled?'启用':'停用',c.enabled?'pass':'idle')+'</button>'+
   row(button('编辑案例','case-edit',c.id,{glyph:'action-edit',only:true})+button('删除案例','case-delete',c.id,{glyph:'action-delete',only:true,tone:'danger'}),'end')+'</article>';
 });
 const heading=row('<h2>案例列表 <small>（'+list.length+' 条）</small></h2>'+button('新增案例','case-new'),'spread model-list-heading');
 const filter='<form class="model-filter" data-form="case-filter">'+field('搜索案例','q',f.q,{placeholder:'请输入案例名称',compact:true})+
 '<div class="case-filter-line">'+select('状态','enabled',f.enabled,[['','全部状态'],['1','启用'],['0','停用']])+button('查询','','',{submit:true})+'</div>'+
 row(button('导入 XML','case-import')+button('下载模板','case-template','',{glyph:'action-export'}),'end')+'</form>';
 return '<div class="grid model-layout">'+panel('',heading+filter+'<div class="model-entries">'+(items.join('')||empty('暂无匹配案例'))+'</div>','model-list')+
 (selected?caseEditor(selected,Boolean(caseDraft)):panel('',empty('暂无可预览案例'),'model-details'))+'</div>';
}
function caseEditor(c,editing){const step=c.mode==='STEP_UP';
 const actions=editing?button('取消','case-cancel')+button('保存','','',{tone:'primary',submit:true}):button('下载 XML','case-download',c.id,{glyph:'action-export'})+button('编辑案例','case-edit',c.id,{tone:'primary',glyph:'action-edit'});
 return panel(c.id?(editing?'编辑案例 · ':'案例预览 · ')+c.name:'新增案例','<form'+(editing?' data-form="case"':'')+'><fieldset class="model-fields case-fields"'+(editing?'':' disabled')+'><div class="field-row">'+field('案例名称','name',c.name,{required:true})+field('版本','version',c.version,{required:true})+
 select('执行模式','case-mode',c.mode,Object.entries(modeNames))+'</div><label class="field">描述<textarea name="desc">'+esc(c.desc)+'</textarea></label>'+field('XML 范围说明','scope',c.scope)+
 '<div class="field-row">'+(step?field('起始电压（mV）','start',c.start,{type:'number',min:0,max:60000,required:true})+field('最高电压（mV）','max',c.max,{type:'number',min:1,max:60000,required:true})+field('步长（mV）','step',c.step,{type:'number',min:1,max:60000,required:true}):
 field('额定电压（mV）','voltage',c.voltage,{type:'number',min:1,max:60000,required:true})+
 (c.mode==='AGING'?field('轮次','count',c.count,{type:'number',min:1,max:100,required:true})+field('轮间隔（ms）','delay',c.delay,{type:'number',min:0,max:120000,required:true}):''))+'</div>'+
 row(check('启用','enabled',c.enabled)+(editing?button('选择 XML','case-import','draft')+(c.xml?button('清除附加 XML','case-clear-xml'):''):'')+'<small>'+esc(c.file||'XML 文件：无')+'</small>')+
 '</fieldset><div class="actions savebar">'+actions+'</div></form>','model-details case-details');
}
function captureCase(form){const f=new FormData(form);for(const k of ['name','version','desc','scope'])caseDraft[k]=f.get(k).trim();
 for(const key of ['voltage','count','delay','start','max','step'])if(f.has(key)&&f.get(key)!=='')caseDraft[key]=Number(f.get(key));caseDraft.enabled=f.has('enabled');}
function caseConfigValid(c){return c.mode==='STEP_UP'?c.start<c.max&&c.step>0&&c.step<=c.max-c.start:c.voltage>0&&(c.mode!=='AGING'||c.count>=1&&c.count<=100&&c.delay>=0);}
function parseXml(content){
 if(content.length>1024*1024||/<!DOCTYPE/i.test(content))throw Error('仅支持 1 MB 以内的 TCGL XML 文件。');
 const doc=new DOMParser().parseFromString(content,'application/xml'),root=doc.documentElement;
 if(doc.querySelector('parsererror')||root.tagName!=='TCGL')throw Error('XML 格式错误，根元素应为 TCGL。');
 const h=root.querySelector(':scope > Header'),r=root.querySelector(':scope > RelayTestRule');
 const mode=r?.getAttribute('mode')||'RATED';if(!modes[mode])throw Error('无法识别 RelayTestRule 测试模式。');
 const c={...clone(baseCases.find(x=>x.mode===mode)),id:0,xml:content};
 c.name=h?.getAttribute('name')||'未命名';c.version=h?.getAttribute('tcVersion')||'1.0';c.desc=h?.getAttribute('desc')||'';c.scope=h?.getAttribute('scope')||'';
 const attrs={ratedVoltageMv:'voltage',cycleCount:'count',cycleDelayMs:'delay',startVoltageMv:'start',maxVoltageMv:'max',stepVoltageMv:'step'};
 for(const [a,k] of Object.entries(attrs))if(r?.hasAttribute(a)){const n=Number(r.getAttribute(a));if(!Number.isInteger(n)||n<0)throw Error('XML 执行参数无效：'+a);c[k]=n;}
 if(!caseConfigValid(c))throw Error('XML 执行参数不在原型支持范围内。');return c;
}
function xmlFor(c){
 const doc=new DOMParser().parseFromString(c.xml||CASE_XML[c.mode],'application/xml'),root=doc.documentElement;
 const ensure=tag=>{let n=root.querySelector(':scope > '+tag);if(!n){n=doc.createElement(tag);root.append(n);}return n;};
 const h=ensure('Header'),r=ensure('RelayTestRule');
 for(const [k,v] of Object.entries({name:c.name,tcVersion:c.version,desc:c.desc,scope:c.scope}))h.setAttribute(k,v);
 for(const name of ['ratedVoltageMv','cycleCount','cycleDelayMs','startVoltageMv','maxVoltageMv','stepVoltageMv'])r.removeAttribute(name);
 const params=c.mode==='STEP_UP'?{startVoltageMv:c.start,maxVoltageMv:c.max,stepVoltageMv:c.step}:c.mode==='AGING'?{ratedVoltageMv:c.voltage,cycleCount:c.count,cycleDelayMs:c.delay}:{ratedVoltageMv:c.voltage};
 for(const [k,v] of Object.entries({mode:c.mode,...params}))r.setAttribute(k,v);
 return new XMLSerializer().serializeToString(doc);
}
function download(name,type,content){const url=URL.createObjectURL(new Blob([content],{type})),a=document.createElement('a');a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);}
function importXml(intoDraft){
 const input=document.createElement('input');input.type='file';input.accept='.xml,application/xml,text/xml';
 input.addEventListener('change',async()=>{if(!input.files[0])return;try{const c=parseXml(await input.files[0].text());c.file=input.files[0].name;
 if(intoDraft&&caseDraft)c.id=caseDraft.id;caseDraft=c;paint();notify('XML 已读入，确认后保存案例。');}catch(error){notify(error.message);}});
 input.click();
}

const settingGroups=[
 ['设备通信',[['port','TCP监听端口',1,65535]]],
 ['程控电源',[['com','共享电源串口'],['baud','程控电源波特率',['9600','19200','38400','57600','115200']],['tolerance','到压容差（V）',.001,5,.001],['timeout','到压超时（ms）',1000,120000],['poll','读压周期（ms）',50,5000],['samples','连续稳定次数',1,20]]],
 ['报告存储',[['reports','报告输出目录']]],
 ['应用行为',[['autoLogin','自动登录',true],['language','界面语言',[['zh_CN','简体中文'],['en_US','英语']]],['theme','主题名称',[['dark_industrial','深色工业'],['light','浅色']]]]]
];
function settingField([key,label,min,max,step]){const v=data.settings[key];
 if(Array.isArray(min))return select(label,key,v,min.map(x=>Array.isArray(x)?x:[x,x]));
 if(min===true)return check(label,key,v);
 return field(label,key,v,min===undefined?{required:true}:{type:'number',required:true,min,max,step:step||1});
}
function settings(){
 const navigation=row([['run','运行配置','home-gear'],['users','用户管理','nav-users'],['info','系统信息','nav-about']].map(([value,label,glyph])=>button(label,'settings-tab',value,{glyph,tone:value===settingsTab?'selected':''})).join(''),'tab-row settings-tabs');
 if(settingsTab==='run'){
  const [[communication,commFields],[power,powerFields],[reports,reportFields],[behavior,behaviorFields]]=settingGroups;
  return navigation+'<form data-form="settings" class="settings-form"><div class="stack settings-scroll"><div class="grid settings-columns"><div class="stack">'+
   settingsPanel(communication,'device-network',commFields,'','修改后重启软件生效')+
   settingsPanel(reports,'action-folder',reportFields)+
   settingsPanel(behavior,'home-gear',behaviorFields)+
   '</div>'+settingsPanel(power,'device-power',powerFields,'所有工位共用一台程控电源')+'</div></div>'+
   '<div class="actions settings-actions">'+button('保存设置','','',{tone:'primary',submit:true})+'</div></form>';
 }
 if(settingsTab==='info')return navigation+systemInformation();
 if(userDraft)return navigation+panel(userDraft.id?'编辑用户':'添加用户','<form class="stack" data-form="user"><div class="field-row">'+field('账号','name',userDraft.name,{required:true})+field('显示名称','display',userDraft.display,{required:true})+select('角色','role',userDraft.role,['管理员','操作员'].map(v=>[v,v]))+
 '</div><div class="actions">'+button('取消','user-cancel')+button('保存','','',{tone:'primary',submit:true})+'</div></form>');
 return navigation+panel('',row('<h3>用户管理</h3>'+button('添加用户','user-new','',{tone:'primary'}),'spread')+
 '<div class="gap">'+table(['账号','显示名称','角色','最近登录','操作'],data.users.map(u=>tr([esc(u.name),esc(u.display),badge(u.role,'live'),esc(u.last||'—'),u.id===1?badge('内置账号','idle'):row(button('编辑','user-edit',u.id,{glyph:'action-edit',only:true})+button('删除','user-delete',u.id,{glyph:'action-delete',only:true,tone:'danger'}))])))+'</div>');
}
function systemInformation(){
 const entries=[
  ['系统名称',title],['版本','V2.0'],['运行环境','HTML 浏览器原型'],['渲染尺寸',window.innerWidth+' × '+window.innerHeight],
  ['数据库路径',data.settings.db],['XML 模板路径',data.settings.templates],['报告输出目录',data.settings.reports],['存储方式','浏览器本地存储']
 ];
 return panel('','<h3 class="row">'+icon('nav-about')+'系统信息</h3><dl class="system-info-list">'+entries.map(([label,value],index)=>
  '<div class="system-info-row"><dt>'+esc(label)+'</dt><dd'+(index===3?' id="system-viewport"':'')+'>'+esc(value||'—')+'</dd></div>').join('')+'</dl>','system-info');
}
function settingsPanel(title,glyph,items,hint='',note=''){
 const body=items.map(item=>item[0]==='reports'
  ?'<div class="settings-path">'+settingField(item)+button('浏览','settings-browse')+'</div>'
  :settingField(item)).join('');
 return '<section class="panel settings-panel"><h3>'+icon(glyph)+esc(title)+(hint?'<small>'+icon('nav-about')+esc(hint)+'</small>':'')+'</h3>'+
 '<div class="settings-fields">'+body+(note?'<p class="row muted">'+icon('nav-about')+esc(note)+'</p>':'')+'</div></section>';
}
function logs(){
 const tab=tabs([['packets','协议报文'],['connections','连接日志']],logTab,'log-tab');
 const options=data.stations.map(s=>[s.n,'工位 '+two(s.n)]);
 const current=packets.find(x=>x.id===selectedLog);
 const toolbar=row(button('清空','log-clear','',{glyph:'action-delete'})+button('跟随最新','log-follow','',{tone:follow?'selected':''}),'end gap');
 if(logTab==='connections')return tab+panel('连接日志',events.length?table(['时间','工位','事件'],events.slice().reverse().map(e=>tr([esc(e.time),two(e.slot),esc(e.event)]))):empty('暂无连接事件。可在工作台模拟工位连接或断开。'))+toolbar;
 return tab+'<div class="grid split">'+panel('协议报文',packets.length?'<div class="list">'+table(['时间','方向','工位','长度','摘要'],packets.slice().reverse().map(p=>tr([esc(p.time),badge(p.direction,p.direction==='RX'?'pass':'live'),two(p.slot),String(p.hex.split(' ').length),button(p.summary,'log-select',p.id)],p.id===selectedLog?'picked':'')))+'</div>':empty('暂无协议报文。启动模拟试验即可产生报文。'))+
 '<div class="stack">'+panel('报文详情（只读）',current?kv([['时间',current.time],['方向',current.direction],['工位',two(current.slot)],['摘要',current.summary]])+'<pre class="hex" aria-label="完整 HEX">'+esc(current.hex)+'</pre>':empty('请选择一条报文。'))+
 panel('模拟发送','<form class="toolbar" id="log-input" data-form="hex">'+select('工位','station',slot,options)+field('HEX 报文','hex','',{required:true,placeholder:'例如 BA 01 00 00'})+button('发送','','',{tone:'primary',submit:true})+'</form>')+toolbar+'</div></div>';
}
function validateModel(){
 if(!modelDraft.code||!modelDraft.name)return '型号和显示名称不能为空。';
 if(data.models.some(m=>m.id!==modelDraft.id&&m.code.toLowerCase()===modelDraft.code.toLowerCase()))return '型号编码已存在。';
 if(Object.values(modelDraft.rules).some(r=>r.min!==''&&r.max!==''&&Number(r.min)>Number(r.max)))return '指标下限不能大于上限。';
 return '';
}
const actions={
 route:v=>{if(v==='reports')reportId=null;route(v);},
 logout:()=>{account='';try{sessionStorage.removeItem('jdqjy-prototype-account');}catch{}route('login');},
 'bench-mode':v=>{mode=v;paint();},
 config:v=>{slot=Number(v);if(active(runs.get(slot)))return notify('试验执行中，无法更改配置。');configDraft=clone(station(slot));route('config');},
 measure:v=>{slot=Number(v);reportId=null;reportBack='workbench';route('measurement');if($('round-list'))$('round-list').scrollTop=$('round-list').scrollHeight;},
 'close-measure':()=>{const back=reportId?'reports':reportBack;reportId=null;route(back);},
 start,
 stop:()=>{stopBatch(runs.get(slot),'操作员停止试验');paint();},
 fault:v=>{stopBatch(runs.get(Number(v)),'模拟采集异常');paint();},
 online:v=>{const s=station(v);s.online=!s.online;if(!s.online)stopBatch(runs.get(s.n),'工位连接断开');events.push({slot:s.n,time:clock(),event:s.online?'模拟连接已建立':'模拟连接已断开'});save();render();},
 report:v=>{reportId=Number(v);route('measurement');},
 'report-print':v=>{actions.report(v);requestAnimationFrame(()=>window.print());},
 print:()=>window.print(),
 'report-delete':v=>{if(confirm('删除这份模拟校验报告？')){data.reports=data.reports.filter(r=>r.id!==Number(v));save();paint();}},
 'filter-reset':v=>{for(const k of Object.keys(filters[v]))filters[v][k]='';paint();},
 'model-select':v=>{modelDraft=null;modelId=Number(v);paint();},
 'model-edit':v=>{if(modelId!==Number(v))modelTab='basic';modelId=Number(v);modelDraft=clone(byId('models',v));paint();},
 'model-new':()=>{modelDraft={id:0,code:'',name:'',brand:'',voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:makeRules('','',''),cases:[]};modelTab='basic';paint();},
 'model-tab':v=>{if(modelDraft)captureModel(document.querySelector('[data-form="model"]'));modelTab=v;paint();},
 'model-cancel':()=>{modelDraft=null;paint();},
 'model-delete':v=>{const id=Number(v);if(data.stations.some(s=>s.model===id))return notify('该型号仍有工位在使用，请先调整工位配置。');if(confirm('删除该型号和关联规则？')){data.models=data.models.filter(m=>m.id!==id);modelDraft=null;save();paint();}},
 'case-detail':v=>{caseId=Number(v);caseDraft=null;paint();},
 'case-edit':v=>{caseId=Number(v);caseDraft=clone(byId('cases',v));paint();},
 'case-new':()=>{caseId=null;caseDraft={...clone(baseCases[0]),id:0,name:'',desc:'',scope:''};paint();},
 'case-cancel':()=>{caseDraft=null;paint();},
 'case-clear-xml':()=>{captureCase(document.querySelector('[data-form="case"]'));delete caseDraft.xml;delete caseDraft.file;paint();},
 'case-import':v=>importXml(v==='draft'),
 'case-download':v=>{const c=byId('cases',v);download(c.name+'.xml','application/xml;charset=utf-8',xmlFor(c));},
 'case-template':()=>download('测试案例模板.xml','application/xml;charset=utf-8',xmlFor({...baseCases[0],name:'测试案例模板',desc:'',scope:''})),
 'case-delete':v=>{const id=Number(v);if(data.stations.some(s=>s.caseId===id))return notify('该案例仍有工位在使用，请先调整工位配置。');if(confirm('删除该测试案例和型号关联？')){data.cases=data.cases.filter(c=>c.id!==id);for(const m of data.models)m.cases=m.cases.filter(c=>c!==id);save();paint();}},
 'settings-tab':v=>{settingsTab=v;userDraft=null;paint();},
 'settings-browse':async()=>{
  const field=document.querySelector('[data-form="settings"] input[name="reports"]');
  if(!window.showDirectoryPicker){field.focus();return notify('当前浏览器支持手动输入报告目录。');}
  try{const directory=await window.showDirectoryPicker();if(field.isConnected)field.value=directory.name;}
  catch(error){if(error.name!=='AbortError'){field.focus();notify('请手动输入报告目录。');}}
 },
 'user-new':()=>{userDraft={id:0,name:'',display:'',role:'操作员'};paint();},
 'user-edit':v=>{userDraft=clone(byId('users',v));paint();},
 'user-cancel':()=>{userDraft=null;paint();},
 'user-delete':v=>{if(confirm('删除该原型用户？')){data.users=data.users.filter(u=>u.id!==Number(v));save();paint();}},
 'log-tab':v=>{logTab=v;paint();},
 'log-select':v=>{selectedLog=v;follow=false;paint();},
 'log-follow':()=>{follow=!follow;if(follow)selectedLog=packets.at(-1)?.id;paint();},
 'log-clear':()=>{packets.length=0;events.length=0;selectedLog=null;paint();}
};
const forms={
 login:f=>{const name=f.get('name').trim(),u=data.users.find(u=>u.name===name);
 if(!u||f.get('password')!=='admin123'){document.querySelector('.error').textContent='账号或密码错误。演示账号为 admin。';return;}
 account=name;u.last=stamp();save();try{sessionStorage.setItem('jdqjy-prototype-account',name);if(f.has('remember'))localStorage.setItem('jdqjy-remember-account',name);else localStorage.removeItem('jdqjy-remember-account');}catch{}route('home');},
 config:f=>{const s=station(slot),m=byId('models',f.get('station-model')),c=byId('cases',f.get('station-case')),serial=f.get('serial').trim();
 if(active(runs.get(slot))||!m||!c?.enabled||!m.cases.includes(c.id)||!serial)return notify('请选择已关联的测试案例并填写 DUT 序列号。');
 if(!metricKeys(m,c).length)return notify('当前型号和案例没有启用指标。');
 Object.assign(s,{model:m.id,caseId:c.id,serial});configDraft=null;save();route('workbench');notify('工位配置已保存。');},
 'model-filter':f=>{filters.models=Object.fromEntries(f);modelDraft=null;paint();},
 'case-filter':f=>{filters.cases=Object.fromEntries(f);paint();},
 'report-filter':f=>{const next=Object.fromEntries(f);if(next.from&&next.to&&next.from>next.to)return notify('结束日期不能早于起始日期。');filters.reports=next;paint();},
 model:(f,form)=>{captureModel(form);const error=validateModel();if(error)return notify(error);
 const m=modelDraft;if(!m.id){m.id=Date.now();data.models.push(m);}else data.models[data.models.findIndex(x=>x.id===m.id)]=m;
 modelId=m.id;modelDraft=null;save();paint();notify('型号、指标和案例关联已保存。');},
 case:(f,form)=>{captureCase(form);const c=caseDraft;if(!c.name||!c.version||!caseConfigValid(c))return notify('案例名称、版本或执行参数无效。');
 if(data.cases.some(x=>x.id!==c.id&&x.name===c.name&&x.version===c.version))return notify('同名同版本案例已存在。');
 if(!c.id){c.id=Date.now();data.cases.push(c);}else data.cases[data.cases.findIndex(x=>x.id===c.id)]=c;
 caseId=c.id;caseDraft=null;save();paint();notify('测试案例已保存。');},
 settings:f=>{const next={...data.settings};for(const [,items] of settingGroups)for(const [key,,type] of items){const value=f.get(key);next[key]=type===true?f.has(key):typeof type==='number'?Number(value):value.trim();if(value!==null&&!String(value).trim())return notify('请填写所有运行配置。');}
 data.settings=next;save();render();notify('设置已保存到浏览器。');},
 user:f=>{const name=f.get('name').trim(),display=f.get('display').trim();
 if(!name||!display||data.users.some(u=>u.name===name&&u.id!==userDraft.id))return notify('账号重复或信息为空。');
 const u={...userDraft,name,display,role:f.get('role')};if(!u.id){u.id=Date.now();data.users.push(u);}else data.users[data.users.findIndex(x=>x.id===u.id)]=u;
 userDraft=null;save();paint();notify('原型用户已保存。');},
 hex:f=>{const compact=f.get('hex').replace(/\s/g,'').toUpperCase();if(!/^(?:[A-F0-9]{2}){1,512}$/.test(compact))return notify('请输入最多 512 字节的完整 HEX。');
 const n=Number(f.get('station'));appendLog('TX',n,'手动报文 · 模拟',compact.match(/../g).join(' '));if(!follow)selectedLog=packets.at(-1).id;paint();notify('已写入本地模拟通信日志。');}
};
document.addEventListener('click',e=>{const target=e.target.closest('[data-action]');if(target&&!target.disabled)actions[target.dataset.action]?.(target.dataset.value);});
document.addEventListener('submit',e=>{const handler=forms[e.target.dataset.form];if(!handler)return;e.preventDefault();handler(new FormData(e.target),e.target);});
document.addEventListener('input',e=>{if(page==='config'&&e.target.name==='serial'){configDraft.serial=e.target.value;const destination=$('screen').querySelector('.kv dd:nth-of-type(4)');if(destination)destination.textContent=configDraft.serial||'—';}});
document.addEventListener('change',e=>{
 const {name,value}=e.target;
 if(name==='work-slot'){slot=Number(value);render();}
 if(page==='config'&&name==='station-model'){configDraft.model=Number(value);configDraft.caseId=0;paint();}
 if(page==='config'&&name==='station-case'){configDraft.caseId=Number(value);paint();}
 if(name==='case-mode'&&page==='cases'){captureCase(e.target.form);caseDraft.mode=value;delete caseDraft.xml;delete caseDraft.file;paint();}
});
window.addEventListener('hashchange',()=>{const requested=location.hash.slice(1);if(page!==requested)openRoute();});
window.addEventListener('resize',()=>{const viewport=$('system-viewport');if(viewport)viewport.textContent=window.innerWidth+' × '+window.innerHeight;});

const ICONS = {"action-delete":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M4 7h16\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\n  <path d=\"M9.5 7V5.2c0-.7.5-1.2 1.2-1.2h2.6c.7 0 1.2.5 1.2 1.2V7\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linejoin=\"round\"/>\n  <path d=\"M6.5 7l.8 11.1c.1 1 .9 1.9 2 1.9h5.4c1.1 0 1.9-.8 2-1.9L17.5 7\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linejoin=\"round\"/>\n  <path d=\"M10 11v5M14 11v5\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\n</svg>\n","action-edit":"<!-- 作者 Liangjie，2026-11-26。列表行编辑操作。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n  <path d=\"m15 5 4 4M4 20l1-5L16 4a2.8 2.8 0 0 1 4 4L9 19z\"/>\n</svg>\n","action-export":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M12 3v11m0 0 4-4m-4 4-4-4M5 15v4a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2v-4\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n</svg>\n","action-view":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M2.5 12s3.5-6 9.5-6 9.5 6 9.5 6-3.5 6-9.5 6-9.5-6-9.5-6Z\" stroke=\"#54d6ff\" stroke-width=\"1.8\"/>\n  <circle cx=\"12\" cy=\"12\" r=\"2.8\" stroke=\"#54d6ff\" stroke-width=\"1.8\"/>\n</svg>\n","check":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"14\" height=\"14\" viewBox=\"0 0 14 14\">\n  <path d=\"M3 7.2 5.7 10 11 4.4\" fill=\"none\" stroke=\"#08111f\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n</svg>\n","eye-closed":"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 20\" fill=\"none\">\r\n  <!-- 眼眶 -->\r\n  <path d=\"M2 10 C6 4 14 4 18 10 C14 16 6 16 2 10 Z\"\r\n        stroke=\"#8ea6c7\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\r\n  <!-- 瞳孔 -->\r\n  <circle cx=\"10\" cy=\"10\" r=\"3\" fill=\"#8ea6c7\"/>\r\n  <!-- 斜线：表示密码已遮盖 -->\r\n  <line x1=\"3\" y1=\"17\" x2=\"17\" y2=\"3\"\r\n        stroke=\"#ff5378\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\r\n</svg>\r\n","eye-open":"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 20\" fill=\"none\">\r\n  <!-- 眼眶：上下两段贝塞尔曲线围成杏形 -->\r\n  <path d=\"M2 10 C6 4 14 4 18 10 C14 16 6 16 2 10 Z\"\r\n        stroke=\"#8ea6c7\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\r\n  <!-- 瞳孔 -->\r\n  <circle cx=\"10\" cy=\"10\" r=\"3\" fill=\"#8ea6c7\"/>\r\n</svg>\r\n","home-arrow":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M4 12h15m-6-6 6 6-6 6\"/></svg>\r\n","home-gear":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m10 2-.7 3-1.8.8-2.7-1.6L2 7l1.6 2.7L3 12l-1 2 2 3 3-.5 2 1.5.7 3h4.6l.7-3 2-1.5 3 .5 2-3-1-2-.6-2.3L22 7l-2.8-2.8-2.7 1.6-1.8-.8-.7-3z\"/><circle cx=\"12\" cy=\"11.5\" r=\"3.2\"/></svg>\r\n","home-lab":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\r\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#37e8fb\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M9 3h6m-5 0v6l-5.3 9a2 2 0 0 0 1.7 3h11.2a2 2 0 0 0 1.7-3L14 9V3M8 15h8\"/><circle cx=\"11\" cy=\"17.5\" r=\".55\"/><circle cx=\"14.5\" cy=\"18.5\" r=\".55\"/></svg>\r\n","home-layers":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m12 2 10 5-10 5L2 7zm-10 10 10 5 10-5M2 17l10 5 10-5\"/></svg>\r\n","logout":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#ff9aae\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M10 17l5-5-5-5\"/><path d=\"M15 12H3\"/><path d=\"M21 19V5a2 2 0 0 0-2-2h-5\"/><path d=\"M14 21h5a2 2 0 0 0 2-2\"/></svg>\r\n","nav-about":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><circle cx=\"12\" cy=\"12\" r=\"10\"/><line x1=\"12\" y1=\"16\" x2=\"12\" y2=\"12\"/><line x1=\"12\" y1=\"8\" x2=\"12.01\" y2=\"8\"/></svg>\r\n","nav-config":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><line x1=\"4\" y1=\"21\" x2=\"4\" y2=\"14\"/><line x1=\"4\" y1=\"10\" x2=\"4\" y2=\"3\"/><line x1=\"12\" y1=\"21\" x2=\"12\" y2=\"12\"/><line x1=\"12\" y1=\"8\" x2=\"12\" y2=\"3\"/><line x1=\"20\" y1=\"21\" x2=\"20\" y2=\"16\"/><line x1=\"20\" y1=\"12\" x2=\"20\" y2=\"3\"/><line x1=\"1\" y1=\"14\" x2=\"7\" y2=\"14\"/><line x1=\"9\" y1=\"8\" x2=\"15\" y2=\"8\"/><line x1=\"17\" y1=\"16\" x2=\"23\" y2=\"16\"/></svg>\r\n","nav-home":"<!-- 作者 Liangjie，2026-11-26。返回主界面。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n  <path d=\"M3 10 12 3l9 7v10H3zm6 10v-7h6v7\"/>\n</svg>\n","nav-users":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M17 21v-2a4 4 0 0 0-4-4H5a4 4 0 0 0-4 4v2\"/><circle cx=\"9\" cy=\"7\" r=\"4\"/><path d=\"M23 21v-2a4 4 0 0 0-3-3.87\"/><path d=\"M16 3.13a4 4 0 0 1 0 7.75\"/></svg>\r\n","tab-relay":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><rect x=\"5\" y=\"4\" width=\"14\" height=\"16\" rx=\"2\"/><path d=\"M9 8h6\"/><path d=\"M9 12h2\"/><path d=\"M13 12h2\"/><path d=\"M9 16h2\"/><path d=\"M13 16h2\"/><path d=\"M3 8h2\"/><path d=\"M3 16h2\"/><path d=\"M19 8h2\"/><path d=\"M19 16h2\"/></svg>\r\n","tab-report":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z\"/><path d=\"M14 2v6h6\"/><path d=\"M8 17v-3\"/><path d=\"M12 17v-6\"/><path d=\"M16 17v-4\"/></svg>\r\n","tab-system":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M4 6h10\"/><path d=\"M18 6h2\"/><path d=\"M4 12h2\"/><path d=\"M10 12h10\"/><path d=\"M4 18h8\"/><path d=\"M16 18h4\"/><circle cx=\"16\" cy=\"6\" r=\"2\"/><circle cx=\"8\" cy=\"12\" r=\"2\"/><circle cx=\"14\" cy=\"18\" r=\"2\"/></svg>\r\n","tab-task":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><rect x=\"3\" y=\"5\" width=\"18\" height=\"12\" rx=\"2\"/><path d=\"M7 13h3l2-5 3 8 2-5h2\"/><path d=\"M9 21h6\"/><path d=\"M12 17v4\"/></svg>\r\n","tab-testcase":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M9 3h6l1 2h3a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2h3z\"/><path d=\"M9 3h6\"/><path d=\"m8 13 2 2 4-5\"/><path d=\"M15 15h2\"/></svg>\r\n"};
const CASE_XML = {"RATED":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <!-- Header仅用于Qt界面显示、案例检索和版本管理，不直接下发MCU。 -->\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"额定电压综合测试\"\r\n            desc=\"在24V额定电压下完成线圈、触点、吸合和释放动态测试\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <!--\r\n      RATED是单次固定电压测试，只配置ratedVoltageMv，单位mV。\r\n      测试指标由型号与案例的数据库关联配置，XML只定义执行流程。\r\n      指标上下限由Qt从数据库读取，不在本XML中重复保存。\r\n    -->\r\n    <RelayTestRule mode=\"RATED\"\r\n                   ratedVoltageMv=\"24000\"/>\r\n    <!--\r\n      Workflow用于描述跨Qt和MCU的标准执行顺序；action只供界面显示，不作为可执行协议内容。\r\n      owner=Qt表示程控电源等上位机动作，owner=MCU表示板端实时动作，Qt+MCU表示双方协同。\r\n      初始24V由Qt在任务启动前设置并确认回读稳定；随后按配置、计划、综合校验、启动顺序推进。\r\n      POWER_APPLIED(0x25)只响应任务运行期间MCU发出的POWER_REQUEST，不用于初始电压预置。\r\n    -->\r\n    <Workflow mode=\"RATED\">\r\n        <Step order=\"1\" code=\"SAFE_CHECK\" owner=\"MCU\" action=\"确认K0和NMOS断开并检查初始触点\"/>\r\n        <Step order=\"2\" code=\"SET_POWER\" owner=\"Qt\" voltageSource=\"ratedVoltageMv\" action=\"程控电源直接设置24V并使用系统保护限值\"/>\r\n        <Step order=\"3\" code=\"ARM_ACQUISITION\" owner=\"MCU\" action=\"确认外部100mA触点恒流源已就绪，并启动统一计时、ADC DMA和比较器捕获；MCU不控制恒流源启停\"/>\r\n        <Step order=\"4\" code=\"SET_K0\" owner=\"MCU\" state=\"1\" action=\"闭合K0\"/>\r\n        <Step order=\"5\" code=\"SET_NMOS\" owner=\"MCU\" state=\"1\" timestamp=\"t0\" action=\"闭合NMOS并记录线圈上电时刻\"/>\r\n        <Step order=\"6\" code=\"MEASURE_PICKUP\" owner=\"MCU\" action=\"计算线圈、4组触点、吸合断开、吸合和吸合回跳指标\"/>\r\n        <Step order=\"7\" code=\"SET_NMOS\" owner=\"MCU\" state=\"0\" timestamp=\"t2\" action=\"断开NMOS并记录线圈断电时刻\"/>\r\n        <Step order=\"8\" code=\"MEASURE_RELEASE\" owner=\"MCU\" action=\"计算释放断开、释放和释放回跳指标\"/>\r\n        <Step order=\"9\" code=\"SAFE_FINISH\" owner=\"Qt+MCU\" action=\"关闭100mA电流源、电源归零、断开K0并汇总结果\"/>\r\n    </Workflow>\r\n    <!--\r\n      channel=\"NC,NO\"会被Qt展开为channel=1和channel=2两条接触电阻配置。\r\n      MCU通过METRIC_RESULT(0x34)上报结果；物理量在协议内使用整数基础单位，避免浮点和字符串。\r\n    -->\r\n    <!-- 正常完成、停止、超时或故障均执行：MCU断开NMOS/K0，Qt将电源归零；外部触点恒流源由现场安全措施关闭。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n","AGING":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"老化测试\"\r\n            desc=\"在24V额定电压下循环吸合与释放并统计性能漂移\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <RelayTestRule mode=\"AGING\"\r\n                   ratedVoltageMv=\"24000\"\r\n                   cycleCount=\"10\"\r\n                   cycleDelayMs=\"3000\"/>\r\n    <Workflow mode=\"AGING\">\r\n        <Step \r\n              order=\"1\" \r\n              code=\"SET_POWER\" \r\n              owner=\"Qt\"\r\n              targetSource=\"ratedVoltageMv\"\r\n              action=\"任务启动前将程控电源升到24V并确认回读稳定；该初始预置不发送POWER_APPLIED\"/>\r\n        <Step order=\"2\" \r\n              code=\"SET_K0\" \r\n              owner=\"MCU\" \r\n              state=\"1\"\r\n              action=\"收到电源到位确认后闭合K0，并在整个老化试验中保持\"/>\r\n        <Cycle countSource=\"cycleCount\">\r\n            <Step order=\"3\"\r\n                  code=\"SET_NMOS\"\r\n                  owner=\"MCU\"\r\n                  state=\"1\"\r\n                  action=\"闭合NMOS，MCU内部记录线圈上电时刻\"/>\r\n            <Step order=\"4\"\r\n                  code=\"MEASURE_METRICS\"\r\n                  owner=\"MCU\"\r\n                  action=\"NMOS闭合后计算并上报本轮线圈、触点和动作时间指标\"/>\r\n            <Step order=\"5\"\r\n                  code=\"SET_NMOS\"\r\n                  owner=\"MCU\"\r\n                  state=\"0\"\r\n                  action=\"断开NMOS，MCU内部完成释放事件捕获和本轮收尾；随后进入下一轮\"/>\r\n        </Cycle>\r\n    </Workflow>\r\n  \r\n    <Statistics items=\"successRate,min,max,average,outOfLimitCount,firstFaultCycle,lastFaultCycle\"/>\r\n    <!-- CONTACT_SOURCE_OFF表示现场外部安全动作，MCU只监测恒流源，不控制其启停。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n","STEP_UP":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <!-- Header仅用于Qt界面显示、案例检索和版本管理，不直接下发MCU。 -->\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"DC24V四组转换触点步进升压测试\"\r\n            desc=\"步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <!--\r\n      STEP_UP只配置步进扫描实际需要的起始电压、最高电压和步长，单位均为mV。\r\n      测试指标由型号与案例的数据库关联配置，XML只定义执行流程。\r\n    -->\r\n    <RelayTestRule mode=\"STEP_UP\"\r\n                   startVoltageMv=\"10000\" maxVoltageMv=\"29000\"\r\n                   stepVoltageMv=\"500\"/>\r\n    <!--\r\n      Workflow描述Qt与MCU协同顺序；action只用于界面提示，不作为脚本或协议负载执行。\r\n      voltageSource/startSource/stepSource/maxSource引用RelayTestRule中的同名属性。\r\n      Qt负责程控电源步进，MCU负责K0、NMOS、ADC和触点边沿捕获。\r\n    -->\r\n    <Workflow mode=\"STEP_UP\">\r\n        <Step order=\"1\" code=\"SAFE_CHECK\" owner=\"MCU\" action=\"确认K0和NMOS断开并检查初始触点\"/>\r\n        <Step order=\"2\" code=\"SET_POWER\" owner=\"Qt\" voltageSource=\"startVoltageMv\" action=\"程控电源设置起始电压并使用系统保护限值\"/>\r\n        <Step order=\"3\" code=\"ARM_ACQUISITION\" owner=\"MCU\" action=\"启动统一计时、ADC DMA和比较器边沿捕获\"/>\r\n        <Step order=\"4\" code=\"SET_K0\" owner=\"MCU\" state=\"1\" action=\"闭合K0\"/>\r\n        <Step order=\"5\" code=\"SET_NMOS\" owner=\"MCU\" state=\"1\" action=\"闭合NMOS\"/>\r\n        <Step order=\"6\" code=\"LOOP_STEP_VOLTAGE\" owner=\"Qt+MCU\" startSource=\"startVoltageMv\" stepSource=\"stepVoltageMv\" maxSource=\"maxVoltageMv\" action=\"Qt按步长逐点升压全程至最高电压，MCU轮询触点比较器：四组全NO稳态记录AMC CH1为吸合电压；升到最高电压后保持不变，等固件发布全部指标并TEST_FINISHED后Qt才断开程控电源（无降压段时释放/保持电压valid=0）\"/>\r\n        <Step order=\"7\" code=\"CAPTURE_PICKUP_VOLTAGE\" owner=\"MCU\" action=\"四组触点全部稳定切换到NO瞬间记录AMC131M02 CH1实际线圈电压为吸合电压\"/>\r\n        <Step order=\"8\" code=\"SET_NMOS\" owner=\"MCU\" state=\"0\" action=\"释放取值完成后断开NMOS\"/>\r\n        <Step order=\"9\" code=\"CAPTURE_RELEASE_VOLTAGE\" owner=\"MCU\" action=\"降0V回落斜坡期间四组触点全部恢复NC稳态时记录AMC131M02 CH1实际线圈电压为释放电压\"/>\r\n        <Step order=\"10\" code=\"CALCULATE_HOLD_VOLTAGE\" owner=\"MCU\" formula=\"lastStableBeforeRelease\" action=\"保持电压直接取[释放电压,吸合电压]区间双帧发布\"/>\r\n        <Step order=\"11\" code=\"SAFE_FINISH\" owner=\"Qt+MCU\" action=\"电源归零、断开K0并汇总结果\"/>\r\n    </Workflow>\r\n    <!--\r\n      itemBit=2、3、4分别对应吸合电压、保持电压和释放电压，也对应metricMask的bit2至bit4。\r\n      name只供显示和数据库一致性检查；阈值及单位由Qt从数据库读取后写入0x20指标配置。\r\n      MCU以PH13下降沿/上升沿触发判定，电压取值始终来自AMC131M02 CH1线圈实测，\r\n      通过METRIC_RESULT(0x34)上报；保持电压直接取[释放,吸合]区间（通道0xFE/0xFD双帧）。\r\n    -->\r\n    <!-- 正常完成、停止、超时或故障均执行：NMOS断开、程控电源归零、K0断开。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n"};
openRoute(); setInterval(tick, 650); setInterval(updateStatus, 1000);
