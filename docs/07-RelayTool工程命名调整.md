<!-- 作者 Liangjie；创建日期：2026-10-29 -->
# RelayTool工程命名调整

按用户要求，工程入口从 `GsDsasTool.pro` 改为 `RelayTool/RelayTool.pro`，目标程序为RelayTool.exe。运行时applicationName、默认窗口标题和出厂config模板改为RelayTool，原来配置中的自定义标题仍按既有规则保留。

- [x] 同步Windows构建和安装包脚本、Linux脚本中的工程与二进制名称、README及SDK部署说明。
- [x] Release编译和Qt运行库部署成功，产物位于 `RelayTool/build/publish/20261029-155541-7416/RelayTool.exe`。
- [x] UI状态测试13 passed、0 failed，含自定义标题保存和缺省标题校验；证据为 `RelayTool/tests/artifacts/audit-20261029-155526-3a816fc2/summary.json`。

旧构建目录和旧发布包保留，历史验收记录仍记录当时的原文件名。Qt Creator请打开新的RelayTool.pro。未执行Windows安装包生成或Linux构建，Linux已有服务标识未修改。身份协议、嵌入式和原Qt上位机不受此次命名调整影响。
