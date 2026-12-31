# 使用 ara::com 兼容接口

需要 C++17、CMake 3.22+ 和启用 `project.ara_com` 的完整 AmwKit。确认包内有 `metadata/service-model.json`。vSomeIP 服务包另含 `metadata/service-model.arxml`，用于 R25-11 AMW-1 单文件交换，运行时无需加载。对接时按 [载荷契约](SOMEIP.md#与外部应用约定载荷) 核对字节序和长度，ARXML 的 Event ID 加 0x8000 得到线上通知 ID。本接口参考 [AUTOSAR R25-11 Communication Management](https://www.autosar.org/fileadmin/standards/R25-11/AP/AUTOSAR_AP_SWS_CommunicationManagement.pdf)，仅提供部分源码接口。不要与另一套 ARA 运行库混用。

## 运行固定示例

以下完整命令适用于 `ara_demo` 示例包。使用 Linux x64 和允许本机通信的隔离环境。关闭同名实例，在 AmwKit 的父目录执行以下命令。完整客户端见 [ara.cpp](examples/ara.cpp)，服务端使用 [publisher.cpp](examples/publisher.cpp) 的原有 App 接口。

```bash
cmake -S AmwKit/guide/examples -B build-ara -DAMW_GENERATED_DIR="$PWD/AmwKit" -DCMAKE_BUILD_TYPE=Release
cmake --build build-ara --parallel 4
./build-ara/guide_publisher camera_front 500 &
publisher=$!
sleep 1
./build-ara/guide_ara
wait "$publisher"
```

若使用 `ara_dds_demo` PCB1 示例包，沿用上面的构建步骤，将发布端命令替换为 `./build-ara/guide_ara publish &`，客户端仍运行 `./build-ara/guide_ara`，预期只输出帧号。

vSomeIP 正常时客户端输出 `check 42` 和至少一个帧号，发布端约 10 秒后退出。若服务离线，先检查 [SOME/IP 路由宿主](SOMEIP.md) 是否已启动、实例是否重复，再启动客户端。若查找成功却收不到数据，检查订阅结果、来源的发送状态和是否仍持有样本。

## 接入自己的工程

1. 沿用 [集成步骤](INTEGRATION.md) 中的 `amw::app` 和 `amw_deploy`。查看 `metadata/service-model.json` 的 interfaces、provided_instances 和 required_instances。接口名按点分段，小写目录和文件名加 `_proxy.h` 或 `_skeleton.h`，从 generated 的相对路径包含。C++ 命名空间保留原大小写，末级服务名生成 `proxy::<服务名>Proxy` 和 `skeleton::<服务名>Skeleton`。消息继续使用 AMW 生成的业务类型。
2. 服务端用提供端口的 `ara::core::InstanceSpecifier` 构造 Skeleton。若有方法，派生并覆盖生成的纯虚函数，返回 `ara::core::Future<方法名Output>`。先对每个 Field 调用 `Update` 设置初值，为可写字段注册 SetHandler，再检查 `OfferService()` 的结果。事件可用 `Send(value)`，或 `Allocate()` 后移动给 Send。成功表示进入 AMW 发送队列，详见 [运行语义](RUNTIME.md)。
3. 客户端用需求端口的 specifier 查找，格式为 `部署实例ID/端口ID`。`<ara/com/runtime.h>` 的 `ara::com::runtime::ResolveInstanceIDs` 返回已配置的逻辑实例标识。多个本地端口指向同一实例时按标识查找会报歧义，请直接用端口路径。FindService 启动通信后最多轮询约 500 ms，成功且集合为空表示没有符合条件的在线实例，配置或启动错误用 `Error().Message()` 查看。
4. 持续查找用 `StartFindService(handler, specifier)`，保留返回的查找句柄，结束时调用 `StopFindService(handle)`。回调接收服务句柄集合和查找句柄，首次报告当前状态，以后报告观察到的变化。用集合中的服务句柄构造 Proxy。同一需求端口共享会话，各 Proxy 单独管理订阅。释放查找任务、服务句柄、Proxy 和在途调用后会话才可关闭。
5. 在已映射的事件或 Field 上调用 `Subscribe(n)`，n 在 1 到该端点 queue_samples 之间。改变配额前先 Unsubscribe。用 `GetSubscriptionState()` 查询状态，也可注册 `SetSubscriptionStateChangeHandler`。使用 `SetReceiveHandler` 接收合并通知或直接轮询 `GetNewSamples(handler, limit)`。回调收到只可移动的 `SamplePtr<const T>`，析构或 Reset 后归还名额。检查返回的实际取样数，配额耗尽时返回 0。
6. vSomeIP 方法通过同名成员调用，Field 用 Get、可选 Set 及通知。用 Future 的 GetResult 检查结果。客户端每会话最多 64 个并发调用，底层请求超时为 2 秒。get 失败抛 ComException。可用 is_ready 轮询或用 then 接收 Result 并持有返回的 Future。then 会移走原 Future，每次续接启动一个异步任务。销毁未完成的调用 Future 会取消本地等待，已发送请求仍可能在远端执行。销毁时可能等待异步任务或正在执行的回调。服务端方法需及时完成，避免阻塞分发和停机。
7. 退出前注销通知、退订并停止查找。由控制线程调用 StopOfferService，在派生类资源销毁前完成。不要在方法内部启停服务，也不要在回调中销毁所属对象或等待停止线程。重新提供前可显式 Update 覆盖上一次的有效值。

## 发现组与服务状态

在 `metadata/service-model.json` 查询 `discovery_groups`。把组路径作为 InstanceSpecifier 传给 ResolveInstanceIDs、FindService 或 StartFindService。解析结果包含组内符合部署版本条件的标识，查找结果只包含当前在线成员，次序与组内端口一致。已知组全被过滤时返回空集合，未配置的路径返回错误 15。查找会启动所有入选端口的会话，其中一个启动失败会使本次查找失败。直接使用端口路径不应用组过滤。

Proxy 的 `GetServiceState()` 返回 Result，可检查 `ServiceState::kAvailable` 和 `kNotAvailable`。用 `SetServiceStateChangeHandler` 注册变化通知，用 `UnsetServiceStateChangeHandler` 注销。回调在该 Proxy 的轮询线程上串行执行。服务在线后仍需单独检查事件订阅状态。

### 回调与并发取样

同一 Proxy 的**服务状态、订阅状态和接收通知**由一个轮询线程依次执行。`GetNewSamples` 和 `GetNewSamplesWithStatus` 在调用线程同步执行取样回调。即使只有一个 Proxy，业务线程的取样回调也可能与服务状态通知、其他订阅的通知或取样回调并发。共享业务数据需要同步。

同一个 Event 或 Field 的通知和取样不会在两个线程同时执行。在接收通知内可以直接取本订阅的样本。同一订阅忙碌时，普通业务线程等待当前分发完成，轮询线程跳过本轮检查并保留待处理的通知。在 Proxy 通知、取样回调或持续查找回调中调用取样接口时，如果目标正由其他线程分发，本次直接返回，队列不变。

`GetNewSamples(handler, limit)` 成功返回 0 只说明本次没有取到样本。要判断原因，使用 AMW 扩展 `GetNewSamplesWithStatus(handler, limit)`，完整示例见 [ara.cpp](examples/ara.cpp)。两者使用相同的等待和取样规则。未订阅时两者均返回错误，业务取样回调抛出的异常会传给调用者。

扩展接口成功时返回 `ara::com::SampleTakeResult`，其中 `count` 是本次取样数，`status` 的类型是 `ara::com::SampleTakeStatus`。

| 状态 | 含义和处理 |
|---|---|
| `kTaken` | 取到了至少一个样本。查看 `count`，队列中可能还有样本。 |
| `kBusy` | 回调内跨线程取样遇到忙碌订阅。需要取尽样本时，交给业务线程稍后取样，避免在回调内循环重试。 |
| `kZeroLimit` | 指定了零上限。需要取样时传正数或省略上限。 |
| `kEmpty` | 检查时队列为空。等待下次通知或按业务周期再取。 |
| `kQuotaExhausted` | 队列有样本，但借出名额已用完。归还持有的 SamplePtr 后再取。 |

**接收通知异常**。如果接收处理器抛出异常且仍有待取样本，轮询线程会在有可用配额时重试通知，无需等待新样本。连续失败的重试间隔依次为 100、200、400、800 毫秒，之后每次 1 秒。轮询和业务执行耗时可能使实际间隔更长。退订、替换处理器、队列取空或通知成功会清除退避。已取出的样本不会回队，成功返回的合并通知也不会因剩余样本自动重复。可用每个 Event 或 Field 的 `GetReceiveHandlerFailureCount()` 查看该对象自创建起累计的接收通知异常次数。服务和订阅状态通知按变化触发，抛异常后不重放。各通知处理器的异常不会打断后续通知。

**注销和退出**

- 可以在上述回调中替换或注销处理器、退订或停止查找。操作不会等待其他线程的在途回调，已开始的回调仍可执行完毕。回调内退订后，即使立即重新订阅，本轮取样也不会取走新订阅的样本。
- 释放回调引用的资源前，从回调外的控制线程注销相应处理器、退订并停止查找，等待在途回调结束。等待期间不要持有回调需要的业务锁。停止业务取样线程后再销毁 Proxy。

同一服务、实例、主版本及网络范围内重复 Offer 返回成功，第二个 Skeleton 没有发布权，其 Send 返回错误 11，Stop 不会撤销原服务。原服务撤销后，第二个对象应再次 Offer。本机排重采用 Linux 网络命名空间内的抽象套接字或 Windows 会话内的命名对象，其他平台只在进程内登记。网络范围取 DDS Domain 或 SOME/IP network。普通 App 和第三方服务没有接入该登记机制。

## 方法调度、错误与限速

Skeleton 构造函数第二个参数是 `ara::com::MethodCallProcessingMode`。vSomeIP 默认 `kEvent`，两个工作线程可以同时调用业务处理器。共享可变状态需加锁。要求串行时传 `kEventSingleThread`。选 `kPoll` 时由业务线程主动调用 `ProcessNextMethodCall()`，每次在本线程处理至多一条方法、Get 或 Set，空队列返回 false。处理器应及时兑现 Future。外部线程停止服务会等待在途处理器退出。原 App 的 RPC 仍按顺序处理。

可读 Field 可通过 `RegisterGetHandler` 注册返回 Future 的无参函数，未注册时读取绑定缓存。可写 Field 必须用 `RegisterSetHandler` 注册接收字段值并返回 Future 的处理器。返回的有效值用于回复和通知。处理器需在 Offer 前注册。不要传空函数。

在 `<ara/com/com_error_domain.h>` 中使用 `ara::com::ComErrc`。先检查 Result，再读 Error 的 Domain、Value、SupportData 和 Message。域名为 Com。映射层保留部分 AMW 诊断信息，旧版兼容层按 AMW 数值判断错误的代码需迁移到枚举比较。

| Value | 处理建议 |
|---|---|
| 1、3 | 检查可用性、绑定和远端处理结果。 |
| 6、7 | 先 Update 设置初值，并为可写 Field 注册 SetHandler。 |
| 11、15、16 | 分别检查发布权、实例映射和订阅配额。 |
| 23 | 未达到部署的最小发送间隔。该请求已丢弃，不会自动重试。 |

发送间隔按单调时钟计算。事件的两种 Send 共用窗口，Field.Update 单独计时，交给本地队列成功后才开始计时。提供前的初值不计入。Method、Get 和 Set 由客户端分别计时，同一端口的 Proxy 共享窗口，vSomeIP send 返回即开始计时，远端报错不会撤销该窗口。默认 0 关闭限制。传输重发、周期通知和 Set 产生的属性通知不受此规则约束。

## Fast DDS 订阅与首帧

同进程测试中，先订阅目标事件，等该事件的 `GetSubscriptionState()` 返回 `kSubscribed` 再让 Skeleton 发送首帧。等待应设置业务超时。仅凭 FindService 返回句柄，无法判断该事件是否已完成匹配。

对于同一 AMW 绑定内的本地端点，Reader 发现 Writer 后还要确认该 Writer 已匹配当前 Reader，期间状态为 `kSubscriptionPending`。已有其他订阅者也要单独检查新 Reader。提供端重启后同样需要等待。

对于跨进程或外部 Writer，Proxy 只能观察本地 Reader 的匹配状态。一次性发送的重要数据需要业务握手及接收确认。best effort、volatile 不会为晚匹配的订阅者补发首帧，固定延时也不能保证交付。

## 资源与兼容边界

- 每个 Proxy 和每个持续查找各有一个轮询线程，约每 10 ms 检查一次。短暂变化可能被合并。同一 Proxy 的三类通知串行处理，耗时操作应交给业务线程。业务线程取样与通知的并发边界见[回调与并发取样](#回调与并发取样)。
- 底层 Reader 和订阅随端口会话建立。Unsubscribe 清除本地待取样本，底层端点保持运行。Field 可能重放最近值，应用已持有的样本继续占用配额。每个订阅另有最多 n 条待取缓存，满时丢最旧项。该缓存及业务持有的样本独立于 CM 队列字节预算，需按最大消息大小另外估算内存。Allocate 使用堆分配，无零拷贝承诺。
- Fast DDS typed、AMW1、PCB1 支持 Event，匹配任一所选 Reader 即认为服务在线。Raw 无类型化接口。vSomeIP 使用已配置的服务可用性，同一应用实例同时只启动一个本地端口会话，避免同名 App 重复启动。只支持静态来源和带通知的服务。
- 仅提供本页涉及的 Core 子集。未覆盖完整违约处理、应用错误域、执行器重载、通用 Manifest 导入、AUTOSAR DDS 协议及跨设备排重。
