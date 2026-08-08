/**
 * JDQJY UIv3-v2 — 10.1" 触摸屏专用导航
 * 与 nav.js 同构，但 hrefs 全部指向 -v2.html，并且导航条尺寸触摸优化
 */
(function () {
  const NAV_CONFIG = {
    logo: { text: '继电器智能校验装置', mark: 'R' },
    tabs: [
      { id: 'task-execution',   label: '实验工作台', href: 'task-execution-v2.html',   icon: '▶' },
      { id: 'report',           label: '校验报告',   href: 'report-v2.html',           icon: '📊' },
      { id: 'relay-management', label: '继电器管理', href: 'relay-management-v2.html', icon: '⚙' },
      { id: 'test-case',        label: '测试案例',   href: 'test-case-v2.html',        icon: '📋' },
      { id: 'system-settings',  label: '系统管理',   href: 'system-settings-v2.html',  icon: '🔧' }
    ],
    defaultPage: 'task-execution'
  };

  let currentUser = null;
  const STORAGE_KEY = 'jdqjy_user_v3';

  function init() {
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved) { try { currentUser = JSON.parse(saved); } catch (e) {} }
    injectNav();
    highlightActiveTab();
    injectGlobalContainers();
  }

  function injectNav() {
    const navEl = document.getElementById('app-nav');
    if (!navEl) return;
    navEl.innerHTML = `
      <nav class="top-nav" style="height:60px;">
        <div class="logo">
          <span class="logo-dot">${NAV_CONFIG.logo.mark}</span>
          ${NAV_CONFIG.logo.text}
          <span style="margin-left:8px;padding:2px 8px;font-size:10px;font-family:var(--font-mono);
                       background:rgba(69,215,255,0.10);border:1px solid rgba(69,215,255,0.24);
                       color:var(--accent);border-radius:4px;letter-spacing:0.5px;">10.1" v2</span>
        </div>
        <div class="nav-tabs">
          ${NAV_CONFIG.tabs.map(t => `
            <a class="nav-tab" id="nav-${t.id}" href="${t.href}" style="height:44px;font-size:14px;padding:0 18px;">
              <span style="margin-right:6px;opacity:0.85;">${t.icon}</span>${t.label}
            </a>
          `).join('')}
        </div>
        <div class="nav-right" id="navRight">${renderRight()}</div>
      </nav>
    `;
    bindRight();
  }

  function renderRight() {
    if (!currentUser) {
      return `<button id="loginBtn" style="height:40px;padding:0 18px;border-radius:10px;
              background:linear-gradient(180deg,#52dbff,#20a8ff);color:#04121a;
              border:1px solid rgba(69,215,255,0.50);font-size:14px;font-weight:600;cursor:pointer;
              box-shadow:0 2px 10px rgba(30,166,255,0.30);">👤 登录</button>`;
    }
    return `
      <div style="display:flex;align-items:center;gap:10px;position:relative;" id="userMenuWrap">
        <span style="font-family:var(--font-mono);font-size:11px;color:var(--text-muted);" id="navClock">--:--:--</span>
        <button id="userMenuBtn" onclick="window.$nav.toggleUserMenu()"
                style="display:inline-flex;align-items:center;gap:8px;height:40px;padding:0 12px;
                       background:rgba(255,255,255,0.04);border:1px solid var(--border);
                       border-radius:10px;color:var(--text-primary);font-size:14px;cursor:pointer;">
          <span style="width:26px;height:26px;border-radius:50%;background:linear-gradient(145deg,#45d7ff,#1ea6ff);
                       color:#04121a;display:grid;place-items:center;font-size:12px;font-weight:700;">${(currentUser.name||'U').charAt(0).toUpperCase()}</span>
          ${currentUser.name}
          <span style="font-size:9px;color:var(--text-muted);">▼</span>
        </button>
        <div id="userMenu" style="display:none;position:absolute;top:48px;right:0;min-width:180px;
              background:var(--bg-card);border:1px solid var(--border);border-radius:10px;
              box-shadow:0 8px 24px rgba(0,0,0,0.6);z-index:200;overflow:hidden;">
          <div style="padding:14px 16px;border-bottom:1px solid var(--border);">
            <div style="font-size:14px;font-weight:600;color:var(--text-primary);">${currentUser.name}</div>
            <div style="font-size:11px;color:var(--text-muted);margin-top:2px;">${currentUser.role || '操作员'}</div>
          </div>
          <div onclick="window.$nav.logout()"
               style="padding:12px 16px;cursor:pointer;font-size:14px;color:var(--error);
                      display:flex;align-items:center;gap:8px;">
            🚪 退出登录
          </div>
        </div>
      </div>
    `;
  }

  function bindRight() {
    const loginBtn = document.getElementById('loginBtn');
    if (loginBtn) loginBtn.addEventListener('click', () => { window.location.href = 'login-v2.html'; });
    if (currentUser) tickClock();
  }

  let clockTimer = null;
  function tickClock() {
    if (clockTimer) clearInterval(clockTimer);
    function update() {
      const el = document.getElementById('navClock');
      if (!el) return;
      const n = new Date();
      el.textContent = `${String(n.getHours()).padStart(2,'0')}:${String(n.getMinutes()).padStart(2,'0')}:${String(n.getSeconds()).padStart(2,'0')}`;
    }
    update();
    clockTimer = setInterval(update, 1000);
  }

  function highlightActiveTab() {
    const file = (location.pathname.split('/').pop() || '');
    NAV_CONFIG.tabs.forEach(t => {
      const el = document.getElementById(`nav-${t.id}`);
      if (el && (file === t.href || (t.href === NAV_CONFIG.defaultPage + '-v2.html' && file === ''))) {
        el.classList.add('active');
      }
    });
  }

  function refreshRight() {
    const r = document.getElementById('navRight');
    if (r) { r.innerHTML = renderRight(); bindRight(); }
  }

  function logout() {
    currentUser = null;
    localStorage.removeItem(STORAGE_KEY);
    refreshRight();
  }

  function toggleUserMenu() {
    const m = document.getElementById('userMenu');
    if (m) m.style.display = m.style.display === 'none' ? 'block' : 'none';
  }

  function injectGlobalContainers() {
    if (!document.getElementById('toast-container')) {
      const t = document.createElement('div');
      t.id = 'toast-container';
      t.style.cssText = 'position:fixed;top:80px;right:20px;z-index:1000;display:flex;flex-direction:column;gap:8px;';
      document.body.appendChild(t);
    }
  }

  function showToast(type, msg, duration) {
    const c = document.getElementById('toast-container');
    if (!c) return;
    const colors = { success: '#20d39d', error: '#ff6077', warning: '#ffb84d', info: '#45d7ff' };
    const icons = { success: '✓', error: '✕', warning: '⚠', info: 'ℹ' };
    const el = document.createElement('div');
    el.style.cssText = `padding:12px 18px;border-radius:10px;background:#0b1422;color:${colors[type]||'#45d7ff'};
                        border:1px solid ${colors[type]||'#45d7ff'}55;font-size:14px;font-weight:600;
                        box-shadow:0 4px 20px rgba(0,0,0,0.5);display:flex;align-items:center;gap:10px;
                        animation:slideIn 0.25s ease;`;
    el.innerHTML = `<span style="font-size:16px;">${icons[type]||'ℹ'}</span>${msg}`;
    c.appendChild(el);
    setTimeout(() => {
      el.style.opacity = '0';
      el.style.transform = 'translateX(20px)';
      el.style.transition = 'all 0.25s ease';
      setTimeout(() => el.remove(), 280);
    }, duration || 3000);
  }

  document.addEventListener('click', e => {
    const m = document.getElementById('userMenu');
    const b = document.getElementById('userMenuBtn');
    if (m && b && !b.contains(e.target) && !m.contains(e.target)) m.style.display = 'none';
  });

  window.$nav = {
    logout,
    toggleUserMenu,
    showToast,
    isLoggedIn: () => !!currentUser,
    getUser: () => currentUser,
    confirm: (msg, ok) => { if (window.confirm(msg)) ok && ok(); }
  };
  window.showToast = showToast;

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', init);
  else init();
})();
