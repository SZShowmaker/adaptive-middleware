# 使用 ara::com 兼容接口

需要 C++17、CMake 3.22+ 和启用 `project.ara_com` 的完整 AmwKit。确认包内有 `metadata/service-model.json`。本接口参考 [AUTOSAR R25-11 Communication Management](https://www.autosar.org/fileadmin/standards/R25-11/AP/AUTOSAR_AP_SWS_CommunicationManagement.pdf)，仅提供部分源码接口。不要与另一套 ARA 运行库混用。

## 运行固定示例

仅适用于 `ara_demo` 示例包，使用 Linux x64 和允许本机通信的隔离环境。关闭同名实例，在 AmwKit 的父目录执行以下命令。完整客户端见 [ara.cpp](examples/ara.cpp)，服务端使用 [publisher.cpp](examples/publisher.cpp) 的原有 App 接口。

```bash
cmake -S AmwKit/guide/examples -B build-ara -DAMW_GENERATED_DIR="$PWD/AmwKit" -DCMAKE_BUILD_TYPE=Release
cmake --build build-ara --parallel 4
./build-ara/guide_publisher camera_front 500 &
publisher=$!
sleep 1
./build-ara/guide_ara
wait "$publisher"
```

正常时客户端输出 `check 42` 和至少一个帧号，发布端约 10 秒后退出。若服务离线，先检查 [SOME/IP 路由宿主](SOMEIP.md) 是否已启动、实例是否重复，再启动客户端。若查找成功却收不到数据，检查订阅结果、来源的发送状态和是否仍持有样本。

## 接入自己的工程

1. 沿用 [集成步骤](INTEGRATION.md) 中的 `amw::app` 和 `amw_deploy`。查看 `metadata/service-model.json` 的 interfaces、provided_instances 和 required_instances。接口名按点分段，小写目录和文件名加 `_proxy.h` 或 `_skeleton.h`，从 generated 的相对路径包含。C++ 命名空间保留原大小写，末级服务名生成 `proxy::<服务名>Proxy` 和 `skeleton::<服务名>Skeleton`。消息继续使用 AMW 生成的业务类型。
2. 服务端用提供端口的 `ara::core::InstanceSpecifier` 构造 Skeleton。若有方法，派生并覆盖生成的纯虚函数，返回 `ara::core::Future<方法名Output>`。先对每个 Field 调用 `Update` 设置初值，再检查 `OfferService()` 的结果。事件可用 `Send(value)`，或 `Allocate()` 后移动给 Send。成功表示进入 AMW 发送队列，详见 [运行语义](RUNTIME.md)。
3. 客户端用需求端口的 specifier 查找，格式为 `部署实例ID/端口ID`。`<ara/com/runtime.h>` 的 `ara::com::runtime::ResolveInstanceIDs` 返回已配置的逻辑实例标识。多个本地端口指向同一实例时按标识查找会报歧义，请直接用端口路径。FindService 启动通信后最多轮询约 500 ms，成功且集合为空表示暂时离线，配置或启动错误用 `Error().Message()` 查看。
4. 持续查找用 `StartFindService(handler, specifier)`，保留返回的查找句柄，结束时调用 `StopFindService(handle)`。回调接收服务句柄集合和查找句柄，首次报告当前状态，以后报告观察到的变化。用集合中的服务句柄构造 Proxy。同一需求端口共享会话，各 Proxy 单独管理订阅。释放查找任务、服务句柄、Proxy 和在途调用后会话才可关闭。
5. 在已映射的事件或 Field 上调用 `Subscribe(n)`，n 在 1 到该端点 queue_samples 之间。改变配额前先 Unsubscribe。用 `GetSubscriptionState()` 查询状态，也可注册 `SetSubscriptionStateChangeHandler`。使用 `SetReceiveHandler` 接收合并通知或直接轮询 `GetNewSamples(handler, limit)`。回调收到只可移动的 `SamplePtr<const T>`，析构或 Reset 后归还名额。检查返回的实际取样数，配额耗尽时返回 0。
6. vSomeIP 方法通过同名成员调用，Field 用 Get、可选 Set 及通知。用 Future 的 GetResult 检查结果，get 在调用失败时抛异常。客户端每会话最多 64 个并发调用，底层请求超时为 2 秒。异步任务基于 std::async，最后一个 Future 的析构可能等待任务结束。服务端方法需及时完成，避免阻塞分发和停机。
7. 退出前注销通知、退订并停止查找。由控制线程调用 StopOfferService，在派生类资源销毁前完成。不要在方法内部启停服务，也不要在回调中销毁所属对象或等待停止线程。重新提供服务前重新设置所需的 Field 初值，远端 Set 不回写 Skeleton 本地初值。

## Fast DDS 订阅与首帧

同进程测试中，先订阅目标事件，等该事件的 `GetSubscriptionState()` 返回 `kSubscribed` 再让 Skeleton 发送首帧。等待应设置业务超时。仅凭 FindService 返回句柄，无法判断该事件是否已完成匹配。

对于同一 AMW 绑定内的本地端点，Reader 发现 Writer 后还要确认该 Writer 已匹配当前 Reader，期间状态为 `kSubscriptionPending`。已有其他订阅者也要单独检查新 Reader。提供端重启后同样需要等待。

对于跨进程或外部 Writer，Proxy 只能观察本地 Reader 的匹配状态。一次性发送的重要数据需要业务握手及接收确认。best effort、volatile 不会为晚匹配的订阅者补发首帧，固定延时也不能保证交付。

## 资源与兼容边界

- 每个 Proxy 和每个持续查找各有一个轮询线程，约每 10 ms 检查一次。短暂变化可能被合并。同一 Proxy 的通知串行处理，耗时操作应交给业务线程。
- 底层 Reader 和订阅随端口会话建立。Unsubscribe 清除本地待取样本，底层端点保持运行。Field 可能重放最近值，应用已持有的样本继续占用配额。每个订阅另有最多 n 条待取缓存，满时丢最旧项。该缓存及业务持有的样本独立于 CM 队列字节预算，需按最大消息大小另外估算内存。Allocate 使用堆分配，无零拷贝承诺。
- Fast DDS typed、AMW1、PCB1 支持 Event，匹配任一所选 Reader 即认为服务在线。Raw 无类型化接口。vSomeIP 使用已配置的服务可用性，同一应用实例同时只启动一个本地端口会话，避免同名 App 重复启动。只支持静态来源和带通知的服务。
- 仅提供本页涉及的 Core 子集，错误数值沿用 AMW。范围不含标准错误域、完整调度模式、ARXML 导入导出、AUTOSAR DDS 协议或跨进程唯一性保证。
