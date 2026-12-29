# CM 应用开发手册

适用于 Adaptive Middleware 0.2.x 的完整 AmwKit。本手册原样随所有工程交付，不按 App 改写。先确认包的绑定与载荷模式，再使用对应示例；自定义工程的类名和成员以生成头文件为准。

## 按接入顺序阅读

1. [集成与三平台构建](INTEGRATION.md)：CMake、编译器、运行依赖和部署。
2. [公共接口](API.md)：查找 App、选择实例、注册回调、启动和发布。
3. 按模式阅读：[Fast DDS binary](BINARY.md)、[DDS QoS 影响](QOS.md)或 [SOME/IP](SOMEIP.md)。
4. [运行语义](RUNTIME.md)：所有权、队列、线程、停止和可靠性。
5. [应用排错](TROUBLESHOOTING.md)：定位构建、启动、匹配和运行问题。

| 模式 | 应用对象 | 固定示例 |
|---|---|---|
| Fast DDS binary（默认） | `amw::cm::Bytes`，AMW1 和 PCB1 另有结构体接口 | binary_demo 契约，`examples/binary.cpp` |
| Fast DDS typed | 生成 DTO，无版本公开别名 | demo 契约，`examples/publisher.cpp`、`subscriber.cpp` |
| vSomeIP | 生成 DTO，无版本公开别名 | demo 契约，同上；另有 `examples/logging.cpp` |

Fast DDS 包不提供 AMW 日志/时间。vSomeIP 需要这些功能时阅读 [日志与时间工具](LOGGING.md)。三种模式共享生命周期和 CMake 入口，binary 与类型化接口不能直接互换。

## 这份手册与当前生成包怎样配合

手册可以单独阅读，但不会替你列出某个工程的接口清单。请结合完整生成目录中的以下文件：

| 文件 | 用它查什么 |
|---|---|
| `generated/apps.hpp` | 本工程有哪些 App 类、发布成员和 `on_...` 回调注册函数。 |
| `generated/types.hpp` | 仅 typed/vSomeIP 提供业务结构体、枚举；binary 的 apps.hpp 直接引入公共 Bytes。 |
| `metadata/model.resolved.json` | 生成时的源配置快照（省略的 QoS 默认值见有效策略快照）：App、部署实例、字段说明/单位/边界、策略和网络配置。 |
| `metadata/service-model.json` | 仅在启用 [ara::com 兼容接口](ARA_COM.md) 时提供，记录服务、提供和需求实例映射。 |
| `metadata/routes.json` | 各实例的端点键、DDS Topic 或 SOME/IP 标识、输入来源对应的消息路由及最终策略。 |
| `metadata/someip-contract.json` | SOME/IP 外部接口标识和载荷布局（选择 vSomeIP 时）。 |
| `metadata/qos.effective.json` | Fast DDS 的每个实例、端点的完整有效 QoS，以及默认值目录版本和警告。 |
| `generation-manifest.json` | 依赖和工具版本、模型摘要、各文件摘要，包括随包手册与示例。 |

**交付整个 AmwKit 文件夹即可。** 公共运行库源码、三平台所选通信组件 SDK、构建入口和本手册均在包内，不再需要另行交付中间件安装包。应用只需准备匹配的 C++17 工具链与 CMake。

## 先记住的使用约定

1. 业务通常只需包含 `apps.hpp`，使用 `amw_generated` 的类型和 App 类；无须自己创建 DDS Participant、DataWriter 或 DataReader。
2. 先构造 App，再注册全部已配置输入的回调，最后调用 `runtime.start()` 并检查结果。
3. `try_publish()` 成功表示本地队列接纳了消息，不能据此认为对方已经收到或处理完成。
4. 接收回调在中间件工作线程执行。不同订阅可能并发；业务共享状态需要自己同步。
5. 在外部控制线程停止 App；回调里需要停止时调用 `request_stop()`。不要在自己的回调中销毁 App。
6. 网络、路由和策略已经编译进代码。修改旁边的 JSON 文件不会改变已编译程序；应修改源配置、重新生成和编译。

## 示例的适用范围

[examples/publisher.cpp](examples/publisher.cpp) 和 [examples/subscriber.cpp](examples/subscriber.cpp) 是固定示例，使用中间件仓库自带的 **demo 契约**：`producer`、`consumer`、`demo.Frame`、`demo.Health`。它们不按生成包中的 App 自动变换名称，也不会自动加入业务构建。

`examples/binary.cpp` 是 binary_demo 三 App 字节示例，构建方法见 [BINARY](BINARY.md)。

如果拿到的是自定义契约，先按手册理解流程，再使用自己的类名、实例名、消息类型和端口名编写业务代码。示例中的字段值没有替你的业务定义坐标系、物理单位或算法语义。

## 维护规则

手册源文件在中间件仓库 `docs/app-guide/`。不要在生成包里维护自己的修改；下次生成会检查这些文件是否被手改，发现不一致会拒绝覆盖。需要项目补充说明时，放在生成目录之外。

消息字段或 App 名变化通常只需要更新配置和业务代码，不需要改通用手册。公共 API、生命周期、错误语义、构建或交付方式变化时，应修订手册版本并验证示例；重新生成后，各工程得到同一份新手册。旧生成包不会因仓库更新而被自动改写。

默认接口为 `amw::cm`。可选的 [ara::com 兼容接口](ARA_COM.md) 提供服务级 Proxy、Skeleton 和部分 Core 类型，未验证完整 AP 符合性。当前以静态配置的发布订阅为主，vSomeIP 另支持 [同步 Method 和 Field](SOMEIP.md)。尚无动态选源、配置热加载或零拷贝保证。

## 独立观察程序

在完整 AmwKit 根目录执行以下命令，使用与交付包匹配的 C++17 工具链和 CMake 3.22+。

```bash
cmake -S . -B ../observer-build -DCMAKE_BUILD_TYPE=Release
cmake --build ../observer-build --target amw_monitor --config Release --parallel 3
../observer-build/amw_monitor --seconds 10
```

多配置生成器到 Release 子目录寻找程序。可重复使用 `--only` 选择 `metadata/monitor.json` 中的 key。SOME/IP 先启动路由管理器，多主机用 `--host` 指定本机。输出每条通道的 JSON 统计和最新样本，Raw 只显示字节。匹配数为零时检查网卡、绑定和发布方。观察程序只订阅，DDS 使用 best effort 和 volatile。
