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
 scope:'55.34.9.024.0040,MY4N-02-DC24',enabled:true,voltage:24000,count:mode==='AGING'?1000:1,delay:3000,start:10000,max:29000,step:500}));
const makeRules=(configured={})=>Object.fromEntries(Object.keys(defs).map(key=>{
 const [min='',max='',required=false]=configured[key]||[];
 return [key,{enabled:true,required,min,max}];
}));
const voltageRules={pickupV:['',19.2,true],holdV:[2.4,26.4,true],releaseV:[2.4,'',true]};
const finderRules=makeRules({...voltageRules,power:['',.96],pickup:['',9],release:['',5],pickupBounce:['',2,true],releaseBounce:['',4,true]});
const omronRules=makeRules({...voltageRules,power:['',.9],resistance:[540.6,731.4,true],contact:['',100,true],pickup:['',20,true],release:['',20,true]});
const defaults = {models:[
 {id:1,code:'55.34.9.024.0040',name:'Finder 55.34.9.024.0040',brand:'Finder',ratedVoltage:24,ratedCurrent:.04,enabled:true,voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:finderRules,cases:[1,2,3]},
 {id:2,code:'MY4N-02-DC24',name:'OMRON MY4N-02 DC24',brand:'OMRON',ratedVoltage:24,ratedCurrent:.0375,enabled:true,voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:omronRules,cases:[1,2,3]}
],cases:baseCases,reports:[],archives:[],users:[{id:1,name:'admin',display:'administrator',role:'管理员'},{id:2,name:'operator',display:'操作员',role:'操作员'}],
 settings:{simulation:false,archiveEnabled:true,archiveDays:30,archiveDir:'data/archive',archiveBackup:'data/archive-backup',port:6000,com:'COM9',baud:'9600',tolerance:.05,timeout:10000,poll:200,samples:3,db:'data/relay.db',templates:'data/templates',reports:'reports',theme:'dark_industrial',language:'zh_CN',lock:0,maximized:true,w:1280,h:768,pageSize:20,autoLogin:false},
 stations:Array.from({length:8},(_,i)=>({n:i+1,online:true,model:1,caseId:1,serial:'DUT-20261204-'+String(i).padStart(2,'0')}))};
const storageKey='jdqjy-v2-html-prototype-1';
let data=clone(defaults);
try {const saved=JSON.parse(localStorage.getItem(storageKey)); if(saved) data={...data,...saved,settings:{...data.settings,...saved.settings}};} catch {}
function save(){try{localStorage.setItem(storageKey,JSON.stringify(data));}catch{notify('当前浏览器限制了本地存储，本次修改仅在当前页面有效。');}}
let account = '';
try{account=sessionStorage.getItem('jdqjy-prototype-account')||'';}catch{}
let displayMode=data.settings.displayMode||'auto';
document.body.dataset.displayMode=displayMode;
let page='login',slot=1,mode='multi', modelId=null, modelTab='basic', modelDraft=null;
let caseId=null, caseDraft=null, reportId=null, reportBack='reports', settingsTab='run', userDraft=null, configDraft=null;
let logTab='packets', selectedLog=null, follow=true, noticeTimer;
const filters={models:{q:''},cases:{q:''},reports:{q:''}};
const runs=new Map(), packets=[], events=[];
let logSequence=0;
function nextBatchNumber(date=new Date()){
 const day=String(date.getFullYear())+two(date.getMonth()+1)+two(date.getDate());
 const prefix='JDQ-'+day+'-';
 const used=[...data.reports,...data.archives,...runs.values()].reduce((max,record)=>
  record.batch.startsWith(prefix)?Math.max(max,Number(record.batch.slice(prefix.length))||0):max,0);
 data.batchSequences??={};
 const next=Math.max(used,data.batchSequences[day]||0)+1;
 data.batchSequences[day]=next;
 return prefix+String(next).padStart(3,'0');
}
function migrateLegacyBatchNumbers(){
 const records=[...data.reports,...data.archives];
 const legacy=new Map();
 for(const record of records){
  const match=/^BAT-(\d+)$/.exec(record.batch);
  if(!match||legacy.has(record.batch))continue;
  const timestamp=Number(match[1]);
  const date=new Date(timestamp);
  if(!Number.isFinite(date.getTime()))continue;
  legacy.set(record.batch,{timestamp,date});
 }
 if(!legacy.size)return;
 const renamed=new Map();
 // 同一旧批次的报告和归档共用新编号，按原创建时间依次分配流水号。
 for(const [batch,{date}] of [...legacy].sort((a,b)=>a[1].timestamp-b[1].timestamp)){
  renamed.set(batch,nextBatchNumber(date));
 }
 for(const record of records){
  const replacement=renamed.get(record.batch);
  if(replacement)record.batch=replacement;
 }
 save();
}
const reportNumber=record=>record.batch.startsWith('JDQ-')?record.batch+'-'+two(record.slot):record.id??'—';
const clock=()=>new Date().toLocaleTimeString('zh-CN',{hour12:false});
const stamp=()=>new Date().toLocaleString('zh-CN',{hour12:false});
function notify(message){$('notice').textContent=message;clearTimeout(noticeTimer);noticeTimer=setTimeout(()=>$('notice').textContent='',4100);}
const extraIcons={
 'action-add':'M12 5v14M5 12h14',
 'action-search':'M16 16l4 4M18 11a7 7 0 1 1-14 0 7 7 0 0 1 14 0z',
 'action-play':'M8 5l12 7-12 7z',
 'action-stop':'M7 7h10v10H7z',
 'action-prev':'M20 12H5m6-6-6 6 6 6',
 'action-close':'m6 6 12 12M18 6 6 18',
 'action-reset':'M4 11a8 8 0 1 1 2 6m-2-6V5m0 6h6',
 'action-import':'M12 4v11m-4-4 4 4 4-4M5 16v4h14v-4',
 'action-send':'m3 4 18 8-18 8 4-8-4-8Zm4 8h14',
 'action-folder':'M3 7a2 2 0 0 1 2-2h5l2 2h7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z',
 'device-network':'M9 3h6v5H9zM3 16h6v5H3zM15 16h6v5h-6zM12 8v4m-6 4v-4h12v4',
 'device-power':'M12 3v9M7 5a9 9 0 1 0 10 0',
 'filter-up':'M6 15l6-6 6 6','filter-down':'M6 9l6 6 6-6',
 'comm-log':'M4 6h16M4 12h10m-10 6h16M17 10l3 2-3 2'
};
const buttonIcons={
 '查询':'action-search','新增型号':'action-add','新增案例':'action-add','添加':'action-add',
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
 const {type='text',required=false,min,max,step,placeholder='',compact=false,readOnly=false,minLength}=opts;
 let attr=(readOnly?' readonly':'')+(minLength?' minlength="'+minLength+'"':'')+(required?' required':'')+(min!==undefined?' min="'+min+'"':'')+(max!==undefined?' max="'+max+'"':'')+(step!==undefined?' step="'+step+'"':'');
 return '<label class="field">'+(compact?'<span class="model-sr">'+esc(label)+'</span>':esc(label))+'<input name="'+esc(name)+'" type="'+type+'" value="'+esc(value)+'" placeholder="'+esc(placeholder)+'"'+attr+'></label>';
}
function select(label,name,value,options){return '<label class="field">'+esc(label)+'<select name="'+esc(name)+'">'+options.map(([v,t])=>'<option value="'+esc(v)+'"'+(String(v)===String(value)?' selected':'')+'>'+esc(t)+'</option>').join('')+'</select></label>';}
function check(label,name,checked,compact=false,disabled=false){return '<label class="row nowrap"><input type="checkbox" name="'+esc(name)+'"'+(checked?' checked':'')+(disabled?' disabled':'')+'>'+(compact?'<span class="model-sr">'+esc(label)+'</span>':esc(label))+'</label>';}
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
const eligible=s=>{const m=byId('models',s.model),c=byId('cases',s.caseId);return s.online&&m&&m.enabled!==false&&c?.enabled&&m.cases.includes(c.id)&&metricKeys(m,c).length&&s.serial.trim()&&!active(runs.get(s.n));};
const tabs=(items,current,action)=>row(items.map(([v,t])=>button(t,action,v,{tone:v===current?'selected':''})).join(''),'tab-row');
const options=(group)=>data[group].map(x=>[x.id,x.code||x.name]);
function state(s){const r=runs.get(s.n);if(!s.online)return ['离线','idle'];if(r)return [r.state,active(r)?'live':r.state==='已完成'?'pass':'fail'];return ['就绪','pass'];}
function parameter(c){if(!c)return '—';if(c.mode==='STEP_UP')return (c.start/1000).toFixed(3)+' → '+(c.max/1000).toFixed(3)+' V · 步长 '+(c.step/1000).toFixed(3)+' V';return (c.voltage/1000).toFixed(3)+' V'+(c.mode==='AGING'?' · '+c.count+' 轮 · 间隔 '+c.delay+' ms':'');}
function route(target){if(account&&target==='login') target='home';location.hash=target;if(page!==target) openRoute();}
const pageNames={login:'登录系统',home:title,workbench:'实验工作台',config:'工位配置',measurement:'测量详情',reports:'校验报告',models:'型号管理',cases:'测试案例',settings:'系统设置',logs:'通信日志'};
const canOpenSettings=()=>data.users.find(user=>user.name===account)?.role==='管理员';
function openRoute(){
 const next=location.hash.slice(1)||document.body.dataset.startPage;
 const forbidden=account&&next==='settings'&&!canOpenSettings();
 page=account&&pageNames[next]&&next!=='login'&&!forbidden?next:account?'home':'login';
 if(page==='models'&&!byId('models',modelId))modelId=data.models[0]?.id;
 render();
 if(forbidden)notify('当前账号无权访问系统设置。');
}
function applyTheme(){
 const preview=page==='settings'?settingEdits.get('theme'):undefined;
 document.body.classList.toggle('light',(preview??data.settings.theme)==='light');
}
function render(){document.body.dataset.page=page;applyTheme();
 const back=page!=='login'&&page!=='home'?button('返回首页','route','home',{glyph:'nav-home'}):'';
 const user=data.users.find(u=>u.name===account);
 const role=user?.role||'—';
 const accountMenu=account?'<details class="account-menu"><summary>'+icon('nav-users')+'<span>'+esc(account)+'</span></summary><div class="account-options"><small>'+esc(account+' · '+role)+'</small>'+
 button('通信日志','route','logs',{glyph:'comm-log'})+'<div class="display-menu" role="group" aria-label="显示模式"><small>显示模式</small>'+
 [['auto','自动'],['touch','触摸'],['desktop','桌面']].map(([value,label])=>
  button(label,'display-mode',value,{tone:displayMode===value?'selected':''}).replace('<button ','<button aria-pressed="'+(displayMode===value)+'" ')).join('')+'</div>'+button('退出登录','logout','',{glyph:'logout'})+'</div></details>':button('登录','login-open','',{glyph:'nav-users'});
 $('header').innerHTML='<div class="header-start">'+back+'</div><h1>'+esc(page==='login'?title:pageNames[page==='config'?'workbench':page])+'</h1>'+accountMenu;
 updateStatus();
 paint();
}
function updateStatus(){
 const footer=$('status'),notice=$('notice');
 if(notice.parentElement!==footer){
  footer.innerHTML='<strong class="status-simulation">模拟电源 · 非实物</strong>'+
   '<time></time><span class="status-online"><span class="status-station-label">工位</span>在线 <span class="status-count"></span></span>';
  footer.querySelector('time').before(notice);
 }
 const online=data.stations.filter(s=>s.online).length;
 footer.querySelector('.status-simulation').hidden=!data.settings.simulation;
 footer.querySelector('time').textContent=new Date().toLocaleString('sv-SE',{hour12:false});
 footer.querySelector('.status-online').className='status-online '+(online?'pass':'muted');
 footer.querySelector('.status-count').textContent=online+'/'+data.stations.length;
}
function paint(){
 const screen=$('screen');
 const logScroll=screen.querySelector('.log-feed')?.scrollTop??0;
 if(page==='config'){
  const dialog=screen.querySelector('#station-config-dialog');
  if(dialog?.open){dialog.innerHTML=config();return;}
  screen.innerHTML=workbench()+'<dialog id="station-config-dialog" aria-labelledby="station-config-title">'+config()+'</dialog>';
  const popup=$('station-config-dialog');
  popup.addEventListener('cancel',event=>{event.preventDefault();route('workbench');});
  popup.showModal();
  return;
 }
 screen.innerHTML=({login,home,workbench,measurement,reports,models,cases,settings,logs})[page]();
 if(page==='logs'){const feed=screen.querySelector('.log-feed');feed.scrollTop=follow?feed.scrollHeight:logScroll;}
 if(page==='login')screen.querySelector('.login-dialog').showModal();
}
function login(){
 let username='admin';
 try{username=localStorage.getItem('jdqjy-remember-account')||username;}catch{}
 return home()+'<dialog class="login-dialog" aria-labelledby="login-title">'+
  '<section class="panel login"><div class="login-logo">'+icon('tab-task')+'</div><h2 id="login-title">'+title+'</h2>'+
  '<form class="stack" data-form="login"><div class="panel stack login-fields">'+field('账号','name',username,{required:true})+
  '<div class="login-password">'+field('密码','password','',{type:'password',required:true,placeholder:'密码'})+
  button('显示密码','login-password','',{glyph:'eye-closed',only:true})+'</div>'+
  check('记住账号','remember',true)+'<p class="error" aria-live="polite"></p></div>'+
  button('登录','','',{tone:'primary',submit:true,disabled:true})+'</form></section></dialog>';
}
function home(){const entries=[
 ['workbench','home-lab','配置试验参数，执行继电器','校验并采集测量数据'],
 ['reports','tab-report','查看、管理与导出','校验结果报告'],
 ['models','home-layers','查找继电器型号库，','管理型号参数与校验项目'],
 ['cases','tab-testcase','管理典型测试案例，','快速复用试验配置'],
 ['settings','home-gear','配置系统参数、设备通信','与运行策略']];
 const online=data.stations.filter(s=>s.online).length;
 return panel('',row('<h2>工位状态</h2><span>在线 '+online+'/'+data.stations.length+'</span>','spread home-state-heading')+
 '<div class="grid work-state">'+data.stations.map(s=>'<div class="card station-state"><strong>'+two(s.n)+'</strong>'+badge(s.online?'在线':'离线',s.online?'pass':'idle')+'</div>').join('')+'</div>','home-states')+
 '<section class="grid home-grid gap">'+entries.map(([p,g,t,second])=>'<a class="tile '+(p==='workbench'?'home-primary':'')+
  '" '+(p==='settings'&&account&&!canOpenSettings()?'role="link" aria-disabled="true"':
   'href="'+(document.body.dataset.startPage?'':'模块/')+p+'.html" data-action="route" data-value="'+p+'"')+'>'+
  icon(g)+'<span class="home-copy"><strong>'+pageNames[p]+'</strong><small>'+t+'<br>'+second+'</small></span>'+
  (p==='workbench'?'<span class="home-enter">进入工作台</span>':'<span class="arrow">'+icon('home-arrow')+'</span>')+'</a>').join('')+'</section>';
}
function sketch(s,m){
 const online=s.online&&Boolean(m),inactive='var(--muted)';
 const text=online?'var(--text)':inactive,nc=online?'var(--pass)':inactive,no=online?'var(--aqua)':inactive;
 const contacts=Array.from({length:m?.pairs||4},(_,i)=>'<svg viewBox="0 0 132 42" aria-hidden="true" fill="'+text+'" font-size="11">'+
  '<text x="1" y="12">G'+(i+1)+'</text><text x="16" y="25">COM</text><text x="96" y="16">NC</text><text x="96" y="34">NO</text>'+
  '<path d="M52 22L'+(online?'90 13':'82 20')+'" stroke="'+nc+'" stroke-width="1.2"/>'+
  '<rect x="49" y="19" width="6" height="6"/><rect x="87" y="10" width="6" height="6" fill="'+nc+'"/><rect x="87" y="28" width="6" height="6" fill="'+no+'"/></svg>').join('');
 return '<div class="contact-sketch" role="img" aria-label="'+(online?'非实时释放位置示意，COM 与 NC 相连，NO 断开':'未连接，灰色触点示意')+'">'+contacts+'</div>';
}
function stationCard(s,large=false){const m=byId('models',s.model),c=byId('cases',s.caseId),r=runs.get(s.n),[st,tone]=state(s);
 const ops=row(button('配置','config',s.n,{glyph:'nav-config',disabled:!s.online||active(r)})+button(large?'测量详情':'测量','measure',s.n,{glyph:'action-view',disabled:!r}),'end station-actions');

 let caption=st;
 if(!large&&s.online){
  if(r?.failure==='操作员停止试验')caption='已停止';
  else if(r?.state==='执行中')caption='试验中';
  else if(!r&&eligible(s))caption='待启动';
 }
 const title=row('<h3>工位 '+two(s.n)+'</h3>'+badge(caption,tone),'spread');
 if(!large){
  const total=r?.total??1;
  const progress=s.online&&r?.total>0?row('<span>轮次 '+r.completed+' / '+total+'</span><span>'+Math.floor(100*r.completed/Math.max(1,total))+'%</span>','spread station-progress')+
   '<progress class="progress" aria-label="工位轮次进度" max="'+Math.max(1,total)+'" value="'+r.completed+'"></progress>':'';
  const summary='<div class="station-summary"><div>型号 '+esc(m?.name||'—')+'</div><small>SN '+esc(s.serial||'—')+'</small>'+progress+'</div>';
  return '<article class="card station-card '+(s.n===slot?'active':'')+'">'+title+summary+sketch(s,m)+ops+'</article>';
 }
 const total=r?.total||1,completed=r?.completed||0;
 const summary=kv([['继电器型号',m?.name],['DUT 序列号',s.serial],['任务状态',!r&&eligible(s)?'待运行':st]]);
 const progress='<div class="row single-progress"><span>试验进度</span><progress class="progress" aria-label="试验进度" max="'+total+'" value="'+completed+'"></progress><span>'+Math.floor(completed/total*100)+'%</span></div>';
 return '<article class="card station-card single-station active">'+title+'<div class="single-station-body">'+
  '<div class="single-station-summary">'+summary+progress+'</div>'+
  '<section class="single-station-contacts"><h4>触点状态示意</h4>'+sketch(s,m)+'</section></div>'+
  (r?.failure?'<small class="fail">'+esc(r.failure)+'</small>':'')+ops+'</article>';
}
let batchCaseId=0;
function workbench(){const s=station(slot),r=runs.get(slot);
 const batchActive=[...runs.values()].some(active);
 const selected=mode==='single'?[s]:data.stations;
 const availableCases=data.cases.filter(entry=>entry.enabled);
 const batchPicker='<select name="batch-case" aria-label="批次试验类型"'+(batchActive||!availableCases.length?' disabled':'')+'>'+
 [[0,'选择试验类型'],...availableCases.map(entry=>[entry.id,entry.name])].map(([id,label])=>'<option value="'+id+'"'+(id===(batchCaseId||s.caseId)?' selected':'')+'>'+esc(label)+'</option>').join('')+'</select>';
 const controls=row(button('单台','bench-mode','single',{tone:mode==='single'?'selected':'',disabled:batchActive})+
 button('多工位','bench-mode','multi',{tone:mode==='multi'?'selected':'',disabled:batchActive}),'bench-mode-controls')+
 button('开始试验','start','',{tone:'primary',glyph:'action-play',disabled:batchActive||!selected.some(eligible)})+
 (batchActive?button('停止试验','stop','',{tone:'danger',glyph:'action-stop'}):'')+
 batchPicker+
 (mode==='single'?'<div class="workbench-slot">'+select('工位','work-slot',slot,data.stations.map(s=>[s.n,'工位 '+two(s.n)]))+'</div>':'')+
 (batchActive?badge('试验进行中','live'):'');
 return panel('',row(controls,'toolbar'),'workbench-toolbar')+
 '<div class="gap workbench-content">'+(mode==='single'?stationCard(s,true):'<div class="grid stations">'+data.stations.map(s=>stationCard(s)).join('')+'</div>')+'</div>';
}
function configCanSave(draft){
 const model=byId('models',draft.model),testCase=byId('cases',draft.caseId);
 return Boolean(draft.serial.trim()&&model&&testCase?.enabled&&
  model.cases.includes(testCase.id)&&metricKeys(model,testCase).length);
}
function config(){
 const s=configDraft||station(slot),m=byId('models',s.model),c=byId('cases',s.caseId);
 const choices=data.cases.filter(entry=>entry.enabled&&m?.cases.includes(entry.id));
 const modelLabel=model=>model.code+' · '+model.name;
 const control=(glyph,html)=>'<div class="slot-config-field">'+icon(glyph)+html+'</div>';
 const edit=control('tab-relay',select('继电器型号','station-model',s.model,[[0,'请选择型号'],...data.models.map(model=>[model.id,modelLabel(model)])]))+
  control('home-layers',select('测试案例','station-case',s.caseId,[[0,'请选择测试案例'],...choices.map(entry=>[entry.id,entry.name])]))+
  control('tab-task',field('DUT 序列号','serial',s.serial,{required:true,placeholder:'扫码或输入 DUT 序列号'}));
 const preview=kv([['工位编号','#'+two(s.n)],['继电器型号',m?modelLabel(m):''],['测试案例',c?.name],['DUT 序列号',s.serial]]);
 const keys=m&&c?metricKeys(m,c):[];
 const parameters=kv([['额定参数',m?m.voltage+' · '+m.pairs+' 组'+m.type:''],['线圈功率',m?.rules.power?limit('power',m.rules.power):''],['线圈阻抗',m?.rules.resistance?limit('resistance',m.rules.resistance):''],['执行参数',parameter(c)]]);
 const metrics=keys.length?'<small class="muted">指标 '+keys.length+' 项 · '+esc(keys.slice(0,3).map(k=>defs[k][0]).join('、'))+(keys.length>3?' +'+(keys.length-3):'')+'</small>':'';
 return '<form class="stack" data-form="config"><h2 id="station-config-title">工位配置 #'+two(s.n)+'</h2><div class="grid two slot-config-columns">'+
  panel('',row(icon('nav-config')+'<h3>试验配置</h3>','slot-config-heading')+'<div class="stack">'+edit+'</div>')+
  panel('',row(icon('tab-report')+'<h3>配置预览</h3>','slot-config-heading')+'<div class="slot-config-preview">'+preview+'</div>'+parameters+metrics)+'</div>'+
  '<div class="actions savebar">'+button('取消','route','workbench')+button('保存','','',{tone:'primary',glyph:'check',submit:true,disabled:!configCanSave(s)})+'</div></form>';
}
const contactChannels=m=>m.type.includes('CO')?['NC','NO']:m.type.includes('NC')?['NC']:['NO'];
const contactRule=(m,channel)=>m.contactRules?.[channel]||m.rules.contact;
const metricEnabled=(m,k)=>k==='contact'?contactChannels(m).some(channel=>contactRule(m,channel).enabled):m.rules[k]?.enabled;
const measurementRule=(m,k,index)=>k==='contact'?contactRule(m,contactChannels(m)[Math.floor(index/m.pairs)]):m.rules[k];
function metricKeys(m,c){const selected=m.caseMetrics?.[c.id];return (c.mode==='STEP_UP'?stepKeys:ratedKeys).filter(k=>metricEnabled(m,k)&&(!selected||selected.includes(k)));}

function appendLog(direction,slot,summary,hex){const item={id:String(++logSequence),time:clock(),direction,slot,summary,hex};packets.push(item);if(packets.length>1000)packets.shift();if(follow||!packets.some(p=>p.id===selectedLog))selectedLog=item.id;}
const sampleHex=['BA 01 20 01 00 00 01 00 00 00 00 00 0C 00 00 00 34 12 00 00 00 00 22 44','BA 01 21 01 00 02 01 00 00 00 00 00 02 00 00 00 98 71','BA 01 25 01 00 00 02 00 00 00 00 00 12 00 00 00 00 90 5D 00 00 AB 00 00 00 B8 40 00 00 64 00 00 00 B3 21'];
function simLog(direction,slot,label,index=0){appendLog(direction,slot,label,sampleHex[index]);}
function start(){
 if([...runs.values()].some(active))return notify('已有试验批次正在准备或执行。');
 const slots=queuedRetry?queuedRetry.reports.map(report=>station(report.slot)):mode==='single'?[station(slot)]:data.stations;
 const chosen=slots.filter(eligible);if(!chosen.length)return notify('没有在线且已完成配置的可执行工位。');
 const plan=c=>JSON.stringify(c.mode==='STEP_UP'?[c.mode,c.start,c.max,c.step]:c.mode==='AGING'?[c.mode,c.voltage,c.count,c.delay]:[c.mode,c.voltage]);
 const firstPlan=plan(byId('cases',chosen[0].caseId));
 if(chosen.some(s=>plan(byId('cases',s.caseId))!==firstPlan))return notify('共享电源批次须使用相同模式、电压、时序和执行计划。');
 const batch=queuedRetry?queuedRetry.reports[0].batch:nextBatchNumber();
 for(const s of chosen){
  const m=clone(byId('models',s.model)),c=clone(byId('cases',s.caseId));
  const r={slot:s.n,serial:s.serial,m,c,batch,started:stamp(),epoch:Date.now(),total:c.mode==='AGING'?c.count:1,state:'准备中',completed:0,rounds:[],stage:0,failed:0,voltage:0,failure:''};
  if(queuedRetry){const previous=queuedRetry.reports.find(report=>report.slot===s.n);if(previous&&previous.completed<r.total){r.resumeReportId=previous.id;r.started=previous.started;r.completed=previous.completed;r.rounds=clone(previous.rounds.slice(0,previous.completed));}}
  runs.set(s.n,r);simLog('TX',s.n,'启动试验 · 模拟');
 }
 queuedRetry=null;save();paint();notify('已启动 '+chosen.length+' 个工位的模拟试验。');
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
 r.failed=results.reduce((sum,[k,values])=>sum+values.filter((x,i)=>{const rule=measurementRule(r.m,k,i);return rule.enabled&&violates(x,rule);}).length,0);
 const requiredFail=results.some(([k,values])=>values.some((x,i)=>{const rule=measurementRule(r.m,k,i);return rule.enabled&&rule.required&&violates(x,rule);}));
 const id=r.resumeReportId??Date.now()*10+r.slot;
 if(r.resumeReportId!=null)data.reports=data.reports.filter(report=>report.id!==id);
 data.reports.unshift({...clone(r),id,outcome:failure?'异常':requiredFail?'不通过':'通过'});
 simLog('RX',r.slot,failure?'试验异常 · '+failure:'试验完成 · '+(requiredFail?'不通过':'通过'),1);save();
}
function openStopDialog(){
 const running=[...runs.values()].filter(active).sort((a,b)=>a.slot-b.slot);
 if(!running.length)return;
 const dialog=document.createElement('dialog');
 dialog.className='stop-dialog';
 dialog.setAttribute('aria-labelledby','stop-dialog-title');
 dialog.innerHTML='<form class="stack"><h2 id="stop-dialog-title">停止试验</h2><div class="stack stop-stations">'+
 running.map(r=>'<label class="row"><input type="checkbox" name="slot" value="'+r.slot+'" checked>工位 '+two(r.slot)+' · '+esc(r.serial)+'</label>').join('')+
 '</div>'+row('<span class="grow" aria-live="polite"></span><button type="button">取消</button>'+button('停止所选工位','','',{submit:true,tone:'danger',glyph:'action-stop'}),'end')+'</form>';
 const form=dialog.querySelector('form');
 const selected=()=>new FormData(form).getAll('slot');
 const update=()=>{
  const count=selected().length;
  form.querySelector('[aria-live]').textContent='已选 '+count+' 个工位';
  form.querySelector('[type=submit]').disabled=count===0;
 };
 form.addEventListener('change',update);
 form.querySelector('[type=button]').addEventListener('click',()=>dialog.close());
 form.addEventListener('submit',event=>{
  event.preventDefault();
  let stopped=0;
  for(const value of selected()){
   const run=runs.get(Number(value));
   if(!active(run))continue;
   finish(run,'操作员停止试验');stopped++;
  }
  dialog.close();
  updateStatus();
  paint();
  if(stopped)notify('已停止 '+stopped+' 个工位的试验。');
 });
 dialog.addEventListener('close',()=>dialog.remove(),{once:true});
 document.body.append(dialog);
 update();
 dialog.showModal();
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
  if(pending.includes('holdV')&&pending.includes('releaseV'))pending.push(...pending.splice(pending.indexOf('holdV'),1));
  if(r.c.mode==='STEP_UP'){
   const {start,max,step}=r.c;
   const sampleMv=Math.round(sample(r,pending[0]||'releaseV',0)*1000);
   r.voltage=(pending[0]==='pickupV'?Math.min(max,start+Math.ceil(Math.max(0,sampleMv-start)/step)*step):Math.min(max,sampleMv))/1000;
  }
  else r.voltage=r.c.voltage/1000;
  const chunk=r.c.mode==='STEP_UP'?1:3;
  pending.slice(0,chunk).forEach(k=>{
   round[k]=k==='holdV'?[round.releaseV?.[0]??sample(r,'releaseV',0),round.pickupV?.[0]??sample(r,'pickupV',0)]:
    Array.from({length:groupCount(r.m,k)},(_,i)=>sample(r,k,i));
  });
  r.stage++;
  if(pending.length)simLog('RX',r.slot,'测量上报 · '+pending.slice(0,chunk).map(k=>defs[k][0]).join('、'),2);
  if(pending.length<=chunk){r.completed++;if(r.completed>=r.total)finish(r);else r.cooldown=Math.min(2,Math.floor(r.c.delay/1000));}
 }
 if(!changed)return;
 if((page==='measurement'&&!reportId||document.querySelector('.measurement-dialog[open]'))&&!document.activeElement?.closest('.measurement-toolbar'))refreshMeasurement();
 if(page==='logs'&&follow&&!$('log-input')?.matches(':focus-within'))paint();
 if(page==='workbench'&&document.activeElement?.tagName!=='SELECT')paint();
 if(page==='home'||(page==='reports'&&!document.activeElement?.closest('#screen')))paint();
}
function limit(k,rule){const {min,max}=rule;const u=defs[k][1];if(min===''&&max==='')return '—';if(min!==''&&max!=='')return min===max?min+' '+u:min+' ～ '+max+' '+u;return (min!==''?'≥ '+min:'≤ '+max)+' '+u;}
function valueCell(r,round,k,i,showUnit=false){const v=round[k]?.[i],rule=measurementRule(r.m,k,i);if(v===undefined||!rule.enabled)return '<span class="muted">—</span>';const bad=violates(v,rule);return '<span class="'+(bad?'fail':'pass')+'" title="'+esc(limit(k,rule))+'" aria-label="'+esc(v.toFixed(3)+' '+defs[k][1]+(bad?' 超限':' 正常'))+'">'+v.toFixed(3)+(showUnit?' '+defs[k][1]:'')+'</span>';}
function roundGrid(r,round){
 const keys=metricKeys(r.m,r.c),groups=Array.from({length:r.m.pairs},(_,i)=>'G'+(i+1));
 const measures=(heading,prefix)=>{const ks=keys.filter(k=>k.startsWith(prefix));return ks.length?panel(heading,table(['指标',...groups,'标准范围'],ks.map(k=>tr([esc(defs[k][0]),...groups.map((_,i)=>valueCell(r,round,k,i,true)),esc(limit(k,r.m.rules[k]))])),'metrics')):'';};
 const coil=keys.filter(k=>['power','resistance'].includes(k));
 const contacts=contactChannels(r.m);
 return '<div class="grid two measure-grid">'+(coil.length?panel('线圈',table(['指标','实测值','标准范围'],coil.map(k=>tr([esc(defs[k][0]),valueCell(r,round,k,0,true),esc(limit(k,r.m.rules[k]))])),'metrics')):'')+
 (keys.includes('contact')?panel('接触电阻（mΩ）',table(['触点',...groups,'标准范围'],contacts.map((key,j)=>tr([key,...groups.map((_,i)=>valueCell(r,round,'contact',j*r.m.pairs+i,true)),esc(limit('contact',contactRule(r.m,key)))])),'metrics')):'')+measures('吸合时序（ms）','pickup')+measures('释放时序（ms）','release')+'</div>';
}
function stepDetails(r){
 const round=r.rounds[0]||{},keys=metricKeys(r.m,r.c);
 const value=(key,unit=false)=>{
  if(key!=='holdV'||round.holdV?.length!==2)return valueCell(r,round,key,0,unit);
  const [low,high]=round.holdV,rule=r.m.rules.holdV,bad=low>high||violates(low,rule)||violates(high,rule);
  return '<span class="'+(bad?'fail':'pass')+'">'+low.toFixed(3)+' ～ '+high.toFixed(3)+(unit?' V':'')+'</span>';
 };
 return '<div class="grid three">'+keys.map(k=>panel(defs[k][0],'<div class="voltage"><div class="big">'+value(k,true)+'</div><small>'+esc(limit(k,r.m.rules[k]))+'</small></div>')).join('')+'</div>'+
  panel('步进执行',table(['指标','实测值（V）','标准范围'],keys.map(k=>tr([esc(defs[k][0]),value(k),esc(limit(k,r.m.rules[k]))])),'metrics')+
  kv([['扫描参数',parameter(r.c)],['当前实测电压',r.voltage.toFixed(3)+' V']]),'gap');
}
let agingRound=null;
function measurement(){
 const r=reportId?(byId('reports',reportId)||data.archives.find(entry=>entry.id===reportId)):runs.get(slot);
 if(!r)return empty('暂无测量记录。');
 const aging=r.c.mode==='AGING',rounds=r.rounds.length?r.rounds:[{}];
 const shown=aging?Math.min(agingRound??rounds.length-1,rounds.length-1):0;
 const heading='<div class="measurement-heading">'+
  '<div><h2>工位 '+two(r.slot)+' · '+esc(r.m.name)+' · '+esc(modes[r.c.mode])+'</h2><small class="muted">DUT '+esc(r.serial)+'</small></div>'+
  '<div class="row measurement-actions">'+badge(reportId?reportOutcome(r):r.state,active(r)?'live':r.failure?'fail':'pass')+
   (data.settings.simulation?'<span class="muted">模拟电源</span>':'')+'</div></div>';
 const progress='<div class="measurement-progress"><span>总进度</span><strong>'+r.completed+' / '+r.total+' 轮</strong>'+
  '<progress class="progress" aria-label="总进度" value="'+r.completed+'" max="'+Math.max(1,r.total)+'"></progress></div>';
 const roundsControl='<div class="row measurement-rounds">'+button('上一轮','aging-round',shown-1,{glyph:'action-prev',disabled:shown===0})+'<select aria-label="选择测量轮次" data-aging-round>'+
  rounds.map((_,i)=>'<option value="'+i+'"'+(i===shown?' selected':'')+'>第 '+(i+1)+' 轮</option>').join('')+'</select>'+
  button('下一轮','aging-round',shown+1,{glyph:'home-arrow',disabled:shown===rounds.length-1})+
  '<label class="row nowrap"><input type="checkbox" data-aging-follow'+(agingRound===null?' checked':'')+'> 跟随最新</label></div>';
 return '<div class="stack measurement-view">'+heading+
  (r.failure?'<p class="fail">'+esc(r.failure)+'</p>':'')+
  (aging?'<div class="measurement-toolbar">'+progress+(r.rounds.length?roundsControl:'')+'</div>':'')+
  (r.c.mode==='STEP_UP'?stepDetails(r):'<div class="round-list" id="round-list">'+roundGrid(r,rounds[shown])+'</div>')+
   '<div class="actions dialog-actions">'+
 (reportId?button('打印 / 保存 PDF','print','',{glyph:'action-export'}):
  !active(r)?button('校验报告','route','reports',{glyph:'tab-report'}):'')+
 button('关闭','close-measure')+'</div></div>';
}
function openMeasurement(slotNumber){
 const dialog=document.createElement('dialog');
 dialog.className='measurement-dialog';
 dialog.innerHTML=measurement();
 dialog.querySelector('h2').id='measurement-dialog-title';
 dialog.setAttribute('aria-labelledby','measurement-dialog-title');
 dialog.addEventListener('close',()=>{
  dialog.remove();
  document.querySelector('[data-action="measure"][data-value="'+slotNumber+'"]')?.focus();
 },{once:true});
 document.body.append(dialog);dialog.showModal();
}
function refreshMeasurement(){
 const dialog=document.querySelector('.measurement-dialog[open]');
 if(!dialog){paint();return;}
 const scroll=dialog.scrollTop;
 dialog.innerHTML=measurement();
 dialog.querySelector('h2').id='measurement-dialog-title';
 dialog.scrollTop=scroll;
}

function reportOutcome(r){return r.failure==='操作员停止试验'?'中止':r.outcome==='不通过'?'未通过':r.outcome||'未判定';}
function reports(){
 const q=filters.reports.q.toLowerCase();
 const running=[...runs.values()].filter(active);
 const resumed=new Set(running.map(run=>run.resumeReportId));
 const records=[...running,...data.reports.filter(report=>!resumed.has(report.id))];
 const matches=records.filter(r=>!q||r.batch.toLowerCase().includes(q)||String(reportNumber(r)).toLowerCase().includes(q));
 const search='<form class="report-number-search" data-form="report-filter">'+
  field('编号','q',filters.reports.q,{placeholder:'输入任务编号',compact:true})+
  button('查询','','',{submit:true,tone:'primary'})+'</form>';
 return panel('',row('<h3>试验记录（'+new Set(matches.map(r=>r.batch)).size+' 条）</h3>'+
  row(search+button('刷新','report-refresh','',{glyph:'action-reset'})+
   button('打开归档','archive-open','',{glyph:'tab-report'}),'end report-toolbar'),'spread report-batch-heading')+
  (matches.length?reportBatches(matches,records):empty('暂无符合条件的试验记录。')));
}
const openedReportBatches=new Set();
let queuedRetry=null;
function taskStatus(running,completed){
 return badge(running?'执行中':completed?'已完成':'未完成',running?'live':completed?'pass':'idle');
}
function reportBatches(matches,records){
 const batches=new Map();
 for(const report of matches){
  if(!batches.has(report.batch))batches.set(report.batch,[]);
  batches.get(report.batch).push(report);
 }
 const parentColumns=['序号','编号','试验类型','工位数量','开始时间','结束时间','操作'];
 const rows=[...batches].flatMap(([batch,visible],index)=>{
  const all=records.filter(report=>report.batch===batch);
  const pending=all.some(active);
  const archived=data.archives.some(entry=>entry.batch===batch);
  const head=all[0],opened=openedReportBatches.has(batch),aging=head.c.mode==='AGING';
  const controls=button(opened?'收起':'工位','report-batch-toggle',batch,{glyph:'action-view'})
   .replace('<button ','<button aria-expanded="'+opened+'" ')+
   (aging?button('续试','report-resume',batch,{glyph:'action-play',disabled:archived||pending>0||!all.some(report=>report.completed<report.total)}):'')+
   (archived?button('查看归档','archive-open',batch,{glyph:'tab-report'}):button('归档','archive-save',batch,{glyph:'tab-report',disabled:pending>0}))+
   button('删除','report-batch-delete',batch,{glyph:'action-delete',tone:'danger',disabled:pending>0});
  const parent=tr([index+1,esc(batch),esc(modeNames[head.c.mode]||'—'),all.length,esc(head.started),esc(pending?'—':head.ended||'—'),
   row(controls,'report-batch-actions')]);
  const childColumns=['工位','编号','设备型号','状态',...(aging?['轮询次数']:[]),'操作'];
  const children=opened?'<tr><td colspan="'+parentColumns.length+'"><div class="report-batch-children">'+
   table(childColumns,visible.slice().sort((a,b)=>a.slot-b.slot).map(report=>
    tr(['工位 '+two(report.slot),esc(reportNumber(report)),esc(report.m.code||'—'),taskStatus(active(report),report.state==='已完成'),
     ...(aging?[report.completed+' / '+report.total]:[]),
     report.id?row(button('详情','report',report.id,{glyph:'action-view'})+button('PDF','report-print',report.id,{glyph:'action-export'}),'report-batch-actions'):'—']))
   )+'</div></td></tr>':'';
  return [parent,children];
 });
 return table(parentColumns,rows,'report-batch-table');
}
function openArchive(batch=''){
 const reports=data.archives.filter(entry=>!batch||entry.batch===batch);
 const content=reports.length?table(['报告编号','批次号','实验类型','型号','结果','归档时间','操作'],reports.map(entry=>
  tr([esc(reportNumber(entry)),esc(entry.batch),esc(modeNames[entry.c.mode]||'—'),esc(entry.m.code),badge(reportOutcome(entry)),esc(entry.archivedAt||'—'),
   row(button('详情','archive-details',entry.id,{glyph:'action-view'})+button('导出 PDF','archive-print',entry.id,{glyph:'action-export'}),'report-batch-actions')]))):
  empty('暂无模拟归档。试验结束后可在报告列表归档。');
 const dialog=document.createElement('dialog');
 dialog.className='archive-dialog report-preview-dialog';
 dialog.setAttribute('aria-labelledby','archive-title');
 dialog.innerHTML='<div class="stack"><h2 id="archive-title">归档报告（只读）</h2>'+
  '<small class="muted">浏览器模拟归档 · '+reports.length+' 份报告</small><div class="archive-reports">'+content+'</div>'+
  '<form method="dialog" class="actions dialog-actions">'+button('关闭','','',{submit:true})+'</form></div>';
 dialog.addEventListener('close',()=>dialog.remove(),{once:true});
 document.body.append(dialog);dialog.showModal();
}
function openReportRetry(batch){
 const candidates=data.reports.filter(report=>report.batch===batch&&report.c.mode==='AGING'&&report.completed<report.total).sort((a,b)=>a.slot-b.slot);
 if(!candidates.length)return;
 const dialog=document.createElement('dialog');
 dialog.className='archive-dialog';
 dialog.setAttribute('aria-labelledby','report-retry-title');
 dialog.innerHTML='<form class="stack"><h2 id="report-retry-title">继续试验</h2>'+
  table(['选择','工位','上次结果','上次完成时间'],candidates.map(report=>tr([
   check('选择工位 '+two(report.slot),'slot-'+report.slot,false,true),'工位 '+two(report.slot),badge(reportOutcome(report)),esc(report.ended)])))+
  row('<span class="grow" aria-live="polite">已选 0 个工位</span>'+button('取消')+
   button('载入工作台','','',{tone:'primary',glyph:'tab-task',submit:true,disabled:true}),'end')+'</form>';
 const form=dialog.querySelector('form');
 const selected=()=>candidates.filter(report=>form.elements.namedItem('slot-'+report.slot).checked);
 form.addEventListener('change',()=>{
  const count=selected().length;
  form.querySelector('[aria-live]').textContent='已选 '+count+' 个工位';
  form.querySelector('[type=submit]').disabled=!count;
 });
 form.querySelector('[type=button]').addEventListener('click',()=>dialog.close());
 form.addEventListener('submit',event=>{
  event.preventDefault();
  const reports=selected();
  if(!reports.length||[...runs.values()].some(active))return notify('请先停止正在执行的试验。');
  if(reports.some(report=>!station(report.slot)?.online||!byId('models',report.m.id)||!byId('cases',report.c.id)))return notify('所选工位离线，或原型号、案例已不存在。');
  queuedRetry={reports:clone(reports)};
  for(const report of reports)Object.assign(station(report.slot),{model:report.m.id,caseId:report.c.id,serial:report.serial});
  slot=reports[0].slot;mode=reports.length>1?'multi':'single';batchCaseId=reports[0].c.id;save();
  dialog.close();route('workbench');notify('已载入 '+reports.length+' 个工位，请点击开始试验。');
 });
 dialog.addEventListener('close',()=>dialog.remove(),{once:true});
 document.body.append(dialog);dialog.showModal();
}

function models(){
 const f=filters.models, list=data.models.filter(m=>(!f.q||(m.code+' '+m.name+' '+m.brand).toLowerCase().includes(f.q.toLowerCase())));
 if(!modelDraft&&!list.some(m=>m.id===modelId))modelId=list[0]?.id;
 const m=modelDraft||byId('models',modelId), voltages=[...new Set(['DC24V','DC48V','DC110V','DC220V','AC24V','AC110V','AC220V',...data.models.map(m=>m.voltage)])];
 const controls='<form class="model-filter model-search" data-form="model-filter">'+
  field('型号','q',f.q,{placeholder:'搜索型号',compact:true})+button('查询','','',{submit:true,tone:'primary',only:true})+'</form>';
 const listUI=list.map(x=>'<article class="card model-entry '+(x.id===modelId?'active':'')+'"><button class="model-pick" data-action="model-select" data-value="'+x.id+'" aria-pressed="'+(x.id===modelId)+'"><strong>'+esc(x.code)+'</strong><small>'+esc(x.brand+' · '+x.voltage+' · '+x.pairs+' 对触点')+'</small></button>'+
 row(button('删除型号','model-delete',x.id,{glyph:'action-delete',only:true,tone:'danger'}),'end')+'</article>').join('');
 let details=empty('暂无可预览型号');
 if(m)details=modelEditor(m,voltages,Boolean(modelDraft));
 return '<div class="grid model-layout">'+panel('',row('<h2>型号列表 <small>（'+list.length+' 条）</small></h2>'+button('新增型号','model-new','',{tone:'primary'}),'spread model-list-heading')+controls+'<div class="model-entries">'+(listUI||empty('暂无匹配型号'))+'</div>','model-list')+details+'</div>';
}
function modelRuleRows(m){
 return [...ratedKeys,...stepKeys].flatMap(metric=>metric==='contact'?
  contactChannels(m).map(channel=>({key:'contact-'+channel,rule:contactRule(m,channel),label:'接触电阻 ('+channel+')',metric,channel})):
  [{key:metric,rule:m.rules[metric],label:defs[metric][0],metric}]);
}
function modelEditor(m,voltages,editing){
 const seeded=defaults.models.find(entry=>entry.code===m.code);
 let content;
 if(modelTab==='basic')content='<div class="field-row">'+field('型号','code',m.code,{required:true})+field('显示名称','name',m.name,{required:true})+field('制造商','brand',m.brand)+select('额定电压','voltage',m.voltage,voltages.map(v=>[v,v]))+select('触点对数','pairs',m.pairs,Array.from({length:8},(_,i)=>[i+1,(i+1)+' 对']))+select('触点类型','type',m.type,['转换触点（CO）','常开（NO）','常闭（NC）'].map(v=>[v,v]))+field('额定电压（V）','ratedVoltage',m.ratedVoltage??seeded?.ratedVoltage??'',{type:'number',required:true,min:0,step:.1})+
  field('额定电流（A）','ratedCurrent',m.ratedCurrent??seeded?.ratedCurrent??'',{type:'number',required:true,min:0,step:.0001})+
  '<div class="field"><span>状态</span>'+check('启用','modelEnabled',m.enabled!==false)+'</div></div><label class="field gap">备注<textarea name="notes">'+esc(m.notes)+'</textarea></label>';
 else if(modelTab==='metrics')content=table(['指标','单位','下限','上限','启用','必测'],modelRuleRows(m).map(({key:k,rule:r,label:name,metric})=>{
  return tr([name,defs[metric][1],field(name+'下限','min-'+k,r.min,{type:'number',step:'any',placeholder:'—',compact:true}),field(name+'上限','max-'+k,r.max,{type:'number',step:'any',placeholder:'—',compact:true}),check(name+'启用','en-'+k,r.enabled,true),check(name+'必测','req-'+k,r.enabled&&r.required,true,!r.enabled)]);
 }),'model-metric-table');
 else content=modelCaseLinks(m,editing);
 const actions=editing?button('取消','model-cancel')+button('保存','','',{tone:'primary',glyph:'check',submit:true}):button('编辑型号','model-edit',m.id,{glyph:'action-edit',tone:'primary'});
 const caption=m.id?(editing?'编辑型号 · ':'型号预览 · ')+m.code:'新增型号';
 const navigation=row([['basic','基本信息','nav-about'],['metrics','测试项目','tab-task'],['links','关联案例','tab-testcase']].map(([value,label,glyph])=>
  button(label,'model-tab',value,{glyph,tone:modelTab===value?'selected':''})).join(''),'tab-row');
 return panel('','<form'+(editing?' data-form="model"':'')+'>'+
  row('<h3>'+esc(caption)+'</h3>'+row(actions,'end'),'spread model-detail-heading')+navigation+
  '<fieldset class="model-fields"'+(editing||modelTab==='links'?'':' disabled')+' aria-label="'+(editing?'型号编辑字段':'型号只读字段')+'">'+content+'</fieldset></form>','model-details');
}
let linkedCaseId=null;
function modelCaseLinks(m,editing){
 const linked=data.cases.filter(c=>m.cases.includes(c.id));
 const visible=editing?[...linked,...data.cases.filter(c=>!m.cases.includes(c.id))]:linked;
 const selected=linked.find(c=>c.id===linkedCaseId)||linked[0];
 linkedCaseId=selected?.id??null;
 const list=visible.map(c=>row((editing?check('关联 '+c.name,'link-'+c.id,m.cases.includes(c.id),true):'')+
  button(c.name,'model-link-select',c.id,{disabled:!m.cases.includes(c.id),tone:c.id===linkedCaseId?'selected':''}),'linked-case-row')).join('');
 const available=selected?(selected.mode==='STEP_UP'?stepKeys:ratedKeys).filter(k=>metricEnabled(m,k)):[];
 const enabled=selected?metricKeys(m,selected):[];
 const choices=available.filter(k=>editing||enabled.includes(k)).map(k=>check(defs[k][0],'case-metric-'+k,enabled.includes(k),false,!editing)).join('');
 return '<div class="grid model-case-links">'+panel('案例列表',list||empty('暂无关联案例'))+
  panel(selected?.name||'测试指标',selected?'<p class="muted">已选 '+enabled.length+' 项</p><div class="grid link-metrics">'+choices+'</div>':empty('请先关联案例'))+'</div>';
}
function captureModel(form){const f=new FormData(form),m=modelDraft;
 if(modelTab==='basic')Object.assign(m,{code:f.get('code').trim(),name:f.get('name').trim(),brand:f.get('brand').trim(),voltage:f.get('voltage'),pairs:Number(f.get('pairs')),type:f.get('type'),ratedVoltage:Number(f.get('ratedVoltage')),ratedCurrent:Number(f.get('ratedCurrent')),enabled:f.has('modelEnabled'),notes:f.get('notes')});
 if(modelTab==='metrics')for(const {key,channel} of modelRuleRows(m)){
  const min=f.get('min-'+key),max=f.get('max-'+key);
  const rule={min:min===''?'':Number(min),max:max===''?'':Number(max),enabled:f.has('en-'+key),required:f.has('en-'+key)&&f.has('req-'+key)};
  if(channel){m.contactRules??={};m.contactRules[channel]=rule;}
  else m.rules[key]=rule;
 }
 if(modelTab==='links'){
  m.cases=data.cases.filter(c=>f.has('link-'+c.id)).map(c=>c.id);
  if(linkedCaseId&&m.cases.includes(linkedCaseId)){
   m.caseMetrics??={};
   m.caseMetrics[linkedCaseId]=Object.keys(m.rules).filter(k=>f.has('case-metric-'+k));
  }
 }
}
function cases(){
 const f=filters.cases, list=data.cases.filter(c=>(!f.q||(c.name+' '+c.desc).includes(f.q)));
 if(!caseDraft&&!list.some(c=>c.id===caseId))caseId=list[0]?.id;
 const selected=caseDraft||byId('cases',caseId);
 const items=list.map(c=>{
  const current=c.id===caseId;
  return '<article class="card model-entry '+(current?'active':'')+'"><button type="button" class="model-pick case-pick" data-action="case-detail" data-value="'+c.id+'" aria-pressed="'+current+'"><strong>'+esc(c.name)+'</strong><small>'+esc(caseVersion(c))+'</small>'+caseStatus(c)+'</button>'+
   row(button('编辑案例','case-edit',c.id,{glyph:'action-edit',only:true})+button('删除案例','case-delete',c.id,{glyph:'action-delete',only:true,tone:'danger'}),'end')+'</article>';
 });
 const heading=row('<h2>案例列表 <small>（'+list.length+' 条）</small></h2>'+button('新增案例','case-new','',{tone:'primary',disabled:Boolean(caseDraft)}),'spread model-list-heading');
 const filter='<form class="model-filter model-search" data-form="case-filter">'+
  '<input aria-label="搜索案例" name="q" placeholder="搜索案例" value="'+esc(f.q)+'">'+
  button('查询','','',{submit:true,tone:'primary',only:true})+'</form>';
 return '<div class="grid model-layout case-layout">'+panel('',heading+filter+'<div class="model-entries">'+(items.join('')||empty('暂无匹配案例'))+'</div>','model-list')+
 (selected?(caseDraft?caseEditor(selected,true):casePreview(selected)):panel('',empty('暂无可预览案例'),'model-details'))+'</div>';
}
function caseVersion(c){return /^v/i.test(c.version)?c.version:'v'+c.version;}
function caseStatus(c){return '<span class="case-status '+(c.enabled?'enabled':'')+'">'+(c.enabled?'启用':'停用')+'</span>';}
function casePreview(c){
 const group=(name,fields)=>'<section class="case-preview-group"><h3>'+name+'</h3>'+kv(fields)+'</section>';
 const execution=c.mode==='STEP_UP'?[['起始电压',c.start+' mV'],['最高电压',c.max+' mV'],['步长',c.step+' mV']]:[['额定电压',c.voltage+' mV']];
 if(c.mode==='AGING')execution.push(['轮次',c.count+' 轮'],['轮间隔',c.delay+' ms']);
 const actions=button('下载 XML','case-download',c.id,{glyph:'action-export'})+button('编辑','case-edit',c.id,{tone:'primary',glyph:'action-edit'});
 const heading=row('<h2>案例预览 · '+esc(c.name)+'</h2>'+row(actions,'end'),'spread case-preview-heading');
 return panel('',heading+group('基本信息',[['案例名称',c.name],['版本',caseVersion(c)],['执行模式',modeNames[c.mode]],['状态',c.enabled?'启用':'停用'],['描述',c.desc]])+
 group('执行参数',execution)+group('XML 文件',[['文件名',c.file],['范围',c.scope]]),'model-details case-preview '+(c.enabled?'case-enabled':''));
}
function caseEditor(c,editing){const step=c.mode==='STEP_UP';
 const actions=editing?button('取消','case-cancel')+button('保存','','',{tone:'primary',submit:true}):button('下载 XML','case-download',c.id,{glyph:'action-export'})+button('编辑案例','case-edit',c.id,{tone:'primary',glyph:'action-edit'});
 const caption=c.id?(editing?'编辑案例 · ':'案例预览 · ')+c.name:'新增案例';
 return panel('','<form'+(editing?' data-form="case"':'')+'>'+
  row('<h3>'+esc(caption)+'</h3>'+row(actions,'end'),'spread model-detail-heading')+'<fieldset class="model-fields case-fields"'+(editing?'':' disabled')+'><div class="field-row">'+field('案例名称','name',c.name,{required:true})+field('版本','version',c.version,{required:true})+
 select('执行模式','case-mode',c.mode,Object.entries(modeNames))+'</div><label class="field">描述<textarea name="desc">'+esc(c.desc)+'</textarea></label>'+field('XML 范围说明','scope',c.scope)+
 '<div class="field-row">'+(step?field('起始电压（mV）','start',c.start,{type:'number',min:0,max:60000,required:true})+field('最高电压（mV）','max',c.max,{type:'number',min:1,max:60000,required:true})+field('步长（mV）','step',c.step,{type:'number',min:1,max:60000,required:true}):
 field('额定电压（mV）','voltage',c.voltage,{type:'number',min:1,max:60000,required:true})+
 (c.mode==='AGING'?field('轮次','count',c.count,{type:'number',min:1,max:65535,required:true})+field('轮间隔（ms）','delay',c.delay,{type:'number',min:0,max:120000,required:true}):''))+'</div>'+
 row(check('启用','enabled',c.enabled)+(editing?button('选择 XML','case-import')+(c.xml?button('清除附加 XML','case-clear-xml'):''):'')+'<small>'+esc(c.file||'XML 文件：无')+'</small>')+
 '</fieldset></form>','model-details case-details');
}
function captureCase(form){const f=new FormData(form);for(const k of ['name','version','desc','scope'])caseDraft[k]=f.get(k).trim();
 for(const key of ['voltage','count','delay','start','max','step'])if(f.has(key)&&f.get(key)!=='')caseDraft[key]=Number(f.get(key));caseDraft.enabled=f.has('enabled');}
function caseConfigValid(c){return c.mode==='STEP_UP'?c.start<c.max&&c.step>0&&c.step<=c.max-c.start:c.voltage>0&&(c.mode!=='AGING'||Number.isInteger(c.count)&&c.count>=1&&c.count<=65535&&c.delay>=0);}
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
function importXml(){
 const draft=caseDraft;
 if(!draft)return;
 const input=document.createElement('input');input.type='file';input.accept='.xml,application/xml,text/xml';
 input.addEventListener('change',async()=>{if(!input.files[0])return;try{const c=parseXml(await input.files[0].text());c.file=input.files[0].name;
 if(draft!==caseDraft||page!=='cases')return;
 c.id=draft.id;caseDraft=c;paint();notify('XML 已读入，确认后保存案例。');}catch(error){notify(error.message);}});
 input.click();
}

const settingGroups=[
 ['设备通信',[['port','TCP监听端口',1,65535]]],
 ['程控电源',[['simulation','启用模拟电源',true],['com','共享电源串口'],['baud','程控电源波特率',['9600','19200','38400','57600','115200']],['tolerance','到压容差（V）',.001,5,.001],['timeout','到压超时（ms）',1000,120000],['poll','读压周期（ms）',50,5000],['samples','连续稳定次数',1,20]]],
 ['报告存储',[['reports','报告输出目录']]],
 ['历史归档',[['archiveEnabled','空闲自动归档',true],['archiveDays','主库明细保留天数',1,3650],['archiveDir','归档目录'],['archiveBackup','归档备份目录']]],
 ['应用行为',[['autoLogin','自动登录',true],['theme','主题名称',[['dark_industrial','深色工业'],['light','浅色']]]]]
];
const settingEdits=new Map();
function settingField([key,label,min,max,step]){const v=settingEdits.get(key)??data.settings[key];
 if(Array.isArray(min))return select(label,key,v,min.map(x=>Array.isArray(x)?x:[x,x]));
 if(min===true)return check(label,key,v);
 return field(label,key,v,min===undefined?{required:true}:{type:'number',required:true,min,max,step:step||1});
}
function settings(){
 const navigation=row([['run','运行配置','home-gear'],['users','用户管理','nav-users'],['info','系统信息','nav-about']].map(([value,label,glyph])=>button(label,'settings-tab',value,{glyph,tone:value===settingsTab?'selected':''})).join(''),'tab-row settings-tabs');
 if(settingsTab==='run'){
  const [[communication,commFields],[power,powerFields],[reports,reportFields],[archive,archiveFields],[behavior,behaviorFields]]=settingGroups;
  return '<form data-form="settings" class="settings-form"><div class="settings-toolbar">'+navigation+
   button('保存','','',{tone:'primary',submit:true,disabled:settingEdits.size===0})+'</div><div class="stack settings-scroll"><div class="grid settings-columns"><div class="stack">'+
   settingsPanel(power,'device-power',powerFields,'所有工位共用一台程控电源')+
   settingsPanel(communication,'device-network',commFields)+'</div><div class="stack">'+
   settingsPanel(archive,'tab-report',archiveFields)+settingsPanel(behavior,'home-gear',behaviorFields)+
   settingsPanel(reports,'action-folder',reportFields)+'</div></div></div></form>';
 }
 if(settingsTab==='info')return navigation+systemInformation();
 if(userDraft)return navigation+panel('','<form class="stack" data-form="user">'+
  row('<h3>'+(userDraft.id?'编辑用户':'添加用户')+'</h3>'+row(button('取消','user-cancel')+
   button('保存','','',{tone:'primary',submit:true}),'end'),'spread')+
  field('登录账号','name',userDraft.name,{required:true,readOnly:Boolean(userDraft.id)})+
  field('显示名称','display',userDraft.display,{required:true})+
  field('密码','password','',{type:'password',required:!userDraft.id,minLength:6,placeholder:userDraft.id?'留空则不修改':'至少 6 位'})+
  select('角色','role',userDraft.role,['操作员','管理员'].map(v=>[v,v]))+'</form>');
 return navigation+panel('',row('<h3>用户管理</h3>'+button('添加','user-new','',{tone:'primary'}),'spread')+
 '<div class="gap">'+table(['账号','显示名称','角色','最近登录','操作'],data.users.map(u=>tr([esc(u.name),esc(u.display),badge(u.role,'live'),esc(u.last||'—'),u.id===1?badge('内置账号','idle'):row(button('编辑','user-edit',u.id,{glyph:'action-edit',only:true})+button('删除','user-delete',u.id,{glyph:'action-delete',only:true,tone:'danger'}))])))+'</div>');
}
function systemInformation(){
 const entries=[
  ['软件版本','JDQJY 1.0.0'],
  ['版本更新时间','2026-04-29'],
  ['固件版本','v3.2.1'],
  ['硬件版本','H3.0'],
  ['序列号','JDQJY-2026-0427'],
  ['MCU','GD32H759 / GD32F407 兼容'],
  ['ADC','AD7616BSTZ (16bit)'],
  ['通信协议','RS485 + Ethernet']
 ];
 return panel('','<h3 class="row">'+icon('nav-about')+'系统信息</h3><dl class="system-info-list">'+entries.map(([label,value])=>
  '<div class="system-info-row"><dt>'+esc(label)+'</dt><dd>'+esc(value)+'</dd></div>').join('')+'</dl>','system-info');
}
function settingsPanel(title,glyph,items,hint='',note=''){
 const body=items.map(item=>['reports','archiveDir','archiveBackup'].includes(item[0])
  ?'<div class="settings-path">'+settingField(item)+button('浏览','settings-browse',item[0])+'</div>'
  :settingField(item)).join('');
 return '<section class="panel settings-panel"><h3>'+icon(glyph)+esc(title)+(hint?'<small>'+icon('nav-about')+esc(hint)+'</small>':'')+'</h3>'+
 '<div class="settings-fields">'+body+(note?'<p class="row muted">'+icon('nav-about')+esc(note)+'</p>':'')+'</div></section>';
}
function logs(){
 const connected=data.stations.some(s=>s.online);
 const tabs=row([['packets','协议报文','tab-task'],['connections','连接日志','tab-report']].map(([key,label,glyph])=>
  button(label,'log-tab',key,{glyph,tone:logTab===key?'selected':''})).join(''),'tab-row log-tabs');
 const head=row('<span>心跳状态 · '+badge(connected?'正常':'心跳未建立',connected?'pass':'idle')+'</span>'+
  button('协议说明','log-help','',{glyph:'nav-about'}),'spread log-heading');
 const toolbar=row(button('清空','log-clear','',{glyph:'action-delete'})+
  check('跟随最新','log-follow',follow),'log-actions');
 const records=logTab==='packets'?packets.map(p=>'<button type="button" class="log-packet '+(p.id===selectedLog?'picked':'')+
  '" data-action="log-select" data-value="'+p.id+'" title="'+esc(p.summary)+'"><time>'+esc(p.time)+'</time><span class="'+
  (p.direction==='RX'?'pass':'live')+'">['+p.direction+']</span><code>'+esc(p.hex)+'</code></button>').join(''):
  events.map(event=>'<div class="log-event">['+esc(event.time)+'] 工位 #'+two(event.slot)+' | '+esc(event.event)+'</div>').join('');
 const feed='<div class="log-feed" tabindex="0" aria-label="'+(logTab==='packets'?'协议报文':'连接日志')+'">'+
  (records||empty(logTab==='packets'?'暂无协议报文。启动模拟试验即可产生报文。':'暂无连接日志。'))+'</div>';
 const stationOptions=data.stations.map(s=>[s.n,'工位 '+two(s.n)]);
 const send=logTab==='packets'?'<form class="log-send" id="log-input" data-form="hex">'+
  select('工位','station',slot,stationOptions)+field('输入 HEX','hex','',{required:true,placeholder:'例如 BA 01 00 00'})+
  button('发送','','',{tone:'primary',submit:true,disabled:true})+'</form>':'';
 return panel('',head+tabs+'<div class="log-content">'+feed+'<div class="log-controls">'+send+toolbar+'</div></div>','log-page');
}
function openLogDetail(id){
 const entry=packets.find(item=>item.id===id);
 if(!entry)return;
 selectedLog=id;follow=false;paint();
 const dialog=document.createElement('dialog');
 dialog.className='log-help';
 dialog.setAttribute('aria-labelledby','packet-dialog-title');
 dialog.innerHTML='<div class="stack"><h2 id="packet-dialog-title">报文详情（只读）</h2>'+
  kv([['时间',entry.time],['方向',entry.direction],['工位',two(entry.slot)],['摘要',entry.summary]])+
  '<pre class="hex" aria-label="完整 HEX">'+esc(entry.hex)+'</pre>'+
  '<form method="dialog" class="actions dialog-actions">'+button('关闭','','',{submit:true})+'</form></div>';
 dialog.addEventListener('close',()=>{dialog.remove();document.querySelector('.log-packet.picked')?.focus();},{once:true});
 document.body.append(dialog);dialog.showModal();
}
function validateModel(){
 if(!modelDraft.code||!modelDraft.name)return '型号和显示名称不能为空。';
 if(data.models.some(m=>m.id!==modelDraft.id&&m.code.toLowerCase()===modelDraft.code.toLowerCase()))return '型号编码已存在。';
 if(modelRuleRows(modelDraft).some(({rule:r})=>r.min!==''&&r.max!==''&&Number(r.min)>Number(r.max)))return '指标下限不能大于上限。';
 return '';
}
function confirmDelete(message){
 const dialog=document.createElement('dialog');
 dialog.className='delete-dialog';
 dialog.setAttribute('aria-labelledby','delete-dialog-title');
 dialog.innerHTML='<form method="dialog" class="stack"><h2 id="delete-dialog-title">确认删除</h2>'+
  '<p>'+esc(message)+'</p><div class="actions dialog-actions">'+
  '<button value="cancel" autofocus>取消</button><button class="danger" value="delete">'+
  icon('action-delete')+'删除</button></div></form>';
 return new Promise(resolve=>{
  dialog.addEventListener('close',()=>{dialog.remove();resolve(dialog.returnValue==='delete');},{once:true});
  document.body.append(dialog);
  dialog.showModal();
 });
}
const actions={
 route:v=>{document.querySelector('.measurement-dialog[open]')?.close();if(v==='reports')reportId=null;route(v);},
 'login-open':()=>{const dialog=document.querySelector('.login-dialog');if(dialog&&!dialog.open)dialog.showModal();},
 'login-password':()=>{
  const form=document.querySelector('[data-form="login"]');
  const input=form.elements.namedItem('password');
  const toggle=form.querySelector('[data-action="login-password"]');
  const show=input.type==='password';
  input.type=show?'text':'password';
  const label=show?'隐藏密码':'显示密码';
  toggle.title=label;
  toggle.setAttribute('aria-label',label);
  toggle.setAttribute('aria-pressed',String(show));
  toggle.innerHTML=icon(show?'eye-open':'eye-closed');
 },
 'archive-open':openArchive,
 'archive-save':batch=>{
  if(data.archives.some(entry=>entry.batch===batch)||[...runs.values()].some(r=>r.batch===batch&&active(r)))return;
  const reports=data.reports.filter(r=>r.batch===batch);
  if(!reports.length||!confirm('归档此模拟试验批次？'))return;
  data.archives.unshift(...clone(reports).map(report=>({...report,archivedAt:stamp()})));save();paint();openArchive(batch);
 },
 'archive-details':id=>{document.querySelector('.archive-dialog[open]')?.close();actions.report(id);},
 'archive-print':id=>{actions['archive-details'](id);requestAnimationFrame(()=>window.print());},
 'report-refresh':()=>{paint();notify('已刷新报告列表。');},
 'display-mode':value=>{displayMode=value;data.settings.displayMode=value;document.body.dataset.displayMode=value;save();render();const menu=document.querySelector('.account-menu');menu.open=true;menu.querySelector('[aria-pressed=true]').focus();},
 logout:()=>{if(!window.confirm('确定要退出当前登录吗？'))return;account='';settingEdits.clear();try{sessionStorage.removeItem('jdqjy-prototype-account');}catch{}route('login');},
 'bench-mode':v=>{queuedRetry=null;mode=v;paint();},
 config:v=>{slot=Number(v);if(active(runs.get(slot)))return notify('试验执行中，无法更改配置。');configDraft=clone(station(slot));route('config');},
 'aging-round':v=>{agingRound=Number(v);refreshMeasurement();},
 measure:v=>{agingRound=null;slot=Number(v);reportId=null;reportBack='workbench';openMeasurement(slot);},
 'close-measure':()=>{const dialog=document.querySelector('.measurement-dialog[open]');if(dialog){dialog.close();return;}const back=reportId?'reports':reportBack;reportId=null;route(back);},
 start,
 stop:openStopDialog,
 fault:v=>{stopBatch(runs.get(Number(v)),'模拟采集异常');paint();},
 online:v=>{const s=station(v);s.online=!s.online;if(!s.online)stopBatch(runs.get(s.n),'工位连接断开');events.push({slot:s.n,time:clock(),event:s.online?'模拟连接已建立':'模拟连接已断开'});save();render();},
 report:v=>{reportId=Number(v);route('measurement');},
 'report-print':v=>{actions.report(v);requestAnimationFrame(()=>window.print());},
 print:()=>window.print(),
 'report-resume':batch=>openReportRetry(batch),
 'report-batch-toggle':batch=>{if(!openedReportBatches.delete(batch))openedReportBatches.add(batch);paint();},
 'report-batch-delete':async batch=>{
  if([...runs.values()].some(run=>run.batch===batch&&active(run))||!await confirmDelete('确定删除模拟主任务 '+batch+'？'))return;
  data.reports=data.reports.filter(report=>report.batch!==batch);
  openedReportBatches.delete(batch);save();paint();notify('已删除模拟主任务。');
 },
 'model-link-select':v=>{if(modelDraft)captureModel(document.querySelector('[data-form=model]'));linkedCaseId=Number(v);paint();},
 'model-select':v=>{linkedCaseId=null;modelDraft=null;modelId=Number(v);paint();},
 'model-edit':v=>{if(modelId!==Number(v))modelTab='basic';modelId=Number(v);modelDraft=clone(byId('models',v));paint();},
 'model-new':()=>{modelDraft={id:0,code:'',name:'',brand:'',ratedVoltage:24,ratedCurrent:0,enabled:true,voltage:'DC24V',pairs:4,type:'转换触点（CO）',rules:makeRules(),cases:[]};modelTab='basic';paint();},
 'model-tab':v=>{if(modelDraft)captureModel(document.querySelector('[data-form="model"]'));modelTab=v;paint();},
 'model-cancel':()=>{modelDraft=null;paint();},
 'model-delete':async v=>{const id=Number(v);if(data.stations.some(s=>s.model===id))return notify('该型号仍有工位在使用，请先调整工位配置。');if(await confirmDelete('删除该型号和关联规则？')){data.models=data.models.filter(m=>m.id!==id);modelDraft=null;save();paint();}},
 'case-detail':v=>{caseId=Number(v);caseDraft=null;paint();},
 'case-edit':v=>{caseId=Number(v);caseDraft=clone(byId('cases',v));paint();},
 'case-new':()=>{caseId=null;caseDraft={...clone(baseCases[0]),id:0,name:'',desc:'',scope:''};paint();},
 'case-cancel':()=>{caseDraft=null;paint();},
 'case-clear-xml':()=>{captureCase(document.querySelector('[data-form="case"]'));delete caseDraft.xml;delete caseDraft.file;paint();},
 'case-import':importXml,
 'case-download':v=>{const c=byId('cases',v);download(c.name+'.xml','application/xml;charset=utf-8',xmlFor(c));},
 'case-delete':async v=>{const id=Number(v);if(data.stations.some(s=>s.caseId===id))return notify('该案例仍有工位在使用，请先调整工位配置。');if(await confirmDelete('删除该测试案例和型号关联？')){data.cases=data.cases.filter(c=>c.id!==id);for(const m of data.models)m.cases=m.cases.filter(c=>c!==id);save();paint();}},
 'settings-tab':v=>{settingsTab=v;userDraft=null;paint();},
 'settings-browse':async key=>{
  const field=document.querySelector('[data-form="settings"]').elements.namedItem(key);
  if(!window.showDirectoryPicker){field.focus();return notify('当前浏览器支持手动输入目录。');}
  try{const directory=await window.showDirectoryPicker();if(field.isConnected){field.value=directory.name;field.dispatchEvent(new Event('input',{bubbles:true}));}}
  catch(error){if(error.name!=='AbortError'){field.focus();notify('请手动输入目录。');}}
 },
 'user-new':()=>{userDraft={id:0,name:'',display:'',role:'操作员'};paint();},
 'user-edit':v=>{userDraft=clone(byId('users',v));paint();},
 'user-cancel':()=>{userDraft=null;paint();},
 'user-delete':async v=>{if(await confirmDelete('删除该原型用户？')){data.users=data.users.filter(u=>u.id!==Number(v));save();paint();}},
 'log-tab':v=>{logTab=v;paint();},
 'log-select':openLogDetail,
 'log-help':()=>{
  const dialog=document.createElement('dialog');
  dialog.className='log-help';
  dialog.setAttribute('aria-labelledby','log-help-title');
  dialog.innerHTML='<form method="dialog" class="stack"><h2 id="log-help-title">BACP V1 协议说明</h2>'+
   '<p>多字节字段为小端序。</p><p>BA 同步字 | 版本 | 命令 | 从机 ID | 通道 | 标志 | 序号 | 参数 | 载荷长度 | 载荷 | CRC16/MODBUS</p>'+
   '<p>标志 bit0 表示要求应答，bit1 表示当前为应答帧。</p><div class="actions">'+button('关闭','','',{submit:true})+'</div></form>';
  dialog.addEventListener('close',()=>dialog.remove(),{once:true});
  document.body.append(dialog);dialog.showModal();
 },
 'log-clear':()=>{packets.length=0;events.length=0;selectedLog=null;paint();notify('已清空通信日志。');}
};
async function demoPasswordDigest(name,password){
 const bytes=new TextEncoder().encode(name+'\0'+password);
 const hash=await crypto.subtle.digest('SHA-256',bytes);
 return [...new Uint8Array(hash)].map(byte=>byte.toString(16).padStart(2,'0')).join('');
}
const forms={
 login:async f=>{const name=f.get('name').trim(),u=data.users.find(u=>u.name===name);
 if(!u||(u.demoPassword?await demoPasswordDigest(name,f.get('password'))!==u.demoPassword:f.get('password')!=='admin123')){document.querySelector('.error').textContent='账号或密码错误。演示账号为 admin。';return;}
 account=name;u.last=stamp();save();try{sessionStorage.setItem('jdqjy-prototype-account',name);if(f.has('remember'))localStorage.setItem('jdqjy-remember-account',name);else localStorage.removeItem('jdqjy-remember-account');}catch{}route(document.body.dataset.startPage||location.hash.slice(1)||'home');},
 config:f=>{const s=station(slot),m=byId('models',f.get('station-model')),c=byId('cases',f.get('station-case')),serial=f.get('serial').trim();
 if(active(runs.get(slot))||!m||!c?.enabled||!m.cases.includes(c.id)||!serial)return notify('请选择已关联的测试案例并填写 DUT 序列号。');
 if(!metricKeys(m,c).length)return notify('当前型号和案例没有启用指标。');
 Object.assign(s,{model:m.id,caseId:c.id,serial});configDraft=null;save();route('workbench');notify('工位配置已保存。');},
 'model-filter':f=>{filters.models=Object.fromEntries(f);modelDraft=null;paint();},
 'case-filter':f=>{filters.cases=Object.fromEntries(f);paint();},
 'report-filter':f=>{filters.reports.q=f.get('q').trim();paint();},
 model:(f,form)=>{captureModel(form);const error=validateModel();if(error)return notify(error);
 const m=modelDraft;if(!m.id){m.id=Date.now();data.models.push(m);}else data.models[data.models.findIndex(x=>x.id===m.id)]=m;
 modelId=m.id;modelDraft=null;save();paint();notify('型号、指标和案例关联已保存。');},
 case:(f,form)=>{captureCase(form);const c=caseDraft;if(!c.name||!c.version||!caseConfigValid(c))return notify('案例名称、版本或执行参数无效。');
 if(data.cases.some(x=>x.id!==c.id&&x.name===c.name&&x.version===c.version))return notify('同名同版本案例已存在。');
 if(!c.id){c.id=Date.now();data.cases.push(c);}else data.cases[data.cases.findIndex(x=>x.id===c.id)]=c;
 caseId=c.id;caseDraft=null;save();paint();notify('测试案例已保存。');},
 settings:f=>{const next={...data.settings};for(const [,items] of settingGroups)for(const [key,,type] of items){const value=f.get(key);next[key]=type===true?f.has(key):typeof type==='number'?Number(value):value.trim();if(value!==null&&!String(value).trim())return notify('请填写所有运行配置。');}
 data.settings=next;settingEdits.clear();save();render();notify('设置已保存到浏览器。');},
 user:async f=>{const draft=userDraft,name=draft.id?draft.name:f.get('name').trim(),display=f.get('display').trim(),password=f.get('password');
 if(!name||!display||data.users.some(u=>u.name===name&&u.id!==userDraft.id))return notify('账号重复或信息为空。');
 if((!draft.id||password)&&password.length<6)return notify('密码至少需要 6 位。');
 const u={...draft,name,display,role:f.get('role')};
 if(password){try{u.demoPassword=await demoPasswordDigest(name,password);}catch{return notify('当前浏览器无法保存演示密码。');}}
 if(userDraft!==draft)return;
 if(!u.id){u.id=Date.now();data.users.push(u);}else data.users[data.users.findIndex(x=>x.id===u.id)]=u;
 userDraft=null;save();paint();notify('原型用户已保存。');},
 hex:f=>{const compact=f.get('hex').replace(/\s/g,'').toUpperCase();if(!/^(?:[A-F0-9]{2}){1,512}$/.test(compact))return notify('请输入最多 512 字节的完整 HEX。');
 const n=Number(f.get('station'));appendLog('TX',n,'手动报文 · 模拟',compact.match(/../g).join(' '));if(!follow)selectedLog=packets.at(-1).id;paint();notify('已写入本地模拟通信日志。');}
};
document.addEventListener('click',e=>{
 const target=e.target.closest('[data-action]');
 if(!target||target.disabled)return;
 if(target.matches('a[href]')){
  if(e.defaultPrevented||e.button!==0||e.ctrlKey||e.metaKey||e.shiftKey||e.altKey)return;
  e.preventDefault();
 }
 actions[target.dataset.action]?.(target.dataset.value);
});
document.addEventListener('submit',e=>{const handler=forms[e.target.dataset.form];if(!handler)return;e.preventDefault();handler(new FormData(e.target),e.target);});
document.addEventListener('input',e=>{const login=e.target.form;if(login?.dataset.form==='login'){login.querySelector('[type=submit]').disabled=!(login.elements.name.value.trim()&&login.elements.password.value);login.querySelector('.error').textContent='';}if(e.target.name==='hex'&&e.target.form?.dataset.form==='hex')e.target.form.querySelector('[type=submit]').disabled=!e.target.value.trim();if(e.target.form?.dataset.form==='settings'&&e.target.name){
  settingEdits.set(e.target.name,e.target.type==='checkbox'?e.target.checked:e.target.value);
  if(e.target.name==='theme')applyTheme();
  e.target.form.querySelector('[type=submit]').disabled=false;
 }
 if(page==='config'&&e.target.name==='serial'){configDraft.serial=e.target.value;const destination=$('screen').querySelector('#station-config-dialog .slot-config-preview dd:nth-of-type(4)');if(destination)destination.textContent=configDraft.serial.trim()||'—';e.target.form.querySelector('[type=submit]').disabled=!configCanSave(configDraft);}});
document.addEventListener('change',e=>{
 if(e.target.matches('[data-aging-round]')){agingRound=Number(e.target.value);refreshMeasurement();return;}
 if(e.target.matches('[name="log-follow"]')){
  follow=e.target.checked;
  if(follow)selectedLog=packets.at(-1)?.id;
  paint();
  document.querySelector('[name="log-follow"]')?.focus({preventScroll:true});
  return;
 }
 if(e.target.matches('[data-aging-follow]')){agingRound=e.target.checked?null:Number(document.querySelector('[data-aging-round]').value);refreshMeasurement();return;}
 const {name,value}=e.target;
 if(name?.startsWith('link-')&&e.target.form?.dataset.form==='model'){captureModel(e.target.form);if(e.target.checked)linkedCaseId=Number(name.slice(5));paint();return;}
 if(name?.startsWith('en-')&&e.target.form?.dataset.form==='model'){
  const required=e.target.form.elements.namedItem('req-'+name.slice(3));
  required.disabled=!e.target.checked;
  if(required.disabled)required.checked=false;
 }
 if(name==='batch-case'){
  if([...runs.values()].some(active)){paint();return;}
  const chosen=byId('cases',value);
  if(!chosen?.enabled)return;
  queuedRetry=null;batchCaseId=chosen.id;
  for(const entry of data.stations){
   if(!entry.online)continue;
   const model=byId('models',entry.model);
   entry.caseId=model?.cases.includes(chosen.id)?chosen.id:0;
  }
  save();render();return;
 }
 if(name==='work-slot'){slot=Number(value);render();}
 if(page==='config'&&name==='station-model'){configDraft.model=Number(value);configDraft.caseId=0;paint();}
 if(page==='config'&&name==='station-case'){configDraft.caseId=Number(value);paint();}
 if(name==='case-mode'&&page==='cases'){captureCase(e.target.form);caseDraft.mode=value;delete caseDraft.xml;delete caseDraft.file;paint();}
});
window.addEventListener('hashchange',()=>{const requested=location.hash.slice(1);if(page!==requested)openRoute();});

const ICONS = {"action-delete":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M4 7h16\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\n  <path d=\"M9.5 7V5.2c0-.7.5-1.2 1.2-1.2h2.6c.7 0 1.2.5 1.2 1.2V7\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linejoin=\"round\"/>\n  <path d=\"M6.5 7l.8 11.1c.1 1 .9 1.9 2 1.9h5.4c1.1 0 1.9-.8 2-1.9L17.5 7\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linejoin=\"round\"/>\n  <path d=\"M10 11v5M14 11v5\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\n</svg>\n","action-edit":"<!-- 作者 Liangjie，2026-11-26。列表行编辑操作。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n  <path d=\"m15 5 4 4M4 20l1-5L16 4a2.8 2.8 0 0 1 4 4L9 19z\"/>\n</svg>\n","action-export":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M12 3v11m0 0 4-4m-4 4-4-4M5 15v4a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2v-4\" stroke=\"#54d6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n</svg>\n","action-view":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\">\n  <path d=\"M2.5 12s3.5-6 9.5-6 9.5 6 9.5 6-3.5 6-9.5 6-9.5-6-9.5-6Z\" stroke=\"#54d6ff\" stroke-width=\"1.8\"/>\n  <circle cx=\"12\" cy=\"12\" r=\"2.8\" stroke=\"#54d6ff\" stroke-width=\"1.8\"/>\n</svg>\n","check":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"14\" height=\"14\" viewBox=\"0 0 14 14\">\n  <path d=\"M3 7.2 5.7 10 11 4.4\" fill=\"none\" stroke=\"#08111f\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n</svg>\n","eye-closed":"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 20\" fill=\"none\">\r\n  <!-- 眼眶 -->\r\n  <path d=\"M2 10 C6 4 14 4 18 10 C14 16 6 16 2 10 Z\"\r\n        stroke=\"#8ea6c7\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\r\n  <!-- 瞳孔 -->\r\n  <circle cx=\"10\" cy=\"10\" r=\"3\" fill=\"#8ea6c7\"/>\r\n  <!-- 斜线：表示密码已遮盖 -->\r\n  <line x1=\"3\" y1=\"17\" x2=\"17\" y2=\"3\"\r\n        stroke=\"#ff5378\" stroke-width=\"1.8\" stroke-linecap=\"round\"/>\r\n</svg>\r\n","eye-open":"<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 20 20\" fill=\"none\">\r\n  <!-- 眼眶：上下两段贝塞尔曲线围成杏形 -->\r\n  <path d=\"M2 10 C6 4 14 4 18 10 C14 16 6 16 2 10 Z\"\r\n        stroke=\"#8ea6c7\" stroke-width=\"1.5\" stroke-linejoin=\"round\"/>\r\n  <!-- 瞳孔 -->\r\n  <circle cx=\"10\" cy=\"10\" r=\"3\" fill=\"#8ea6c7\"/>\r\n</svg>\r\n","home-arrow":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M4 12h15m-6-6 6 6-6 6\"/></svg>\r\n","home-gear":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m10 2-.7 3-1.8.8-2.7-1.6L2 7l1.6 2.7L3 12l-1 2 2 3 3-.5 2 1.5.7 3h4.6l.7-3 2-1.5 3 .5 2-3-1-2-.6-2.3L22 7l-2.8-2.8-2.7 1.6-1.8-.8-.7-3z\"/><circle cx=\"12\" cy=\"11.5\" r=\"3.2\"/></svg>\r\n","home-lab":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\r\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#37e8fb\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M9 3h6m-5 0v6l-5.3 9a2 2 0 0 0 1.7 3h11.2a2 2 0 0 0 1.7-3L14 9V3M8 15h8\"/><circle cx=\"11\" cy=\"17.5\" r=\".55\"/><circle cx=\"14.5\" cy=\"18.5\" r=\".55\"/></svg>\r\n","home-layers":"<!-- 作者 Liangjie，2026-11-26。首页功能入口。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#edf6ff\" stroke-width=\"1.8\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m12 2 10 5-10 5L2 7zm-10 10 10 5 10-5M2 17l10 5 10-5\"/></svg>\r\n","logout":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#ff9aae\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M10 17l5-5-5-5\"/><path d=\"M15 12H3\"/><path d=\"M21 19V5a2 2 0 0 0-2-2h-5\"/><path d=\"M14 21h5a2 2 0 0 0 2-2\"/></svg>\r\n","nav-about":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><circle cx=\"12\" cy=\"12\" r=\"10\"/><line x1=\"12\" y1=\"16\" x2=\"12\" y2=\"12\"/><line x1=\"12\" y1=\"8\" x2=\"12.01\" y2=\"8\"/></svg>\r\n","nav-config":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><line x1=\"4\" y1=\"21\" x2=\"4\" y2=\"14\"/><line x1=\"4\" y1=\"10\" x2=\"4\" y2=\"3\"/><line x1=\"12\" y1=\"21\" x2=\"12\" y2=\"12\"/><line x1=\"12\" y1=\"8\" x2=\"12\" y2=\"3\"/><line x1=\"20\" y1=\"21\" x2=\"20\" y2=\"16\"/><line x1=\"20\" y1=\"12\" x2=\"20\" y2=\"3\"/><line x1=\"1\" y1=\"14\" x2=\"7\" y2=\"14\"/><line x1=\"9\" y1=\"8\" x2=\"15\" y2=\"8\"/><line x1=\"17\" y1=\"16\" x2=\"23\" y2=\"16\"/></svg>\r\n","nav-home":"<!-- 作者 Liangjie，2026-11-26。返回主界面。 -->\n<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n  <path d=\"M3 10 12 3l9 7v10H3zm6 10v-7h6v7\"/>\n</svg>\n","nav-users":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#8ea6c7\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M17 21v-2a4 4 0 0 0-4-4H5a4 4 0 0 0-4 4v2\"/><circle cx=\"9\" cy=\"7\" r=\"4\"/><path d=\"M23 21v-2a4 4 0 0 0-3-3.87\"/><path d=\"M16 3.13a4 4 0 0 1 0 7.75\"/></svg>\r\n","tab-relay":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><rect x=\"5\" y=\"4\" width=\"14\" height=\"16\" rx=\"2\"/><path d=\"M9 8h6\"/><path d=\"M9 12h2\"/><path d=\"M13 12h2\"/><path d=\"M9 16h2\"/><path d=\"M13 16h2\"/><path d=\"M3 8h2\"/><path d=\"M3 16h2\"/><path d=\"M19 8h2\"/><path d=\"M19 16h2\"/></svg>\r\n","tab-report":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z\"/><path d=\"M14 2v6h6\"/><path d=\"M8 17v-3\"/><path d=\"M12 17v-6\"/><path d=\"M16 17v-4\"/></svg>\r\n","tab-system":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M4 6h10\"/><path d=\"M18 6h2\"/><path d=\"M4 12h2\"/><path d=\"M10 12h10\"/><path d=\"M4 18h8\"/><path d=\"M16 18h4\"/><circle cx=\"16\" cy=\"6\" r=\"2\"/><circle cx=\"8\" cy=\"12\" r=\"2\"/><circle cx=\"14\" cy=\"18\" r=\"2\"/></svg>\r\n","tab-task":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><rect x=\"3\" y=\"5\" width=\"18\" height=\"12\" rx=\"2\"/><path d=\"M7 13h3l2-5 3 8 2-5h2\"/><path d=\"M9 21h6\"/><path d=\"M12 17v4\"/></svg>\r\n","tab-testcase":"<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"24\" height=\"24\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"#7fb8d8\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M9 3h6l1 2h3a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2h3z\"/><path d=\"M9 3h6\"/><path d=\"m8 13 2 2 4-5\"/><path d=\"M15 15h2\"/></svg>\r\n"};
const CASE_XML = {"RATED":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <!-- Header仅用于Qt界面显示、案例检索和版本管理，不直接下发MCU。 -->\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"额定电压综合测试\"\r\n            desc=\"在24V额定电压下完成线圈、触点、吸合和释放动态测试\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <!--\r\n      RATED是单次固定电压测试，只配置ratedVoltageMv，单位mV。\r\n      测试指标由型号与案例的数据库关联配置，XML只定义执行流程。\r\n      指标上下限由Qt从数据库读取，不在本XML中重复保存。\r\n    -->\r\n    <RelayTestRule mode=\"RATED\"\r\n                   ratedVoltageMv=\"24000\"/>\r\n    <!--\r\n      Workflow用于描述跨Qt和MCU的标准执行顺序；action只供界面显示，不作为可执行协议内容。\r\n      owner=Qt表示程控电源等上位机动作，owner=MCU表示板端实时动作，Qt+MCU表示双方协同。\r\n      初始24V由Qt在任务启动前设置并确认回读稳定；随后按配置、计划、综合校验、启动顺序推进。\r\n      POWER_APPLIED(0x25)只响应任务运行期间MCU发出的POWER_REQUEST，不用于初始电压预置。\r\n    -->\r\n    <Workflow mode=\"RATED\">\r\n        <Step order=\"1\" code=\"SAFE_CHECK\" owner=\"MCU\" action=\"确认K0和NMOS断开并检查初始触点\"/>\r\n        <Step order=\"2\" code=\"SET_POWER\" owner=\"Qt\" voltageSource=\"ratedVoltageMv\" action=\"程控电源直接设置24V并使用系统保护限值\"/>\r\n        <Step order=\"3\" code=\"ARM_ACQUISITION\" owner=\"MCU\" action=\"确认外部100mA触点恒流源已就绪，并启动统一计时、ADC DMA和比较器捕获；MCU不控制恒流源启停\"/>\r\n        <Step order=\"4\" code=\"SET_K0\" owner=\"MCU\" state=\"1\" action=\"闭合K0\"/>\r\n        <Step order=\"5\" code=\"SET_NMOS\" owner=\"MCU\" state=\"1\" timestamp=\"t0\" action=\"闭合NMOS并记录线圈上电时刻\"/>\r\n        <Step order=\"6\" code=\"MEASURE_PICKUP\" owner=\"MCU\" action=\"计算线圈、4组触点、吸合断开、吸合和吸合回跳指标\"/>\r\n        <Step order=\"7\" code=\"SET_NMOS\" owner=\"MCU\" state=\"0\" timestamp=\"t2\" action=\"断开NMOS并记录线圈断电时刻\"/>\r\n        <Step order=\"8\" code=\"MEASURE_RELEASE\" owner=\"MCU\" action=\"计算释放断开、释放和释放回跳指标\"/>\r\n        <Step order=\"9\" code=\"SAFE_FINISH\" owner=\"Qt+MCU\" action=\"关闭100mA电流源、电源归零、断开K0并汇总结果\"/>\r\n    </Workflow>\r\n    <!--\r\n      channel=\"NC,NO\"会被Qt展开为channel=1和channel=2两条接触电阻配置。\r\n      MCU通过METRIC_RESULT(0x34)上报结果；物理量在协议内使用整数基础单位，避免浮点和字符串。\r\n    -->\r\n    <!-- 正常完成、停止、超时或故障均执行：MCU断开NMOS/K0，Qt将电源归零；外部触点恒流源由现场安全措施关闭。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n","AGING":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"老化测试\"\r\n            desc=\"在24V额定电压下循环吸合与释放并统计性能漂移\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <RelayTestRule mode=\"AGING\"\r\n                   ratedVoltageMv=\"24000\"\r\n                   cycleCount=\"10\"\r\n                   cycleDelayMs=\"3000\"/>\r\n    <Workflow mode=\"AGING\">\r\n        <Step \r\n              order=\"1\" \r\n              code=\"SET_POWER\" \r\n              owner=\"Qt\"\r\n              targetSource=\"ratedVoltageMv\"\r\n              action=\"任务启动前将程控电源升到24V并确认回读稳定；该初始预置不发送POWER_APPLIED\"/>\r\n        <Step order=\"2\" \r\n              code=\"SET_K0\" \r\n              owner=\"MCU\" \r\n              state=\"1\"\r\n              action=\"收到电源到位确认后闭合K0，并在整个老化试验中保持\"/>\r\n        <Cycle countSource=\"cycleCount\">\r\n            <Step order=\"3\"\r\n                  code=\"SET_NMOS\"\r\n                  owner=\"MCU\"\r\n                  state=\"1\"\r\n                  action=\"闭合NMOS，MCU内部记录线圈上电时刻\"/>\r\n            <Step order=\"4\"\r\n                  code=\"MEASURE_METRICS\"\r\n                  owner=\"MCU\"\r\n                  action=\"NMOS闭合后计算并上报本轮线圈、触点和动作时间指标\"/>\r\n            <Step order=\"5\"\r\n                  code=\"SET_NMOS\"\r\n                  owner=\"MCU\"\r\n                  state=\"0\"\r\n                  action=\"断开NMOS，MCU内部完成释放事件捕获和本轮收尾；随后进入下一轮\"/>\r\n        </Cycle>\r\n    </Workflow>\r\n  \r\n    <Statistics items=\"successRate,min,max,average,outOfLimitCount,firstFaultCycle,lastFaultCycle\"/>\r\n    <!-- CONTACT_SOURCE_OFF表示现场外部安全动作，MCU只监测恒流源，不控制其启停。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n","STEP_UP":"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<TCGL schemaVersion=\"1.0\">\r\n    <!-- Header仅用于Qt界面显示、案例检索和版本管理，不直接下发MCU。 -->\r\n    <Header basic=\"继电器智能校验装置测试案例\"\r\n            name=\"DC24V四组转换触点步进升压测试\"\r\n            desc=\"步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压\"\r\n            scope=\"55.34.9.024.0040,MY4N-02-DC24\"\r\n            tcType=\"2\" tcVersion=\"1.0\" tool=\"继电器智能校验装置\"/>\r\n    <Preparation>\r\n        <step id=\"1\" content=\"匹配Finder或OMRON DC24V四组转换触点型号并读取各自指标\"/>\r\n        <step id=\"2\" content=\"确认程控电源、MCU、ADC、比较器和BACP通信正常\"/>\r\n        <step id=\"3\" content=\"确认K0、NMOS及100mA触点测试电流源均断开\"/>\r\n        <step id=\"4\" content=\"确认4组NC闭合且NO断开\"/>\r\n    </Preparation>\r\n    <!--\r\n      STEP_UP只配置步进扫描实际需要的起始电压、最高电压和步长，单位均为mV。\r\n      测试指标由型号与案例的数据库关联配置，XML只定义执行流程。\r\n    -->\r\n    <RelayTestRule mode=\"STEP_UP\"\r\n                   startVoltageMv=\"10000\" maxVoltageMv=\"29000\"\r\n                   stepVoltageMv=\"500\"/>\r\n    <!--\r\n      Workflow描述Qt与MCU协同顺序；action只用于界面提示，不作为脚本或协议负载执行。\r\n      voltageSource/startSource/stepSource/maxSource引用RelayTestRule中的同名属性。\r\n      Qt负责程控电源步进，MCU负责K0、NMOS、ADC和触点边沿捕获。\r\n    -->\r\n    <Workflow mode=\"STEP_UP\">\r\n        <Step order=\"1\" code=\"SAFE_CHECK\" owner=\"MCU\" action=\"确认K0和NMOS断开并检查初始触点\"/>\r\n        <Step order=\"2\" code=\"SET_POWER\" owner=\"Qt\" voltageSource=\"startVoltageMv\" action=\"程控电源设置起始电压并使用系统保护限值\"/>\r\n        <Step order=\"3\" code=\"ARM_ACQUISITION\" owner=\"MCU\" action=\"启动统一计时、ADC DMA和比较器边沿捕获\"/>\r\n        <Step order=\"4\" code=\"SET_K0\" owner=\"MCU\" state=\"1\" action=\"闭合K0\"/>\r\n        <Step order=\"5\" code=\"SET_NMOS\" owner=\"MCU\" state=\"1\" action=\"闭合NMOS\"/>\r\n        <Step order=\"6\" code=\"LOOP_STEP_VOLTAGE\" owner=\"Qt+MCU\" startSource=\"startVoltageMv\" stepSource=\"stepVoltageMv\" maxSource=\"maxVoltageMv\" action=\"Qt按步长逐点升压全程至最高电压，MCU轮询触点比较器：四组全NO稳态记录AMC CH1为吸合电压；升到最高电压后保持不变，等固件发布全部指标并TEST_FINISHED后Qt才断开程控电源（无降压段时释放/保持电压valid=0）\"/>\r\n        <Step order=\"7\" code=\"CAPTURE_PICKUP_VOLTAGE\" owner=\"MCU\" action=\"四组触点全部稳定切换到NO瞬间记录AMC131M02 CH1实际线圈电压为吸合电压\"/>\r\n        <Step order=\"8\" code=\"SET_NMOS\" owner=\"MCU\" state=\"0\" action=\"释放取值完成后断开NMOS\"/>\r\n        <Step order=\"9\" code=\"CAPTURE_RELEASE_VOLTAGE\" owner=\"MCU\" action=\"降0V回落斜坡期间四组触点全部恢复NC稳态时记录AMC131M02 CH1实际线圈电压为释放电压\"/>\r\n        <Step order=\"10\" code=\"CALCULATE_HOLD_VOLTAGE\" owner=\"MCU\" formula=\"lastStableBeforeRelease\" action=\"保持电压直接取[释放电压,吸合电压]区间双帧发布\"/>\r\n        <Step order=\"11\" code=\"SAFE_FINISH\" owner=\"Qt+MCU\" action=\"电源归零、断开K0并汇总结果\"/>\r\n    </Workflow>\r\n    <!--\r\n      itemBit=2、3、4分别对应吸合电压、保持电压和释放电压，也对应metricMask的bit2至bit4。\r\n      name只供显示和数据库一致性检查；阈值及单位由Qt从数据库读取后写入0x20指标配置。\r\n      MCU以PH13下降沿/上升沿触发判定，电压取值始终来自AMC131M02 CH1线圈实测，\r\n      通过METRIC_RESULT(0x34)上报；保持电压直接取[释放,吸合]区间（通道0xFE/0xFD双帧）。\r\n    -->\r\n    <!-- 正常完成、停止、超时或故障均执行：NMOS断开、程控电源归零、K0断开。 -->\r\n    <SafetyFinalize order=\"NMOS_OFF,POWER_ZERO,K0_OFF\"/>\r\n</TCGL>\r\n"};
migrateLegacyBatchNumbers();
openRoute(); setInterval(tick, 650); setInterval(updateStatus, 1000);
