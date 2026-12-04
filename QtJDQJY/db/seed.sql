-- ============================================================
-- 种子数据（首次启动时由 main.cpp 加载执行）
-- 所有写入均按幂等方式设计，重复启动不会产生重复数据
-- ============================================================

-- ============================================================
-- 0. 历史型号清理
--
-- 当前只维护 OMRON MY4N-02 DC24 与 Finder 55.34.9.024.0040。
-- JZC32F-24DC 是 Finder 型号的历史误名称：已有数据库优先保留旧记录主键，
-- 把重复 Finder 记录的历史任务归并到旧主键后删除重复项，再修正型号信息。
-- 这里显式清除白名单之外的历史型号及其业务数据，
-- 确保已有数据库升级后不会继续显示历史型号。由于部分旧数据库可能
-- 没有启用 SQLite 外键约束，因此按依赖关系主动删除，不能只依赖级联。
-- ============================================================
UPDATE calib_task
SET relay_template_id = (
    SELECT relay_template_id FROM relay_template WHERE code = 'JZC32F-24DC'
)
WHERE relay_template_id = (
    SELECT relay_template_id FROM relay_template WHERE code = '55.34.9.024.0040'
)
AND EXISTS (SELECT 1 FROM relay_template WHERE code = 'JZC32F-24DC');

DELETE FROM template_case_item_link
WHERE relay_template_id = (
    SELECT relay_template_id FROM relay_template WHERE code = '55.34.9.024.0040'
)
AND EXISTS (SELECT 1 FROM relay_template WHERE code = 'JZC32F-24DC');

DELETE FROM template_case_link
WHERE relay_template_id = (
    SELECT relay_template_id FROM relay_template WHERE code = '55.34.9.024.0040'
)
AND EXISTS (SELECT 1 FROM relay_template WHERE code = 'JZC32F-24DC');

DELETE FROM template_item_link
WHERE relay_template_id = (
    SELECT relay_template_id FROM relay_template WHERE code = '55.34.9.024.0040'
)
AND EXISTS (SELECT 1 FROM relay_template WHERE code = 'JZC32F-24DC');

DELETE FROM relay_template
WHERE code = '55.34.9.024.0040'
  AND EXISTS (SELECT 1 FROM relay_template WHERE code = 'JZC32F-24DC');

UPDATE relay_template
SET code = '55.34.9.024.0040',
    model_name = 'Finder 55.34.9.024.0040',
    voltage_type = 'DC24V',
    coil_voltage = 'DC 24V',
    contact_groups = 4,
    manufacturer = 'Finder',
    rated_voltage = 24.0,
    rated_current = 0.0400,
    status = 1,
    notes = '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；Finder S55EN：4组转换触点；工作电压19.2～26.4V，释放电压≥2.4V，目录保持电压12V，吸合/释放时间参考9/5ms。吸合回跳≤2ms、释放回跳≤4ms为项目判据。'
WHERE code = 'JZC32F-24DC';

UPDATE calib_task
SET relay_model = '55.34.9.024.0040'
WHERE relay_model = 'JZC32F-24DC';

DELETE FROM measure_record
WHERE sub_task_id IN (
    SELECT st.sub_task_id
    FROM sub_task AS st
    JOIN calib_task AS ct ON ct.calib_task_id = st.calib_task_id
    JOIN relay_template AS rt ON rt.relay_template_id = ct.relay_template_id
    WHERE rt.code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

DELETE FROM sub_task
WHERE calib_task_id IN (
    SELECT ct.calib_task_id
    FROM calib_task AS ct
    JOIN relay_template AS rt ON rt.relay_template_id = ct.relay_template_id
    WHERE rt.code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

DELETE FROM calib_task
WHERE relay_template_id IN (
    SELECT relay_template_id
    FROM relay_template
    WHERE code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

-- 先删除只属于历史型号、且未被目标型号使用的测试案例。
DELETE FROM test_case
WHERE test_case_id IN (
    SELECT old_link.test_case_id
    FROM template_case_link AS old_link
    JOIN relay_template AS old_rt
      ON old_rt.relay_template_id = old_link.relay_template_id
    WHERE old_rt.code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
)
AND test_case_id NOT IN (
    SELECT keep_link.test_case_id
    FROM template_case_link AS keep_link
    JOIN relay_template AS keep_rt
      ON keep_rt.relay_template_id = keep_link.relay_template_id
    WHERE keep_rt.code IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

-- 清除早期被错误关联到目标型号的 AC220V 历史种子方案。
DELETE FROM template_case_link
WHERE test_case_id IN (
    SELECT test_case_id
    FROM test_case
    WHERE test_case_id = 3
      AND name = 'AC220V 大功率继电器'
);

DELETE FROM test_case
WHERE test_case_id = 3
  AND name = 'AC220V 大功率继电器';

DELETE FROM template_case_link
WHERE relay_template_id IN (
    SELECT relay_template_id
    FROM relay_template
    WHERE code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

DELETE FROM template_item_link
WHERE relay_template_id IN (
    SELECT relay_template_id
    FROM relay_template
    WHERE code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

DELETE FROM relay_template
WHERE code NOT IN ('MY4N-02-DC24', '55.34.9.024.0040');

-- ============================================================
-- 1. 用户账号（密码为 SHA-256 哈希值）
-- ============================================================
INSERT OR IGNORE INTO user (username, password_hash, display_name, role)
VALUES ('admin',    '240be518fabd2724ddb6f04eeb1da5967448d7e831c08c8fa822809f74c720a9',    '管理员', 'admin');

INSERT OR IGNORE INTO user (username, password_hash, display_name, role)
VALUES ('operator', 'ec6e1c25258002eb1c67d15c7f45da7945fa4c58778fd7d88faa5e53e3b4698d', '操作员', 'operator');

-- ============================================================
-- 2. 继电器型号
-- ============================================================
INSERT OR IGNORE INTO relay_template
    (code, model_name, voltage_type, coil_voltage, contact_groups, manufacturer,
     rated_voltage, rated_current, status, notes)
VALUES
    ('55.34.9.024.0040', 'Finder 55.34.9.024.0040', 'DC24V', 'DC 24V', 4, 'Finder',
     24.0, 0.0400, 1,
     '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；Finder S55EN：4组转换触点；工作电压19.2～26.4V，释放电压≥2.4V，目录保持电压12V，吸合/释放时间参考9/5ms。吸合回跳≤2ms、释放回跳≤4ms为项目判据。'),
    ('MY4N-02-DC24', 'OMRON MY4N-02 DC24', 'DC24V', 'DC 24V', 4, 'OMRON',
     24.0, 0.0375, 1,
     '用户提供标准（2026-08-28）：线圈功率约0.9W；线圈阻抗636Ω（±15%，23℃）；吸合电压≤19.2V；释放电压≥2.4V；接触电阻≤100mΩ（初始值，DC5V 1A压降法）；吸合/释放时间≤20ms且不包含触点回跳；最大允许线圈电压26.4V。保持区间采用项目实测定义，回跳及独立断开时间仅记录。OMRON MY系列标准型DC24V公开规格为36.3mA、662Ω，单触点4PDT初始接触电阻≤50mΩ（DC5V 1A）。官网目录分别列出插座式带指示灯MY4N和PCB端子MY4-02，项目录入的MY4N-02型号待核对铭牌，沿用上述项目判据。');

UPDATE relay_template
SET model_name = 'Finder 55.34.9.024.0040', voltage_type = 'DC24V',
    coil_voltage = 'DC 24V', contact_groups = 4, manufacturer = 'Finder',
    rated_voltage = 24.0, rated_current = 0.0400, status = 1,
    notes = '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；Finder S55EN：4组转换触点；工作电压19.2～26.4V，释放电压≥2.4V，目录保持电压12V，吸合/释放时间参考9/5ms。吸合回跳≤2ms、释放回跳≤4ms为项目判据。'
WHERE code = '55.34.9.024.0040';

UPDATE relay_template
SET model_name = 'OMRON MY4N-02 DC24', voltage_type = 'DC24V',
    coil_voltage = 'DC 24V', contact_groups = 4, manufacturer = 'OMRON',
    rated_voltage = 24.0, rated_current = 0.0375, status = 1,
    notes = '用户提供标准（2026-08-28）：线圈功率约0.9W；线圈阻抗636Ω（±15%，23℃）；吸合电压≤19.2V；释放电压≥2.4V；接触电阻≤100mΩ（初始值，DC5V 1A压降法）；吸合/释放时间≤20ms且不包含触点回跳；最大允许线圈电压26.4V。保持区间采用项目实测定义，回跳及独立断开时间仅记录。OMRON MY系列标准型DC24V公开规格为36.3mA、662Ω，单触点4PDT初始接触电阻≤50mΩ（DC5V 1A）。官网目录分别列出插座式带指示灯MY4N和PCB端子MY4-02，项目录入的MY4N-02型号待核对铭牌，沿用上述项目判据。'
WHERE code = 'MY4N-02-DC24';

-- ============================================================
-- 3. 测试指标基础定义（字典级，全局唯一）
-- ============================================================
INSERT OR IGNORE INTO template_item (template_item_id, item_bit, item_name, unit, std_min, std_max) VALUES
    (1, 0, '线圈功率',   'W',  NULL, 6),
    (2, 1, '线圈阻抗',   'Ω',  70,   100),
    (3, 2, '吸合电压',   'V',  NULL, 19.2),
    (4, 3, '保持电压',   'V',  2.4,  26.4),
    (5, 4, '释放电压',   'V',  2.4,  NULL),
    (6, 5, '接触电阻',   'mΩ', NULL, 100),
    (7, 6, '吸合时间',   'ms', NULL, 10),
    (8, 7,  '释放时间',     'ms', NULL, 5),
    (9, 8,  '吸合回跳时间', 'ms', NULL, 2),
    (10, 9, '吸合断开时间', 'ms', NULL, 10),
    (11,10, '释放断开时间', 'ms', NULL, 5),
    (12,11, '释放回跳时间', 'ms', NULL, 2);

-- 兼容已经存在旧“回跳时间”名称的数据库。
UPDATE template_item
SET item_name = '吸合回跳时间', unit = 'ms', std_max = 2
WHERE template_item_id = 9;

-- 指标说明（幂等：仅当描述为空时补充，不覆盖用户自定义文案；
-- 公式细节以 docs/协议/继电器测试指标计算说明.md 为准）。
UPDATE template_item SET description = 'NMOS闭合稳定后由线圈电压×电流计算，MCU内部采样U/I' WHERE item_bit = 0 AND description IS NULL;
UPDATE template_item SET description = '线圈电压÷电流；电流不足1mA时整轮判无效' WHERE item_bit = 1 AND description IS NULL;
UPDATE template_item SET description = '步进升压中目标触点首次确认吸合瞬间的线圈电压' WHERE item_bit = 2 AND description IS NULL;
UPDATE template_item SET description = '保持电压区间[释放电压,吸合电压]，由步进试验两端实测直接取值' WHERE item_bit = 3 AND (description IS NULL OR description = '吸合/释放电压区间中值，非实测最低保持电压');
UPDATE template_item SET description = '线圈断电后目标触点首次确认复位瞬间的线圈电压' WHERE item_bit = 4 AND description IS NULL;
UPDATE template_item SET description = '100mA恒流源下触点电压÷电流，按组×NC/NO分通道' WHERE item_bit = 5 AND description IS NULL;
UPDATE template_item SET description = 'NO首次确认闭合时刻−NMOS闭合命令时刻，0.5µs硬件时基' WHERE item_bit = 6 AND description IS NULL;
UPDATE template_item SET description = 'NC首次确认闭合时刻−NMOS断开命令时刻' WHERE item_bit = 7 AND description IS NULL;
UPDATE template_item SET description = 'NO末次确认闭合−NO首次确认闭合（弹跳持续时间）' WHERE item_bit = 8 AND description IS NULL;
UPDATE template_item SET description = 'NC首次确认断开时刻−NMOS闭合命令时刻（先断后合的断开段）' WHERE item_bit = 9 AND description IS NULL;
UPDATE template_item SET description = 'NO首次确认断开时刻−NMOS断开命令时刻' WHERE item_bit = 10 AND description IS NULL;
UPDATE template_item SET description = 'NC末次确认闭合−NC首次确认闭合（释放弹跳持续时间）' WHERE item_bit = 11 AND description IS NULL;

-- ============================================================
-- 4. 型号 ↔ 测试指标 关联配置（中间表 template_item_link）
-- ============================================================

-- 两种实际型号执行同一组测试项目；无厂家判定边界的项目仍采集记录，
-- 但required=0且上下限为空，不参与合格判定。
DELETE FROM template_item_link
WHERE relay_template_id IN (
    SELECT relay_template_id FROM relay_template
    WHERE code IN ('MY4N-02-DC24', '55.34.9.024.0040')
);

-- --- OMRON MY4N-02 DC24 ---
INSERT INTO template_item_link
    (relay_template_id, template_item_id, channel, std_min, std_max, enabled, required)
SELECT rt.relay_template_id, i.template_item_id, cfg.channel,
       cfg.std_min, cfg.std_max, cfg.enabled, cfg.required
FROM relay_template rt
JOIN (
    SELECT 0 item_bit, '' channel, NULL std_min, 0.9 std_max, 1 enabled, 0 required
    UNION ALL SELECT 1,  '', 540.6, 731.4, 1, 1
    UNION ALL SELECT 2,  '', NULL, 19.2,  1, 1
    UNION ALL SELECT 3,  '', 2.4,  26.4, 1, 1
    UNION ALL SELECT 4,  '', 2.4,  NULL,  1, 1
    UNION ALL SELECT 5,  'NC', NULL, 100.0, 1, 1
    UNION ALL SELECT 5,  'NO', NULL, 100.0, 1, 1
    UNION ALL SELECT 6,  '', NULL, 20.0,  1, 1
    UNION ALL SELECT 7,  '', NULL, 20.0,  1, 1
    UNION ALL SELECT 8,  '', NULL, NULL,  1, 0
    UNION ALL SELECT 9,  '', NULL, NULL,  1, 0
    UNION ALL SELECT 10, '', NULL, NULL,  1, 0
    UNION ALL SELECT 11, '', NULL, NULL,  1, 0
) cfg
JOIN template_item i ON i.item_bit = cfg.item_bit
WHERE rt.code = 'MY4N-02-DC24';

-- --- Finder 55.34：吸合和释放电压采用目录阈值，吸合和释放时间采用目录参考值，保持区间和回跳采用项目判据。 ---
INSERT INTO template_item_link
    (relay_template_id, template_item_id, channel, std_min, std_max, enabled, required)
SELECT rt.relay_template_id, i.template_item_id, cfg.channel,
       cfg.std_min, cfg.std_max, cfg.enabled, cfg.required
FROM relay_template rt
JOIN (
    SELECT 0 item_bit, '' channel, NULL std_min, 0.96 std_max, 1 enabled, 0 required
    UNION ALL SELECT 1,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 2,  '', NULL, 19.2, 1, 1
    UNION ALL SELECT 3,  '', 2.4, 26.4, 1, 1
    UNION ALL SELECT 4,  '', 2.4,  NULL, 1, 1
    UNION ALL SELECT 5,  'NC', NULL, NULL, 1, 0
    UNION ALL SELECT 5,  'NO', NULL, NULL, 1, 0
    UNION ALL SELECT 6,  '', NULL, 9.0,  1, 0
    UNION ALL SELECT 7,  '', NULL, 5.0,  1, 0
    UNION ALL SELECT 8,  '', NULL, 2.0,  1, 1
    UNION ALL SELECT 9,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 10, '', NULL, NULL, 1, 0
    UNION ALL SELECT 11, '', NULL, 4.0,  1, 1
) cfg
JOIN template_item i ON i.item_bit = cfg.item_bit
WHERE rt.code = '55.34.9.024.0040';

-- ============================================================
-- 5. 测试案例
-- ============================================================
-- 数据库只存XML相对路径（相对应用数据目录，如 testcases/DC24V-4CO-aging.xml）；
-- XML内容以磁盘文件为唯一来源，运行时由TestCaseService按路径加载。
INSERT OR IGNORE INTO test_case
    (test_case_id, name, version, description, scope, xml_path, file_name, status) VALUES
    (1, '额定电压综合测试', '1.0',
     '24V额定电压下的线圈、触点、吸合和释放综合测试',
     '55.34.9.024.0040,MY4N-02-DC24', 'testcases/DC24V-4CO-rated.xml', 'DC24V-4CO-rated.xml', 1),
    (2, '步进升压测试', '1.0',
     '步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压',
     '55.34.9.024.0040,MY4N-02-DC24', 'testcases/DC24V-4CO-step-up.xml', 'DC24V-4CO-step-up.xml', 1),
    (3, '老化测试', '1.0',
     '24V额定电压下循环吸合释放并统计性能漂移',
     '55.34.9.024.0040,MY4N-02-DC24', 'testcases/DC24V-4CO-aging.xml', 'DC24V-4CO-aging.xml', 1);

-- ============================================================
-- 6. 型号 ↔ 测试案例 关联
-- ============================================================
INSERT OR IGNORE INTO template_case_link (relay_template_id, test_case_id)
SELECT rt.relay_template_id, tc.test_case_id
FROM relay_template rt
CROSS JOIN test_case tc
WHERE rt.code IN ('55.34.9.024.0040', 'MY4N-02-DC24')
  AND tc.test_case_id IN (1, 2, 3)
  AND tc.status = 1;

-- 两种型号使用相同案例和相同测量项目；每条规则的阈值、required属性
-- 仍从各自template_item_link取得，因此流程共用不会混用厂家标准。
DELETE FROM template_case_item_link
WHERE relay_template_id IN (
    SELECT relay_template_id FROM relay_template
    WHERE code IN ('55.34.9.024.0040', 'MY4N-02-DC24')
)
AND test_case_id IN (1, 2, 3);

INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT l.relay_template_id, 1, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
JOIN relay_template rt ON rt.relay_template_id=l.relay_template_id
WHERE rt.code IN ('55.34.9.024.0040', 'MY4N-02-DC24') AND l.enabled=1
  AND i.item_bit IN (0,1,5,6,7,8,9,10,11)
;

INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT l.relay_template_id, 2, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
JOIN relay_template rt ON rt.relay_template_id=l.relay_template_id
WHERE rt.code IN ('55.34.9.024.0040', 'MY4N-02-DC24') AND l.enabled=1
  AND i.item_bit IN (2,3,4)
;

INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT l.relay_template_id, 3, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
JOIN relay_template rt ON rt.relay_template_id=l.relay_template_id
WHERE rt.code IN ('55.34.9.024.0040', 'MY4N-02-DC24') AND l.enabled=1
  AND i.item_bit IN (0,1,5,6,7,8,9,10,11)
;

-- ============================================================
-- 7. 系统配置（完整种子数据，启动时自动同步到 INI）
--    删除某行即可去掉对应配置项；editable=0 为静态只读，editable=1 为动态可编辑
-- ============================================================
INSERT OR IGNORE INTO system_config (key, value, category, type, options, sort_order, editable, description) VALUES
    -- 外观（动态）
    ('theme',               'dark_industrial', '外观', 'combo', 'dark_industrial,light', 0, 1, '界面主题'),
    -- 导出（动态）
    ('report_output_dir',   '',                '导出', 'path',  '',                      0, 1, '报告输出目录（空=默认）'),
    -- 系统（动态）
    ('device_port',         'COM1',            '系统', 'combo', 'COM1,COM2,COM3,COM4,COM5,COM6', 0, 1, '串口通信端口'),
    ('device_baud',         '115200',          '系统', 'combo', '9600,19200,38400,57600,115200', 1, 1, '波特率'),
    ('auto_save',           'true',            '系统', 'check', '',                      2, 1, '自动保存'),
    ('language',            'zh-CN',           '系统', 'combo', 'zh-CN,en',              3, 1, '界面语言'),
    ('default_template',    '55.34.9.024.0040', '系统', 'line',  '',                     4, 1, '默认继电器型号编码'),
    ('data_retention_days', '365',             '系统', 'spin',  '',                      5, 1, '数据保留天数'),
    -- 关于（静态，编译期常量）
    ('software_version',    'JDQJY 1.0.0',     '关于', 'readonly', '',                   0, 0, '软件版本'),
    ('version_update_time', '2026-04-29',      '关于', 'readonly', '',                   1, 0, '版本更新时间'),
    ('firmware_version',    'v3.2.1',          '关于', 'readonly', '',                   2, 0, '固件版本'),
    ('hardware_version',    'H3.0',            '关于', 'readonly', '',                   3, 0, '硬件版本'),
    ('serial_number',       'JDQJY-2026-0427', '关于', 'readonly', '',                   4, 0, '序列号'),
    ('mcu',                 'GD32H759 / GD32F407 兼容', '关于', 'readonly', '',          5, 0, 'MCU'),
    ('adc',                 'AD7616BSTZ (16bit)', '关于', 'readonly', '',                6, 0, 'ADC'),
    ('communication',       'RS485 + Ethernet', '关于', 'readonly', '',                  7, 0, '通信协议');

UPDATE system_config
SET value = '55.34.9.024.0040'
WHERE key = 'default_template' AND value = 'JZC32F-24DC';
