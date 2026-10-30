# 准备环境并生成第一份 AmwKit

本指南面向维护工程配置的人员，生成环境以 Linux 为主。应用开发者拿到完整 AmwKit 后直接阅读 [应用集成](../app-guide/INTEGRATION.md)，不需要安装本仓库的 Python 或代码生成器。

## 1. 准备工具与通信 SDK

需要 Git、Python 3.10+（含 venv/pip）和浏览器。SDK 由独立的 fastdds-build-kit、vsomeip-build-kit 或团队提供，本仓库不下载或编译这些第三方源码。

| 模式 | 生成需要的外部依赖 |
|---|---|
| Fast DDS binary（默认） | Fast DDS 3.6.2.0、Fast CDR 2.3.6 及其依赖的三平台 SDK，不调用 Java/Gen。 |
| Fast DDS typed | 同上，另需 JDK 17、Fast DDS-Gen 4.3.0 和开发机 C/C++ 预处理器。 |
| vSomeIP | vSomeIP 3.6.4 三平台 SDK，不需要 DDS、Java 或 Gen。 |

所选组件均须提供 Linux x64、ARM64 Linux、Windows x64 的完整安装产物，含头文件、库、CMake 配置和许可。生成机不需要 ARM 或 Windows 编译器。SDK 的额外运行依赖也须完整提供，详见 [依赖维护](../development/DEPENDENCIES.md)。

## 2. 配置本机路径

clone 后进入 **仓库根目录**执行：

```bash
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
test -e config.local.json || cp config.example.json config.local.json
```

编辑 `config.local.json`，把 [完整配置模板](../../config.example.json) 中的占位路径改为实际路径：Fast DDS 使用 `delivery_sdks`，vSomeIP 使用 `vsomeip_delivery_sdks`；typed 还使用 `generator_jar` 和 `java`。不用的组件配置可以移除；需要哪种组件就准备该组件的三平台 SDK。已有个人配置不覆盖，不提交 Git。

CLI 默认读取仓库根目录的 `config.local.json`；也可用 `--config` 指定其他文件。相对 SDK/JAR 路径按该配置文件所在目录解析。

## 3. 校验、生成与打开界面

保持虚拟环境已激活，在仓库根目录执行：

```bash
./amw validate --project examples/binary/project.cm.json
./amw generate --project examples/binary/project.cm.json
./amw gui --project examples/binary/project.cm.json
```

预期得到 `out/delivery/binary_demo/AmwKit/`，包含代码、运行库源码、三平台 SDK、手册、清单和 `binary_demo.amw.json`。GUI 终端显示 `http://127.0.0.1:8765` 后用浏览器打开，Ctrl+C 停止服务。端口占用时加 `--port 8766`。

不传 `--project` 时加载的是显式 typed 的 demo，需要 Java/Gen。`./amw doctor` 检查 Fast DDS SDK 和 Gen，即使准备使用 binary 也会检查 Gen；binary 生成本身不要求它。

SOME/IP 可执行 `./amw doctor --binding vsomeip`，然后按 [SOME/IP 指南](SOMEIP.md) 生成。缺少 SDK、类型校验失败或已有输出被手改时，不会发布不完整包；不要删除清单绕过保护。

## 4. 常见启动问题

| 现象 | 处理 |
|---|---|
| 找不到 jsonschema / Python | 激活 `.venv`，核对 Python 版本并安装 requirements.txt。 |
| 找不到 config.local.json | 复制模板并填写真实 SDK 路径；或通过 `--config` 指定已有文件。 |
| SDK 缺失、版本或架构错误 | 为所选组件补齐三套匹配 SDK，不混用平台库或只修改版本声明。 |
| 找不到 Java / JAR / 预处理器 | typed 要求完整生成环境，核对实际配置；binary 不调用 Gen。 |
| Permission denied | 检查脚本执行位及输出目录写权限，Windows 使用 PowerShell 入口。 |
| 动态库或 ABI 错误 | 核对 SDK 及工具链的系统兼容性，生成通过不代表目标程序已运行。 |

## 5. 编译应用与下一步

编译需要 CMake 3.22+、make/Ninja 与匹配 SDK 的 C++17 编译器：Linux x64 的基线 GNU 11.x、ARM64 GNU 9.x、Windows MSVC 19.x Release /MD。工具链不包含在 AmwKit 中；ARM 必须在 CMake 配置时指定 `AMW_TOOLCHAIN_ROOT`，可选编译器前缀和 sysroot。

Windows 原生生成需要自行准备 Python/jsonschema、所需生成工具与本地配置，入口为 `.\amw.ps1`；该完整生成链尚未验收。Windows 消费已生成包的 C++ 构建是独立能力，见 [支持范围](../reference/SUPPORT.md)。

下一步：[配置工程](GUI.md) → [保存与交付](DELIVERY.md)；维护依赖的人员阅读 [依赖指南](../development/DEPENDENCIES.md)。
