# 在界面中配置 QoS 和默认策略

Fast DDS binary 模式只支持 XCDR1，Data-sharing 必须 off、force_type_validation 必须 false；普通 SHM Transport 保留。历史内存默认 dynamic_reusable，显式配置仍可覆盖；Reliable 端点必须配 CM overflow=reject。点击工程栏的模式按钮，进入“载荷模式”。binary 单条消息上限为 1 字节至 16 MiB，默认 1 MiB，独立于队列预算。typed 隐藏此输入框，切回 binary 时保留已设置的上限。详见 [二进制接入](../app-guide/BINARY.md)。

此页配置仅在选择 **Fast DDS** 时生效。选择 vSomeIP 后界面提供独立的 ID/部署/SD/UDP-TCP/资源配置，公共 CM 队列仍可设置，见 [SOME/IP 指南](SOMEIP.md)。

前提：已完成 [环境启动](START.md)。下列命令均在仓库根目录执行。当前参数目录对应 Fast DDS 3.6.2；它区分 DDS 已实现、本中间件已接入，以及尚不可使用的选项。

## 1. 不修改 QoS，也可以直接生成

```bash
./amw gui
```

打开终端给出的网址，直接点击“校验”，再点击“生成 AmwKit”。默认 demo 为 typed，无需填写新的 QoS 字段，demo 工程的默认 GUI 交付目录是 `out/delivery/demo/AmwKit/`，其他工程按工程 ID 分目录。

在“消息策略模板”中展开“管理策略”，输入名称并点击“新建默认策略”，即可得到可使用的策略。无需把表单中的默认值逐个保存。每个开放字段都有默认值，界面显示当前值、继承值以及是否已自定义。“恢复继承”只清除该字段的覆盖；“整份策略恢复默认”清除该策略的队列和 DDS 覆盖，使用前应留意它可能被多个实例引用。

默认采用 best_effort、volatile、KEEP_LAST 深度 16；DDS 样本上限与初始分配为 16，可靠写入最大阻塞时间为 20 ms；CM 队列为 16 个样本、4 MiB，满时丢弃最旧样本。Deadline、Lifespan 和活性租约默认无限；DDS 发布为同步模式，Data-sharing 默认关闭。普通 SHM 由独立网络开关控制。

这些是 **AMW 的版本化默认值**，不应理解为所有 Fast DDS 原始默认值。七个公共策略字段与 DDS 专用覆盖共同参与解析。未配置字段补齐默认值，不改写源 JSON。默认值目录版本会记录在生成清单和 `metadata/qos.effective.json` 中。

## 2. 修改输出消息的可靠性

1. 在导航栏点击“网络与 QoS”。
2. 保持“消息策略模板”，选择要修改的策略，例如 demo 的 `state`。
3. 作用范围选择“输出 · DataWriter”，将“可靠性”从 `best_effort` 改为 `reliable`。
4. binary 模式下，如果出现冲突列表，先核对受影响的策略，再点“按 binary 要求修正”，或展开“中间件队列”手动选择 `reject`。点击“应用”。如有字段或组合错误，窗口会保留输入并显示错误，可直接修正重试。
5. 点击主界面的“校验”，检查整个工程的收发兼容性；通过后“保存草稿”，再“生成 AmwKit”。
6. 交付完整 AmwKit；应用工程师重新编译受影响的应用。

切到 binary 后，数据表示、Data-sharing 和强制类型验证控件会锁定。修正按钮只修改弹窗中的草稿，会清除列表中不兼容的覆盖，并将需要可靠收发的策略改为 `reject`。核对后点击“应用”，或点“取消”放弃本次更改。应用后可以撤销。

Reader 要求 reliable 而对应 Writer 是 best_effort 会被拒绝。修改共享模板影响所有引用它的实例或端点；只想修改某个消息时，先“复制当前策略”，再按下一节给目标端点选择新策略。

“网络与发现”管理 Domain、普通共享内存、网卡和发现对端。更改后切换到其他配置页，未应用的内容仍保留在本次窗口中。点击“应用”一次提交各页修改，点击“取消”放弃本次修改。

“常用参数”优先显示可靠性、持久性、历史模式和深度。选择“全部参数”可检查高级设置，选择“仅看自定义”只显示当前 DDS 实体显式覆盖的字段。常用视图中输入 DDS 参数名也会检索高级字段，例如 `deadline.period`。清空搜索返回当前筛选范围。“恢复继承”删除当前字段的显式覆盖。

## 3. 实例、端点与分组参数

“实例与消息策略分配”中，先选择部署实例，再选择实例默认消息策略。选择具体输入或输出消息后，可用下拉框设置端点策略覆盖，或恢复继承。常用生效值直接显示，展开“全部生效参数”查看完整结果。也可以在应用消息表点击消息，再选择实例直接进入对应端点。“编辑所用策略”跳转到对应模板；它不会自动创建仅属于该端点的新模板。

模板中的 `Topic` 值作为对应 Reader/Writer 同名字段的默认值，Reader/Writer 显式覆盖优先。同一个 Runtime 共用 Participant、Publisher 和 Subscriber；这些参数在“工程默认 QoS”中设置，也可以在具体实例中覆盖。实例覆盖以整个字段为单位，例如替换一份列表或资源分配结构。

生效顺序如下：

| 配置范围 | 优先顺序（右侧优先） |
|---|---|
| 选择消息模板 | 实例默认策略 → 单个消息端点策略 |
| 模板中的消息参数 | AMW 默认值 → 公共策略字段 → Topic 同名字段 → Writer/Reader 显式字段 |
| 通信实例和分组 | AMW 默认值 → 项目 QoS → 实例 QoS |

界面提供枚举下拉框、布尔开关、带范围的数值输入、秒/纳秒时间、无限时间/容量选项，以及可增删的列表和嵌套表单。64 位线程亲和掩码使用十进制字符串保存，避免浏览器数值精度损失。十六进制数据每两个字符表示一个字节，例如 `414d57`。

此页面可编辑现有实例的 QoS 和策略分配；实例新增、删除及来源绑定的复杂调整仍使用“编辑完整模型”。App 新建时会建立默认实例。网络域、普通 SHM、网卡地址及发现对端已提供表单。

## 4. 当前开放范围和限制

| 参数组 | 已接入的配置 |
|---|---|
| 标准消息策略 | Reliability、Durability（volatile / transient_local）、History、ResourceLimits、Deadline、Lifespan、Liveliness（automatic）、Ownership、OwnershipStrength、TransportPriority |
| 标准实体附加信息 | UserData、TopicData、GroupData、Partition；EntityFactory 显示固定的自动启用值 |
| DDS 类型扩展 | XCDR1，typed 另支持 XCDR2 和强制类型验证，Reader 类型一致性设置；仍要求本项目契约与版本一致 |
| 发布与数据共享 | 同步/异步发布、具名流量控制器及其调度/容量/周期/线程、typed 的 Data-sharing off/auto/on、目录/域 ID/域数上限 |
| RTPS | Writer/Reader 可靠传输时序、关闭正向 ACK、心跳附带开关、历史内存分配策略、UDPv4 端点地址列表 |
| 资源和线程 | Participant/Writer/Reader 的已建模资源分配、发送缓冲区、发现数据限制、定时/内置发送/类型查找/Data-sharing 监听线程 |
| 发现和传输 | SIMPLE 发现租约与通告周期、默认 UDPv4 地址、套接字缓冲区、现有 Domain/网卡/peers/普通 SHM 设置 |
| 属性 | 可传播的自定义发现元数据；内置功能的保留属性名不能绕过专用配置与校验 |

界面“不支持的策略 / 选项”会列出具体原因：

- Fast DDS 3.6.2 官方文档标注未实现的 DestinationOrder、DurabilityService、LatencyBudget、Presentation、ReaderDataLifecycle、TimeBasedFilter、WriterDataLifecycle 不开放覆盖。
- transient/persistent 持久化服务、手动活性断言、延迟启用实体、内容过滤、安全插件等需要对应的 CM 接口或部署能力，当前尚未接入。
- Discovery Server/STATIC、自定义 GUID、外部地址映射、TCP/TLS/自定义传输、任意内置插件属性不属于已接入的配置。它们明确显示为不可用，不会保存一个看似有效但实际被忽略的值。

配置工具提供标准与扩展的可视化配置框架和上述有效参数，**不声明每一个 Fast DDS API 成员都已接入**。准确范围以参数目录及本表为准。官方依据：[标准 QoS](https://fast-dds.docs.eprosima.com/en/v3.6.2/fastdds/dds_layer/core/policy/standardQosPolicies.html)、[Fast DDS 扩展](https://fast-dds.docs.eprosima.com/en/v3.6.2/fastdds/dds_layer/core/policy/eprosimaExtensions.html)。

## 5. 校验怎样帮助排错

表单“应用”检查部署字段及单个策略一致性；主界面“校验”和生成器还会检查完整工程。CLI 与 GUI 共用后端规则：

- 字段类型、枚举、数值/时间边界、未知字段与不可用选项。
- KEEP_LAST 深度与资源上限、初始分配、资源增长方式、发现和活性通告周期。
- Writer/Reader 的可靠性、持久性、Deadline、活性租约、所有权、数据表示、ACK 模式和分区匹配。
- 流量控制器引用及发布模式、Data-sharing 域数/内存分配条件、同一 Runtime 内相同 Topic 的 QoS 一致性。

错误包含实例、端点或策略字段路径，阻止生成。无限容量、无 key 类型的实例上限、线程平台依赖、Data-sharing 实际使用条件等会给出警告。校验通过不代表硬实时、业务处理确认或实际容量已验证。Deadline 不替业务周期发布；当前 CM 没有暴露 deadline/liveliness 状态回调。

如果应用启动失败，保留 `runtime.start()` 的 `Result.detail`，并核对目标机器的线程权限、内存、地址与共享目录。库会在创建 DDS 实体时做最终检查；失败后回滚。修改 `metadata/` 中的 JSON 不会改变运行行为，也不能绕过重新生成、编译。

## 6. 可直接运行的自定义策略示例

仓库提供完整工程 [examples/qos/project.cm.json](../../examples/qos/project.cm.json)，复用 demo 的业务消息。它配置了 reliable、transient_local、历史深度 3、分区、异步发布和流量控制器，并为一个输出单独选择策略。示例用于验证配置，不是项目容量建议。

```bash
./amw validate --project examples/qos/project.cm.json
./amw build --demo --project examples/qos/project.cm.json \
  --output out/delivery/qos/AmwKit --build-dir out/build/qos
```

预期得到 `out/delivery/qos/AmwKit/` 和 `out/build/qos/amw_producer`、`amw_consumer`。需要 SDK/Gen；失败时先按 [排错指南](TROUBLESHOOTING.md) 检查环境。实际网络验证方法和各平台证据见 [验证记录](../reference/SUPPORT.md)。

只查看生成结果时，首先读 `metadata/qos.effective.json`：它按实例和端点列出最终值、模板名和警告。本节 typed 示例的私有配置在 `generated/qos.hpp`，binary 的私有配置在 `generated/endpoints/*_qos.hpp`。字节接口使用 `apps.hpp`，Binary 结构体接口使用 `objects.hpp`。

## 7. 下一步

校验后按 [交付指南](DELIVERY.md) 保存源工程并交付完整包。应用行为见 [运行手册](../app-guide/RUNTIME.md)；维护参数目录与 schema 的人员阅读 [依赖与参数维护](../development/DEPENDENCIES.md#5-维护-qos-参数目录)。

## Binary 编码

在“载荷模式”选择 AMW Binary V1 或 PCB1 兼容，可同时生成结构体和字节接口。旧工程省略 codec 时沿用 Raw，业务自定义字节布局。修改编码后应同时更新通信双方及[监控程序](MONITOR.md)。
