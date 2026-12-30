# CM 规范差距评估：AUTOSAR R25-11

当前 AMW 提供自定义 App 接口及可选的 [ara::com 源码接口子集](../app-guide/ARA_COM.md)，**不能声明完整 AUTOSAR AP 或 ara::com 符合性**。本页保留规范定位、源码入口与待补齐的语义，按当前 binary/typed/vSomeIP 能力说明边界；不以测试数量计算符合率。

## 1. 三个目标要分别判断

| 目标 | 当前状态 |
|---|---|
| 满足本项目的通信需求 | 有生成、发布订阅、队列、生命周期和多平台验证，具体见 [支持范围](../reference/SUPPORT.md)。 |
| 标准应用接口与服务语义 | 可选生成服务级 Proxy/Skeleton，覆盖静态映射、可用性、逻辑订阅和样本配额。类型、错误、执行和发现语义仍有差距。 |
| AUTOSAR DDS 线上互通 | 自定义 Topic 和 wire 契约，未实现标准服务发现公告与事件封装，也无独立 AP 对端验收。 |

使用 DDS 或 vSomeIP 只是通信实现选择，不自动满足上面后两项目标。若选择标准应用接口加自定义绑定，仍需明确适用条款，不能因此免除公共服务语义。

## 2. 规范范围与源码

参考固定为 R25-11，以下链接用于定位所评估的正文，并不表示它是后续实施时自动采用的最新版本。

| 规范 | 定位 |
|---|---|
| [Communication Management](https://www.autosar.org/fileadmin/standards/R25-11/AP/AUTOSAR_AP_SWS_CommunicationManagement.pdf) | Document 717，重点为服务模型、DDS 绑定、公共 API、平台依赖。 |
| [DDS Service Communication Protocol](https://www.autosar.org/fileadmin/standards/R25-11/FO/AUTOSAR_FO_PRS_DDSCommunicationProtocol.pdf) | Document 1110，Topic、实例与事件封装。 |
| [DDS Service Discovery Protocol](https://www.autosar.org/fileadmin/standards/R25-11/FO/AUTOSAR_FO_PRS_DDSServiceDiscoveryProtocol.pdf) | Document 1111，发现、撤销与公告。 |

相关 DDS 协议条款含 DRAFT 状态；正式验收须固定目标版本、勘误、适用条件和对端约定。Core、Manifest、语言绑定、E2E、安全与 SOME/IP 的完整条款尚未审计。下列 26 个条款组不是全部要求的分母，验收列是建议补充的证据，不是已通过测试。

### 2.2 源码和测试入口

下表的证据编号用于后续矩阵。不存在某功能的判断来自模型、生成器、公开接口和绑定实现的联合检查，不只依靠关键词搜索。

| 证据 | 位置与检查点 |
|---|---|
| E1 | [cm.hpp](../../include/amw/cm/cm.hpp)：`Result`、`SampleInfo`、`Publisher<T>`、`Runtime`、`NetworkBinding` 的完整接口。 |
| E2 | [cm.cpp](../../src/cm.cpp)：`Endpoint::enqueue/work/request_stop`、`Runtime::add_subscription/start/stop`；按端点线程、配置冻结和停止语义。 |
| E3 | [generate.py](../../tools/amw_tool/generate.py)：`emit`、`conversion`、`registry` 生成内容；App 成员、binary 端点、typed 的 DTO/wire 转换与 IDL、静态装配。 |
| E4 | [model.py](../../tools/amw_tool/model.py)：`validate_types`、`validate`、`routes`；[bundle.schema.json](../../schemas/bundle.schema.json)：服务模型、版本、实例和配置可表达范围。 |
| E5 | [fastdds_binding.cpp](../../src/fastdds_binding.cpp)：`Binding`、`NativeWriter::write`、`NativeReader::on_data_available`；[绑定头文件](../../include/amw/cm/fastdds_binding.hpp)：类型注册和私有 QoS。 |
| E6 | [qos.py](../../tools/amw_tool/qos.py)、[QoS 指南](../project-guide/FAST_DDS.md)：默认值、覆盖、兼容检查、明确未接入能力。 |
| E7 | [runtime_test.cpp](../../tests/runtime_test.cpp)：当前自定义 API 的溢出、错误、重启、启动回滚、回调停止和启动时历史样本竞态用例。 |
| E8 | [test_model.py](../../tests/test_model.py)、[test_qos.py](../../tests/test_qos.py)：实例隔离、非法引用、覆盖、资源及 requested/offered 检查；[qos_delivery_test.cpp](../../tests/qos_delivery_test.cpp)：有效 QoS、晚加入历史样本和失败清理。 |
| E9 | [test_delivery.py](../../tests/test_delivery.py)、[test_guide.py](../../tests/test_guide.py)、[integration.py](../../tests/integration.py)、[验证记录](../reference/SUPPORT.md)：交付、自有栈收发和平台验证范围。 |
| E10 | [服务模型](../../tools/amw_tool/service_model.py)、[生成器](../../tools/amw_tool/ara_generate.py)、[运行模板](../../tools/amw_tool/templates/ara_runtime.h)、[模型测试](../../tests/test_service_model.py)、[服务测试](../../tests/ara_service_test.cpp) 与 [固定客户端](../app-guide/examples/ara.cpp)。 |

### 条款追溯

[P4 至 P7 追溯表](CM_TRACEABILITY.json)依据上面的 CM 版本及 [Adaptive Platform Core R25-11](https://www.autosar.org/fileadmin/standards/R25-11/AP/AUTOSAR_AP_SWS_Core.pdf)、[SOME/IP 协议](https://www.autosar.org/fileadmin/standards/R25-11/FO/AUTOSAR_FO_PRS_SOMEIPProtocol.pdf)和 [Manifest](https://www.autosar.org/fileadmin/standards/R25-11/AP/AUTOSAR_AP_TPS_ManifestSpecification.pdf)。每项关联规范编号、阶段、适用绑定、实现文件、测试文件内的定位文本与偏差。subset 表示指定应用子集通过了对应行为测试，partial 表示实现与条款仍有已知差异，deferred 表示留待后续工作。状态仅适用于表内范围。下方 G 表的优先级为差距分级，与交付阶段分别记录。

更改语义时同步更新对应 clauses、implementation、tests 和 limitation。按[自动回归](TESTING.md#自动回归入口)运行网络门禁，检查对应配置的 CTest 与 Python 日志。更新[平台证据](../reference/SUPPORT.md#服务级兼容接口)后再调整状态。引用检查只验证记录完整性。

Linux/Windows 的本机收发、ARM64 交叉编译、浏览器配置成功分别证明各自范围；它们不等于 AP 互通、板端验证或规范认证。条款映射是核心差距评估，不是全条款认证报告。

## 3. 差距矩阵

状态含义：**不同**＝已有实现与目标接口/行为不同；**缺失**＝现有模型和实现没有该能力；**局部基础**＝有可复用部分但不能判符合；**待验证**＝现有证据不足；**条件项**＝由绑定、配置或集成范围决定适用性。各行是条款组，不是完整逐条追溯矩阵。

优先级是改造顺序建议：**P0** 先确定会影响公开契约的设计；**P1** 补选定范围的行为、绑定与证据；**P2** 按集成目标扩展。若项目安全要求使某条件项必需，它直接成为交付门槛，不能因写成 P2 就延期。

### 3.1 应用接口与服务语义

| 编号 / 规范定位 | 当前证据及状态 | 影响与建议验收条件 | 优先级 |
|---|---|---|---|
| G01 · 服务 Proxy/Skeleton；CM §7.1.2、§8.3/§8.4，p.65–66、320 起、379 起 | **局部基础**，E10。生成每个服务的 Proxy/Skeleton 及部分 ara/com、ara/core 头文件。保留 AMW DTO，未逐条核对语言绑定及全部重载。 | 扩充独立标准应用的接口契约测试，检查头文件、类型、签名、构造/析构及服务边界；不只测试同名函数存在。 | P0 |
| G02 · 实例解析；CM `SWS_CM_10452`、`SWS_CM_00118`，p.303、418 | **局部基础**，E10。支持端口与发现组的零、一、多标识解析。歧义标识需改用端口路径。 | 补 Manifest、多绑定解析和供应商标识验证。 | P0 |
| G03 · 服务发现/重连；CM `SWS_CM_00124`、`SWS_CM_10491`，p.289；`SWS_CM_00123/00125`，p.372–373 | **局部基础**，E10。发现组按部署版本筛选并比较在线集合，支持 Proxy 状态查询及变化通知。持续查找轮询 SD 可用性或 DDS Reader 匹配，可能遗漏瞬时变化。 | 验收先客户端后服务端、多个实例、离线/重启、查找取消和通知竞态；DDS 自动重匹配不单独算服务发现通过。 | P0 |
| G04 · 提供/撤销与唯一性；CM `SWS_CM_00102`、`SWS_CM_00811/00814/00815`，p.279–280 | **局部基础**，E10。OfferService 与 StopOfferService 按提供端口启停，Linux 同网络命名空间跨进程排重，重复请求成功但不启动。尚无远端排重，vSomeIP 同一应用名限制多端口并行。 | 单服务 offer/stop 不影响同 App 其他服务；验收重复调用、撤销后回调边界和两个进程提供相同实例。现有 stop 等待机制可复用但需改变粒度。 | P0 |
| G05 · 订阅状态机；CM `SWS_CM_00141/00151`、`SWS_CM_00313/00314/00315`，p.290–292、330–331 | **局部基础**，E10。提供 Subscribe、Unsubscribe、三态和变更通知。底层 Reader 随端口会话建立，逻辑退订保留底层订阅。 | 验收 Pending/Subscribed/NotSubscribed 的转换、重复订阅、重订阅参数和服务恢复；取消后不再交付回调。 | P0 |
| G06 · 通知与取样分离；CM `SWS_CM_00701`、`SWS_CM_00710`、`SWS_CM_00181`，p.294、327–328、332 | **局部基础**，E10。支持合并到达通知及按限额调用 GetNewSamples。前置 AMW 队列与各 Proxy 缓存独立，执行时序与标准仍待比对。 | 验收无 handler 时轮询、无数据、限量取样、通知期间新样本到达。 | P0 |
| G07 · 样本所有权与配额；CM `SWS_CM_00700/00703/00707`、`SWS_CM_00085/00087`，p.290–293 | **局部基础**，E10。每个订阅用只可移动 SamplePtr 跟踪持有配额，归还后恢复。满额暂取零个，支持置空归还，缺少预分配和完整违约处理。 | 验收持有 N 个后不能继续借出、释放后恢复、取消和析构的前提。不能把队列容量冒充 maxSampleCount。 | P0 |
| G08 · 发送与 Allocate；CM `SWS_CM_99031/99032/99033`、`SWS_CM_90438/00162/90437`，p.283、382–384 | **局部基础**，E10。可调用 Allocate 和两种 Send。分配使用堆，提交成功表示本地入队。编码和传输允许复制。 | 补充所有权迁移和失败语义测试。`try_publish` 成功仅为入队，不应直接映射成已证明符合标准 Send 的成功语义；标准 Send 也不应被解释为远端业务确认。 | P0 |
| G09 · 错误和违约处理；CM §7.5.22.6、`SWS_CM_11265`、`SWS_CM_10417`，p.285、307 | **局部基础**，E10。已映射 ComErrc、ComErrorDomain、ComException。缺少应用错误建模与 Core violation 集成。 | 对每个 API 区分返回错误、违约和异常；验证错误域/数值、失败状态保持、noexcept 等签名要求。不是所有 API 都一律不能抛异常，须按所选版本逐项核对。 | P0 |
| G10 · 回调执行语义；CM `SWS_CM_00182`、`SWS_CM_12007`、`SWS_CM_11356`，p.294–295、332 | **局部基础**，E10。每个 Proxy 自有通知线程，支持注销及回调内退订。缺少 executor 重载，轮询合并变化。 | 保留串行处理基础；补重入、替换/注销 handler、析构竞态、executor 和回调执行上下文测试。不以线程数多少直接判断符合性。 | P1 |
| G11 · Method/RPC；CM §7.5.6、§7.5.19、`SWS_CM_10411`，p.284–285、297–302；CM DDS 绑定 §7.2.3.5 | **局部基础**，E10。vSomeIP 方法使用部分 Future/Promise 和生成的 Skeleton 虚函数。支持三种调度模式、续接与本地取消。仅单请求、单响应结构体，缺少应用错误。DDS 未提供方法。 | 覆盖请求关联、并发/顺序/轮询处理、超时/取消、迟到应答、服务退出与资源释放。 | P1 |
| G12 · 服务 Field 与 Trigger；CM §7.5.8/9/16–20，p.286–288、295–303；CM DDS 绑定 §7.2.3.4/6 | **局部基础**，E10。服务模型显式区分 Event 和 Field。vSomeIP 支持 Update、Get、可选 Set 及通知。可注册 Get/Set 处理器，缺少其他组合与 Trigger。 | Field 验收初值、Getter/Setter/Notifier 和组合合法性；Trigger 验收无业务载荷通知。模型/生成器须显式区分三者。 | P1 |
| G13 · R25-11 最小发送间隔；CM `SWS_CM_00138/00139`，p.284 | **局部基础**，E10。事件和属性更新以 CM 入队为界，方法和访问器以 SDK send 返回为界。拒绝返回错误 23。 | 配置默认 0；验收首次发送、间隔边界、超频拒绝、失败后计时基准。不能只给 DDS 设置发送速率就认定满足。 | P1 |

### 3.2 模型、部署与 DDS 绑定

| 编号 / 规范定位 | 当前证据及状态 | 影响与建议验收条件 | 优先级 |
|---|---|---|---|
| G14 · 服务版本；CM §7.1.4、`SWS_CM_99003`，p.68–70；DDS 发现筛选 §7.2.3 | **局部基础**，E10。提供端部署版本与契约分离，支持发现组兼容筛选与排除版本。仍以已知部署为准。 | 建立契约/部署版本映射，验证兼容 minor、不兼容 major、拒绝版本和同机多版本。精确隔离是已有能力，不等于标准版本协商。 | P0 |
| G15 · 类型与建模交换；CM §7.5.23.1/2，p.309，引用 Language Binding；§7.2.3 引用 Manifest 配置 | **局部基础**，E10。以 JSON 表达 ServiceInterface、Event、Method、Field、提供与需求端口及实例映射。业务类型为 AMW DTO，Raw 不能启用。vSomeIP 服务模型支持 [R25-11 ARXML 子集](../project-guide/ARXML.md)。依赖 AMW-1 补充信息，未完成标准语言绑定校验。 | GUI/JSON 可以保留。需评估所选数据类型子集、命名/编码/值域和配置对象对应关系，再验证与外部建模工具交换。不能只因用 JSON 就判所有运行语义不符合，也不能因生成 IDL 就判建模兼容。 | P0 设计，P1/P2 实施 |
| G16 · 部署变更不重编应用；CM `SWS_CM_10384/10385`，p.70–71 | **待验证**，E3。路由和 QoS 编入生成实现，现有操作要求重新生成并构建；尚无保持业务目标文件不变、只重建绑定/部署并重链接的证明。 | 增加应用源码/目标文件保持不变的构建验收。标准允许重链接，编译生成的部署代码不必然违规；热加载 JSON 也不是该条款的必然要求。 | P0 边界，P1 验收 |
| G17 · AUTOSAR DDS 服务发现；CM `SWS_CM_90500`、§7.2.3.1/2，p.177–192；DDS-SD §6.7/6.8（DRAFT） | **缺失**，E4/E5/E6。没有公告编码/解析、发现方式字段、发现 Topic、服务版本筛选或独立撤销。UserData 可填写任意字节不等于实现服务发现。 | 为选定发现方式建立公告、晚加入、撤销、掉线和重现用例；与独立对端互通。不能用 AMW 两端匹配替代。 | P0 方案，P1 实现 |
| G18 · Event 的 Topic 与 wire 封装；CM `SWS_CM_11015/11016/11017`，p.192–193；DDS-C `FO_PRS_DDS_00100/00101/00102`，p.15–16（DRAFT） | **不同**，E3/E4。当前 Topic 为 `amw/v1/...`；typed wire 是业务结构，binary 是固定 BytesV1 字节序列；均没有标准事件包装中的 keyed 实例标识。 | 这是明确的线上不兼容点。比较生成类型/Topic、服务实例隔离、已知样本和对端读写；更换前必须有协议版本与迁移方案。仅改 Topic 前缀不够。 | P0 |
| G19 · DDS 实体生命周期与资源映射；CM `SWS_CM_11002`，p.178；DDS-SD `FO_PRS_DDSSD_00101/00201`，p.14、20（DRAFT） | **不同**，E2/E5。每 Runtime 新建 Participant，一个 Publisher/Subscriber 服务整个 Runtime；没有进程内按 domain/QoS 查找复用或按服务管理分区/撤销。 | 重设服务到实体的资源关系，验证同配置复用、不同配置隔离、最后引用释放、单服务退出不影响其他服务。具体策略依选定发现/实例标识方式确定。 | P1 |
| G20 · QoS 与标准配置的关系；CM `SWS_CM_11019`，p.193；DDS-C `FO_PRS_DDS_00104`，p.17；DDS-SD `FO_PRS_DDSSD_00202`，p.21–22（后两项 DRAFT） | **局部基础**，E6/E8。有默认、覆盖和收发兼容检查，但没有协议用途约束、订阅缓存参数映射或发现专用 QoS。 | 将用户业务 QoS 与协议保留配置分开；验收默认值、允许覆盖、协议固定值和非法组合。Event 默认 best_effort 本身不能据此判不符合，发现通道也不能直接套业务默认。 | P1 |
| G21 · DDS 底层与序列化；CM `SWS_CM_11000`、§7.2.3.7，p.177、205–207 | **局部基础/待验证**，E3/E5/E9。Fast DDS、typed 的 Gen 及 binary 固定字节类型支持提供基本收发；尚无目标 DDS profile 与本项目所有支持类型的逐项证据。 | 固定标准/SDK/生成器版本，核对供应方能力，增加独立实现的字节与类型互通向量、值域/边界测试。不能把“官方 Gen”当作整个 AP 绑定通过。 | P1 |

### 3.3 安全、平台依赖与评审证据

| 编号 / 规范定位 | 当前证据及状态 | 影响与建议验收条件 | 优先级 |
|---|---|---|---|
| G22 · DDS 保护状态与故障通知；CM §7.4.2、`SWS_CM_00210/00211`，p.274–275（两条为 DRAFT） | **条件项/缺失**，E1/E5/E6。SampleInfo 只有时间，绑定没有向应用转发 deadline/liveliness/sample-lost 等状态。 | 先确认所选保护与可选通知接口范围，再做状态映射和故障注入。DDS 路径应按 §7.4.2 评估，不把 SOME/IP 的 E2E 包头照搬；reliable 和业务 CRC 字段也不自动构成符合性证据。 | P1 或集成门槛 |
| G23 · 权限与安全通信；CM `SWS_CM_10493/10494`、`SWS_CM_90218`，p.209、219 | **条件项/缺失**，E4/E5/E6。没有 ComGrant、身份映射、安全配置与凭证部署，界面明确禁用安全插件配置。 | 对照目标部署确认权限开关、默认行为与安全策略；验证允许/拒绝、凭证错误和启动失败。没有配置模型不能自动算作“按规范禁用”；仅链接 OpenSSL 不算安全集成。 | 适用时为交付门槛 |
| G24 · Core 与平台生命周期/报告；CM §3.2、§7.6/7.7，p.29、309–314 | **条件项/待展开**，E1/E2/E9。由应用拥有 Runtime；Fast DDS 只交付通信，vSomeIP 另有独立 amw::log/time；无 AP Core 通用能力验证和 EM/SM 集成证据。 | 明确 CM 自身职责与平台提供的依赖，补启动/停止顺序、异常退出及报告策略验证。不能要求为一次 CM 评估实现整个 AP，也不能在声明完整 CM 时遗漏适用 Core 要求。 | P0 定义责任，P2 集成 |
| G25 · 其他绑定；CM §7.2.1/7.2.2 | **局部基础**，E4。vSomeIP 支持 Event、Method、Field、同传输事件组、可配置数值字节序和长度。已核对部分序列化与部署条款，未完成整个绑定逐条审计。 | 在产品声明中写明绑定范围。SOME/IP 实际收发与外部字节契约不替代 AUTOSAR 接口和绑定评估。 | P2 |
| G26 · 符合性证据管理；本评估的工程建议，非某条 SWS 原文要求 | **局部基础**，E10。P4 至 P7 已记录条款、偏差、测试和平台。其他范围尚未逐项覆盖。 | 为选定范围建立逐条矩阵；每项标必需/条件/不适用及依据，附实现、测试、版本、结果和未决问题；不得以测试数量换算符合率。 | P0 |

## 4. 确定下一阶段目标的方法

以现有兼容子集为起点，按目标平台、绑定和应用实际使用的接口形成逐条验收表。独立记录源码兼容性、运行语义和线上协议证据。

服务级状态机应分别覆盖 offer/withdraw、find/stop-find、subscribe/unsubscribe、通知与取样、样本持有配额和归还。现有 App 生命周期不能直接代替这些状态；配置 GUI、默认值、NetworkBinding 和单目录交付仍可复用。

标准 DDS 互通需要独立审视发现通道、服务实例标识、事件包装、实体生命周期及协议专用 QoS。AMW 自有两端能通信不证明标准互通，必须固定独立对端和字节/发现测试向量。

R25-11 的 partition 文本仍有待澄清差异：DDS-C `FO_PRS_DDS_00100` 使用服务/实例间 `/`，CM `SWS_CM_11002` 与 DDS-SD `FO_PRS_DDSSD_00101` 使用 `_`。实施前应核对勘误及对端约定，不能自行宣称某种规则已经获标准确认。

不因使用 JSON、线程、复制传输或有限队列直接判断符合与否。应按具体接口、状态转换、错误、协议和平台要求建立源码与测试追溯链；零拷贝优化与标准样本所有权接口分别评估。
