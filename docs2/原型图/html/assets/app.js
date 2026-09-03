/* ============================================================
   app.js — 原型共享数据、顶栏导航、示意图生成与通用组件
   数据与 seed.sql / 双端代码逻辑保持一致
   ============================================================ */
const WB_MODELS = [
  { code:'55.34.9.024.0040', name:'Finder 55.34', voltage:'DC24V', pairs:4, coil:'600 Ω',
    ratedPower:0.960, ratedResistance:600, resistanceRule:'600 Ω（23℃）', resistanceStd:[540,660], caseIds:[0,1,2] },
  { code:'MY4N-02-DC24', name:'OMRON MY4N', voltage:'DC24V', pairs:4, coil:'636 Ω',
    ratedPower:0.900, ratedResistance:636, resistanceRule:'636 Ω（±15%，23℃）', resistanceStd:[540,731], caseIds:[0,1,2] },
];
const WB_MODEL = WB_MODELS[0];
const WB_CASES = [
  { name:'额定电压综合测试', mode:'额定电压综合', param:'24.000V · 1轮',
    metrics:'指标 10项/10条规则：功率、阻抗、接触、吸合断开…' },
  { name:'步进升压测试', mode:'步进升压', param:'0.000→24.000V · 步长0.500V',
    metrics:'指标 3项/3条规则：吸合电压、保持电压、释放电压' },
  { name:'老化试验（5轮）', mode:'老化测试', param:'24.000V · 5轮 · 间隔500ms',
    metrics:'指标 10项/10条规则：功率、阻抗、接触、吸合断开…' },
];
/* 8 个工位：rec=已识别，cls=状态配色，ci=案例下标(null=未连接)，
   connected=TCP 连接（【下位机①】onConnectionStateChanged 驱动），
   checking/pending=校验中/等待启动确认（期间锁定配置） */
const SLOTS = [
  { n:1, rec:true, cls:'ok',   state:'已完成',        mi:1, ci:1, connected:true },
  { n:2, rec:true, cls:'run',  state:'第3/5轮 · 执行中', mi:0, ci:2, connected:true, current:true },
  { n:3, rec:true, cls:'ok',   state:'已完成',        mi:0, ci:0, connected:true },
  { n:4, rec:false },
  { n:5, rec:false },
  { n:6, rec:true, cls:'warn', state:'待校验',        mi:1, ci:1, connected:true },
  { n:7, rec:true, cls:'off',  state:'未连接',        mi:0, ci:null, connected:false },
  { n:8, rec:false },
];
/* 老化第3轮明细（取自真实任务日志）+ 各列判定上限（ms / mΩ） */
const AGING_ROWS = [
  ['G1','41.000','40.000','9.074','11.958','1.748','3.940','4.847','3.023'],
  ['G2','41.000','44.000','9.214','12.026','1.469','3.926','4.827','3.123'],
  ['G3','41.000','41.000','8.817','12.016','1.463','3.925','4.853','2.759'],
  ['G4','43.000','42.000','8.824','12.005','1.495','3.903','4.850','2.930'],
];
const AGING_STD = [100,100,10,10,2,5,5,2];
const USER = { name:'admin', role:'管理员' };

const $ = id => document.getElementById(id);
function qs(k){ return new URLSearchParams(location.search).get(k); }

let toastTimer = null;
function toast(msg){
  let t = $('toast');
  if (!t){ t = document.createElement('div'); t.id = 'toast'; document.body.appendChild(t); }
  t.textContent = msg; t.classList.add('show');
  clearTimeout(toastTimer); toastTimer = setTimeout(() => t.classList.remove('show'), 2600);
}

/* ===== 触点示意图：按型号触点对数动态生成（释放态杠杆接NC） ===== */
function sketchSVG(pairs, coil, big){
  const W = big?560:312, H = big?200:104;
  const coilW = big?110:64, coilH = big?84:48, coilX = big?24:16, coilY = (H-coilH)/2;
  const x0 = coilX + coilW + (big?50:34);
  const step = (W - x0 - (big?20:10)) / pairs;
  let g = '';
  for (let i = 0; i < pairs; ++i){
    const cx = x0 + step*i + step/2 - 6;
    const ncY = big?40:26, comY = big?H/2:46, noY = big?H-40:58;
    g += `<line x1="${cx}" y1="${comY}" x2="${cx+10}" y2="${ncY}" stroke="#67f7b1" stroke-width="1.4"/>
          <circle cx="${cx+10}" cy="${ncY}" r="${big?5:3.5}" fill="#67f7b1"/>
          <line x1="${cx}" y1="${comY}" x2="${cx+13}" y2="${noY}" stroke="#45d7ff" stroke-width="1.2" stroke-dasharray="3,2"/>
          <circle cx="${cx+13}" cy="${noY}" r="${big?5:3.5}" fill="none" stroke="#8ea6c7"/>
          <circle cx="${cx}" cy="${comY}" r="${big?5:3.5}" fill="#ebf3ff"/>
          <text x="${cx-(big?10:8)}" y="${H-(big?16:14)}" fill="#ebf3ff" font-size="${big?13:10}">G${i+1}</text>`;
  }
  return `<svg width="100%" height="100%" viewBox="0 0 ${W} ${H}" preserveAspectRatio="xMidYMid meet">
    <rect x="${coilX}" y="${coilY}" width="${coilW}" height="${coilH}" rx="8" fill="rgba(255,142,60,.12)" stroke="rgba(255,142,60,.5)"/>
    <text x="${coilX+coilW/2}" y="${coilY+coilH/2-2}" fill="#ff8e3c" font-size="${big?13:11}" text-anchor="middle">线圈</text>
    <text x="${coilX+coilW/2}" y="${coilY+coilH/2+16}" fill="#ff8e3c" font-size="${big?11:10}" text-anchor="middle">${coil}</text>
    <text x="${x0-(big?34:22)}" y="${coilY+12}" fill="#67f7b1" font-size="${big?10:8.5}">NC</text>
    <text x="${x0-(big?30:18)}" y="${coilY+coilH-6}" fill="#45d7ff" font-size="${big?10:8.5}">NO</text>
    <text x="${x0-(big?46:24)}" y="${coilY+coilH-2}" fill="#8ea6c7" font-size="${big?10:8.5}">COM</text>${g}</svg>`;
}

/* ===== 顶栏（各主页面共用，active 高亮当前导航） ===== */
const NAV = [['workbench','实验工作台'],['report','校验报告'],['model','型号管理'],['case','测试案例'],['settings','系统设置']];
function topbarHTML(active){
  return `<div class="topbar">
    <div class="brandmark">R</div><div class="brand"><span>继电器智能校验装置</span></div>
    ${NAV.map(([k,label]) => `<a class="navtab ${active===k?'active':''}" href="${k}.html">${label}</a>`).join('')}
    <div class="flex1"></div>
    <button class="userbtn" onclick="toggleUserMenu(event)"><span class="avatar">A</span> admin ▾</button>
  </div>`;
}
function mountChrome(active){
  const tb = $('topbar');
  if (tb) tb.innerHTML = topbarHTML(active);
  if (!$('toast')){
    const t = document.createElement('div'); t.id = 'toast'; document.body.appendChild(t);
  }
}
function statusbarHTML(){
  return `<div class="statusbar"><span>Session #1024</span><span>型号 55.34.9.024.0040</span>
    <span>批次 LOT-20260426</span><span>工位2电压 24.000 V</span><span>轮次 3 · 62.5%</span>
    <span class="flex1"></span><span>2026-08-28 15:51:32</span></div>`;
}

/* ===== 用户菜单（用户信息 / 通信调试 / 退出登录） ===== */
function toggleUserMenu(e){
  if (e) e.stopPropagation();
  let um = $('userMenu'), bd = $('userMenuBackdrop');
  if (!um){
    um = document.createElement('div'); um.id = 'userMenu';
    bd = document.createElement('div'); bd.id = 'userMenuBackdrop';
    bd.onclick = hideUserMenu;
    document.body.append(bd, um);
  }
  if (um.style.display === 'block'){ hideUserMenu(); return; }
  um.innerHTML = `
    <div class="um-head">
      <div class="avatar" style="width:34px;height:34px">A</div>
      <div><div style="font-size:13px;font-weight:600">${USER.name}</div>
      <div class="sechint" style="font-size:11px">${USER.role}</div></div>
    </div><div class="um-div"></div>
    <a class="um-item" href="comm.html">🛠 通信调试窗口</a>
    <div class="um-div"></div>
    <a class="um-item danger" href="login.html">⏻ 退出登录</a>`;
  um.style.display = 'block'; bd.style.display = 'block';
}
function hideUserMenu(){
  const um = $('userMenu'), bd = $('userMenuBackdrop');
  if (um) um.style.display = 'none';
  if (bd) bd.style.display = 'none';
}
document.addEventListener('click', e => {
  if (!e.target.closest('#userMenu') && !e.target.closest('.userbtn')) hideUserMenu();
});
document.addEventListener('keydown', e => { if (e.key === 'Escape') hideUserMenu(); });
/* Esc 统一关闭任务进度/报告弹窗 */
document.addEventListener('keydown', e => {
  if (e.key === 'Escape') ['slotConfigModal','reportDialogHost'].forEach(id => {
    const h = $(id); if (h && h.innerHTML) h.innerHTML = '';
  });
});

/* ===== 老化/额定任务详情共用：触点指标表（超限标红） ===== */
function agingRowsHTML(rows = AGING_ROWS, showUnit = false){
  return rows.map(r => `<tr>${r.map((v,i) => {
    const lim = AGING_STD[i-1];
    const bad = i >= 1 && parseFloat(v) > lim;
    const unit = showUnit && i > 0 ? (i <= 2 ? ' mΩ' : ' ms') : '';
    return `<td style="color:${bad?'var(--bad)':'inherit'}" class="${i===0?'':'mono'}">${v}${unit}${bad?' ↑':''}</td>`;
  }).join('')}</tr>`).join('');
}

/* ===== 工作台/校验报告共用的任务详情弹框 ===== */
function metricRowsForCycle(cycle){
  return AGING_ROWS.map((row,rowIndex)=>row.map((value,columnIndex)=>{
    if (columnIndex === 0) return value;
    const number = Number(value);
    return Number.isFinite(number) ? (number + (cycle-3)*0.012 + rowIndex*0.001).toFixed(3) : value;
  }));
}
function metricTableHTML(cycle){
  const headers = [
    ['触点组',''],['NC','&lt;100 mΩ'],['NO','&lt;100 mΩ'],['吸合断开','&lt;10 ms'],['吸合时间','&lt;10 ms'],
    ['吸合回跳','&lt;2 ms'],['释放断开','&lt;5 ms'],['释放时间','&lt;5 ms'],['释放回跳','&lt;2 ms']];
  return `<table class="tb metric-round-table"><colgroup><col class="col-group"><col class="col-contact"><col class="col-contact">
    ${Array.from({length:6},()=>'<col class="col-time">').join('')}</colgroup><thead><tr>
    ${headers.map(h=>`<th><span>${h[0]}</span>${h[1]?`<small>(${h[1]})</small>`:''}</th>`).join('')}</tr></thead>
    <tbody>${agingRowsHTML(metricRowsForCycle(cycle),true)}</tbody></table>`;
}
function taskMetricRoundCardsHTML(options){
  const model = options.model;
  if (options.mode === '步进升压') {
    return `<fieldset class="metric-round-card"><legend>第1轮</legend><div class="stepup-metric-row">
      <div><span>吸合电压</span><b class="ok">18.650 V</b><small>标准 ≤ 19.200 V</small></div>
      <div><span>保持电压</span><b class="ok">11.250 V</b><small>记录吸合保持边界</small></div>
      <div><span>释放电压</span><b class="ok">3.850 V</b><small>标准 ≥ 2.400 V</small></div></div></fieldset>`;
  }
  return Array.from({length:Math.max(1,options.cycleCount||1)},(_,index)=>{
    const cycle=index+1, current=Boolean(options.running)&&cycle===options.cycleCount;
    const rStd = model.resistanceStd || [0, Infinity];
    const rVal = model.ratedResistance + 3.720 + cycle*.118;
    const rOk = rVal >= rStd[0] && rVal <= rStd[1];
    return `<fieldset class="metric-round-card ${current?'current':''}" id="task-round-${cycle}"><legend>第${cycle}轮</legend>
      <div class="metric-coil-row"><div class="coil-metric"><span>线圈功率<small>标准 ≤ 6.000 W</small></span>
        <b class="ok">${(model.ratedPower-0.009+cycle*.001).toFixed(3)} <small>W</small></b></div>
        <div class="coil-metric"><span>线圈阻抗<small>标准 ${rStd[0]} ~ ${rStd[1]} Ω</small></span>
        <b class="${rOk?'ok':'bad'}">${rVal.toFixed(3)} <small>Ω</small></b></div>
        ${current?'<em>实时刷新</em>':''}</div>${metricTableHTML(cycle)}</fieldset>`;
  }).join('');
}
function scrollToRound(cycle){
  const el = $('task-round-' + cycle);
  if (el) el.scrollIntoView({ behavior: 'smooth', block: 'start' });
}
function showTaskMetricDialog(options, hostId){
  const host = $(hostId);
  if (!host) return;
  const liveStatus = options.liveText ? `<span>${options.liveText}</span>` : '';
  const chips = (options.cycleCount || 1) > 1
    ? `<div class="task-round-chips">${Array.from({length: options.cycleCount}, (_,i) =>
        `<span class="pill ${i===0?'info':'dim'}" style="cursor:pointer" onclick="scrollToRound(${i+1})">第${i+1}轮</span>`).join('')}</div>`
    : '';
  host.innerHTML = `<div class="modeless-layer" onclick="closeTaskMetricDialog('${hostId}')"><section class="task-metric-dialog" role="dialog" aria-label="工位任务详情" onclick="event.stopPropagation()">
    <div class="task-dialog-titlebar"><strong>工位 #${options.slot} · ${options.model.code} · ${options.testCaseName}</strong>${liveStatus}
      <button class="config-close" onclick="closeTaskMetricDialog('${hostId}')">×</button></div>
    <div class="task-dialog-body">${chips}<div class="task-round-scroll">${taskMetricRoundCardsHTML(options)}</div>
      <div class="task-dialog-actions"><button class="btn ghost" onclick="closeTaskMetricDialog('${hostId}')">关闭</button></div>
    </div></section></div>`;
}
function closeTaskMetricDialog(hostId){ const host=$(hostId); if(host) host.innerHTML=''; }
