# 支持与验证范围

本页记录当前能力边界和已有验证覆盖，不是逐次开发日志。测试的执行方式见 [维护验证指南](../development/TESTING.md)。已有环境证据不等于每个后续改动都在所有设备上重新测试。

## 1. 产品支持范围

| 项目 | 当前支持 | 限制 |
|---|---|---|
| 生成环境 | Linux Python 3.10+/jsonschema，GUI 与 CLI 共用逻辑，SDK 通过本地配置提供 | Windows 原生完整生成链尚未验收。 |
| 交付目标 | Linux x64、ARM64 Linux、Windows x64，三平台 SDK 随包 | 工具链/ABI 必须匹配，不支持任意 Linux/编译器。 |
| Fast DDS binary | 默认模式，按 App 生成端点/QoS，无占位入口文件；Bytes、固定 BytesV1、XCDR1、UDP/普通 SHM | AMW1 / PCB1 支持 DTO 与字节，Raw 自行解析。无 TypeObject、XCDR2、Data-sharing。 |
| Fast DDS typed | DTO、Gen/IDL、类型转换、DDS QoS | typed 与 binary 不互通；Data-sharing 配置不等于实际路径已验证。 |
| vSomeIP | 类型化 Event、同步 Method、带通知的 Field、指定输入端口的服务可用性；UDP/TCP、SD、节点与路由配置 | 每个服务仍需事件或 Field 通知。无纯方法端口、动态选源、SOME/IP-TP。外部互通需一致载荷契约。 |
| 类型命名 | 无版本公开别名；一个类型 ID 一个版本 | 别名稳定不保证 ABI 或线上协议兼容。 |
| 配置与交付 | 默认值、覆盖、兼容性检查、完整包清单保护 | 无运行时网络/QoS 热加载；binary 仍需详细类型库。 |
| 日志/时间 | vSomeIP 与独立构建提供终端日志/XML初始化 | Fast DDS 包不提供 AMW 日志/时间。 |
| AUTOSAR | [R25-11 兼容子集](../app-guide/ARA_COM.md)，服务级 Proxy、Skeleton、Com 错误域子集、版本发现组与 JSON 服务模型，vSomeIP 支持 [ARXML 子集](../project-guide/ARXML.md) | 非完整 AP 或 ara::com 符合实现，无符合率或认证结论。 |

## 2. 验证覆盖与证据边界

| 环境或功能 | 已有验证覆盖 | 不能据此推断 |
|---|---|---|
| 模型与生成 | Python 回归覆盖格式、单版本约束、别名冲突、QoS、绑定、SDK、生成保护、手册逐字节复制，以及占位文件清理、手改拒绝与 binary/typed 切换 | 所有任意业务配置均能编译或与外部程序互通。 |
| 外部依赖配置 | 默认 config.local.json、显式覆盖、相对路径与缺失配置回归；外部 SDK 下的三平台生成、Linux 构建及 GUI 生成 | 任意发行版、工具链 ABI 或未配置 SDK 的环境可直接生成。 |
| GUI | Linux Chromium 10 个脚本通过，覆盖数据流与消息导航、工程保存和打开、路径、类型搜索与导入冲突、撤销重做、绑定切换、binary 限制与修正、QoS 筛选、新建工程和实际生成。Windows Chrome 访问 WSL 服务，抽查已有工程的消息与端点、类型库窄屏布局及新工程校验提示 | Windows 原生生成环境、其他浏览器或全部业务工程组合均已验证。 |
| Linux native | 使用外部 SDK 验证七组工程及六套手册示例，详见[本机回归](#当前工程修复的验证边界) | CTest 通过本身证明跨机通信或 SHM 传输。 |
| Fast DDS binary 网络 | Linux 与 Windows 三进程双向多消息、订阅重启；Linux 隔离网络 UDP-only | 新 binary 的 ARM 实机、跨设备长时间运行已验收。 |
| ARM64 binary | Release 交叉编译；相同工具链与 strip 条件的体积对比 | 已上板运行或所有业务都达到相同比例的体积缩减。 |
| 普通 SHM Transport | 类型化集成中有受控阻断 UDP 业务数据、同机仍收新帧的证据；板端持续接收与停止检查 | 当前 binary 或 Data-sharing 的实机路径已经证明。 |
| vSomeIP 实机 | 生成 App 的 ARM64 → Windows TCP/UDP、消费者及完整重启，并有物理网卡抓包 | Windows → ARM 发布、所有拓扑、长期压力或路由宿主故障转移。 |
| 无版本公开类型 | typed/vSomeIP 示例构建，嵌套枚举/数组/序列、版本更新后公开接口、固定编码回归 | 本命名改动已经在 Windows、ARM 和实际板端重新编译验收。 |

## 3. 已知限制与排查入口

- 某 WSL 宿主纯 UDP 回环的大消息未达；同一二进制在全新网络命名空间通过。宿主网络差异尚未定位，不能把隔离环境成功推广到任意宿主。
- `matches()` 表示绑定的匹配状态，不是远端业务就绪、健康或实际传输路径证据。`/dev/shm` 文件存在只能说明共享内存资源被创建。
- 发送成功只表示本地队列接纳；DDS Reliable/TCP 不保证业务执行、恰好一次、持久恢复或跨端点全序。
- 每端点队列与线程有成本；无全项目规模性能上限、零拷贝、零分配或硬实时保证。
- vSomeIP UDP 最大业务载荷 1392 字节，大载荷应选 TCP；同机 SDK IPC 收发不等于跨机 UDP/TCP 证据。
- 原始日志、抓包和业务工程只保存在本地验证目录或业务仓库，不随中间件提交。需要新的设备结论时按验证指南重新执行并保存提交号和包摘要。

构建或应用运行问题见 [应用排错](../app-guide/TROUBLESHOOTING.md)；模型和生成问题见 [配置排错](../project-guide/TROUBLESHOOTING.md)。

## 当前工程修复的验证边界

本机维护门禁已覆盖 96 项 Python 测试（含真实 HTTP 草稿保存、并发快照读取、失败注入和 Node QoS 预览对比），七示例校验与生成、binary/typed/vSomeIP Event/vSomeIP RPC/ara_demo/ara_dds_demo/QoS 构建及 CTest（7/7、7/7、8/8、8/8、10/10、8/8、1/1），前六套随包手册固定示例编译。三组 vSomeIP 构建均检测到 Python 解释器并运行了日志背压测试。Fast DDS 的实际绑定测试覆盖接收转换异常后继续处理、转换在途停止、流量下销毁重建及匹配查询；SOME/IP 覆盖超时回滚、重复实例和启停。

公开版的外部 SDK 回归在 Linux x64 运行。本页的压力数据和 ASan/UBSan 结果来自共用源码的专项测试。公开工作树未重复插桩或重新验证 Windows、ARM 和物理跨机通信。浏览器脚本在独立副本中用 Playwright 串行运行，单独验证 GUI 操作。自动回归命令见 [验证方法](../development/TESTING.md#自动回归入口)，已修复项及未决边界见 [评审](../development/REVIEW.md)。

## 编解码和通信监控

Linux x64 已验证 AMW1、PCB1 字节样本及非法数据拒绝。独立监控在隔离回环环境实测 Raw、AMW1、PCB1、Typed 和同机 SOME/IP。浏览器实测 AMW1、PCB1 选路、字段、趋势与停止。Windows x64 已编译独立监控并验证 PCB1 同机回环。上述检查未覆盖跨机或板端监控。

## CM 压力与 SOME/IP 服务

复现见 [通信压力与服务恢复](../development/TESTING.md#通信压力与服务恢复)。以下结果限 Linux x64，网络节点为隔离命名空间内的虚拟节点。

- 四线程进程内回送、队列预算各 256 字节。10 分钟故障注入压力测试完成 2398 次重启，排队字节峰值均为 256，停止后的队列与计数断言全部通过。另一次带延迟统计的 300 秒运行完成 1199 次重启，成功回调约 34.5 万次/秒，提交前到回调入口的 P50 为 22 微秒、P99 为 115 微秒。两次均包含主动注入的失败和过载丢弃。结果仅反映本机进程内回送，不覆盖 SDK 网络传输、整车负载或长周期耐久性。
- CM、匹配查询、压力和 vSomeIP RPC 的 ASan/UBSan 测试 5/5 通过，通信 SDK 使用预编译库。RPC 覆盖缺少注册、异常、迟到回复、并发关联、64 个在途调用与超限拒绝、停止取消和重启。固定手册示例同机运行通过；Chromium 验证新增方法、结构体选择、可写 Field、保存到当前模型及撤销。
- 两个隔离的 Linux 虚拟节点间，生成应用互通、手写 vSomeIP 对端分别作为客户端和服务端、提供者单独重启均通过。观察到 SD Offer、StopOffer、订阅及应答、TCP 方法请求与响应、UDP Getter/Setter 请求与响应、非法 Setter 的错误响应及 Field 通知。原 Event 用例的三个组合也通过。这组虚拟节点使用同一 vSomeIP SDK。

## 服务级兼容接口

Linux x64 隔离回环中，Fast DDS PCB1 和 vSomeIP 的 `ara_callbacks` 通过跨订阅取样、异常后配额归还、退订重订、服务下线时并发更换处理器、查找互停与清理时重复停止测试。另在接收线程持有订阅队列时从控制线程退订并释放最后一个 Proxy 和服务句柄，两种绑定均正常退出。上述并发场景未在 Windows 或板端复验。

Linux x64 隔离回环中，两种绑定的服务测试各连续通过 3 轮。单帧首次接收通知抛异常后，无需第二帧即可再次通知并取出原样本。回调测试还覆盖五种取样状态、状态与接收通知异常隔离、退避上限、替换处理器和退订重订。独立测试确认同一 Proxy 的通知串行，业务取样可与其他订阅的通知并发。两种绑定的回调测试各通过 5 轮 ASan/UBSan。此项仅验证 Linux x64。

[条款追溯](../development/CM_TRACEABILITY.json)记录 R25-11 中选定的 CM、Core、SOME/IP 和 Manifest 条款、适用范围、实现、测试和已知差异。下表仅说明公开版 Linux x64 的验证范围。

| 范围 | 验证内容 |
|---|---|
| 服务与发现 | PCB1 和 vSomeIP 覆盖多实例查找、版本筛选、状态变化、重复提供、发送间隔和样本归还。vSomeIP 另测并发、顺序与轮询分发、Field 处理器、Future 续接、取消和停止期间的在途调用。 |
| SOME/IP 编码 | 默认及配置型 C++ 字节向量覆盖嵌套结构、数组、枚举、UTF-8、截断和长度错误。检查同组通知的合并与不同传输混组的拒绝。 |
| 虚拟网络 | 两个隔离 Linux 节点验证小端数值与大端结构体长度，覆盖生成端互通、独立编解码对端的两个方向及提供端重启。捕获 SD、TCP 方法、UDP Field 访问和通知。双方使用 vSomeIP。 |
| 服务交换 | CLI 与 Chromium 完成 AMW-1 ARXML 导出和重载。工作台拒绝错误引用并保留已编辑模型。往返前后生成源码和运行配置逐文件一致。autosar-data 0.18.1 严格读取示例、检查引用并重写，重写后的文件经 CLI 导入得到相同工程。此项未覆盖任意供应商工程或完整 Manifest 语义。 |

复现步骤见[服务交换与序列化](../development/TESTING.md#服务交换与序列化)。

[示例与复现](../project-guide/ARA_COM.md) 适用于 Linux x64。下列专项记录覆盖共用源码，公开版回归另行验证 vSomeIP 服务和工作台的服务模型编辑。

- Chromium 验证开启、关闭、改为只读 Field 和撤销。临时工程验证草稿保存、重新载入、导出、生成和 CLI 复验。模型测试覆盖非法引用、部署冲突、外部提供端过滤及源快照往返。
- 隔离回环环境中，Fast DDS typed、AMW1、PCB1 和 vSomeIP 均跑通服务发现、重复提供排重、分配发送、样本配额与归还、回调内退订、查找取消和重新提供。三种 DDS 路径另验证客户端保持运行时提供端撤销与重现。
- vSomeIP 验证 Field 初始化、Get、Set、通知和方法异常后的再次调用。兼容接口测试在 ASan/UBSan 下重复 10 次通过，预编译 SDK 未插桩。随包 App 发布端和 Proxy 客户端分进程运行，得到 check 42 和帧号，发布端两路各发送 500 条，发送失败数为零。隔离网络中出现 SDK 组播等待和退出取消日志，结果仅证明本机进程间收发。
- 公开版未验证独立 AP 对端、跨机 DDS 首帧交付或完整 AP 符合性。未实现标准 DDS 发现及封装，详见 [CM 差距评估](../development/CM_GAP_ASSESSMENT.md)。
