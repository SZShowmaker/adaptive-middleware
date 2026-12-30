# 项目级通信组件与 SOME/IP 配置

需要服务级 Proxy、Skeleton 和异步调用时，参照 [服务模型示例](ARA_COM.md)。两种接口共用本页的通信配置和线上编码。

> vSomeIP 保留本章的 DTO/编码和日志/时间功能。Fast DDS binary 使用 Bytes；Fast DDS typed 与 vSomeIP 使用类型化接口。Runtime/端点生命周期约定共用。

前提：完成 [环境准备](START.md)，在 config.local.json 的 vsomeip_delivery_sdks 中配置 vSomeIP 3.6.4 三平台 SDK。SDK 的 Boost 是内部依赖，应用无需直接包含 Boost。以下在仓库根目录操作；编译示例还需要 CMake 3.22+ 和匹配的 C++17 编译器。

完整可用的输入示例位于 `examples/someip/`，它与 DDS demo 使用同一组业务类型和 App API，frame 选择 TCP，health 选择 UDP：

```bash
./amw doctor --binding vsomeip
./amw validate --project examples/someip/project.cm.json
./amw build --project examples/someip/project.cm.json \
  --output out/delivery/someip_demo/AmwKit --build-dir out/build/someip --demo
```

生成后交付整个 `out/delivery/someip_demo/AmwKit/`。SOME/IP 生成不使用 Java、Fast DDS-Gen 或 DDS SDK；只需配置 `vsomeip_delivery_sdks`。Fast DDS 项目继续使用原来的 `delivery_sdks` 和生成器配置。两种包均支持 Linux x64、ARM64 Linux 和 Windows x64；各平台实际验证边界见 [支持与验证范围](../reference/SUPPORT.md)。默认生成位置仍由 `project_id` 决定，示例中的 `--output` 是显式覆盖，typed、QoS、SOME/IP 示例的 project_id 分别为 demo、qos_demo、someip_demo。

在两个终端先后运行 `out/build/someip/amw_producer camera_front 500` 和 `out/build/someip/amw_consumer monitor 7`，预期输出 `frames>0 health>0 invalid=0`。这是同机 IPC 验证，不能据此声称走了跨设备 TCP/UDP。

实际板端到 Windows 的部署、抓包与验收步骤见 [上板验证指南](../development/SOMEIP_BOARD_VALIDATION.md)。已有验证范围见 [支持范围](../reference/SUPPORT.md)，不能将单一拓扑结果推广到所有部署。

## Method 与 Field

在同样的 Linux 环境下，从仓库根目录运行下方完整示例。需要可用的本机 vSomeIP 路由和空闲的示例端口。不要与使用相同服务标识的程序并行运行。

```bash
./amw validate --project examples/someip/rpc.cm.json
./amw generate --project examples/someip/rpc.cm.json
cmake -S . -B out/build/rpc -DCMAKE_BUILD_TYPE=Release \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/someip_rpc/AmwKit" -DAMW_BUILD_RPC_EXAMPLE=ON
cmake --build out/build/rpc --target someip_rpc_test --parallel 4
ctest --test-dir out/build/rpc -R '^someip_rpc$' --output-on-failure
```

预期生成 `someip_rpc/AmwKit`，本机测试通过 1 项。[工程入口](../../examples/someip/rpc.cm.json)复用同目录的类型库，[部署](../../examples/someip/rpc.deployment.json)设置方法和状态。[完整应用测试](../../tests/someip_rpc_test.cpp)演示启动、调用、错误处理和重启。测试目标针对本示例，其他项目按生成的 `apps.hpp` 调整名称。若启动报缺少 handler，先补齐提供端注册。发现超时检查路由宿主、组播和实例版本。

工作台选择 vSomeIP，打开通信配置中的“Method 与 Field”。先建立服务输出、输入连接和部署实例。

1. 在目标服务下输入方法名，点“新增方法”，选择请求与响应结构体，填 Method ID，选择 TCP 或 UDP。每个连接该服务的输入端口都获得其方法。仍需至少一个 Event 或 Field 通知，暂不支持纯方法端口。
2. 将需要保存最近值的输出设为只读或可写 Field，指定 Getter ID，可写时还需 Setter ID。通知复用此输出的 Event ID、事件组与传输。开放写入表示允许可达客户端写入任何符合类型契约的值，敏感操作应使用有业务校验的 Method 并在部署层限制访问。
3. 同一服务的 Method、Getter、Setter 使用不重复的 1～32767 编号。应用配置、校验并重新生成。请核对 `metadata/someip-contract.json` 的 methods、instances 与 types，再同步部署两端。Fast DDS 不生成这些接口。

## 界面操作

1. `./amw gui`，打开或建立工程，配置类型、App、输入输出。
2. 工作区选择“通信组件 → vSomeIP”。确认框显示原模式和目标模式。若从 binary 切换，发布和回调由 Bytes 改为业务类型，需要适配应用。DDS 专用 QoS 将清除，保留公共 CM 队列、Fast DDS 传输和载荷设置。撤销可恢复原模型。SOME/IP 设置在切回 Fast DDS 时保留但不生效。
3. “SOME/IP 与队列”中设置输出的 Service/Event/Eventgroup ID、Major/Minor 版本、UDP/TCP、主动发布后的重复发送周期。每个输出默认独立事件组。相同传输的多个通知可填同一 Eventgroup ID，按组订阅。同一逻辑服务的各实例复用同一组事件标识和传输设置。
4. 同机进程选择同一部署节点；跨设备增加节点并填各自网卡 IPv4。为每个实例选择节点，必要时修改 Client ID、服务 Instance ID 和 UDP/TCP 服务端口。输入直接继承来源输出，不重复选择协议。
5. 按需修改 SD 组播地址/端口、初始延迟、重发次数/间隔、TTL、周期 Offer、响应延迟、日志级别、消息体上限、通信发送队列和启动超时。CM 队列策略独立设置，可按实例或端点覆盖。
6. 应用配置，校验、保存、生成。所有开放字段均填默认值；无需逐项填写。ID 默认按逻辑名称确定，已填 ID 不因增加其他消息而重排；默认哈希或端口若碰撞，校验会要求显式修改，不擅自换号。

表单使用枚举下拉框、布尔开关和数值/文本输入。保存和生成会补全缺省 SOME/IP 配置。重大契约变更仍应管理版本和同步两端，不把自动默认值当作企业级 ID 注册中心。

## 路由与启动

每个节点共享一个 vSomeIP routing manager。`hosts.<节点>.routing` 指定承担此角色的本项目实例；留空时生成器按实例名排序、优先选有输出的本机实例。实际选择写在 `config/someip/<实例>.json` 的 `routing` 中。它在生成时确定，与运行时谁先启动无关。

先启动路由宿主，再启动其他实例。其他进程提前启动可以在 `startup_timeout_ms` 内等待宿主；超时返回启动失败，宿主就绪后可再次 start。宿主必须覆盖其他本机应用的通信生命周期；停止宿主会影响整个节点，本版不提供路由高可用或自动接管。Windows 上已有实测限制：让接收者作为路由宿主，同时接收其他本机提供者的通知，可能出现订阅成功而无数据；默认优先选择提供者可避开普通单向场景，复杂循环拓扑仍需专项验证。

Linux 使用 SDK 默认 Unix-domain IPC，Windows 使用 SDK 默认本机 TCP IPC。每条输出的 UDP/TCP 指跨设备 SOME/IP 业务传输，不强制改变本机 IPC。SD 使用 UDP 组播；业务通知默认单播给已订阅者，不会因为发现用了组播就把全部业务广播给所有 App。路由命名空间隔离不能替代端口隔离；尤其 Windows 同机多项目/多个 routing manager 的端口编排尚未开放。

## 配置载荷编码

在仓库根目录运行 `./amw gui --project examples/someip/ara.cm.json`，打开“SOME/IP 与队列 → 载荷编码”。此例采用小端数值，结构体、定长和动态数组使用 2 字节长度，枚举和字符串长度各用 1 字节。应用后校验、生成，将 `metadata/someip-contract.json` 同步给全部对端。若提示上界超出前缀容量，应加宽相应前缀或缩小类型上界。检查 UDP 载荷上界时应包含每一层前缀。

未配置时沿用 `someip-be-v1`。使用非默认设置生成 `someip-configured-v1`。同一工程的所有服务共用一套参数，参见 [JSON 参考](../reference/JSON.md#someip-序列化)。

## 外部应用互通

随包 `metadata/someip-contract.json` 包含端点数字标识、服务版本、端口、传输、消息类型和最大编码长度；类型定义与[载荷规则](../app-guide/SOMEIP.md#与外部应用约定载荷)一起交给对端。SOME/IP 基础协议不规定你的业务结构体自动如何编码。双方必须约定一致的布局，不能直接发送 C/C++ 内存或 DDS CDR。

需要订阅外部提供者时，在工程中声明对应的 App、输出、类型和实例，将该实例标记 `external=true`，再让本项目输入绑定它。该实例只表示远端契约，不能启动为生成 App；也不参与本节点路由宿主选择。只让外部应用订阅本项目输出时，无需额外建立伪输入 App，对端按交付契约订阅即可。

外部实例不能充当生成包的路由宿主。外部提供者所在节点与地址仍要声明，ID、服务版本及输入来源照常校验。若对端使用不同字节序、长度字段、枚举宽度、对齐、结构体长度前缀或字符串编码，需要先统一契约；本版支持 [ARXML 交换子集](ARXML.md)，未提供任意序列化模板、FIDL 导入或自动桥接。

## 校验与边界

- Service ID、同服务 Event ID、Client ID、Service/Instance 对、同节点同协议服务端口不得冲突；TCP 31490..31999 预留给 Windows 本机路由 IPC。地址必须是具体 IPv4，SD 地址必须是组播地址。
- SD 最小延迟不大于最大延迟；周期 Offer 必须小于 TTL；发送队列至少容纳完整最大消息。未知字段、超范围值和 SOME/IP 模式下的有效 DDS QoS 均拒绝。
- 以类型上界计算载荷长度。UDP 限制 1392 字节，TCP 受 `max_payload_bytes` 限制；大消息请选择 TCP。本版没有 SOME/IP-TP。TCP 可靠传输不等于应用处理确认，也不能防止 CM 队列溢出丢弃。
- 支持 Event、同步 Method 和带通知的 Field。选择性事件、E2E、安全策略、持久化、DDS↔SOME/IP 桥接和按端点混用不同编码尚未支持。
- 本机及 Linux 隔离网络中的独立 vSomeIP 测试应用使用手写载荷验证双向编码；这不等于已验证所有第三方 SOME/IP 栈或宣称符合 AUTOSAR AP。

启动失败时先检查宿主、IPv4、实例重复、端口占用、依赖库和环境覆盖。生成程序拒绝 `VSOMEIP_CONFIGURATION`、应用级同名配置环境变量、配置模块覆盖，以及当前目录 `vsomeip.json`/`vsomeip/`，防止环境静默改变生成契约。不要修改系统配置排错；请在独立运行目录清除冲突并重试。

## 实现和参考

公共 `amw::cm`、DTO 和生成 App 不包含 vSomeIP 头文件；`NetworkBinding` 下的 `vsomeip_binding.cpp` 负责通信，`someip.py` 负责模型/配置，`someip_generate.py` 负责载荷编码和清单，`ui/someip.js` 是表单入口。日志和时间继续独立于通信组件。

协议依据：[AUTOSAR SOME/IP 协议](https://www.autosar.org/fileadmin/standards/R25-11/FO/AUTOSAR_FO_PRS_SOMEIPProtocol.pdf)、[vSomeIP 配置说明](https://github.com/COVESA/vsomeip/blob/3.6.4/documentation/vsomeipConfiguration.md)。实现以 build-kit 固定的 3.6.4 SDK 公共 API 为准；不修改 build-kit 源码。
