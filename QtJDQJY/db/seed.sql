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
    notes = '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；吸合回跳≤2ms、释放回跳≤4ms。'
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
     '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；吸合回跳≤2ms、释放回跳≤4ms。'),
    ('MY4N-02-DC24', 'OMRON MY4N-02 DC24', 'DC24V', 'DC 24V', 4, 'OMRON',
     24.0, 0.0375, 1,
     '用户提供标准（2026-08-28）：线圈功率约0.9W；线圈阻抗636Ω（±15%，23℃）；吸合电压≤19.2V；释放电压≥2.4V；接触电阻≤100mΩ（初始值，DC5V 1A压降法）；吸合/释放时间≤20ms且不包含触点回跳；最大允许线圈电压26.4V。保持、回跳及独立断开时间未给出量化值。');

UPDATE relay_template
SET model_name = 'Finder 55.34.9.024.0040', voltage_type = 'DC24V',
    coil_voltage = 'DC 24V', contact_groups = 4, manufacturer = 'Finder',
    rated_voltage = 24.0, rated_current = 0.0400, status = 1,
    notes = '用户确认（2026-08-28）：旧JZC32F-24DC实际为Finder 55.34.9.024.0040；线圈功率约0.96W（24V×40mA）；线圈阻抗标称600Ω（23℃）；吸合回跳≤2ms、释放回跳≤4ms。'
WHERE code = '55.34.9.024.0040';

UPDATE relay_template
SET model_name = 'OMRON MY4N-02 DC24', voltage_type = 'DC24V',
    coil_voltage = 'DC 24V', contact_groups = 4, manufacturer = 'OMRON',
    rated_voltage = 24.0, rated_current = 0.0375, status = 1,
    notes = '用户提供标准（2026-08-28）：线圈功率约0.9W；线圈阻抗636Ω（±15%，23℃）；吸合电压≤19.2V；释放电压≥2.4V；接触电阻≤100mΩ（初始值，DC5V 1A压降法）；吸合/释放时间≤20ms且不包含触点回跳；最大允许线圈电压26.4V。保持、回跳及独立断开时间未给出量化值。'
WHERE code = 'MY4N-02-DC24';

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
UPDATE template_item SET description = '带电降压过程中，四组触点释放前仍全部稳定保持NO闭合的最低实测线圈电压' WHERE item_bit = 3 AND (description IS NULL OR description = '吸合/释放电压区间中值，非实测最低保持电压');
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
    UNION ALL SELECT 3,  '', NULL, NULL,  1, 0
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

-- --- Finder 55.34：全部项目采集，仅厂家明确的回跳时间参与判定。 ---
INSERT INTO template_item_link
    (relay_template_id, template_item_id, channel, std_min, std_max, enabled, required)
SELECT rt.relay_template_id, i.template_item_id, cfg.channel,
       cfg.std_min, cfg.std_max, cfg.enabled, cfg.required
FROM relay_template rt
JOIN (
    SELECT 0 item_bit, '' channel, NULL std_min, 0.96 std_max, 1 enabled, 0 required
    UNION ALL SELECT 1,  '', 600.0, 600.0, 1, 0
    UNION ALL SELECT 2,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 3,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 4,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 5,  'NC', NULL, NULL, 1, 0
    UNION ALL SELECT 5,  'NO', NULL, NULL, 1, 0
    UNION ALL SELECT 6,  '', NULL, NULL, 1, 0
    UNION ALL SELECT 7,  '', NULL, NULL, 1, 0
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
    description = '步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压',
    scope = 'JZC32F-24DC', status = 1,
    xml_content = '<TCGL schemaVersion="1.0"><Header basic="继电器智能校验装置测试案例" name="JZC32F-24DC步进升压测试" desc="步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压" scope="JZC32F-24DC" tcType="2" tcVersion="1.0" tool="继电器智能校验装置"/><Preparation><step id="1" content="匹配JZC32F-24DC型号并读取型号指标"/><step id="2" content="确认程控电源、MCU、ADC、比较器和BACP通信正常"/><step id="3" content="确认K0、NMOS及100mA触点测试电流源均断开"/><step id="4" content="确认4组NC闭合且NO断开"/></Preparation><RelayTestRule mode="STEP_UP" startVoltageMv="0" maxVoltageMv="24000" stepVoltageMv="100"/><Workflow mode="STEP_UP"><Step order="1" code="SAFE_CHECK" owner="MCU" action="确认K0和NMOS断开并检查初始触点"/><Step order="2" code="SET_POWER" owner="Qt" voltageSource="startVoltageMv" action="程控电源设置起始电压并使用系统保护限值"/><Step order="3" code="ARM_ACQUISITION" owner="MCU" action="启动统一计时、ADC DMA和比较器边沿捕获"/><Step order="4" code="SET_K0" owner="MCU" state="1" action="闭合K0"/><Step order="5" code="SET_NMOS" owner="MCU" state="1" action="闭合NMOS"/><Step order="6" code="LOOP_STEP_VOLTAGE" owner="Qt+MCU" startSource="startVoltageMv" stepSource="stepVoltageMv" maxSource="maxVoltageMv" action="步进升压确认四组吸合，额定预励磁后保持NMOS闭合并步进降压"/><Step order="7" code="CAPTURE_PICKUP_VOLTAGE" owner="MCU" action="四组触点均由NC稳定切换到NO时记录实际线圈电压"/><Step order="8" code="SET_NMOS" owner="MCU" state="0" action="带电降压测量完成后断开NMOS"/><Step order="9" code="CAPTURE_RELEASE_VOLTAGE" owner="MCU" action="带电降压至四组均稳定恢复NC时记录实际线圈电压"/><Step order="10" code="CALCULATE_HOLD_VOLTAGE" owner="MCU" formula="lastStableBeforeRelease" action="记录四组触点释放前仍全部保持NO闭合的最低线圈电压"/><Step order="11" code="SAFE_FINISH" owner="Qt+MCU" action="电源归零、断开K0并汇总结果"/></Workflow><SafetyFinalize order="NMOS_OFF,POWER_ZERO,K0_OFF"/></TCGL>',
    file_name = 'JZC32F-24DC-step-up.xml'
WHERE test_case_id = 2
  AND (
      xml_content IS NULL
      OR TRIM(xml_content) = ''
      OR INSTR(xml_content, 'code="LOOP_STEP_VOLTAGE" owner="Qt"') > 0
      OR INSTR(xml_content, 'formula="(pickupVoltageMv+releaseVoltageMv)/2"') > 0
  );

UPDATE test_case SET
    name = 'JZC32F-24DC老化测试',
    description = '24V额定电压下循环吸合释放并统计性能漂移',
    scope = 'JZC32F-24DC', status = 1,
    xml_content = '<TCGL schemaVersion="1.0"><Header basic="继电器智能校验装置测试案例" name="JZC32F-24DC老化测试" desc="在24V额定电压下循环吸合与释放并统计性能漂移" scope="JZC32F-24DC" tcType="2" tcVersion="1.0" tool="继电器智能校验装置"/><Preparation><step id="1" content="匹配JZC32F-24DC型号并读取型号指标"/><step id="2" content="确认程控电源、MCU、ADC、比较器和BACP通信正常"/><step id="3" content="确认K0、NMOS及100mA触点测试电流源均断开"/><step id="4" content="确认4组NC闭合且NO断开"/></Preparation><RelayTestRule mode="AGING" ratedVoltageMv="24000" cycleCount="5" cycleDelayMs="500"/><Workflow mode="AGING"><Step order="1" code="SET_POWER" owner="Qt" targetSource="ratedVoltageMv" action="程控电源升到24V；回读电压到位并稳定后发送POWER_APPLIED"/><Step order="2" code="SET_K0" owner="MCU" state="1" action="收到电源到位确认后闭合K0，并在整个老化试验中保持"/><Cycle countSource="cycleCount"><Step order="3" code="SET_NMOS" owner="MCU" state="1" action="闭合NMOS，MCU内部记录线圈上电时刻"/><Step order="4" code="MEASURE_METRICS" owner="MCU" action="NMOS闭合后计算并上报本轮线圈、触点和动作时间指标"/><Step order="5" code="SET_NMOS" owner="MCU" state="0" action="断开NMOS，MCU内部完成释放事件捕获和本轮收尾；随后进入下一轮"/></Cycle></Workflow><Statistics items="successRate,min,max,average,outOfLimitCount,firstFaultCycle,lastFaultCycle"/><SafetyFinalize order="NMOS_OFF,CONTACT_SOURCE_OFF,POWER_ZERO,K0_OFF"/></TCGL>',
    file_name = 'JZC32F-24DC-aging.xml'
WHERE test_case_id = 3 AND (xml_content IS NULL OR TRIM(xml_content) = '');

-- 三个流程由 Finder 与 OMRON 共用；scope使用逗号分隔的型号编码清单。
UPDATE test_case
SET name = 'DC24V四组转换触点额定电压综合测试',
    description = '24V额定电压下的线圈、触点、吸合和释放综合测试',
    scope = '55.34.9.024.0040,MY4N-02-DC24',
    xml_content = REPLACE(
        REPLACE(xml_content, 'JZC32F-24DC', 'DC24V四组转换触点'),
        'scope="DC24V四组转换触点"',
        'scope="55.34.9.024.0040,MY4N-02-DC24"'),
    file_name = 'DC24V-4CO-rated.xml', status = 1
WHERE test_case_id = 1;

UPDATE test_case
SET name = 'DC24V四组转换触点步进升压测试',
    description = '步进升压测量吸合电压，额定预励磁后带电降压测量保持及释放电压',
    scope = '55.34.9.024.0040,MY4N-02-DC24',
    xml_content = REPLACE(
        REPLACE(xml_content, 'JZC32F-24DC', 'DC24V四组转换触点'),
        'scope="DC24V四组转换触点"',
        'scope="55.34.9.024.0040,MY4N-02-DC24"'),
    file_name = 'DC24V-4CO-step-up.xml', status = 1
WHERE test_case_id = 2;

UPDATE test_case
SET name = 'DC24V四组转换触点老化测试',
    description = '24V额定电压下循环吸合释放并统计性能漂移',
    scope = '55.34.9.024.0040,MY4N-02-DC24',
    xml_content = REPLACE(
        REPLACE(xml_content, 'JZC32F-24DC', 'DC24V四组转换触点'),
        'scope="DC24V四组转换触点"',
        'scope="55.34.9.024.0040,MY4N-02-DC24"'),
    file_name = 'DC24V-4CO-aging.xml', status = 1
WHERE test_case_id = 3;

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
