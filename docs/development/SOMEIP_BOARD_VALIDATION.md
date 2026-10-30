# SOME/IP：ARM64 板端到 Windows 验证

本指南用于验证生成 App 的 ARM64 板端发布、Windows 接收，分别检查 TCP、UDP 与重启恢复。已有证据范围见 [支持范围](../reference/SUPPORT.md)。独立 build-kit 的库验证不能代替这里的生成应用验证。

## 1. 前提与独立工程

使用两台设备：ARM64 Linux 板端发布，Windows x64 接收。准备已配置的三平台 vSomeIP SDK、Python/jsonschema 生成环境、CMake 3.22+、与板端 ABI 匹配的 GNU 9 工具链，以及 Windows MSVC 19 Release 工具链。先完成 [SOME/IP 配置](../project-guide/SOMEIP.md)。两端网卡已有可达的 IPv4 地址，允许 SD 组播和测试业务 TCP/UDP。不要替换业务程序或修改它的自启动配置。

下面在 Linux 的中间件仓库根目录执行。把两个地址替换为实际网卡地址；它们是输入参数，不会修改网卡。生成工程和运行日志都放入被 Git 忽略的 out/。第一次执行时目标目录必须不存在；再次测试可使用新目录，避免覆盖已有工程。

```bash
export BOARD_IP='192.0.2.1'     # 示例占位地址：替换为板端实际地址
export WINDOWS_IP='192.0.2.2'   # 示例占位地址：替换为 Windows 实际地址
python3 - <<'PY'
import ipaddress, json, os, shutil
from pathlib import Path
board = str(ipaddress.IPv4Address(os.environ['BOARD_IP']))
windows = str(ipaddress.IPv4Address(os.environ['WINDOWS_IP']))
assert board != windows, 'two devices need different addresses'
dst = Path('out/verification/someip-board/project')
shutil.copytree('examples/someip', dst)
path = dst / 'deployment.json'
d = json.loads(path.read_text())
d['instances'] = [i for i in d['instances'] if i['id'] in ('camera_front', 'monitor')]
s = d['someip']
s['network'] = 'amw_board_test'
s['hosts'] = {
    'board': {'address': board, 'routing': 'camera_front'},
    'windows': {'address': windows, 'routing': 'monitor'},
}
s['instances'] = {k: v for k, v in s['instances'].items() if k in ('camera_front', 'monitor')}
s['instances']['camera_front']['host'] = 'board'
s['instances']['monitor']['host'] = 'windows'
path.write_text(json.dumps(d, indent=2) + '\n')
PY
./amw validate --project out/verification/someip-board/project/project.cm.json
./amw generate --project out/verification/someip-board/project/project.cm.json \
  --output out/verification/someip-board/AmwKit
```

该工程只有两个实例，frame 走 TCP，health 走 UDP；数字标识继承公开示例。预期生成完整 AmwKit，检查 `metadata/someip-contract.json` 及 `config/someip/camera_front.json`、`monitor.json` 中的地址与端口。配置嵌入生成代码，修改这些 JSON 副本不会改变运行行为；修改工程后应重新生成、重新编译两端。也可以在 GUI 中完成相同节点和实例配置。

## 2. 编译与部署板端程序

仍在仓库根目录，将工具链路径改为本机实际路径。若编译器前缀不同，同时设置 `-DAMW_COMPILER_PREFIX=...`；需要独立 sysroot 时设置 `-DAMW_SYSROOT=...`。

```bash
export ARM_TOOLCHAIN_ROOT='/path/to/aarch64-toolchain'
cmake -S examples/someip -B out/build/someip-board \
  -DAMW_GENERATED_DIR="$PWD/out/verification/someip-board/AmwKit" \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/out/verification/someip-board/AmwKit/toolchains/aarch64-linux.cmake" \
  -DAMW_TOOLCHAIN_ROOT="$ARM_TOOLCHAIN_ROOT" -DCMAKE_BUILD_TYPE=Release
cmake --build out/build/someip-board --parallel 4
cmake --install out/build/someip-board \
  --prefix "$PWD/out/verification/someip-board/deploy-arm64"
```

产物 `deploy-arm64/bin/` 包含 `amw_producer`、`amw_consumer`、通信共享库（包括配置和 SD 插件）及日志配置。将整个 bin 目录复制到板端独立目录，例如 `/opt/amw-someip-test/bin/`，不要只复制可执行文件。可先用 `file` 确认程序是 AArch64；在板端用 `ldd` 排查依赖缺失。缺少 GLIBC/GLIBCXX 版本时，应核对工具链与系统 ABI，不应覆盖板端系统库。

## 3. 编译 Windows 接收程序

将**同一份** AmwKit 与仓库 `examples/` 目录复制到 Windows 测试目录，保留 examples/someip 与 examples/demo 的相对关系。下例假设工作目录为 `C:\amw-someip-test`，里面有 `AmwKit/` 和 `examples/`。在 VS 2022 x64 Native Tools Command Prompt 中执行：

```bat
cd /d C:\amw-someip-test
cmake -S examples/someip -B build -G "Visual Studio 17 2022" -A x64 -DAMW_GENERATED_DIR="%CD%\AmwKit"
cmake --build build --config Release --parallel 4
cmake --install build --config Release --prefix "%CD%\deploy"
```

预期 `deploy\bin` 有两个 exe、vSomeIP DLL 和配置。使用匹配的 MSVC x64 Release 运行库。不要把 Linux 的程序或 .so 拷到这里使用。

## 4. 实机运行与验收

启动前检查板端 SD 组播出口：`ip route get 224.244.224.245` 应指向直连网卡；Windows 多网卡时也需检查路由选择。示例 SD 为 UDP 30490，服务端口为 TCP/UDP 34225。UDP 通知接收端口可能动态分配；Windows 应按测试程序及直连网段配置防火墙入站许可，不要只放行服务端固定端口，也不建议关闭整个防火墙。若需要临时路由或规则，先记录原状态，测试后撤销仅本次添加的内容。

在板端终端执行，发布约两分钟：

```bash
cd /opt/amw-someip-test/bin
LD_LIBRARY_PATH="$PWD${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  ./amw_producer camera_front 6000
```

随后在 Windows 命令提示符执行：

```bat
cd /d C:\amw-someip-test\deploy\bin
amw_consumer.exe monitor 30
echo %ERRORLEVEL%
```

接收程序在 30 秒结束时汇总输出，期间没有逐帧打印是正常行为。预期 `frames>0 health>0 invalid=0` 且退出码 0；发送端最终 `failures=0`。计数受启动和发现时机影响，不要求两端计数完全相等。`sent`/匹配数单独不能证明对端收到或证明实际网络协议。

在 Windows 的实际直连网卡用 Wireshark 抓包，先以 `udp.port == 30490 || tcp.port == 34225 || udp.port == 34225` 定位流量。若业务端口未自动识别，使用 Decode As → SOME/IP，并检查：

- SD Offer、Subscribe 和 Subscribe ACK 存在，源/目的地址是这两台设备。
- Service ID 为 20419（0x4fc3），frame Event ID 为 32769（0x8001）的 Notification 经 TCP。
- health Event ID 为 32770（0x8002）的 Notification 经 UDP。

再做两轮完整收发以检查退出/重启；在发布进程仍运行时重新运行消费者，确认再次发现与订阅。更长时间负载、宿主重启后存活消费者的恢复能力需另行记录，不能从一次短测推断。

无数据时按顺序检查：两端是否使用同一新包、地址/网卡、SD 路由与防火墙、订阅 ACK、业务通知包、载荷与回调。启动报配置覆盖冲突时，清理测试进程的 `VSOMEIP_CONFIGURATION` 等覆盖环境变量，检查运行目录下有无 `vsomeip.json`/`vsomeip/`；不要更改系统或业务配置来绕过错误。大业务结构应选 TCP，本版 UDP 最大载荷为 1392 字节，不支持 SOME/IP-TP。

## 5. 保存证据与恢复

记录代码提交号、两端系统/编译器、生成包摘要、运行命令、退出码、收发计数和抓包结果。真实 IP、设备代号、工具链路径、原始日志和抓包保存在本地忽略目录，不提交 Git。结束测试程序，移除本次临时网络规则，恢复测试前状态；只在完成实机测试后更新 [验证记录](../reference/SUPPORT.md) 中的结论。
