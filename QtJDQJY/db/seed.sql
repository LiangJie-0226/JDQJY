-- ============================================================
-- 种子数据（首次启动时由 main.cpp 加载执行）
-- 所有写入均按幂等方式设计，重复启动不会产生重复数据
-- ============================================================

-- ============================================================
-- 0. 历史型号清理
--
-- 当前产品仅支持 JZC32F-24DC。这里显式清除其他型号及其业务数据，
-- 确保已有数据库升级后不会继续显示历史型号。由于部分旧数据库可能
-- 没有启用 SQLite 外键约束，因此按依赖关系主动删除，不能只依赖级联。
-- ============================================================
DELETE FROM measure_record
WHERE sub_task_id IN (
    SELECT st.sub_task_id
    FROM sub_task AS st
    JOIN calib_task AS ct ON ct.calib_task_id = st.calib_task_id
    JOIN relay_template AS rt ON rt.relay_template_id = ct.relay_template_id
    WHERE rt.code <> 'JZC32F-24DC'
);

DELETE FROM sub_task
WHERE calib_task_id IN (
    SELECT ct.calib_task_id
    FROM calib_task AS ct
    JOIN relay_template AS rt ON rt.relay_template_id = ct.relay_template_id
    WHERE rt.code <> 'JZC32F-24DC'
);

DELETE FROM calib_task
WHERE relay_template_id IN (
    SELECT relay_template_id
    FROM relay_template
    WHERE code <> 'JZC32F-24DC'
);

-- 先删除只属于历史型号、且未被目标型号使用的测试案例。
DELETE FROM test_case
WHERE test_case_id IN (
    SELECT old_link.test_case_id
    FROM template_case_link AS old_link
    JOIN relay_template AS old_rt
      ON old_rt.relay_template_id = old_link.relay_template_id
    WHERE old_rt.code <> 'JZC32F-24DC'
)
AND test_case_id NOT IN (
    SELECT keep_link.test_case_id
    FROM template_case_link AS keep_link
    JOIN relay_template AS keep_rt
      ON keep_rt.relay_template_id = keep_link.relay_template_id
    WHERE keep_rt.code = 'JZC32F-24DC'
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
    WHERE code <> 'JZC32F-24DC'
);

DELETE FROM template_item_link
WHERE relay_template_id IN (
    SELECT relay_template_id
    FROM relay_template
    WHERE code <> 'JZC32F-24DC'
);

DELETE FROM relay_template
WHERE code <> 'JZC32F-24DC';

-- ============================================================
-- 1. 用户账号（密码为 SHA-256 哈希值）
-- ============================================================
INSERT OR IGNORE INTO user (username, password_hash, display_name, role)
VALUES ('admin',    '240be518fabd2724ddb6f04eeb1da5967448d7e831c08c8fa822809f74c720a9',    '管理员', 'admin');

INSERT OR IGNORE INTO user (username, password_hash, display_name, role)
VALUES ('operator', 'ec6e1c25258002eb1c67d15c7f45da7945fa4c58778fd7d88faa5e53e3b4698d', '操作员', 'operator');

-- ============================================================
-- 2. 继电器型号（当前产品仅支持 JZC32F-24DC）
-- ============================================================
INSERT OR IGNORE INTO relay_template (relay_template_id, code, model_name, voltage_type, contact_groups, manufacturer, rated_voltage, rated_current, status, notes)
VALUES (1, 'JZC32F-24DC', 'JZC-32F DC24V 中间继电器',
        'DC24V', 4, '宏发', 24.0, 0.036, 1, '通用中间继电器');

-- ============================================================
-- 3. 测试指标基础定义（字典级，全局唯一）
-- ============================================================
INSERT OR IGNORE INTO template_item (template_item_id, item_bit, item_name, unit, std_min, std_max) VALUES
    (1, 0, '线圈功率',   'W',  NULL, 6),
    (2, 1, '线圈阻抗',   'Ω',  70,   100),
    (3, 2, '吸合电压',   'V',  NULL, 19.2),
    (4, 3, '保持电压',   'V',  NULL, 19.2),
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
UPDATE template_item SET description = '吸合/释放电压区间中值，非实测最低保持电压' WHERE item_bit = 3 AND description IS NULL;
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

-- --- JZC32F-24DC (relay_template_id=1) ---
INSERT OR IGNORE INTO template_item_link (relay_template_id, template_item_id, channel, std_min, std_max, enabled, required) VALUES
    (1, 1, '',  NULL, 1.0,   1, 1),
    (1, 2, '',  500,  1200,  1, 1),
    (1, 3, '',  NULL, 18.0,  1, 1),
    (1, 4, '',  NULL, 14.4,  1, 0),
    (1, 5, '',  2.4,  NULL,  1, 1),
    (1, 6, 'NC',NULL, 100,   1, 1),
    (1, 6, 'NO',NULL, 100,   1, 1),
    (1, 7, '',  NULL, 10,    1, 1),
    (1, 8, '',  NULL, 5,     1, 1),
    (1, 9, '',  NULL, 2,     1, 1),
    (1,10, '',  NULL, 10,    1, 1),
    (1,11, '',  NULL, 5,     1, 1),
    (1,12, '',  NULL, 2,     1, 1);

-- 旧数据库升级后，吸合回跳也作为额定综合测试的必测指标。
UPDATE template_item_link
SET enabled = 1, required = 1, std_max = 2
WHERE relay_template_id = 1 AND template_item_id = 9;

-- ============================================================
-- 5. 测试案例
-- ============================================================
INSERT OR IGNORE INTO test_case (test_case_id, name, version, description, scope, status) VALUES
    (1, 'JZC32F-24DC额定电压综合测试', '1.0', '24V额定电压下的线圈、触点、吸合和释放综合测试', 'JZC32F-24DC', 1),
    (2, 'JZC32F-24DC步进升压测试',     '1.0', '逐步升压测量吸合电压并验证保持能力',             'JZC32F-24DC', 1),
    (3, 'JZC32F-24DC老化测试',         '1.0', '24V额定电压下循环吸合释放并统计性能漂移',       'JZC32F-24DC', 1);

-- XML只保存可读测试流程和RelayTestRule流程参数。
-- 指标由型号—案例三元关联选择，阈值以template_item_link为唯一来源。
UPDATE test_case SET
    name = 'JZC32F-24DC额定电压综合测试',
    description = '24V额定电压下的线圈、触点、吸合和释放综合测试',
    scope = 'JZC32F-24DC', status = 1,
    xml_content = '<TCGL schemaVersion="1.0"><Header basic="继电器智能校验装置测试案例" name="JZC32F-24DC额定电压综合测试" desc="在24V额定电压下完成线圈、触点、吸合和释放动态测试" scope="JZC32F-24DC" tcType="2" tcVersion="1.0" tool="继电器智能校验装置"/><Preparation><step id="1" content="匹配JZC32F-24DC型号并读取型号指标"/><step id="2" content="确认程控电源、MCU、ADC、比较器和BACP通信正常"/><step id="3" content="确认K0、NMOS及100mA触点测试电流源均断开"/><step id="4" content="确认4组NC闭合且NO断开"/></Preparation><RelayTestRule mode="RATED" ratedVoltageMv="24000"/><Workflow mode="RATED"><Step order="1" code="SAFE_CHECK" owner="MCU" action="确认K0和NMOS断开并检查初始触点"/><Step order="2" code="SET_POWER" owner="Qt" voltageSource="ratedVoltageMv" action="程控电源直接设置24V并使用系统保护限值"/><Step order="3" code="ARM_ACQUISITION" owner="MCU" action="启动100mA电流源、统一计时、ADC DMA和比较器捕获"/><Step order="4" code="SET_K0" owner="MCU" state="1" action="闭合K0"/><Step order="5" code="SET_NMOS" owner="MCU" state="1" timestamp="t0" action="闭合NMOS并记录线圈上电时刻"/><Step order="6" code="MEASURE_PICKUP" owner="MCU" action="计算线圈、4组触点、吸合断开、吸合和吸合回跳指标"/><Step order="7" code="SET_NMOS" owner="MCU" state="0" timestamp="t2" action="断开NMOS并记录线圈断电时刻"/><Step order="8" code="MEASURE_RELEASE" owner="MCU" action="计算释放断开、释放和释放回跳指标"/><Step order="9" code="SAFE_FINISH" owner="Qt+MCU" action="关闭100mA电流源、电源归零、断开K0并汇总结果"/></Workflow><SafetyFinalize order="NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF"/></TCGL>',
    file_name = 'JZC32F-24DC-rated.xml'
WHERE test_case_id = 1 AND (xml_content IS NULL OR TRIM(xml_content) = '');

UPDATE test_case SET
    name = 'JZC32F-24DC步进升压测试',
    description = '逐步升压测量吸合电压并验证保持能力',
    scope = 'JZC32F-24DC', status = 1,
    xml_content = '<TCGL schemaVersion="1.0"><Header basic="继电器智能校验装置测试案例" name="JZC32F-24DC步进升压测试" desc="逐步提高程控电源电压，测量吸合、释放及保持电压" scope="JZC32F-24DC" tcType="2" tcVersion="1.0" tool="继电器智能校验装置"/><Preparation><step id="1" content="匹配JZC32F-24DC型号并读取型号指标"/><step id="2" content="确认程控电源、MCU、ADC、比较器和BACP通信正常"/><step id="3" content="确认K0、NMOS及100mA触点测试电流源均断开"/><step id="4" content="确认4组NC闭合且NO断开"/></Preparation><RelayTestRule mode="STEP_UP" startVoltageMv="0" maxVoltageMv="24000" stepVoltageMv="100"/><Workflow mode="STEP_UP"><Step order="1" code="SAFE_CHECK" owner="MCU" action="确认K0和NMOS断开并检查初始触点"/><Step order="2" code="SET_POWER" owner="Qt" voltageSource="startVoltageMv" action="程控电源设置起始电压并使用系统保护限值"/><Step order="3" code="ARM_ACQUISITION" owner="MCU" action="启动统一计时、ADC DMA和比较器边沿捕获"/><Step order="4" code="SET_K0" owner="MCU" state="1" action="闭合K0"/><Step order="5" code="SET_NMOS" owner="MCU" state="1" action="闭合NMOS"/><Step order="6" code="LOOP_STEP_VOLTAGE" owner="Qt" startSource="startVoltageMv" stepSource="stepVoltageMv" maxSource="maxVoltageMv" action="逐步升压直到触点稳定吸合或达到最大电压"/><Step order="7" code="CAPTURE_PICKUP_VOLTAGE" owner="MCU" action="触点由NC切换到NO时记录实际线圈电压"/><Step order="8" code="SET_NMOS" owner="MCU" state="0" action="断开NMOS，使线圈电压自然衰减"/><Step order="9" code="CAPTURE_RELEASE_VOLTAGE" owner="MCU" action="触点由NO复位到NC时记录实际线圈电压"/><Step order="10" code="CALCULATE_HOLD_VOLTAGE" owner="Qt" formula="(pickupVoltageMv+releaseVoltageMv)/2" action="计算吸合与释放电压区间中值"/><Step order="11" code="SAFE_FINISH" owner="Qt+MCU" action="电源归零、断开K0并汇总结果"/></Workflow><SafetyFinalize order="NMOS_OFF,POWER_ZERO,K0_OFF"/></TCGL>',
    file_name = 'JZC32F-24DC-step-up.xml'
WHERE test_case_id = 2 AND (xml_content IS NULL OR TRIM(xml_content) = '');

UPDATE test_case SET
    name = 'JZC32F-24DC老化测试',
    description = '24V额定电压下循环吸合释放并统计性能漂移',
    scope = 'JZC32F-24DC', status = 1,
    xml_content = '<TCGL schemaVersion="1.0"><Header basic="继电器智能校验装置测试案例" name="JZC32F-24DC老化测试" desc="在24V额定电压下循环吸合与释放并统计性能漂移" scope="JZC32F-24DC" tcType="2" tcVersion="1.0" tool="继电器智能校验装置"/><Preparation><step id="1" content="匹配JZC32F-24DC型号并读取型号指标"/><step id="2" content="确认程控电源、MCU、ADC、比较器和BACP通信正常"/><step id="3" content="确认K0、NMOS及100mA触点测试电流源均断开"/><step id="4" content="确认4组NC闭合且NO断开"/></Preparation><RelayTestRule mode="AGING" ratedVoltageMv="24000" cycleCount="5" cycleDelayMs="500"/><Workflow mode="AGING"><Step order="1" code="SET_POWER" owner="Qt" targetSource="ratedVoltageMv" action="程控电源升到24V；回读电压到位并稳定后发送POWER_APPLIED"/><Step order="2" code="SET_K0" owner="MCU" state="1" action="收到电源到位确认后闭合K0，并在整个老化试验中保持"/><Cycle countSource="cycleCount"><Step order="3" code="SET_NMOS" owner="MCU" state="1" action="闭合NMOS，MCU内部记录线圈上电时刻"/><Step order="4" code="MEASURE_METRICS" owner="MCU" action="NMOS闭合后计算并上报本轮线圈、触点和动作时间指标"/><Step order="5" code="SET_NMOS" owner="MCU" state="0" action="断开NMOS，MCU内部完成释放事件捕获和本轮收尾；随后进入下一轮"/></Cycle></Workflow><Statistics items="successRate,min,max,average,outOfLimitCount,firstFaultCycle,lastFaultCycle"/><SafetyFinalize order="NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF"/></TCGL>',
    file_name = 'JZC32F-24DC-aging.xml'
WHERE test_case_id = 3 AND (xml_content IS NULL OR TRIM(xml_content) = '');

-- ============================================================
-- 6. 型号 ↔ 测试案例 关联
-- ============================================================
INSERT OR IGNORE INTO template_case_link (relay_template_id, test_case_id) VALUES
    (1, 1),   -- JZC32F-24DC → 额定电压综合测试
    (1, 2),   -- JZC32F-24DC → 步进升压测试
    (1, 3);   -- JZC32F-24DC → 老化测试

-- 型号—案例的默认指标。只在该关联尚未选择指标时写入，
-- 用户在“型号→关联案例”界面中的后续调整不会被重启覆盖。
INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT 1, 1, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
WHERE l.relay_template_id=1 AND l.enabled=1
  AND i.item_bit IN (0,1,5,6,7,8,9,10,11)
  AND NOT EXISTS (
      SELECT 1 FROM template_case_item_link
      WHERE relay_template_id=1 AND test_case_id=1);

INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT 1, 2, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
WHERE l.relay_template_id=1 AND l.enabled=1
  AND i.item_bit IN (2,3,4)
  AND NOT EXISTS (
      SELECT 1 FROM template_case_item_link
      WHERE relay_template_id=1 AND test_case_id=2);

INSERT INTO template_case_item_link
    (relay_template_id, test_case_id, template_item_id, channel)
SELECT 1, 3, l.template_item_id, l.channel
FROM template_item_link l
JOIN template_item i ON i.template_item_id=l.template_item_id
WHERE l.relay_template_id=1 AND l.enabled=1
  AND i.item_bit IN (0,1,5,6,7,8,9,10,11)
  AND NOT EXISTS (
      SELECT 1 FROM template_case_item_link
      WHERE relay_template_id=1 AND test_case_id=3);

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
    ('default_template',    'JZC32F-24DC',     '系统', 'line',  '',                      4, 1, '默认继电器型号编码'),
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
