/**
 * JDQJY UIv3 — 统一导航 + 登录状态管理
 * 用法: 在页面 <body> 底部引入本文件，并在 <div id="app-nav"></div> 中注入
 */

(function () {
  // ===== 配置 =====
  const NAV_CONFIG = {
    logo: {
      text: '继电器智能校验装置',
      showDot: true,
      mark: 'R'
    },
    tabs: [
      { id: 'task-execution',  label: '实验工作台',  href: 'task-execution.html',  icon: '▶' },
      { id: 'report',          label: '校验报告',    href: 'report.html',           icon: '📊' },
      { id: 'relay-management', label: '继电器管理',  href: 'relay-management.html', icon: '⚙' },
      { id: 'test-case',        label: '测试案例',    href: 'test-case.html',        icon: '📋' },
      { id: 'system-settings',  label: '系统管理',    href: 'system-settings.html',  icon: '🔧' },
    ],
    defaultPage: 'task-execution'
  };

  // ===== 状态 =====
  let currentUser = null;  // null = 未登录
  const STORAGE_KEY = 'jdqjy_user_v3';

  // ===== 初始化 =====
  function init() {
    // 恢复登录状态
    const saved = localStorage.getItem(STORAGE_KEY);
    if (saved) {
      try { currentUser = JSON.parse(saved); } catch (e) { currentUser = null; }
    }
    // 注入导航
    injectNav();
    // 高亮当前页
    highlightActiveTab();
    // 注入全局容器
    injectGlobalContainers();
  }

  // ===== 注入导航 =====
  function injectNav() {
    let navEl = document.getElementById('app-nav');
    if (!navEl) return;

    navEl.innerHTML = `
      <nav class="top-nav">
        <div class="logo">
          ${NAV_CONFIG.logo.showDot ? '<span class="logo-dot">' + (NAV_CONFIG.logo.mark || '') + '</span>' : ''}
          ${NAV_CONFIG.logo.text}
        </div>
        <div class="nav-tabs" id="navTabs">
          ${NAV_CONFIG.tabs.map(tab => `
            <a class="nav-tab" id="nav-${tab.id}" href="${tab.href}">
              <span style="margin-right:4px;opacity:0.7">${tab.icon}</span>${tab.label}
            </a>
          `).join('')}
        </div>
        <div class="nav-right" id="navRight">
          ${renderNavRight()}
        </div>
      </nav>
    `;

    // 绑定事件
    bindNavEvents();
  }

  function renderNavRight() {
    if (!currentUser) {
      return `
        <button class="btn btn-primary btn-sm" id="loginBtn">
          <span>👤</span> 登录
        </button>
      `;
    } else {
      return `
        <div style="display:flex;align-items:center;gap:8px;" id="userArea">
          <div style="position:relative;" id="userMenuWrap">
            <button class="btn btn-secondary btn-sm" id="userMenuBtn" onclick="toggleUserMenu()" style="gap:6px;">
              <span style="width:20px;height:20px;background:var(--accent);border-radius:50%;display:flex;align-items:center;justify-content:center;font-size:11px;color:#fff;">${currentUser.name?.charAt(0)?.toUpperCase() || 'U'}</span>
              ${currentUser.name || '用户'}
              <span style="font-size:10px;color:var(--text-muted);">▼</span>
            </button>
            <div id="userMenu" style="display:none;position:absolute;top:calc(100% + 6px);right:0;min-width:160px;background:var(--bg-card);border:1px solid var(--border);border-radius:var(--radius-lg);box-shadow:var(--shadow-lg);z-index:200;overflow:hidden;">
              <div style="padding:12px 14px;border-bottom:1px solid var(--border);">
                <div style="font-size:var(--fs-sm);font-weight:600;">${currentUser.name}</div>
                <div style="font-size:var(--fs-xs);color:var(--text-muted);">${currentUser.role || '操作员'}</div>
              </div>
              <div onclick="logout()" style="padding:10px 14px;cursor:pointer;font-size:var(--fs-sm);color:var(--error);display:flex;align-items:center;gap:6px;transition:background var(--transition-fast);" onmouseover="this.style.background='var(--error-light)'" onmouseout="this.style.background='transparent'">
                <span>🚪</span> 退出登录
              </div>
            </div>
          </div>
        </div>
      `;
    }
  }

  function bindNavEvents() {
    const loginBtn = document.getElementById('loginBtn');
    if (loginBtn) loginBtn.addEventListener('click', showLogin);
  }

  function highlightActiveTab() {
    const path = window.location.pathname;
    const filename = path.split('/').pop() || '';
    NAV_CONFIG.tabs.forEach(tab => {
      const el = document.getElementById(`nav-${tab.id}`);
      if (el) {
        if (filename === tab.href || (tab.href === NAV_CONFIG.defaultPage + '.html' && filename === '')) {
          el.classList.add('active');
        }
      }
    });
  }

  // ===== 登录/退出 =====
  function showLogin() {
    const overlay = getOrCreateModal('loginOverlay', '用户登录', '420px');
    overlay.classList.add('active');
    overlay.querySelector('.modal-body').innerHTML = `
      <div style="text-align:center;margin-bottom:var(--sp-5);">
        <div style="width:56px;height:56px;background:var(--accent-light);border-radius:50%;display:flex;align-items:center;justify-content:center;margin:0 auto var(--sp-4);">
          <span style="font-size:24px;">👤</span>
        </div>
        <div style="font-size:var(--fs-lg);font-weight:600;">继电器智能校验装置</div>
        <div style="font-size:var(--fs-sm);color:var(--text-muted);margin-top:4px;">请输入账号信息登录系统</div>
      </div>
      <div class="form-row cols-1" style="margin-bottom:var(--sp-4);">
        <div class="form-group">
          <label class="form-label">账号</label>
          <input type="text" class="form-input" id="loginUsername" placeholder="请输入账号" value="admin" autocomplete="username">
        </div>
        <div class="form-group">
          <label class="form-label">密码</label>
          <input type="password" class="form-input" id="loginPassword" placeholder="请输入密码" value="admin123" autocomplete="current-password" onkeydown="if(event.key==='Enter')doLogin()">
        </div>
      </div>
      <div style="display:flex;align-items:center;justify-content:space-between;margin-bottom:var(--sp-5);">
        <label style="display:flex;align-items:center;gap:6px;cursor:pointer;font-size:var(--fs-sm);color:var(--text-secondary);">
          <input type="checkbox" class="checkbox" id="rememberMe" checked style="width:14px;height:14px;"> 记住登录状态
        </label>
        <a href="#" style="font-size:var(--fs-sm);color:var(--accent);text-decoration:none;">忘记密码？</a>
      </div>
      <button class="btn btn-primary" style="width:100%;justify-content:center;" onclick="doLogin()">
        登录
      </button>
      <div style="text-align:center;margin-top:var(--sp-4);font-size:var(--fs-xs);color:var(--text-muted);">
        默认账号: <code style="background:var(--bg-input);padding:1px 6px;border-radius:4px;">admin</code> &nbsp; 密码: <code style="background:var(--bg-input);padding:1px 6px;border-radius:4px;">admin123</code>
      </div>
    `;
    overlay.querySelector('.modal-footer').innerHTML = '';
  }

  function doLogin() {
    const username = document.getElementById('loginUsername')?.value?.trim();
    const password = document.getElementById('loginPassword')?.value;
    const remember = document.getElementById('rememberMe')?.checked;

    if (!username || !password) {
      showToast('error', '请输入账号和密码');
      return;
    }

    // 简单验证（实际项目中调用后端API）
    if (password === 'admin123') {
      currentUser = { name: username, role: username === 'admin' ? '管理员' : '操作员' };
      if (remember) {
        localStorage.setItem(STORAGE_KEY, JSON.stringify(currentUser));
      }
      closeModal('loginOverlay');
      refreshNavRight();
      showToast('success', `欢迎回来，${currentUser.name}！`);
    } else {
      showToast('error', '密码错误，请重试');
      document.getElementById('loginPassword')?.focus();
    }
  }

  function logout() {
    currentUser = null;
    localStorage.removeItem(STORAGE_KEY);
    // 关闭下拉菜单
    const menu = document.getElementById('userMenu');
    if (menu) menu.style.display = 'none';
    refreshNavRight();
    showToast('info', '已退出登录');
  }

  function toggleUserMenu() {
    const menu = document.getElementById('userMenu');
    if (!menu) return;
    menu.style.display = menu.style.display === 'none' ? 'block' : 'none';
  }

  function refreshNavRight() {
    const right = document.getElementById('navRight');
    if (right) {
      right.innerHTML = renderNavRight();
      bindNavEvents();
    }
  }

  // 全局点击关闭用户菜单
  document.addEventListener('click', function (e) {
    const menu = document.getElementById('userMenu');
    const btn = document.getElementById('userMenuBtn');
    if (menu && btn && !btn.contains(e.target) && !menu.contains(e.target)) {
      menu.style.display = 'none';
    }
  });

  // ===== 全局容器 =====
  function injectGlobalContainers() {
    if (!document.getElementById('modal-root')) {
      const modalRoot = document.createElement('div');
      modalRoot.id = 'modal-root';
      document.body.appendChild(modalRoot);
    }
    if (!document.getElementById('toast-container')) {
      const toast = document.createElement('div');
      toast.id = 'toast-container';
      toast.className = 'toast-container';
      document.body.appendChild(toast);
    }
  }

  // ===== 通用弹窗（可直接调用） =====
  function getOrCreateModal(id, title, maxWidth) {
    let el = document.getElementById(id);
    if (!el) {
      el = document.createElement('div');
      el.className = 'modal-overlay';
      el.id = id;
      el.innerHTML = `
        <div class="modal" style="${maxWidth ? 'max-width:' + maxWidth : ''}">
          <div class="modal-header">
            <div class="modal-title">${title || ''}</div>
            <button class="modal-close" onclick="closeModal('${id}')">×</button>
          </div>
          <div class="modal-body"></div>
          <div class="modal-footer"></div>
        </div>
      `;
      document.body.appendChild(el);
      el.addEventListener('click', function (e) {
        if (e.target === el) closeModal(id);
      });
    }
    return el;
  }

  // ===== Toast =====
  function showToast(type, message, duration) {
    const container = document.getElementById('toast-container') || document.body.appendChild(Object.assign(document.createElement('div'), { id: 'toast-container', className: 'toast-container' }));
    const toast = document.createElement('div');
    toast.className = `toast ${type}`;
    const icons = { success: '✓', error: '✕', warning: '⚠', info: 'ℹ' };
    toast.innerHTML = `<span style="font-weight:700;">${icons[type] || '·'}</span> ${message}`;
    container.appendChild(toast);
    setTimeout(() => {
      toast.style.opacity = '0';
      toast.style.transform = 'translateX(20px)';
      setTimeout(() => toast.remove(), 300);
    }, duration || 3500);
  }

  // ===== Confirm 对话框 =====
  function confirm(message, onOk, onCancel) {
    const overlay = getOrCreateModal('confirmOverlay', '', '420px');
    overlay.classList.add('active');
    overlay.querySelector('.modal-title').textContent = '确认操作';
    overlay.querySelector('.modal-body').innerHTML = `
      <div style="text-align:center;padding:var(--sp-4) 0;">
        <div style="width:48px;height:48px;background:var(--warning-light);border-radius:50%;display:flex;align-items:center;justify-content:center;margin:0 auto var(--sp-4);font-size:22px;">⚠</div>
        <div style="font-size:var(--fs-md);font-weight:600;margin-bottom:var(--sp-2);">${message}</div>
      </div>
    `;
    overlay.querySelector('.modal-footer').innerHTML = `
      <button class="btn btn-ghost" onclick="closeModal('confirmOverlay')">取消</button>
      <button class="btn btn-danger" id="confirmOkBtn">确认</button>
    `;
    const okBtn = document.getElementById('confirmOkBtn');
    okBtn?.addEventListener('click', function () {
      closeModal('confirmOverlay');
      onOk?.();
    });
  }

  // ===== 对外 API =====
  window.$nav = {
    showLogin,
    logout,
    isLoggedIn: () => !!currentUser,
    getUser: () => currentUser,
    showToast,
    confirm,
    openModal: (id, title, maxWidth) => {
      const overlay = getOrCreateModal(id, title, maxWidth);
      overlay.classList.add('active');
      return overlay;
    },
    closeModal: (id) => closeModal(id),
  };

  // 全局别名
  window.showToast = showToast;
  window.doLogin = doLogin;
  window.logout = logout;
  window.toggleUserMenu = toggleUserMenu;

  // ===== 关闭弹窗函数 =====
  window.closeModal = function (id) {
    const el = document.getElementById(id);
    if (el) el.classList.remove('active');
  };

  // ===== 启动 =====
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
