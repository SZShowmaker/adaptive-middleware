# SOME/IP 应用接入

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

## 与外部应用约定载荷

`metadata/someip-contract.json` 列出本包所有端点的 ID、服务版本、UDP/TCP、端口、类型与最大长度，`metadata/someip.effective.json` 是补全默认值后的配置。对端需匹配 `someip-be-v1`：

| 类型 | 线上编码 |
|---|---|
| 定宽整数 | 大端、固定宽度；有符号数为二进制补码 |
| bool | 1 字节，严格为 0/1 |
| float32 / float64 | IEEE 754，大端；业务校验拒绝 NaN/Infinity |
| enum | 大端有符号 32 位；枚举值为 JSON 列表从 0 开始的序号 |
| struct | 按 JSON fields 数组顺序递归串接；无长度前缀，无对齐填充；field.id 不参与排序 |
| 定长数组 | 连续元素，无长度前缀 |
| sequence | 大端 uint32 元素区域字节数，然后连续元素；不是元素数量 |
| string | 大端 uint32 后续字节数，UTF-8 BOM `EF BB BF` + UTF-8 内容 + `00`；长度包含 BOM/NUL，类型 max_length 只限制内容字节数 |

解码拒绝非法枚举、非法 UTF-8、越界长度、截断和多余字节。不同序列化布局需双方先协调，本版不自动适配其他厂商默认编码。它是受约束的 SOME/IP Event 实现，不代表完整 AUTOSAR AP 符合性，也不包含 Method/Field、安全、E2E 或 DDS 桥接。
