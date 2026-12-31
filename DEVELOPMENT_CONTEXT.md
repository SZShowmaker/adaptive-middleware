# 当前开发基线

本文件供维护者接手时快速定位当前实现，不记录讨论过程。先阅读 [AGENTS.md](AGENTS.md)，检查 `git status --short --branch` 和本次任务；候选优化方向不是自动执行授权。

## 分支与交付

当前为公开 `main`，源码仓库不携带企业离线依赖与工具链。CLI 默认读取忽略的 `config.local.json`，通过外部 build-kit 产物提供三平台 SDK；typed 另配置 Java/Gen。`--config` 可显式选择其他配置。使用入口见 [环境指南](docs/project-guide/START.md)。

版本为 0.2.0，默认生成 `out/delivery/<工程ID>/AmwKit/`，包含生成接口、运行库源码、三平台 SDK、清单、完整 `.amw.json` 快照和通用 `guide/`。显式 `--output` 指定目录本身。源工程、业务代码与构建目录放在包外，生成器拒绝覆盖未知或手改文件。

## 通信能力

工程统一选择 Fast DDS 或 vSomeIP。公共 CM 的队列、线程、启停、Result 和指标与绑定分离；工程静态指定服务来源。vSomeIP 另支持同步 Method、Field 和已配置端口的可用性查询。无动态服务选择或完整 ara::com 接口。

- **Fast DDS 默认 binary**。CM 使用固定 BytesV1，每个 App 独立编译。缺省 codec 兼容 Raw。GUI 新建工程明确选择 amw1，另可选择 pcb1。两种编码均生成 apps.hpp 字节接口及 objects.hpp 结构体接口。
- binary 默认载荷上限 1MiB，允许 1 字节至 16 MiB；队列按容器及 capacity 计费。仅 XCDR1，支持 UDP/普通 SHM，不支持 Data-sharing 或强制类型验证；Reliable 端点要求 `overflow=reject`。
- **Fast DDS typed 显式选择**：生成 DTO、IDL 和转换，调用 Gen。仓库默认 CLI demo 明确为 typed，不代表新工程默认也是 typed。
- **vSomeIP 使用类型化接口**：输出独立选择 UDP/TCP；节点、SD、数字标识和载荷契约独立于 DDS QoS。外部互通需遵守明确的编码约定；同机 IPC 不证明跨机网络协议。
- typed/vSomeIP 的 `types.hpp` 集中生成无版本公开别名，嵌套字段和 App 签名使用别名；一个类型 ID 在工程中只允许一个版本。配置、内部定义和线上身份保留版本，别名不是兼容性保证。
- Fast DDS 两种模式都不交付 AMW log/time/XML/TinyXML-2。vSomeIP 和独立基础模块构建仍保留这些功能。

`start()` 首次尝试冻结端点配置，必须预先注册所有输入回调。注册操作完整加锁；setup 期间的软停会取消启动；request_stop 后必须完成 stop 才能重新启动。配置参数错误返回 invalid_configuration，接收失败通过 receive_failed/last_error 诊断，不引入 Fast DDS 日志依赖。每个通信端点有自己的有界队列与工作线程；`stop()` 丢弃排队消息并等待在途任务，回调内只能请求停止。发送成功不是业务 ACK；ACK、重试、去重、会话、配置重放与租约由应用实现。端点线程由生命周期控制线程回收。旧 Reader 的回调按启动代次隔离。详细规则见 [运行手册](docs/app-guide/RUNTIME.md)。

### 服务级接口

Proxy 回调在内部互斥锁外执行。同一 Proxy 的通知串行，业务线程在调用线程取样，可与其他订阅及服务状态通知并发。跨回调取样遇到忙碌订阅时 `GetNewSamples` 返回 0，扩展接口 `GetNewSamplesWithStatus` 返回 `kBusy`。接收通知异常且仍有待取样本时按 100 毫秒至 1 秒退避重试，可查 `GetReceiveHandlerFailureCount`。外部控制线程注销处理器或停止查找时等待在途回调结束。订阅队列弱引用会话，接收线程不会因释放队列而销毁 Runtime。Linux x64 的 PCB1 和 vSomeIP 已验证跨回调取样、重复停止查找和会话释放，见[兼容接口验证](docs/reference/SUPPORT.md#服务级兼容接口)。

[P4 至 P7 条款追溯](docs/development/CM_TRACEABILITY.json)关联 R25-11 CM、Core、SOME/IP 协议及 Manifest 的选定条款、测试与偏差。兼容层支持 Com 错误码、Future 续接与本地取消、最小发送间隔、三种方法调度方式、Field 处理器、版本发现组和本机排重。可写 Field 在提供前需注册 SetHandler。部署版本与发现候选在生成时确定，不能动态引入未知部署。参见 [JSON 配置](docs/reference/JSON.md#兼容接口部署策略)。已有轻量 PCB1 App 可继续关闭兼容层。

工作台“服务模型”和 `project.ara_com` 共用 [服务模型与示例](docs/project-guide/ARA_COM.md)。默认保持 App API，启用时另生成服务级 Proxy、Skeleton、部分 Core 头文件及 `metadata/service-model.json`。服务声明与数字部署分离，入口为 service_model.py、ara_generate.py 和 templates/ara_runtime.h。typed、AMW1、PCB1 和 vSomeIP 支持 Event，后者另有异步 Method 与带通知的 Field。端口映射静态，订阅为会话内逻辑订阅。同进程 AMW Fast DDS 通过 Runtime::subscription_ready 检查具体 Reader 与 Writer 双向匹配，外部 Writer 仅查本地匹配。vSomeIP 同一本地应用名只并行支持一个端口会话。完整边界见 [兼容接口手册](docs/app-guide/ARA_COM.md) 与 [规范差距](docs/development/CM_GAP_ASSESSMENT.md)。

### SOME/IP 服务与恢复

`deployment.someip.serialization` 配置业务数值字节序、长度前缀和枚举宽度，长度始终使用网络字节序。同传输通知可共享事件组。vSomeIP 服务模型支持 [R25-11 ARXML 单文件交换](docs/project-guide/ARXML.md)，CLI、工作台和生成包共用 `tools/amw_tool/arxml.py`，依赖 AMW-1 扩展保留运行配置。运行时不读取 ARXML。示例 `examples/someip/ara.cm.json` 使用小端数值，两端应使用匹配的载荷契约。

[配置示例](docs/project-guide/SOMEIP.md#method-与-field) 和 [应用调用](docs/app-guide/SOMEIP.md#服务发现和同步调用)覆盖生成、注册及错误边界。启用兼容层后，方法签名和 Field 放在服务声明中，数字标识和传输放在部署中，每个端口仍需 Event 或 Field 通知。Method 同步返回，Field 必须有初值和 Getter，Setter 可选。普通 App 每 Runtime 一个服务端串行工作线程，Skeleton 可选择并发、顺序或轮询，客户端在途调用和服务端排队请求上限各 64。SD 可用性与订阅 ACK 分开。服务端逻辑和请求关联见 src/someip_rpc.hpp。默认读写使用 someip-be-v1，第三方 AP 平台待验证。

## 代码与文档入口

| 修改对象 | 入口 |
|---|---|
| 模型、格式、QoS、生成 | `tools/amw_tool/`、`schemas/`、`ui/`；CLI/GUI 共享校验。 |
| 公共 CM 与绑定 | `include/amw/`、`src/`；固定字节类型在 `src/fastdds_binary.cpp`。 |
| 运行库构建与依赖部署 | `cmake/AmwRuntime.cmake`、`tools/package/`。 |
| 应用手册 | `docs/app-guide/` 是唯一源，`generate.py` 的 `GUIDE_FILES` 控制原样随包复制。 |
| 文档导航 | [三条阅读路线](docs/README.md)：工程配置、应用接入、中间件维护。 |
| 验证执行 / 能力边界 | [验证方法](docs/development/TESTING.md) / [支持范围](docs/reference/SUPPORT.md)。 |

工作台默认展示数据流总览，连线标注订阅消息数。点击应用可筛选输入输出，从消息详情跳转到实例端点配置。类型库支持引用导航和批量导入预览。常见校验错误提供配置入口，编辑后旧结果失效。

工程栏显示绑定、接口模式和 binary 消息上限，可直接进入配置。新工程采用 Fast DDS binary，仅沿用 transport，使用空的 state 默认策略。QoS 表单默认展示常用参数，可搜索、查看全部或仅看自定义。表单按参数目录锁定 binary 固定值，按端点策略和可靠性提示冲突，用户可预览并修正，应用前可取消。typed 隐藏字节上限。

草稿以不可变 .revisions 快照和 project.cm.json 原子入口保存，允许未完成配置重新进入 GUI；生成仍执行完整校验。各示例工程 ID 独立，模型拒绝无部署 App、Windows 保留工程名及非有限 JSON 数值。dependencies.lock.json 是 CMake/Python/交付版本源；schema 公共 definitions 单点维护，UI 使用 catalogue 的默认值和映射。

文档按当前产品组织，不保留旧方案、开发过程或重复的阶段性结论。操作指南写明工作目录、前提、产物、错误处理和下一步；随包手册不能依赖仓库外页面才能完成接入。

## 验证与未决边界

已有专项证据包括 GUI 路径、分组/类型命名和 binary 配置/实际生成的浏览器验证，Linux 隔离网络完成 binary 三进程双向通信与订阅重启。binary 有 Linux/Windows 多进程及 ARM 交叉编译证据，当前 binary 未完成 ARM 实机验收。vSomeIP 有 ARM → Windows TCP/UDP 及重启实测；类型化 Fast DDS 有受控 SHM 和板端停止验证。这些证据不能互相替代。

无版本命名已验证 typed/vSomeIP native 构建、固定编码与 GUI 单版本冲突行为；没有由此推断 Windows/ARM/板端重验。宿主 WSL UDP-only 大消息差异尚未定位；隔离网络已通过。当前无 Data-sharing 实际路径或完整 AP 符合性证明。

公共同步覆盖 binary、无版本类型别名、AmwKit 路径与三条文档路线；外部 SDK 配置及工具链显式传入。binary 目录精简验证包含受控包重新生成、手改拒绝和模式切换；native 三种模式手册编译、binary 隔离网络收发与订阅重启通过。端点代码和有效 QoS/路由与精简前保持一致，Windows/ARM/板端未因此重验。文档维护检查覆盖本地链接、随包手册完整性、JSON 示例校验及固定 CMake/C++ 示例。实际执行结果在提交说明中注明；设备验证只按实际发生的范围报告。

工程修复状态、未证实风险与可选方向见 [工程评审](docs/development/REVIEW.md)。自动门禁为 `python3 tools/regression.py`，批准的本机网络环境追加 `--network`。公开版通过外部 SDK 配置运行 Python 测试、七组 CTest 和六套随包手册示例构建，范围见[验证记录](docs/reference/SUPPORT.md)。Linux Chromium 的 10 个脚本覆盖工作台导航、保存与撤销、类型导入、通信策略和生成交付。Windows Chrome 访问 WSL 服务的检查仅覆盖界面操作，公开版此次另测 Linux 双虚拟节点和 ARXML 独立解析，未重测 Windows 原生运行库、ARM 实机或物理跨机通信。自动生成锁恢复仍未实现，CI 服务端尚未接入。候选方向见 [优化评估](docs/development/IMPROVEMENTS.md)，实施前按用户本次授权确定范围。外部业务工程与两个 build-kit 不属于普通 CM 修改范围。

## 通信监控

CLI 和 GUI 都接受完整工程包。工作台的独立监控窗口和交付目标 amw_monitor 共用只读核心。入口和限制见 [监控指南](docs/project-guide/MONITOR.md)。Linux 已覆盖编解码、AMW1 和 PCB1 浏览器、Raw、Typed 和同机 SOME/IP 订阅。Windows 已验证 PCB1 独立监控同机收发。跨机与板端监控待验证。
