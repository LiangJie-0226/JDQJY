# UIv3 界面设计系统 — JDQJY 继电器智能校验装置

**版本**：V3.4（8工位卡片 + 单继电器展开测试）
**日期**：2026-08-07
**状态**：实验工作台设计已对齐当前测试流程

---

## 1. 目录结构

```
UIv3/
├── SPEC.md              ← 本文件：设计规范总览
│
├── assets/              ← 公共资源
│   ├── css/
│   │   ├── variables.css      ← 设计令牌（色彩/字体/间距/阴影）
│   │   ├── reset.css          ← 样式重置
│   │   └── common.css         ← 公共组件（导航/按钮/表格/弹窗/表单）
│   │
│   ├── js/
│   │   ├── nav.js             ← 统一导航 + 登录状态管理
│   │   ├── api.js             ← API 请求封装
│   │   └── utils.js           ← 工具函数
│   │
│   └── images/                ← SVG图标/图片资源
│
├── pages/               ← 页面
│   ├── login.html      ← 登录页
│   ├── task-execution.html    ← 实验工作台（首页/主入口）
│   ├── report.html           ← 校验报告
│   ├── relay-management.html ← 继电器管理
│   ├── test-case.html        ← 测试案例管理
│   └── system-settings.html  ← 系统管理
│
├── shared/
│   └── header-nav.html       ← 导航栏模板（各页 include）
│
└── doc/                ← 本次新增设计文档
    ├── UIv3_设计规范.md
    ├── UIv3_页面流程图.md
    └── 10_简化交互设计文档.md
```

---

## 2. 页面清单

| # | 页面 | 路径 | 功能 |
|---|---|---|---|
| 1 | 登录页 | `pages/login.html` | 用户认证（账号/密码/记住登录） |
| 2 | 实验工作台 | `pages/task-execution-v2.html` | 8工位选择，单只继电器展开执行步进升压、额定电压综合或老化测试 |
| 3 | 校验报告 | `pages/report.html` | 历史查询/统计图表/PDF导出 |
| 4 | 继电器管理 | `pages/relay-management.html` | 型号CRUD/测试项目/阈值配置 |
| 5 | 测试案例 | `pages/test-case.html` | TCGL案例管理/导入导出/时序预览 |
| 6 | 系统管理 | `pages/system-settings.html` | 设备配置/通信诊断/校准/用户管理 |

---

## 3. 导航规范

### 3.1 顶部导航顺序（固定）

```
[R] 继电器智能校验装置    实验工作台 | 校验报告 | 继电器管理 | 测试案例 | 系统管理    [登录] [L admin]
```

### 3.2 登录状态

| 状态 | 右上角显示 |
|---|---|
| 未登录 | `[登录]` |
| 已登录 | `[L admin ▼]` 展开：个人中心 / 退出登录 |

### 3.3 页面激活

当前页面菜单项高亮（青蓝色背景 + 微光边框）

---

## 4. 设计规范

### 4.1 色彩系统 — v4-highfi 科技深蓝

| 令牌 | 色值 | 用途 |
|---|---|---|
| `--bg-primary` | #07101a | 主背景 |
| `--bg-secondary` | #0b1422 | 次级背景/页面容器 |
| `--bg-card` | #101b2c | 卡片/面板背景 |
| `--bg-input` | #0a1525 | 输入框背景 |
| `--border` | rgba(91,132,173,0.18) | 边框 |
| `--border-strong` | rgba(91,132,173,0.28) | 强调边框 |
| `--text-primary` | #edf6ff | 主文本 |
| `--text-secondary` | #a8bfd7 | 次要文本 |
| `--text-muted` | #687d95 | 占位符/禁用 |
| `--accent` | #45d7ff | 主色（青蓝） |
| `--accent-hover` | #5ce0ff | 主色悬停 |
| `--accent-active` | #1ea6ff | 主色按下 |
| `--success` | #20d39d | 成功/正常 |
| `--warning` | #ffb84d | 警告 |
| `--error` | #ff6077 | 错误/失败 |
| `--info` | #45d7ff | 信息 |

### 4.2 背景效果

全局背景包含两层伪元素：
1. **径向光晕**：左上角青蓝光晕 + 右上角淡蓝光晕
2. **网格纹理**：96px 间距的淡蓝网格线

### 4.3 面板/卡片风格

```css
background: linear-gradient(180deg, rgba(15, 27, 43, 0.98), rgba(11, 20, 33, 0.98));
border: 1px solid rgba(91, 132, 173, 0.18);
border-radius: 16px;
```

### 4.4 按钮风格

- **Primary**：青蓝渐变 `linear-gradient(180deg, #52dbff, #20a8ff)`，深色文字，无边框
- **Success**：翠绿渐变 `linear-gradient(180deg, #36edb2, #16bf8d)`，深色文字
- **Danger**：红色渐变 `linear-gradient(180deg, rgba(255,96,119,0.92), rgba(200,56,85,0.92))`
- **Ghost**：透明背景 + 微光边框，悬停时青蓝微光

### 4.5 电压等级色彩

| 等级 | 色值 | 用途 |
|---|---|---|
| DC 24V | #45d7ff | 青蓝 |
| DC 48V | #1ea6ff | 深蓝 |
| DC 110V | #ffb84d | 橙黄 |
| DC 220V | #ff8c42 | 橙 |
| AC 24V | #a78bfa | 紫 |
| AC 110V | #f472b6 | 粉 |
| AC 220V | #f9a8d4 | 浅粉 |

### 4.6 字体

- 主字体：`Segoe UI` / `Microsoft YaHei` / `PingFang SC`
- 等宽字体：`Bahnschrift` / `JetBrains Mono` / `Consolas`
- 字号：12px / 13px / 14px / 15px / 17px / 20px / 24px

### 4.7 间距

基础单位 4px，比例：4 / 8 / 12 / 16 / 20 / 24 / 32 / 48

---

## 5. 页面通用布局

```
┌──────────────────────────────────────────────────────┐
│  顶部导航栏（56px，固定定位，渐变半透明）                │
├──────────────────────────────────────────────────────┤
│  页面标题栏（可选，40~52px）                           │
├──────────────────────────────────────────────────────┤
│                                                      │
│  主内容区（padding: 20px）                            │
│                                                      │
├──────────────────────────────────────────────────────┤
│  底部状态栏（36px，固定定位）                          │
└──────────────────────────────────────────────────────┘
```

---

## 6. 技术约定

### 6.1 HTML 模板结构

每个页面 `<body>` 内包含：

```html
<!-- 顶部导航（通过 nav.js 自动注入） -->
<div id="app-nav"></div>

<!-- 页面内容 -->
<div class="page-wrapper">
  <!-- 页面标题 -->
  <!-- 内容区 -->
</div>

<!-- 通用弹窗容器 -->
<div id="modal-root"></div>

<!-- Toast容器 -->
<div id="toast-container"></div>
```

### 6.2 命名规范

- 文件名：小写 + 连字符（`task-execution.html`）
- CSS类：BEM + 小写（`.table-container`, `.btn-primary`）
- JS函数：camelCase（`renderTable`, `openModal`）
- 变量：camelCase

### 6.3 API 路径规范

| 前缀 | 说明 |
|---|---|
| `/api/v1/relay-models` | 继电器型号 |
| `/api/v1/test-cases` | 测试案例 |
| `/api/v1/tasks` | 任务 |
| `/api/v1/reports` | 报告 |
| `/api/v1/system` | 系统 |

---

## 7. 风格来源

本次视觉升级基于 `relay-tester-v4-highfi.html` 的高保真原型风格：
- 深蓝黑科技底色
- 青蓝色（#45d7ff）强调系
- 径向光晕 + 网格纹理背景
- 渐变半透明面板
- 圆角 16px 大面板 / 10px 按钮
- 精致的 chip/tag 组件

---

## 8. 里程碑

| 阶段 | 内容 | 状态 |
|---|---|---|
| M1 | 创建目录结构 + 设计令牌CSS + 公共导航JS | ✅ 完成 |
| M2 | 登录页 + 实验工作台 | ✅ 完成 |
| M3 | 继电器管理页 + 测试案例页 | ✅ 完成 |
| M4 | 校验报告页 + 系统管理页 | ✅ 完成 |
| M5 | v4-highfi 风格升级 | ✅ 完成 |
| M6 | 联调 + 响应式适配 | 待开始 |
| M7 | 8工位卡片与单继电器展开流程对齐 | ✅ 完成 |
