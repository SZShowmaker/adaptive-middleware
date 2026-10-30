# 外部 SDK 与生成工具维护

本仓库消费独立 build-kit 或团队提供的已编译 SDK，不携带企业 SDK、工具链或个人安装目录。普通配置人员先按 [环境准备](../project-guide/START.md) 安装 Python 依赖并填写本地配置。

## 1. 依赖来源与版本

Fast DDS 3.6.2.0、Fast CDR 2.3.6、foonathan_memory 及对应依赖由 fastdds-build-kit 提供；vSomeIP 3.6.4 由 vsomeip-build-kit 提供。生成时按所选绑定收集三平台安装产物，不复制两个 build-kit 的源码。

Fast DDS typed 另调用 Gen 4.3.0 和 Java 17；binary 与 vSomeIP 不调用 Gen。`dependencies.lock.json` 记录依赖基线，实际打包还检查 SDK 的版本、架构、CMake 文件与许可。

## 2. 本地配置与路径

在仓库根目录执行（保留已有配置）：

```bash
test -e config.local.json || cp config.example.json config.local.json
```

编辑 [完整模板](../../config.example.json) 的占位值。默认读取 `config.local.json`，也可通过 `--config` 显式选择。Fast DDS 用 `delivery_sdks`，vSomeIP 用 `vsomeip_delivery_sdks`；每个组件都包括 linux-x64、linux-arm64 和 windows-x64。

`compiler_id/compiler_major` 声明对应 SDK 的工具链要求。主版本匹配不能替代 ABI/sysroot 验证，不要通过改声明绕过不兼容。`extra_files` 将额外运行依赖及许可复制到 SDK 相对路径，不能覆盖已有文件。相对来源路径以配置文件所在目录为基准，`~` 按当前用户展开。

typed 的 `generator_jar` 和 `java` 指向 Gen/JDK；可选 `preprocessor` 指向可执行预处理包装工具，其调用约定是输入 IDL 路径和输出路径。未设置时使用 Gen 自身的预处理机制。

个人配置、SDK 下载与验证产物放在被忽略的位置或仓库外。工具链本体不放进 AmwKit；ARM 在应用构建时显式传 `AMW_TOOLCHAIN_ROOT`，见 [构建指南](BUILD.md)。

## 3. 检查并更新依赖

前提：配置指向完整安装产物，维护机已激活 Python 虚拟环境。仓库根目录执行：

```bash
./amw doctor --config config.local.json
./amw doctor --binding vsomeip --config config.local.json
./amw generate --config config.local.json --project examples/binary/project.cm.json --output out/verification/sdk-review/AmwKit
```

上面两个 doctor 分别要求对应组件；Fast DDS doctor 还要求 Gen。只维护一种组件时仅运行对应检查。生成 binary 可直接使用最后一条命令，不因缺少 Gen 而失败。

更新 SDK 后按 [验证指南](TESTING.md) 检查相关模式、编译平台和实际运行。doctor 不递归核查所有 ELF/DLL 间接依赖，需在部署目录检查依赖加载、许可和 ABI。失败时恢复已验证的 SDK 配置，保留日志，不混拷同名库。

已有 AmwKit 不会随 SDK 路径变更自动更新，应重新生成完整包。生成清单记录工具、模型与文件摘要；发布前审查包内是否包含不应分享的业务定义或构建信息。

## 4. 默认值与协议参数

通信默认值属于生成契约的一部分，变更需要评审既有工程及收发双方的影响。不能仅因为 GUI 能保存某参数就宣称绑定已经支持它。

## 5. 维护 QoS 参数目录

`tools/amw_tool/qos.py` 维护字段类型、默认值、支持条件和 C++ 映射，GUI 使用同一目录。修改后在已准备 Python/jsonschema 的仓库根目录执行：

```bash
PYTHONPATH=tools python3 tools/update_qos_schema.py
PYTHONPATH=tools python3 tools/update_qos_schema.py --check
python3 -m unittest discover -s tests -p 'test_qos.py'
```

增加字段前核对 SDK 公共接口，生成后编译，并补充必要的行为验证。默认值变化更新目录版本，明确升级方式。
