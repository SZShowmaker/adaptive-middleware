# Adaptive Middleware

C++17 通信中间件及可视化工程工具。配置人员定义类型、App、输入输出和部署，生成一份 **AmwKit/**；各应用开发者集成同一份包，使用其中属于自己 App 的接口。

当前版本为 0.2.0。整个工程选择一个通信组件：Fast DDS 或 vSomeIP。Fast DDS 默认传输二进制字节，新建工程使用 AMW Binary V1，可选 PCB1 或 Raw；显式 typed 模式和 vSomeIP 提供生成的业务类型接口。公共 CM 管理端点、队列、线程、启停和统计，不提供业务处理确认。

使用前按 [环境准备](docs/project-guide/START.md) 安装 Python 依赖、取得所选组件的三平台 SDK，并填写忽略的 `config.local.json`。然后在仓库根目录、已激活的 Python 环境中启动：

```bash
./amw gui
```

终端显示地址后用浏览器打开。默认加载 typed demo，需要 Java/Gen；binary 可用 `./amw gui --project examples/binary/project.cm.json` 启动，不调用 Gen。编译应用另需匹配的 C++ 工具链。

## 按职责开始阅读

| 阅读路线 | 顺序与目标 |
|---|---|
| **工程配置人员** | [启动环境](docs/project-guide/START.md) → [配置工程](docs/project-guide/GUI.md) → [生成与交付](docs/project-guide/DELIVERY.md)。得到可保存的源配置和完整 AmwKit。 |
| **应用开发工程师** | [随包手册](docs/app-guide/README.md) → [集成构建](docs/app-guide/INTEGRATION.md) → [接口](docs/app-guide/API.md) → [运行语义](docs/app-guide/RUNTIME.md)。完成应用接入和部署。 |
| **中间件维护人员** | [架构与源码入口](docs/development/ARCHITECTURE.md) → [构建](docs/development/BUILD.md) → [验证](docs/development/TESTING.md) → [协作与提交](docs/development/CONTRIBUTING.md)。修改和交付中间件自身。 |

[完整文档导航](docs/README.md)包含配置参考和排错入口；[支持范围](docs/reference/SUPPORT.md)区分实现能力、已验证环境和未验证项。开发接手先读 [AGENTS.md](AGENTS.md) 与 [当前开发基线](DEVELOPMENT_CONTEXT.md)。

## 从配置到运行

![配置、生成、编译和交付](docs/diagrams/generation-flow.png)

[查看 SVG](docs/diagrams/generation-flow.svg)

每份 AmwKit 包含生成接口、公共运行库源码、所选组件的 Linux x64 / ARM64 Linux / Windows x64 SDK、CMake、配置快照和通用手册。根目录的 `<工程ID>.amw.json` 可在 GUI 中打开。应用源码和构建目录放在包外，运行环境只部署编译后的程序及其运行依赖。

| 通信模式 | 应用收发对象 | 业务编码 | AMW 日志/时间 |
|---|---|---|---|
| Fast DDS binary（默认） | `amw::cm::Bytes` | 按 codec 生成结构体接口或使用 Raw，CM 使用固定 DDS 字节类型 | 不交付 |
| Fast DDS typed | 生成的结构体/枚举 | 生成的转换与 DDS 类型支持 | 不交付 |
| vSomeIP | 生成的结构体/枚举 | 生成的 SOME/IP 载荷编码，支持 Event、同步 Method 和 Field | 随包提供 |

三种模式共用 CM 生命周期和 `amw::app` 构建入口，但切换字节/类型化接口需要应用适配。不同协议之间没有自动桥接。typed/vSomeIP 使用无版本号类型别名；每个类型 ID 在工程内只允许一个版本。

在仓库根目录生成默认二进制模式的完整示例：

```bash
./amw validate --project examples/binary/project.cm.json
./amw generate --project examples/binary/project.cm.json
```

结果在 `out/delivery/binary_demo/AmwKit/`。不传 `--project` 时 CLI 加载的是显式 typed 的 `examples/demo/project.cm.json`，不是二进制示例。

vSomeIP 的 [服务发现、Method 和 Field 示例](docs/project-guide/SOMEIP.md#method-与-field)包含类型化请求应答和可读写状态。

vSomeIP 支持[配置载荷编码](docs/project-guide/SOMEIP.md#配置载荷编码)和同传输事件分组。启用服务模型后可[导入导出 R25-11 ARXML 子集](docs/project-guide/ARXML.md)。

默认使用 `amw::cm`。工作台“服务模型”可选生成 [ara::com 兼容接口](docs/project-guide/ARA_COM.md)，包含服务级 Proxy、Skeleton、方法调度、发送间隔与按版本筛选的发现组。默认关闭，已有 PCB1 工程可保留原有 App 与载荷。见 [R25-11 条款追溯](docs/development/CM_TRACEABILITY.json)。只覆盖 R25-11 部分源码接口，未验证完整 AP 符合性。评估边界见 [CM 差距评估](docs/development/CM_GAP_ASSESSMENT.md)。

从工程 JSON [监控通信](docs/project-guide/MONITOR.md)，可在工作台打开独立窗口，或单独构建和运行交付包中的 `amw_monitor`。
