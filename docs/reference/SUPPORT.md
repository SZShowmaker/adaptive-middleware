# 支持与验证范围

本页记录当前能力边界和已有验证覆盖，不是逐次开发日志。测试的执行方式见 [维护验证指南](../development/TESTING.md)。已有环境证据不等于每个后续改动都在所有设备上重新测试。

## 1. 产品支持范围

| 项目 | 当前支持 | 限制 |
|---|---|---|
| 生成环境 | Linux Python 3.10+/jsonschema，GUI 与 CLI 共用逻辑，SDK 通过本地配置提供 | Windows 原生完整生成链尚未验收。 |
| 交付目标 | Linux x64、ARM64 Linux、Windows x64，三平台 SDK 随包 | 工具链/ABI 必须匹配，不支持任意 Linux/编译器。 |
| Fast DDS binary | 默认模式，按 App 生成端点/QoS，无占位入口文件；Bytes、固定 BytesV1、XCDR1、UDP/普通 SHM | AMW1 / PCB1 支持 DTO 与字节，Raw 自行解析。无 TypeObject、XCDR2、Data-sharing。 |
| Fast DDS typed | DTO、Gen/IDL、类型转换、DDS QoS | typed 与 binary 不互通；Data-sharing 配置不等于实际路径已验证。 |
| vSomeIP | 类型化 Event；输出可选 UDP/TCP；SD、节点与路由宿主配置 | 无 Method/Field、SOME/IP-TP；外部互通需一致载荷契约。 |
| 类型命名 | 无版本公开别名；一个类型 ID 一个版本 | 别名稳定不保证 ABI 或线上协议兼容。 |
| 配置与交付 | 默认值、覆盖、兼容性检查、完整包清单保护 | 无运行时网络/QoS 热加载；binary 仍需详细类型库。 |
| 日志/时间 | vSomeIP 与独立构建提供终端日志/XML初始化 | Fast DDS 包不提供 AMW 日志/时间。 |
| AUTOSAR | CM 职责参考，已有核心差距评估 | 非完整 AP 或 ara::com 符合实现，无符合率或认证结论。 |

## 2. 验证覆盖与证据边界

| 环境或功能 | 已有验证覆盖 | 不能据此推断 |
|---|---|---|
| 模型与生成 | Python 回归覆盖格式、单版本约束、别名冲突、QoS、绑定、SDK、生成保护、手册逐字节复制，以及占位文件清理、手改拒绝与 binary/typed 切换 | 所有任意业务配置均能编译或与外部程序互通。 |
| 外部依赖配置 | 默认 config.local.json、显式覆盖、相对路径与缺失配置回归；外部 SDK 下的三平台生成、Linux 构建及 GUI 生成 | 任意发行版、工具链 ABI 或未配置 SDK 的环境可直接生成。 |
| GUI | Linux Chromium 10 个脚本通过，覆盖数据流与消息导航、工程保存和打开、路径、类型搜索与导入冲突、撤销重做、绑定切换、binary 限制与修正、QoS 筛选、新建工程和实际生成。Windows Chrome 访问 WSL 服务，抽查已有工程的消息与端点、类型库窄屏布局及新工程校验提示 | Windows 原生生成环境、其他浏览器或全部业务工程组合均已验证。 |
| Linux native | 外部 SDK 配置下 binary/typed/vSomeIP/QoS 分别通过 6/6、6/6、7/7、1/1 项 CTest；三模式手册示例编译 | CTest 通过本身证明跨机通信或 SHM 传输。 |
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

本机维护门禁已覆盖 72 项 Python 测试（含真实 HTTP 草稿保存、并发快照读取、失败注入和 Node QoS 预览对比），四示例校验与生成、binary/typed/vSomeIP/QoS 构建及 CTest（6/6、6/6、7/7、1/1），三模式随包手册固定示例编译。Fast DDS 的实际绑定测试覆盖接收转换异常后继续处理、转换在途停止、流量下销毁重建及匹配查询；SOME/IP 覆盖超时回滚、重复实例和启停。

当前公开工作树未重新执行 ASan/UBSan；本机测试不能保证所有并发时序或平台无缺陷。运行库修改尚未做 Windows、ARM/板端或跨机重验。浏览器脚本在独立副本中用 Playwright 串行运行，单独验证 GUI 操作。自动回归命令见 [验证方法](../development/TESTING.md#自动回归入口)，已修复项及未决边界见 [评审](../development/REVIEW.md)。

## 编解码和通信监控

Linux x64 已验证 AMW1、PCB1 字节样本及非法数据拒绝。独立监控在隔离回环环境实测 Raw、AMW1、PCB1、Typed 和同机 SOME/IP。浏览器实测 AMW1、PCB1 选路、字段、趋势与停止。Windows x64 已编译独立监控并验证 PCB1 同机回环。上述检查未覆盖跨机或板端监控。
