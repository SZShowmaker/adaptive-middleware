# 文档导航

文档按三种职责组织。先走完自己的一条路线，遇到具体参数再查参考文档，不必按目录逐份阅读。

## 路线一：工程配置人员

目标：定义通信关系，保存可复现的源工程，交付一份完整 AmwKit。

1. [启动环境](project-guide/START.md)：Python 与外部 SDK 准备、首次启动、编译前提。
2. [配置工程](project-guide/GUI.md)：工程菜单、数据流总览、应用消息表、类型搜索、部署实例和保存。
3. 按项目组件配置通信：[Fast DDS 与 QoS](project-guide/FAST_DDS.md)或 [SOME/IP](project-guide/SOMEIP.md)，需要请求应答或可读写状态时看 [Method 与 Field](project-guide/SOMEIP.md#method-与-field)。
4. 可选 [服务模型和 ara::com 接口](project-guide/ARA_COM.md)，配置 Event、Method、Field、发送间隔和版本发现组。取样状态、通知异常重试和线程规则见[回调与并发取样](app-guide/ARA_COM.md#回调与并发取样)。vSomeIP 服务工程还可[选择载荷编码](project-guide/SOMEIP.md#配置载荷编码)和[交换 ARXML](project-guide/ARXML.md)。
5. [生成与交付](project-guide/DELIVERY.md)：区分源配置、草稿、快照和交付包，交给应用团队。

[通信监控](project-guide/MONITOR.md)说明如何订阅工程消息、查看字段和独立运行。

按需查询：[类型与工程 JSON](reference/JSON.md)、[CLI 参数](reference/CLI.md)、[配置与生成排错](project-guide/TROUBLESHOOTING.md)。

## 路线二：应用开发工程师

目标：拿到 AmwKit 后，完成接入、构建、运行和故障定位。

1. [应用手册入口](app-guide/README.md)：确认组件、载荷模式、接口位置和示例适用范围。
2. [集成与三平台构建](app-guide/INTEGRATION.md)：完整 CMake、工具链与部署步骤。
3. [应用接口](app-guide/API.md)：实例、发布、回调、Result、指标；binary 另读 [binary 目录与字节契约](app-guide/BINARY.md)，vSomeIP 另读 [服务发现、请求应答与载荷约定](app-guide/SOMEIP.md)。
4. 生成包包含 `metadata/service-model.json` 时可用 [Proxy 和 Skeleton](app-guide/ARA_COM.md)，发送前请区分[服务在线与事件订阅就绪](app-guide/ARA_COM.md#fast-dds-订阅与首帧)。
5. [运行语义](app-guide/RUNTIME.md)：线程、队列、启停、所有权与可靠性边界。
6. [应用排错](app-guide/TROUBLESHOOTING.md)：从编译、启动、匹配到收发及停止定位。

这条路线的全部文档与固定示例原样交付到 `AmwKit/guide/`，离开中间件仓库仍能阅读。不需要应用开发者先学习生成器内部实现。

## 路线三：中间件维护人员

目标：理解边界、定位源码、验证改动、维护依赖并提交。

1. [架构与源码入口](development/ARCHITECTURE.md)：模型、生成器、CM、绑定、打包的关系。
2. [构建](development/BUILD.md) → [验证方法](development/TESTING.md)：按模式构建，按修改范围选测试。
3. [依赖维护](development/DEPENDENCIES.md)：本地配置、外部 SDK、工具版本与更新。
4. [协作与提交](development/CONTRIBUTING.md)：公共源码、外部 SDK、个人配置、生成物的边界。

设计参考：[产品要求](development/REQUIREMENTS.md)、[CM 规范差距](development/CM_GAP_ASSESSMENT.md)、[可评估的优化方向](development/IMPROVEMENTS.md)、[工程评审：缺陷、风险与改进](development/REVIEW.md)。

[CM 压测和 SOME/IP 虚拟网络验证](development/TESTING.md#通信压力与服务恢复)覆盖并发启停、独立对端与服务恢复。

专项操作：[SOME/IP 板端到 Windows 验证](development/SOMEIP_BOARD_VALIDATION.md)、[图片维护](diagrams/README.md)。

## 共用参考与术语

[支持与验证范围](reference/SUPPORT.md)描述已经获得的证据和限制；[当前开发基线](../DEVELOPMENT_CONTEXT.md)供接手维护时快速定位。二者不替代具体操作指南，也不记录讨论过程。

| 术语 | 含义 |
|---|---|
| 工程 | 一组类型、服务、App、连接和部署配置，不等于一个可执行程序。 |
| 类型 | 消息字段定义。binary 中作为设计元数据，不能据此推断 C/C++ 内存布局。 |
| 服务 / Event | 服务将一组输出组织起来；Event 是其中一条完整可发布订阅消息。 |
| 输入/输出分组 | App 的逻辑端口名称，不是 UDP/TCP 数字端口。 |
| App / 实例 | App 定义通信接口；实例确定本次部署的身份和输入来源。 |
| AmwKit | 完整源码接入包，包含三平台 SDK；不是可直接跨平台运行的二进制。 |
| NetworkBinding | 公共 CM 与协议实现之间的边界。 |
| Gen | Fast DDS typed 模式使用的代码生成器；binary 和 vSomeIP 不调用它。 |

命令若未另行声明，均在中间件仓库根目录执行。`/path/to/...`、示例设备地址等均需换成本机实际值；应用手册明确使用应用工程或 AmwKit 作为工作目录。

[CM 条款追溯](development/CM_TRACEABILITY.json) 与 [条款状态说明](development/CM_GAP_ASSESSMENT.md#条款追溯) 覆盖 P4 至 P7 的适用边界和测试入口。

维护入口：[自动回归](development/TESTING.md#自动回归入口)；草稿持久化：[一致性与恢复](project-guide/GUI.md#草稿保存的一致性)。
