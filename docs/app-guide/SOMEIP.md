# SOME/IP 应用接入

使用 [ara::com 兼容接口](ARA_COM.md) 时，Proxy 和 Skeleton 负责注册与启停，方法和属性读写返回 Future。本页的同步 App API 和线上传输约定继续适用。

拿到 `AmwKit/` 后，按 [集成指南](INTEGRATION.md) 添加 CMake 子目录并链接 `amw::app`。业务包含 `apps.hpp`，构造 App、注册回调、调用 `runtime.start()`、`try_publish()` 和 `runtime.stop()`。CM 生命周期与 Fast DDS 共用；消息参数采用 DTO，与 Fast DDS binary 的 Bytes 接口不同。更换组件后需适配接口、重新生成并编译全部相关应用；不承诺两个后端二进制 ABI 或线上报文相同。

查 `generation-manifest.json` 的 `binding` 确认所选组件。SOME/IP 包自带对应的三平台 SDK，不需要 Java、Gen 或 DDS SDK；`amw_deploy()` 部署相应动态库与默认日志 XML。

## 启动与排错

1. 查看 `config/someip/<实例>.json` 的 `routing`，先启动此节点的路由宿主，再启动其他进程。节点 IPv4 和 ID 已编译进生成代码；快照仅供查看，编辑它不会改变程序行为。
2. `runtime.start()` 失败时检查返回 detail：宿主未启动/超时、重复实例、地址、库加载、外部配置覆盖都可能导致失败。修复后可重试 start；不要启动同名实例的多个副本。
3. 所有输入均需先注册回调。UDP/TCP 是跨设备业务传输需求；Linux 同机通常使用 Unix-domain IPC，Windows 使用本机 TCP IPC，不能用 matches 数量证明某条物理数据路径。
4. 宿主进程要覆盖其余本机应用的运行周期；当前没有宿主故障自动接管。Windows 路由宿主同时作为其他本机提供者的订阅者存在已知收不到通知的限制，普通单向场景使用生成器默认选出的提供者宿主。复杂双向拓扑需在目标系统验证。
5. `NetworkOptions.interface_address` 可覆盖本机具体 IPv4，同一节点的应用须保持一致。非空 `peers` 属于 DDS 发现配置，在 SOME/IP 启动时拒绝。`amw_generated::domain_id` 为保留的 DDS 配置值，在 SOME/IP 下无通信意义。

网络配置嵌入程序；启动时为 SDK 配置加载器写入临时私有配置，正常停止会清理，异常退出可能留下临时目录。程序不读取旁边快照来热更新配置。清除环境中的 `VSOMEIP_CONFIGURATION`/应用配置/配置模块覆盖，当前工作目录不要放 `vsomeip.json` 或 `vsomeip/`。

## 接口语义

- `try_publish()` 成功仅表示进入 CM 队列；发送统计成功表示绑定已交给 vSomeIP，不保证远端收到或处理完成。vSomeIP notify 本身不返回远端接收确认。
- TCP 负责传输可靠性，无法替代有界队列、离线缓存或业务确认。UDP 不提供重传，当前未实现 SOME/IP-TP；类型最大载荷超过 1392 字节必须改用 TCP。
- 输入 matches 表示已发现服务且收到订阅 ACK。输出 matches 统计 SDK 回调中的客户端标识；跨设备标识可能聚合订阅者，不是精确应用总数，也不是健康状态。
- SOME/IP 消息没有本接口对应的 DDS 来源时间戳；`source_time_valid=false`，`dds_source_unix_ns=0`。使用接收单调时间或在业务消息中显式携带源时间戳。
- 回调线程、样本所有权、CM 队列、溢出、停止时丢弃待处理数据等公共语义仍见 [API](API.md)。重复发送周期会重发最近有效样本，不能把每次接收都当作业务产生了新帧。

## 服务发现和同步调用

先检查 `generated/apps.hpp` 的 App 类与 `metadata/someip-contract.json`。若 methods 为空且事件没有 getter_id，沿用普通发布订阅。固定 RPC 示例的完整调用见 [提供端](examples/publisher.cpp)和[使用端](examples/subscriber.cpp) 中的 AMW_GUIDE_RPC 分支。其他工程请按自己的生成名称适配。

1. 在首次 start 前，提供端为每个 Method 调用 `handle_<端口>_<方法>` 注册函数。函数接收请求的常量引用，返回响应结构体。每个 Field 调用 `init_<端口>_<事件>` 设置合法初值。缺失时启动失败，配置冻结后须重新构造 App。
2. 使用端先注册全部输入回调，包括 Field 通知。启动后用 `runtime.available("输入端口名")` 查询该端口指定实例的 SD 可用状态。离线、停止、未知端口及非 SOME/IP 绑定返回 false。服务恢复后自动重新订阅。订阅 ACK 另看 matches。应用应给等待上线设期限。
3. 调用 `call_<端口>_<方法>(请求, 响应, 超时)`、`get_<端口>_<事件>(响应, 超时)` 或 `set_<端口>_<事件>(请求, 响应, 超时)`。使用 std::chrono::milliseconds，范围 1 毫秒至 24 小时。返回 Result，成功后才能使用响应。调用线程同步等待，请在业务线程调用，同 Runtime 的回调内调用会返回 would_deadlock。
4. Field 在每次启动时恢复注册初值。Getter 发送空载荷，返回当前值。Setter 接受通过载荷校验的值，直接更新缓存并返回新值，无业务审批或持久化。只读 Field 不提供 Setter。提供端也可通过原发布接口更新，入队与缓存更新之间有延迟。首次订阅可收到当前值，同值更新可能合并，不能靠通知次数统计写入。

每个运行实例最多 64 个在途客户端调用。提供端有一个串行工作线程，最多排队 64 个请求，排队报文总量还受 endpoint_queue_bytes 限制（每个请求含 16 字节头）。慢方法会拖延其他方法和 Field 访问。处理函数应合作退出，stop 等待已进入的函数返回。request_stop 取消本地等待，未执行的排队请求会丢弃。运行库不自动重试。

| 返回值 | 建议处理 |
|---|---|
| unavailable / not_running | 确认服务已被发现、本地 Runtime 尚在运行。 |
| timeout | 响应等待超时，迟到响应会丢弃。超时或取消后远端仍可能执行，先核实业务状态再考虑重试。 |
| queue_full | 客户端并发达到上限，降低并发。 |
| remote_error | 核对 detail 的 SOME/IP 返回码。对端处理异常、队列已满或请求格式错误均可能返回错误。 |
| invalid_sample / invalid_configuration / transport_error | 检查数据范围、超时参数、类型和传输状态。 |

请求按服务、实例、方法及客户端和会话组成的 Request ID 匹配。会话号由 SDK 分配，跨进程重启或编号回绕时若要求严格去重，需业务会话号。监控只观察通知，不主动读写 Field 或调用方法。

## 与外部应用约定载荷

`metadata/someip-contract.json` 列出本包所有端点的 ID、服务版本、UDP/TCP、端口、类型与最大长度，`metadata/someip.effective.json` 是补全默认值后的配置。对端需匹配完整的 profile 参数。以下为未指定序列化配置时的 `someip-be-v1`。

| 类型 | 线上编码 |
|---|---|
| 定宽整数 | 大端、固定宽度；有符号数为二进制补码 |
| bool | 1 字节，严格为 0/1 |
| float32 / float64 | IEEE 754，大端；业务校验拒绝 NaN/Infinity |
| enum | 大端无符号 32 位；枚举值为 JSON 列表从 0 开始的序号 |
| struct | 按 JSON fields 数组顺序递归串接；无长度前缀，无对齐填充；field.id 不参与排序 |
| 定长数组 | 连续元素，无长度前缀 |
| sequence | 大端 uint32 元素区域字节数，然后连续元素；不是元素数量 |
| string | 大端 uint32 后续字节数，UTF-8 BOM `EF BB BF` + UTF-8 内容 + `00`；长度包含 BOM/NUL，类型 max_length 只限制内容字节数 |

`someip-configured-v1` 以随包契约中的参数覆盖上表。byte_order 决定多字节整数、浮点和枚举的顺序。enum_bytes 指定枚举宽度。struct_length_bytes、array_length_bytes、sequence_length_bytes、string_length_bytes 分别指定结构体、每一维定长数组、动态数组、字符串的前缀宽度。0 表示省略，限结构体和定长数组。其余宽度为 1、2 或 4 字节。长度始终为大端，值为紧随其后的内容字节数，包括内部前缀，不计自身。没有自动探测。

例如示例中的小端布尔和 uint32 结构体带 2 字节前缀，值 true、42 编为 `00 05 01 2A 00 00 00`。如对端报错，先逐项核对契约，再检查 SD、组号和端口。一个事件组内可包含同一种传输的多个通知，SD 按组订阅，应用按事件接收。

解码拒绝非法枚举、非法 UTF-8、越界长度、截断和多余字节。不同序列化布局需双方先协调，本版不自动适配其他厂商默认编码。本实现不声明完整 AUTOSAR AP 符合性，不包含安全、E2E 或 DDS 桥接。
