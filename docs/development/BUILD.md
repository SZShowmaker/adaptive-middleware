# 构建中间件与固定示例

本页面向维护者，命令均从仓库根目录执行。前提：已完成 [环境准备](../project-guide/START.md)，安装 CMake 3.22+、匹配 SDK 的 C++17 编译器和 make/Ninja。应用开发者拿到包后使用 [随包集成指南](../app-guide/INTEGRATION.md)。

## 1. Fast DDS binary

```bash
./amw generate --project examples/binary/project.cm.json
cmake -S examples/binary -B out/build/binary \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/binary_demo/AmwKit" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/binary --parallel 4
```

得到 `out/build/binary/binary_peer`，支持 platform、worker、observer 三个角色。它们是固定示例名，不是任意项目接口。多进程收发与重启验证命令见 [验证指南](TESTING.md#真实通信验证)。binary 不需要调用 Java/Gen。

## 2. Fast DDS typed 与 vSomeIP

以下两个工程使用同一组 demo App 名称，分别构建在独立目录：

```bash
./amw build --demo --project examples/demo/project.cm.json \
  --build-dir out/build/native --build-type Release
ctest --test-dir out/build/native --output-on-failure

./amw build --demo --project examples/someip/project.cm.json \
  --output out/delivery/someip_demo/AmwKit \
  --build-dir out/build/someip --build-type Release
ctest --test-dir out/build/someip --output-on-failure
```

产物包括通信库、`amw_producer`、`amw_consumer` 和测试程序。CTest 不等于两个真实设备已通信。Fast DDS 不含 AMW log/time targets，vSomeIP 包含这些基础模块。

自己的工程使用 `--project`、`--output`、`--build-dir`，不要加 `--demo`；build 只编译库和生成接口，不替应用编写 main。build 会重新生成，要只编译已有构建目录使用 `cmake --build`。

## 3. 固定手册示例

每种模式都能从生成包的 `guide/examples` 构建，避免用仓库手册掩盖遗漏的随包文件。下面是 typed demo 的完整命令：

```bash
cmake -S out/delivery/demo/AmwKit/guide/examples -B out/build/guide-typed \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/demo/AmwKit" -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/guide-typed --parallel 4
```

binary 使用 `out/delivery/binary_demo/AmwKit`，vSomeIP 使用 `out/delivery/someip_demo/AmwKit`，分别选新的构建目录。binary 目标为 `guide_binary`；typed/vSomeIP 为 `guide_publisher`、`guide_subscriber`，仅 vSomeIP 另有 `guide_logging`。运行参数见 [随包手册](../app-guide/INTEGRATION.md#5-编译随包固定示例)。

## 4. ARM64 与 Windows

ARM 使用同一示例源与生成包，独立构建目录，显式指定包内工具链文件：

```bash
cmake -S examples/binary -B out/build/binary-arm \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/binary_demo/AmwKit" \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/out/delivery/binary_demo/AmwKit/toolchains/aarch64-linux.cmake" \
  -DAMW_TOOLCHAIN_ROOT=/path/to/aarch64-toolchain \
  -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/binary-arm --parallel 4
```

将命令中的工具链占位路径换成实际目录；可配置 `-DAMW_TOOLCHAIN_ROOT=/path/to/toolchain`、`-DAMW_COMPILER_PREFIX=aarch64-none-linux-gnu` 和可选 `-DAMW_SYSROOT=...`。前缀不带结尾连字符，替换占位路径后使用。交叉编译不启动板端进程。

Windows 使用 Linux 已生成的完整包，在 VS 2022 x64 开发环境按 [应用构建步骤](../app-guide/INTEGRATION.md#3-windows-x64)编译。Windows 原生生成需要另外配置 Python 和所需工具。仓库维护脚本 `tools/build_windows.ps1` 读取已有包，参数见脚本 `param` 定义；不要把生成与编译混为一步。

## 5. 独立运行库与错误处理

根仓库 CMake 保留独立运行库构建；单独基础模块使用 `AMW_BUILD_CM=OFF`，应用消费基础模块见 [日志手册](../app-guide/LOGGING.md)。

维护者仍可在中间件仓库根目录独立验证基础库：

```bash
cmake -S . -B out/build/log-only \
  -DAMW_BUILD_CM=OFF -DAMW_BUILD_LOG_EXAMPLE=ON \
  -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/log-only --parallel 4
ctest --test-dir out/build/log-only --output-on-failure
```

需要通信时默认 Fast DDS，vSomeIP 使用 `-DAMW_BINDING=vsomeip` 和匹配的 `CMAKE_PREFIX_PATH`；提供生成包时以该包选择为准。

SDK 缺失先检查完整包及 profile；编译器冲突换正确工具链和新的构建目录；不要混用系统安装的其他 DDS targets。Windows 使用 Release /MD。安装运行目录后检查所有动态依赖，不能只凭链接成功宣称运行验证通过。

下一步按 [验证指南](TESTING.md) 选择所需测试，再按 [提交约定](CONTRIBUTING.md) 审查。

## QoS 历史与失败清理测试

在允许 DDS 网络的维护机，从仓库根目录执行：

```bash
./amw generate --project examples/qos/project.cm.json
cmake -S tests/qos-client -B out/build/qos \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/qos_demo/AmwKit" -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/qos --parallel 4
ctest --test-dir out/build/qos --output-on-failure
```

预期 `qos_delivery` 通过：晚加入者收到最后三条样本、有效 QoS 与 SDK 实体一致、失败清理后可重新启动。失败查看 CTest 输出与 `Testing/Temporary/LastTest.log`，不要改业务包绕过校验。
