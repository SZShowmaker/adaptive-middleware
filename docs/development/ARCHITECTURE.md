# 架构与源码入口

本仓库有两个阶段：开发时把工程模型生成 AmwKit；运行时将公共 CM 和选定绑定链接进业务进程。配置网页、Python、Java 和 Gen 不参与应用运行。

## 1. 职责与交付边界

| 层 | 职责 | 主要位置 |
|---|---|---|
| 工程模型 | 类型、服务、App、连接、实例、部署；格式与语义检查 | `schemas/`、`tools/amw_tool/model.py` |
| 服务交换 | R25-11 ARXML 的类型、端口、SOME/IP 部署与 AMW-1 扩展。导入先解析引用，再校验 JSON 模型，重新投影核对冗余值。仅开发工具使用 | `tools/amw_tool/arxml.py`、[交换范围](../project-guide/ARXML.md) |
| 配置工具 | CLI/GUI 共用模型、默认值与生成；界面负责编辑交互 | `tools/amw_tool/`、`ui/` |
| 代码生成与打包 | App 接口、端点、编码、配置、依赖、清单与手册 | `tools/amw_tool/generate.py`、`someip_generate.py`、`tools/package/` |
| 公共 CM | 有界队列、线程、生命周期、Result、统计 | `include/amw/cm/`、`src/` |
| 协议绑定 | Writer/Reader 创建与释放、发现匹配、收发与协议策略 | `src/fastdds_binding.cpp`、`src/fastdds_binary.cpp`、`src/vsomeip_binding.cpp` |
| 依赖来源 | 独立 build-kit 构建 SDK；本地配置引用安装产物 | `config.example.json`、`cmake/` |

[组件关系 SVG](../diagrams/component-map.svg)可放大查看：

![开发依赖与运行路径](../diagrams/component-map.png)

`NetworkBinding` 是 CM 与协议实现的边界。公共 CM 和业务 DTO 不要求应用操作 DDS 实体，但最终程序仍链接对应通信库。没有单独的 CM 转发守护进程；vSomeIP 的 routing manager 属于该协议自身的职责。

## 2. 三条生成与数据路径

![生成到交付](../diagrams/generation-flow.png)

| 模式 | 生成内容 | 运行路径 |
|---|---|---|
| Fast DDS binary（默认） | App 端点与配置；`generated/endpoints/` 按 App 独立编译 | 应用字节 → CM 队列 → 公共固定 BytesV1 → SHM/UDP |
| Fast DDS typed | DTO、IDL、Gen 类型支持、转换和 App 接口 | DTO → CM 队列 → DDS 类型转换/序列化 → SHM/UDP |
| vSomeIP | DTO、SOME/IP 编码、数字标识和配置 | DTO → CM 队列 → SOME/IP 载荷 → 绑定传输 |

Raw 只生成 `apps.hpp` 与各 App 的端点/QoS 文件，不保留空的 `apps.cpp`、`types.hpp`、`qos.hpp`。不生成业务 DTO、IDL、TypeObject 或递归转换；详细类型库仍参与工程设计与引用检查。固定字节类型支持由运行库维护，应用负责业务编解码。仅支持 XCDR1，无 key、无 Data-sharing；默认载荷上限 1MiB，可配 1 字节至 16 MiB，历史内存默认 dynamic_reusable。

typed/vSomeIP 的 `types.hpp` 集中定义版本化类型和无版本公开别名，嵌套字段及 App 签名使用别名；模型拒绝同一类型 ID 的多版本和生成名称冲突。版本仍属于配置和线上身份，别名不自动提供协议兼容。

整个工程选择一个绑定，不自动桥接 Fast DDS 与 vSomeIP。更换绑定或载荷模式后，应用适配并重新编译。

## 3. 类型、服务、App 与实例

类型定义完整消息；服务组织 Event，SOME/IP 可附加同步方法并把事件声明为 Field 通知；App 定义提供和订阅的逻辑端口；部署实例确定本次运行身份以及具体输入来源。两个实例可以使用同一类型，但路由并不因此合并。

DDS Topic 映射为 `amw/v1/<service>/<version>/<instance>/<event-id>`，其中 instance 是部署 `provides` 指定的服务实例名。实际端点键与线上标识以 `metadata/routes.json` 为准。SOME/IP 使用显式服务、实例、Event 和 Eventgroup 数字标识，见 [配置指南](../project-guide/SOMEIP.md)。

### 可选服务接口

[service_model.py](../../tools/amw_tool/service_model.py) 将接口声明和部署信息投影到既有校验及路由逻辑。源快照保留分离的契约。每个需求端口静态指向一个提供端口，逻辑实例名与协议数字标识分别保存。[ara_generate.py](../../tools/amw_tool/ara_generate.py) 生成实例解析表和按端口构造的 App 适配器。[兼容层](../../tools/amw_tool/templates/ara_runtime.h) 管理服务会话和通知，复用 Runtime 与 NetworkBinding。绑定的 Topic、载荷、SD 与 QoS 不因开关而改变。

同一需求端口的查找和 Proxy 共用弱引用索引的会话。每个 Proxy 单独缓存样本并跟踪借出计数，退订清空待取队列，旧样本释放后才归还配额。提供端按进程内逻辑实例名防重复。线程、缓存和多端口限制见 [兼容接口手册](../app-guide/ARA_COM.md)。

## 4. 生命周期与资源

每个 Runtime 创建自己的绑定；Fast DDS 每个 Runtime 有自己的 Participant，当前不在多个 Runtime 间自动复用。每个发布/订阅端点有独立有界队列与工作线程；慢回调被隔离，但端点增长会增加资源成本。

所有输入回调须在首次 start 前注册，首次启动尝试后配置冻结。setup 阶段软停会取消启动；软停后须完成 stop 才能重启。停止拒绝新样本、丢弃排队内容、等待执行中的任务并释放端点。应用回调内只请求停止，由外部拥有者完成 stop 和销毁。匹配查询保留端点引用后释放 CM 锁再进入绑定，避免反向加锁。

服务发现使用端点匹配数。事件订阅状态另查 Reader 的 ready()。Fast DDS 绑定在创建端点之前登记 Participant 前缀，按 Writer 句柄保存弱引用，销毁 Participant 时清理。查询在登记表锁外比对双向匹配列表中的端点句柄，避免把同一 Topic 上其他 Reader 的匹配当成当前 Reader 已就绪。外部 Writer 只能查本地发现状态，公共 CM 不接触 DDS 实体。

本地队列接纳、绑定写入、远端接收、业务处理是不同阶段。ACK、去重、会话隔离、重试、配置重放和租约由应用负责。详细语义以 [运行手册](../app-guide/RUNTIME.md) 为唯一操作参考。

### SOME/IP 服务调用

生成器按现有端口绑定方法。类型化包装经 Runtime 转发到 NetworkBinding，SDK 报文与请求关联保留在 [someip_rpc.hpp](../../src/someip_rpc.hpp)。先安装 Reader 和服务处理函数，再激活 SDK。首次订阅可收到 Field 缓存初值。输入端口的服务可用状态来自 SD，订阅匹配单独统计。

客户端按 Request ID 和操作关联回复，暂停服务时唤醒等待者。服务端使用有界队列和每个 Runtime 一个串行工作线程。Field 更新与通知串行化。停止时先取消等待，再等待活动调用和处理函数退出，最后关闭绑定。Reader 注册时绑定启动代次，入队和诊断均检查代次，避免重启前滞留的绑定回调影响新端点。

## 5. 配置到绑定

`dependencies.lock.json` 统一工具及通信 SDK 版本，仓库与生成包的 CMake/Python 读取相同版本源。

`qos.py` 维护 Fast DDS 参数目录、默认值、作用实体、schema 和生成映射。GUI 使用此目录构造表单；CLI/GUI 共用覆盖合并、范围及兼容性检查。分别输出有效策略快照和私有配置代码（binary 的 `endpoints/*_qos.hpp`、typed 的 `qos.hpp`），绑定工厂在创建 DDS 实体时应用。

SOME/IP 的模型、编码及 SDK 打包位于 `someip.py`、`someip_generate.py`、`vsomeip_binding.cpp` 和 `ui/someip.js`。DDS QoS 不适用于 vSomeIP，公共队列仍然存在。

配置编译进代码；可选 `NetworkOptions` 仅覆盖启动 IPv4 网卡与初始发现对端，不覆盖 Domain、路由、QoS，也不支持热更新。

## 6. 构建、依赖与手册

`cmake/AmwRuntime.cmake` 统一仓库及生成包 targets。AmwKit 用 `amw::app` 传递依赖，`amw_deploy` 部署运行库。一个 CMake 构建只接一份工程契约，可有多个应用目标。

Fast DDS 交付只包含通信。vSomeIP 另含独立 log/time/TinyXML-2；日志只在显式初始化时读取 XML，输出终端，无热更新。根仓库可通过 `AMW_BUILD_CM=OFF` 单独构建基础模块。

`docs/app-guide/` 原样复制到 `guide/`，清单由 `GUIDE_FILES` 定义。增加随包页面须同步清单、逐字节交付测试和示例构建。项目专用接口清单从生成代码/metadata 查询，不写入通用手册。

下一步：[构建](BUILD.md) → [验证](TESTING.md) → [提交](CONTRIBUTING.md)。产品边界见 [要求](REQUIREMENTS.md)，规范差距见 [CM 评估](CM_GAP_ASSESSMENT.md)。

## 可选服务接口

`service_model.py` 生成服务视图，`ara_policy.py` 校验部署版本、发送间隔和发现组。生成器按入选顺序生成候选端口表。兼容 Proxy 按需求端口共享会话，每次比较服务句柄集合，保留离线会话等待重新匹配。排重键包含绑定网络范围、服务、提供实例及主版本。Linux 抽象套接字由 Skeleton 持有，启动失败与停止时释放。

兼容 Proxy 在锁内取得处理器快照和分发权，释放互斥锁后执行用户代码。服务状态和各订阅独立记录分发线程，退出或抛异常时归还分发权。所有订阅类型与查找任务共享线程局部回调深度，回调内不等待其他分发线程。轮询遇到忙碌的订阅会保留通知标记，下轮再检查。两种取样接口共享同一分发逻辑，扩展接口保留本次未取到样本的原因。各通知独立捕获异常，接收通知失败时按单调时钟退避。退订或更换处理器会改变通知版本，旧回调结束时不能为新订阅或新处理器安排重试。外部控制线程注销时等待对应分发完成，停止查找时等待工作线程退出。业务约定见[回调与并发取样](../app-guide/ARA_COM.md#回调与并发取样)。

`ServiceBinding` 是 NetworkBinding 的可选 RPC 扩展，保留原绑定虚函数表。Runtime 使用同一个在途计数保护方法调用和轮询分发，关闭时先取消等待，再排空调用和工作线程。vSomeIP 绑定集中维护有界请求队列和每操作发送时间。普通 App 只启用原有顺序处理。Fast DDS 保持原有发布和订阅路径。兼容层的事件发送间隔以入队为界。实现定位和未覆盖范围见 [条款记录](CM_TRACEABILITY.json)。

## Binary 与只读监控

`codec.py` 生成普通 C++ 类型和逐字段编解码。对象接口组合字节接口，两者共享 CM 和 BytesV1。业务会话仍归应用。

`monitor_generate.py` 按输出生成观察路由和字段访问代码。独立程序使用对应 NetworkBinding 和 Runtime，只注册订阅。Web 服务 `live.py` 在私有目录构建同一目标，接收按通道输出的 JSON，合并最新样本。页面只保留有限的趋势点。
