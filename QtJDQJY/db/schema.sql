-- ============================================================
-- RelayTesterHost 数据库结构定义
--
-- 命名规范：
--   主键统一命名为 {表名}_id
--   任务相关表（calib_task / sub_task）主键为 UUID（TEXT）
--
-- status 字段约定：
--   二选一状态（启用/禁用）→ INTEGER，1=启用 0=禁用
--   多态流转（PENDING/RUNNING/COMPLETED/ABORTED）→ TEXT
-- ============================================================

-- 开发库SQL资源指纹。Schema.cpp 比较 schema.sql + seed.sql 内容，
-- 任一资源变化时直接覆盖重建开发数据库，不执行版本升级迁移。
CREATE TABLE IF NOT EXISTS dev_schema_meta (
    id        INTEGER PRIMARY KEY CHECK (id = 1),
    signature TEXT NOT NULL
);

-- ============================================================
-- 设备表（记录校验装置硬件信息）
-- ============================================================
CREATE TABLE IF NOT EXISTS device (
    device_id  INTEGER  PRIMARY KEY AUTOINCREMENT,
    sn         TEXT     UNIQUE NOT NULL,              -- 设备序列号
    model      TEXT,                                  -- 设备型号
    fw_ver     TEXT,                                  -- 固件版本
    hw_ver     TEXT,                                  -- 硬件版本
    last_seen  DATETIME                               -- 最后在线时间
);

-- ============================================================
-- 用户账号表
-- ============================================================
CREATE TABLE IF NOT EXISTS user (
    user_id       INTEGER  PRIMARY KEY AUTOINCREMENT,
    username      TEXT     UNIQUE NOT NULL,            -- 登录用户名
    password_hash TEXT     NOT NULL,                   -- SHA-256 密码哈希
    display_name  TEXT     NOT NULL DEFAULT '',        -- 显示名称
    role          TEXT     NOT NULL DEFAULT 'operator',-- admin / operator
    created_at    DATETIME DEFAULT CURRENT_TIMESTAMP,
    updated_at    DATETIME DEFAULT CURRENT_TIMESTAMP,
    last_login    DATETIME                             -- 最后登录时间
);

CREATE UNIQUE INDEX IF NOT EXISTS uk_user_username ON user(username);

-- ============================================================
-- 继电器型号库
--
-- 仅保留型号规格参数（铭牌/规格书上的标称值）。
-- 测试指标阈值与项目启用/必测配置统一由 template_item 子表管理，
-- 避免主表与子表数据冲突。
-- ============================================================
CREATE TABLE IF NOT EXISTS relay_template (
    relay_template_id INTEGER  PRIMARY KEY AUTOINCREMENT,
    code              TEXT     NOT NULL UNIQUE,        -- 型号编码，如 55.34.9.024.0040
    model_name        TEXT     NOT NULL,               -- 型号全称
    voltage_type      TEXT     DEFAULT 'DC24V',        -- DC24V / DC110V / AC220V 等
    coil_voltage      TEXT     DEFAULT '',             -- 兼容旧字段的自由文本电压描述
    contact_groups    INTEGER  DEFAULT 4,              -- 触点对数
    manufacturer      TEXT     DEFAULT '',             -- 制造商名称

    -- 型号规格参数（标称值）
    rated_voltage     REAL     DEFAULT 24,             -- 额定电压（V）
    rated_current     REAL,                            -- 额定电流（A）

    status            INTEGER  DEFAULT 1,              -- 1=启用，0=禁用
    notes             TEXT,                            -- 备注
    created_at        DATETIME DEFAULT CURRENT_TIMESTAMP,
    updated_at        DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE INDEX IF NOT EXISTS idx_template_code    ON relay_template(code);
CREATE INDEX IF NOT EXISTS idx_template_voltage ON relay_template(voltage_type);
CREATE INDEX IF NOT EXISTS idx_template_status  ON relay_template(status);

-- ============================================================
-- 测试指标基础定义表（字典级，全局唯一）
--
-- item_bit 与测试项位编号对应（0~11）：
--   0 线圈功率  1 线圈阻抗  2 吸合电压  3 保持电压  4 释放电压
--   5 接触电阻  6 吸合时间  7 释放时间  8 吸合回跳时间
--   9 吸合断开时间  10 释放断开时间  11 释放回跳时间
-- ============================================================
CREATE TABLE IF NOT EXISTS template_item (
    template_item_id INTEGER PRIMARY KEY AUTOINCREMENT,
    item_bit         INTEGER NOT NULL UNIQUE,        -- 测试项位编号 0~11
    item_name        TEXT NOT NULL,                  -- 指标名称，如"吸合电压"
    unit             TEXT NOT NULL DEFAULT '',       -- 计量单位，如 V / mΩ / ms / W / Ω
    std_min          REAL,                           -- 默认标准范围下限（NULL=无限制）
    std_max          REAL,                           -- 默认标准范围上限（NULL=无限制）
    description      TEXT,                           -- 描述/备注
    status           INTEGER DEFAULT 1               -- 1=启用，0=禁用
);

-- ============================================================
-- 继电器型号 ↔ 测试指标 关联配置表（中间表）
--
-- 每个型号最多拥有 12~13 行配置（接触电阻 bit5 拆 NC/NO）。
-- 阈值（std_min/std_max）与启用/必测状态均为型号特定。
-- ============================================================
CREATE TABLE IF NOT EXISTS template_item_link (
    link_id           INTEGER PRIMARY KEY AUTOINCREMENT,
    relay_template_id INTEGER NOT NULL,              -- 关联 relay_template
    template_item_id  INTEGER NOT NULL,              -- 关联 template_item（基础定义）
    channel           TEXT NOT NULL DEFAULT '',      -- 通道：'NC' / 'NO' / ''
    std_min           REAL,                          -- 标准范围下限（NULL=无限制）
    std_max           REAL,                          -- 标准范围上限（NULL=无限制）
    enabled           INTEGER DEFAULT 1,             -- 1=启用，0=禁用
    required          INTEGER DEFAULT 0,             -- 1=必测，0=选测
    FOREIGN KEY (relay_template_id)
        REFERENCES relay_template(relay_template_id) ON DELETE CASCADE,
    FOREIGN KEY (template_item_id)
        REFERENCES template_item(template_item_id) ON DELETE CASCADE,
    UNIQUE (relay_template_id, template_item_id, channel)
);

CREATE INDEX IF NOT EXISTS idx_template_item_link_tmpl ON template_item_link(relay_template_id);

-- ============================================================
-- 测试案例表（TCGL XML 案例管理）
-- ============================================================
CREATE TABLE IF NOT EXISTS test_case (
    test_case_id INTEGER  PRIMARY KEY AUTOINCREMENT,
    name         TEXT     NOT NULL,                    -- 案例名称
    version      TEXT     DEFAULT '1.0',               -- 版本号
    description  TEXT,                                 -- 功能描述
    scope        TEXT,                                 -- 适用继电器型号范围（文字说明）
    xml_content  TEXT,                                 -- XML 原始内容（TCGL 格式）
    file_name    TEXT,                                 -- 原始上传文件名
    status       INTEGER  DEFAULT 1,                   -- 1=启用，0=禁用
    created_at   DATETIME DEFAULT CURRENT_TIMESTAMP,
    updated_at   DATETIME DEFAULT CURRENT_TIMESTAMP
);

CREATE INDEX IF NOT EXISTS idx_test_case_name   ON test_case(name);
CREATE INDEX IF NOT EXISTS idx_test_case_status ON test_case(status);

-- ============================================================
-- 继电器型号 ↔ 测试案例 关联表（多对多）
-- ============================================================
CREATE TABLE IF NOT EXISTS template_case_link (
    relay_template_id INTEGER NOT NULL,                -- 关联 relay_template.relay_template_id
    test_case_id      INTEGER NOT NULL,                -- 关联 test_case.test_case_id
    PRIMARY KEY (relay_template_id, test_case_id),
    FOREIGN KEY (relay_template_id)
        REFERENCES relay_template(relay_template_id) ON DELETE CASCADE,
    FOREIGN KEY (test_case_id)
        REFERENCES test_case(test_case_id)          ON DELETE CASCADE
);

-- ============================================================
-- 继电器型号 × 测试案例 × 测试指标 三元关联表
--
-- XML只保存测试流程，不保存指标。同一案例关联到不同型号时，
-- 可以选择不同指标。指标阈值仍由template_item_link统一管理。
-- ============================================================
CREATE TABLE IF NOT EXISTS template_case_item_link (
    relay_template_id INTEGER NOT NULL,
    test_case_id      INTEGER NOT NULL,
    template_item_id  INTEGER NOT NULL,
    channel           TEXT NOT NULL DEFAULT '',       -- '' / 'NC' / 'NO'
    PRIMARY KEY (relay_template_id, test_case_id, template_item_id, channel),
    FOREIGN KEY (relay_template_id, test_case_id)
        REFERENCES template_case_link(relay_template_id, test_case_id) ON DELETE CASCADE,
    FOREIGN KEY (template_item_id)
        REFERENCES template_item(template_item_id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_template_case_item_link
    ON template_case_item_link(relay_template_id, test_case_id);

-- ============================================================
-- 校验任务表（批次级，主键 UUID）
--
-- 一次 calib_task 通常针对同一型号的一批继电器，
-- 使用一个主测试案例（test_case_id）。
-- relay_model 为型号名称快照，型号被删除后仍可显示历史记录。
-- ============================================================
CREATE TABLE IF NOT EXISTS calib_task (
    calib_task_id     TEXT     PRIMARY KEY,            -- UUID
    task_no           TEXT     NOT NULL UNIQUE,        -- 人读编号，如 JDQ20260428001
    relay_template_id INTEGER,                         -- 关联 relay_template.relay_template_id（可空）
    relay_model       TEXT,                            -- 型号名称快照（型号删除后保留历史）
    test_case_id      INTEGER,                         -- 关联 test_case.test_case_id（批次默认案例，可空）
    operator          TEXT,                            -- 操作员用户名
    cycle_count       INTEGER  DEFAULT 1,              -- 每只继电器计划执行轮次数
    progress          INTEGER  DEFAULT 0,              -- 批次整体进度 0-100
    pass_count        INTEGER  DEFAULT 0,              -- 合格继电器数
    fail_count        INTEGER  DEFAULT 0,              -- 不合格继电器数
    start_time        DATETIME,                        -- 任务开始时间
    end_time          DATETIME,                        -- 任务结束时间
    status            TEXT     DEFAULT 'PENDING',      -- PENDING / RUNNING / COMPLETED / ABORTED
    created_at        DATETIME DEFAULT CURRENT_TIMESTAMP,
    updated_at        DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (relay_template_id)
        REFERENCES relay_template(relay_template_id) ON DELETE SET NULL,
    FOREIGN KEY (test_case_id)
        REFERENCES test_case(test_case_id)          ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_calib_task_no       ON calib_task(task_no);
CREATE INDEX IF NOT EXISTS idx_calib_task_status   ON calib_task(status);
CREATE INDEX IF NOT EXISTS idx_calib_task_time     ON calib_task(start_time);
CREATE INDEX IF NOT EXISTS idx_calib_task_template ON calib_task(relay_template_id);

-- ============================================================
-- 子任务表（批次中每只继电器的执行记录，主键 UUID）
--
-- 继承 calib_task 的 relay_template_id；
-- test_case_id 可覆盖父任务默认，为空时以父任务为准。
-- pass_count / fail_count 表示本只继电器合格 / 不合格轮次数。
-- ============================================================
CREATE TABLE IF NOT EXISTS sub_task (
    sub_task_id   TEXT     PRIMARY KEY,                -- UUID
    calib_task_id TEXT     NOT NULL,                   -- 关联 calib_task.calib_task_id
    report_no     TEXT     NOT NULL DEFAULT '',        -- 固定报告编号
    relay_template_id INTEGER,                         -- 本只继电器实际采用的型号
    test_case_id  INTEGER,                             -- 覆盖父任务测试案例（NULL=沿用父任务）
    model_code_snap TEXT NOT NULL DEFAULT '',          -- 执行时型号编码快照
    model_name_snap TEXT NOT NULL DEFAULT '',          -- 执行时型号名称快照
    test_case_name_snap TEXT NOT NULL DEFAULT '',      -- 执行时案例名称快照
    test_case_version_snap TEXT NOT NULL DEFAULT '',   -- 执行时案例版本快照
    planned_cycle_count INTEGER DEFAULT 1,             -- 计划执行轮次数
    protocol_task_id INTEGER DEFAULT 0,                -- BACP 32位任务流水号，用于结果关联
    relay_sn      TEXT,                                -- 继电器铭牌序号
    slot          INTEGER  DEFAULT -1,                 -- 槽位（0基，对应板卡ID-1；-1=未绑定）
    cycle_count   INTEGER  DEFAULT 0,                  -- 实际已执行轮次数
    pass_count    INTEGER  DEFAULT 0,                  -- 合格轮次数
    fail_count    INTEGER  DEFAULT 0,                  -- 不合格轮次数
    result        TEXT     DEFAULT 'PENDING',          -- PENDING / PASS / FAIL / ABORTED
    fail_items    INTEGER  DEFAULT 0,                  -- 不合格项目位掩码（与 item_bit 对应）
    started_at    DATETIME,                            -- 开始时间
    finished_at   DATETIME,                            -- 结束时间
    created_at    DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (calib_task_id)
        REFERENCES calib_task(calib_task_id)   ON DELETE CASCADE,
    FOREIGN KEY (relay_template_id)
        REFERENCES relay_template(relay_template_id) ON DELETE SET NULL,
    FOREIGN KEY (test_case_id)
        REFERENCES test_case(test_case_id)     ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_sub_task_task   ON sub_task(calib_task_id);
CREATE INDEX IF NOT EXISTS idx_sub_task_result ON sub_task(result);
CREATE INDEX IF NOT EXISTS idx_sub_task_slot   ON sub_task(slot);
CREATE UNIQUE INDEX IF NOT EXISTS uk_sub_task_report_no ON sub_task(report_no);

-- ============================================================
-- 子任务判定规则快照
--
-- 保存任务创建时实际参与判定的规则。型号标准后续变更时，历史报告仍能
-- 解释当时结论；当前型号/案例资料仍通过 sub_task 上的外键查询。
-- ============================================================
CREATE TABLE IF NOT EXISTS sub_task_metric_rule (
    rule_id       INTEGER PRIMARY KEY AUTOINCREMENT,
    sub_task_id   TEXT NOT NULL,
    template_link_id INTEGER,
    item_bit      INTEGER NOT NULL,
    item_name     TEXT NOT NULL,
    channel       TEXT NOT NULL DEFAULT '',
    unit          TEXT NOT NULL DEFAULT '',
    std_min_snap  REAL,
    std_max_snap  REAL,
    required      INTEGER NOT NULL DEFAULT 0,
    created_at    DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (sub_task_id)
        REFERENCES sub_task(sub_task_id) ON DELETE CASCADE,
    UNIQUE (sub_task_id, item_bit, channel)
);

CREATE INDEX IF NOT EXISTS idx_sub_task_metric_rule_sub
    ON sub_task_metric_rule(sub_task_id);

-- ============================================================
-- 测量记录表（子任务每轮次每测试项的实测值）
--
-- template_link_id 关联 template_item_link（中间表），可空（SET NULL）。
-- 通过中间表可追溯到具体型号配置，同时快照字段保证历史判定背景可还原。
-- ============================================================
CREATE TABLE IF NOT EXISTS measure_record (
    measure_record_id INTEGER  PRIMARY KEY AUTOINCREMENT,
    sub_task_id       TEXT     NOT NULL,               -- 关联 sub_task.sub_task_id
    template_link_id  INTEGER,                         -- 关联 template_item_link.link_id（可空）
    cycle_no          INTEGER  NOT NULL,               -- 轮次序号（1/2/3…）
    item_bit          INTEGER  DEFAULT -1,             -- 指标位编号0～11
    channel           TEXT     NOT NULL DEFAULT '',    -- 指标通道：NC/NO/空
    item_name         TEXT     NOT NULL,               -- 指标名称快照，如"吸合电压"
    unit              TEXT     NOT NULL DEFAULT '',    -- 计量单位快照，如 V / mΩ / ms
    std_min_snap      REAL,                            -- 标准下限快照（NULL=无下限要求）
    std_max_snap      REAL,                            -- 标准上限快照（NULL=无上限要求）
    value             REAL,                            -- 实测值
    valid             INTEGER  DEFAULT 1,              -- 1=测量有效，0=无有效采样
    timestamp_us      INTEGER  DEFAULT 0,              -- MCU统一计时基准下的微秒时间戳
    fault_flags       INTEGER  DEFAULT 0,              -- MCU采样/捕获/计算故障位图
    result            TEXT     DEFAULT 'PENDING',      -- PENDING / PASS / FAIL
    slot              INTEGER  DEFAULT -1,             -- 槽位（0基，对应板卡ID-1；-1=未绑定）
    created_at        DATETIME DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (sub_task_id)
        REFERENCES sub_task(sub_task_id)               ON DELETE CASCADE,
    FOREIGN KEY (template_link_id)
        REFERENCES template_item_link(link_id)         ON DELETE SET NULL
);

CREATE INDEX IF NOT EXISTS idx_measure_sub    ON measure_record(sub_task_id);
CREATE INDEX IF NOT EXISTS idx_measure_cycle  ON measure_record(sub_task_id, cycle_no);
CREATE INDEX IF NOT EXISTS idx_measure_result ON measure_record(result);
CREATE INDEX IF NOT EXISTS idx_measure_slot   ON measure_record(slot);

-- ============================================================
-- 系统配置表（键值对，配置键为自然主键）
-- ============================================================
CREATE TABLE IF NOT EXISTS system_config (
    key         TEXT     PRIMARY KEY,                  -- 配置键
    value       TEXT,                                  -- 配置值
    category    TEXT,                                  -- 分类：外观 / 导出 / 系统 / 关于
    type        TEXT,                                  -- 控件类型：line / spin / doublespin / combo / check / path / readonly
    options     TEXT,                                  -- combo 选项，逗号分隔
    sort_order  INTEGER DEFAULT 0,                     -- 同分类内的展示排序
    editable    INTEGER DEFAULT 1,                     -- 1=可编辑 0=只读（静态）
    description TEXT,                                  -- 用途说明
    updated_at  DATETIME DEFAULT CURRENT_TIMESTAMP
);

-- ============================================================
-- 系统配置变更审计表（决策 3B：仅记录关键 key 的变更）
-- ============================================================
CREATE TABLE IF NOT EXISTS system_config_audit (
    audit_id    INTEGER  PRIMARY KEY AUTOINCREMENT,
    key         TEXT     NOT NULL,                     -- 变更的配置键
    old_value   TEXT,                                  -- 旧值（首次写入为 NULL）
    new_value   TEXT,                                  -- 新值
    changed_by  TEXT,                                  -- 操作账号（user.username）
    changed_at  DATETIME DEFAULT CURRENT_TIMESTAMP
);
CREATE INDEX IF NOT EXISTS idx_audit_key_time ON system_config_audit(key, changed_at);
