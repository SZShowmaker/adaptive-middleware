# 从工程 JSON 监控通信

在已配置生成环境的仓库根目录，准备 CMake 3.22+、C++17 编译器和本机平台 SDK。先用回环示例验证。不要在生产网络直接运行测试发布器。

```bash
./amw gui --project examples/amw1/project.cm.json
```

在浏览器访问 `http://127.0.0.1:8765`。点击左侧“通信监控”，选择 `platform_instance.control.state`，点“开始监控”。首次会在临时目录生成并编译程序。出现“监控中”后，在同一台 Linux x64 主机的第二个终端从仓库根目录执行以下完整示例。

```bash
./amw generate --project examples/amw1/project.cm.json --output out/live/kit
cmake -S out/live/kit -B out/live/build -DCMAKE_BUILD_TYPE=Release
cmake --build out/live/build --target amw_monitor --parallel 3
c++ -std=c++17 -Iout/live/kit/generated -Iout/live/kit/runtime/include \
  examples/amw1/publisher.cpp -Lout/live/build -lamw_project -lamw_fastdds \
  -Lout/live/kit/dependencies/linux-x64/lib -lfastdds -lfastcdr -lamw_cm \
  -pthread -Wl,-rpath,'$ORIGIN' -o out/live/build/publisher
out/live/build/publisher
```

预期程序发送约四秒。点击通道名称，查看 `frame`、`speed` 和 `flags[0]`，展开二进制原文确认开头为 `41 4d 57 31`。点击字段的“趋势”可同时查看最多八条曲线。重新运行发布器即可继续观察。“暂停显示”只冻结画面，“停止监控”释放订阅。

## 监控自己的工程

1. 在编辑器打开完整 `.amw.json`，也可用 `--project` 指定工程包或引用类型和部署文件的 `project.cm.json`。只有字段定义的类型文件缺少路由信息。校验工程后打开监控窗口，核对工程摘要、编码和通信双方。窗口读取当前编辑内容。修改后停止监控并点“读取工程”。
2. 按实例、消息、类型或 Topic 筛选。全选和清空只影响可见行。勾选决定实际订阅，点击行决定查看哪条消息。实例间的箭头显示工程配置的下游，匹配数反映监控程序自己的连接。无法由此判断业务接收方是否处理成功。
3. DDS 默认沿用工程网卡和发现对端，可临时指定本机 IPv4 和单个对端。SOME/IP 先运行本地路由管理器，再选择对应主机。监控使用独立客户端身份，要求路由配置允许该客户端，不能同时在同一网络运行多个同身份观察者。
4. 每个编辑器服务只运行一份监控，复用相同工程的编译结果。停止或关闭窗口后结束接收，断联超过 90 秒会回收任务。退出编辑器后清理临时包。生成失败先检查模型、SDK、磁盘空间及 CMake 输出。

## 独立运行

第二个终端已构建的程序可脱离浏览器和 Python 运行。在仓库根目录执行以下命令，再在其他终端运行示例发布器。

```bash
out/live/build/amw_monitor --only platform_instance.control.state --seconds 30 --interval-ms 250
```

自有工程从完整 AmwKit 目录执行 `cmake -S . -B ../observer-build -DCMAKE_BUILD_TYPE=Release` 和 `cmake --build ../observer-build --target amw_monitor --config Release --parallel 3`。程序及运行库在构建目录或其 Release 子目录。目标只在单独配置包时提供。用 `--help` 查看参数，`--only` 可重复指定 `metadata/monitor.json` 中的 key。省略时订阅全部输出。DDS 可用 `--interface` 和 `--peer`，SOME/IP 用 `--host`。默认持续到 Ctrl+C，`--stdin` 用于由父进程管道控制退出。

每个周期每条消息输出一行 JSON。绑定库也可能输出日志，解析时筛选包含 key 和 received 的记录。收到新样本时才附带 fields。64 位整数按十进制字符串显示，枚举显示名称。每条最多展示 4096 个字段，单个字符串最多 2048 字节，字段区约 512 KiB，截断时标记 truncated。Binary 另有总长度和前 4096 字节。Raw 无字段解析，AMW1、PCB1 按工程声明严格解码。Typed 和 SOME/IP 直接展示各自的业务对象。

接收数包含解码失败的样本，invalid 表示解码失败，errors 和 discarded 分别反映运行时失败和本地队列丢弃。无匹配先查域、网卡、分区、传输和路由管理器，有字节但无字段则核对 codec、类型签名及长度。DDS 监控使用 best effort、volatile，不要求补发历史样本。速率是最近报告周期的观测值，趋势只取页面轮询到的最新样本。低频事件长时间无新消息并不代表故障。
