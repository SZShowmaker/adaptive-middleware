# 维护验证方法

本页说明怎样复现检查；已经获得的环境证据见 [支持范围](../reference/SUPPORT.md)。命令默认从仓库根目录执行，结果放 `out/verification/` 或独立测试目录，不提交原始日志和业务数据。

## 按改动选择检查

| 改动范围 | 必要检查 |
|---|---|
| 文档、导航、随包手册 | 链接与交付清单检查；新增完整 JSON 示例真实校验；更改 CMake/C++ 示例实际编译。 |
| 模型、默认值、命名、生成器 | Python 全量回归；对应模式生成、构建；配置变化同步 schema/GUI。 |
| CM 队列、生命周期、绑定 | CTest 加有意义的失败/并发场景；改变收发行为再做真实通信测试。 |
| GUI 编辑与保存 | 浏览器交互测试，检查草稿、撤销、导入、路径与实际生成。 |
| 外部 SDK | 双绑定构建、所需目标平台、本地配置、许可与依赖完整性。 |

## 文档、模型与生成

```bash
python3 tools/check_docs.py
python3 -m unittest discover -s tests -p 'test_*.py'
./amw validate --project examples/binary/project.cm.json
./amw validate --project examples/demo/project.cm.json
./amw validate --project examples/someip/project.cm.json
./amw validate --project examples/qos/project.cm.json
```

`check_docs.py` 检查本地 Markdown 链接和标题锚点，以及通用手册的独立链接和 `GUIDE_FILES` 完整性。单元测试检查真实生成、保护与手册逐字节复制；不把纯模型检查当作 C++ 编译。

QoS schema 同步检查（维护机有 Python 3/jsonschema 时）：

```bash
python3 tools/update_qos_schema.py --check
```

新增 JSON 代码块需标明完整文件或片段。完整类型库可以通过 `read` 与 `validate_types` 检查；完整工程使用 `./amw validate --project ...`。片段不能伪装成可直接传给 CLI 的文件。

## C++ 与手册示例

按 [构建指南](BUILD.md) 构建 binary、typed 和 vSomeIP 对应目标，并运行相关 CTest。维护接口/手册时，从实际生成包的 `guide/examples` 构建固定例子，检查包内源码，不只编译仓库中的副本。

生命周期测试应覆盖启动回滚、回调期间停止、停止和查询并发等失败条件；通过现有用例后不重复无关压力测试，除非本次变化引入新风险。

## 真实通信验证

前提：Linux 允许非特权 user/network namespace，安装 iproute2，已按构建指南得到 `out/build/binary/binary_peer`。以下命令只在新隔离命名空间内设置回环和组播路由：

```bash
unshare --user --map-root-user --net \
  python3 tests/binary_network.py --isolated out/build/binary/binary_peer
```

预期三个角色接收计数大于零、invalid 为零、退出码零，并完成 observer 重启。脚本拒绝在已有活动网卡的命名空间执行 `--isolated`。系统禁止 namespace 时不要绕过保护改宿主网络；使用批准的隔离网络环境。

Fast DDS typed 的真实集成（需允许 DDS socket/SHM，避免同 Domain 的其他程序）：

```bash
python3 tests/integration.py out/build/native
```

共享内存路径应通过受控传输证据确认，不能用匹配数或 `/dev/shm` 文件替代。SOME/IP 实机 TCP/UDP 验证使用 [板端到 Windows 指南](SOMEIP_BOARD_VALIDATION.md)，同机 IPC 不能作为验收证据。

## 浏览器与外部依赖

浏览器测试依赖额外的 Playwright/Chromium，只用于维护，不是产品运行依赖。脚本会写草稿和生成物。请使用包含待测改动的独立副本，确认该副本可以找到 SDK，在副本根目录激活装有 Playwright 和 Chromium 的 Python 环境后执行以下命令。

```bash
(
  for script in tests/browser.py tests/browser_*.py; do
    [ "$script" = tests/browser_helpers.py ] && continue
    echo "$script"
    python3 "$script" || exit 1
  done
)
```

应依次完成 10 个脚本，`browser_helpers.py` 只提供辅助函数。不同副本也要串行运行，脚本使用固定端口，例如路径和 vSomeIP 测试都使用 18772。若中途停止，先查看失败脚本的异常和端口占用情况，确认测试服务来自当前副本，再单独重跑该脚本。

外部 SDK 检查与更新步骤见 [依赖维护](DEPENDENCIES.md#3-检查并更新依赖)。缺少浏览器或设备时，应记录未执行范围，不能把单元测试推断成浏览器或板端验证。

## 保存结果与更新结论

记录提交号、生成清单摘要、契约、系统/编译器、命令、退出码、计数和网络证据。Linux native、Windows、交叉编译、实际板端、跨机通信分别记录，不相互替代。临时路由/防火墙等变更先保存原状态，完成后只撤销本次增加的内容。

更新支持范围时保留实际适用条件，不堆叠日期流水；更新开发基线时只写当前能力和未决边界。提交说明注明本次实际执行的检查及未重新验证的平台。

## 自动回归入口

前提：Linux x86_64 维护机、匹配的 C++ 工具链和 CMake；先按 [环境准备](../project-guide/START.md) 安装 Python/jsonschema，并在 config.local.json 配置两种组件的三平台 SDK、Java/Gen。Node.js 用于 UI QoS 预览一致性测试，缺少时该项明确跳过。激活 Python 环境后，在仓库根目录运行：

```bash
python3 tools/regression.py
```

入口执行 Python（包括真实 HTTP 保存与并发读取）、文档、schema 同步检查，校验七个示例，生成并编译 binary、typed、vSomeIP Event、vSomeIP RPC、[ara::com 兼容接口](../project-guide/ARA_COM.md) （vSomeIP 和 PCB1）与 QoS 测试包，执行非网络 CTest，编译前六个包的随包手册例子。所有输出位于 `out/verification/regression/`；`summary.json` 记录提交、工作区、SDK 版本、SDK 配置文件摘要、命令、耗时和退出码，每一步有独立日志。失败返回非零并保留证据，修复后用相同命令重试，生成保护仍然生效。

在允许本机通信的测试机追加真实绑定测试：

```bash
python3 tools/regression.py --network
```

兼容层测试 `ara_service` 使用 vSomeIP 和 PCB1，覆盖发现组、同机跨进程重复提供、间隔、持有样本、回调内退订和撤销。两种绑定的 `ara_callbacks` 覆盖单帧接收通知异常后重试、连续异常退避、处理器替换、五种取样状态、跨订阅取样、异常后配额归还、退订后重新订阅、服务下线时并发取样与更换处理器、互停查找、查找回调资源释放时重复停止、接收期间释放会话及外部等待。vSomeIP 增加方法轮询、属性处理器、取消和停止竞态，`ara_concurrent` 与 `ara_sequential` 分别验证并发和顺序分发。Python 的 `test_cm_traceability.py` 检查[条款记录](CM_TRACEABILITY.json)的编号和证据引用，实际运行结果仍需检查 CTest 日志。CTest 的 `network` 标签包含 Fast DDS 持续流量下的接收转换失败、阻塞转换与停止、重建与查询并发，以及 SOME/IP 超时回滚/重复实例/重启和 QoS 晚加入历史。测试串行运行；Fast DDS 生命周期使用回环网卡与 Domain 166，QoS 使用示例 Domain 147/149，vSomeIP 使用示例的本机实例名。避免与其他相同契约程序同时运行。单独执行时可用 `ctest --test-dir <构建目录> -LE network --output-on-failure` 排除网络测试。

其中 `cm_matches` 检查就绪查询与停止重叠时的端点寿命。`fastdds_lifecycle` 保持已有订阅者在线，依次创建 10 个新 Reader，每次就绪后立即只发一个带轮次的样本，校验新订阅者收到本轮数据。失败时先检查 Domain 冲突和双方匹配，保留退出日志。

单独复测 DDS 兼容接口时，在工作台打开 `examples/demo/ara.cm.json`，保留发现组、部署版本和发送间隔，配置空闲 Domain、回环网卡和回环初始对端，关闭 SHM。保留 best effort 和 volatile，选择 typed、AMW1 或 PCB1，生成到独立目录。按[服务示例](../project-guide/ARA_COM.md)的 CMake 步骤替换生成目录及构建目录，启用 `AMW_BUILD_ARA_EXAMPLE`。ARM 交叉构建另按[构建指南](BUILD.md)指定工具链，在目标机携带对应动态库运行 `ara_service_test`。预期首次订阅和提供端重启后均可单次发送并取到指定帧，退出码为 0。检查实际加载的外部 SDK 和进程退出日志。同进程测试不能替代跨设备收发。

该脚本可接入 CI 执行器；仓库内入口不等于服务器已配置流水线。Windows、ARM 交叉编译、板端和跨机验证仍按各自指南执行，不由本机门禁推断。

Schema 的公共 definitions 维护在 `schemas/bundle.schema.json`，QoS/SOME/IP/binary 定义由 Python 目录生成；`tools/update_qos_schema.py` 同步四份可独立离线使用的 schema，`--check` 也检查公共定义漂移。SDK/工具版本统一来自 `dependencies.lock.json`，Python、CMake 与生成包共享该锁定文件。UI 使用后端 catalogue 的字段、默认值和 legacy 映射，Node 测试比较每种实体及 binary/typed 的实际预览结果。

## 通信压力与服务恢复

使用相同 `someip.network` 和主机 ID 的测试套件应串行运行。Linux 的网络命名空间仍可能共用文件系统中的 vSomeIP 路由锁和本机套接字。若出现 `other routing manager present`，先核对同名示例是否仍在运行，待正常退出后再复测。需要并行时在独立工程副本中指定不同的网络名并重新生成。

从仓库根目录执行。Linux 需允许创建 user/network namespace，并已安装 iproute2。以下网络测试在新命名空间中启用回环，不改变宿主网卡。完整回归构建含压力测试和固定手册示例。

```bash
unshare --user --map-root-user --net sh -ec '
  ip link set lo up
  ip route add 224.0.0.0/4 dev lo
  python3 tools/regression.py --network --jobs 4
'
out/verification/regression/build-binary/cm_stress 600
python3 tests/someip_network.py --prepare --rpc
unshare --user --map-root-user --net python3 tests/someip_network.py --run --rpc
```

检查回归目录下的 summary.json 和分步骤日志。cm_stress 使用四个提交线程、进程内回送绑定和 8 字节时间戳，每 250 毫秒重启，定期注入发送和回调异常。默认 CTest 运行 2 秒，命令行接受 1～86400 秒。输出每秒成功回调数、提交前到回调入口的 P50/P99 微秒数（含抛异常的回调，65535 表示该值或更高）、队列峰值和失败数。断言检查停机清空、累计统计与队列预算。压力场景包含拒绝和替换，不用于推算网络吞吐或全量消息延迟。对比时保持编译设置、负载和 CPU 环境一致。

RPC 测试在两个虚拟网络节点间验证生成应用、手写 vSomeIP 对端的两个方向及提供者单独重启。预期四组通过，在 `out/verification/someip-rpc-network/result.json` 查看观察到的 SD 条目和传输层协议号、方法号、消息类型。失败时先看同目录各组日志，核对本次退出码和时间，检查命名空间支持、动态库路径和路由。未指定 --rpc 时使用原 Event 工程及独立输出目录。

## 服务交换与序列化

仓库根目录执行 [ARXML 示例](../project-guide/ARXML.md)，保留同一终端中的 d 变量。具备 uv 和可用的 autosar-data 0.18.1 时，独立检查 R25-11 结构与跨对象引用，并用仓库 CLI 对比第三方库重写前后的工程。此项是额外验证，工程生成和常规门禁不依赖该库。

```bash
uv run --no-project --with autosar-data==0.18.1 --with-requirements requirements.txt python tests/check_arxml.py "$d/ara.arxml"
python3 -m unittest discover -s tests -p 'test_arxml.py'
python3 -m unittest discover -s tests -p 'test_someip.py'
```

预期独立检查输出 AUTOSAR R25-11 OK。遇到引用错误，检查绝对路径与 DEST 类型。Python 测试覆盖模型往返、配置变更、拒绝矛盾值和 C++ 字节向量。独立检查不覆盖完整 Manifest 语义或供应商导入。

在支持无特权用户和网络命名空间、已安装 iproute2 的 Linux 测试机运行以下命令。每组先准备交付包，再创建独立网络。准备失败时先检查 SDK 与构建日志，命名空间被禁用时换到允许隔离测试的机器。网络用例需预先配置 config.local.json 中的 vSomeIP SDK。

```bash
python3 tests/someip_network.py --prepare --configured
unshare -Urn python3 tests/someip_network.py --run --configured
```

预期 generated、独立消费者、独立提供者和重启四组通过，末行报告 passed 和捕获的 SD、TCP、UDP 组合。两条命令都改用 --rpc 验证默认 RPC，均省略该选项则验证默认事件。结果限于虚拟网络。
