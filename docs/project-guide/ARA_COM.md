# 配置服务模型和 ara::com 接口

在 Linux x64 生成环境配置外部 SDK 并完成 [启动准备](START.md)。以下命令从仓库根目录执行，示例使用本机 vSomeIP，需空闲的示例实例与端口。建议在隔离测试网络中运行。

```bash
./amw validate --project examples/someip/ara.cm.json
./amw generate --project examples/someip/ara.cm.json
cmake -S . -B out/build/ara -DCMAKE_BUILD_TYPE=Release \
  -DAMW_GENERATED_DIR="$PWD/out/delivery/ara_demo/AmwKit" -DAMW_BUILD_ARA_EXAMPLE=ON
cmake --build out/build/ara --target ara_service_test --parallel 4
ctest --test-dir out/build/ara -R '^ara_service$' --output-on-failure
```

预期生成 `out/delivery/ara_demo/AmwKit/`，测试 1/1 通过。示例包含 [服务定义](../../examples/someip/ara.cm.json)、[部署](../../examples/someip/ara.deployment.json) 和同目录类型库。[完整测试](../../tests/ara_service_test.cpp) 展示如何派生 Skeleton、提供服务、查找、订阅、调用和撤销。这个 CMake 测试目标只适用于指定示例契约。

## 在工作台修改

1. 运行 `./amw gui --project examples/someip/ara.cm.json`，打开终端给出的网址。点“服务模型”，核对接口版本、Event、Field、Method、端口路径和提供实例。示例已勾选“生成 ara::com 兼容接口”。
2. 自有工程先配置输出、输入及部署实例。要提供方法或属性，选择 vSomeIP，按 [Method 与 Field](SOMEIP.md#method-与-field) 在通信配置中编辑。Fast DDS typed、AMW1 或 PCB1 可用 Event。Raw 需先选择有业务类型的载荷模式。
3. 在“服务模型”勾选兼容接口并应用。工作台将方法签名和 Field 声明移入服务接口，自动保留传输配置。关闭开关并应用可恢复原有配置布局。含 Method 或 Field 的工程切回 DDS 前先关闭开关。
4. 校验后保存草稿，导出工程包并重新生成 AmwKit。生成结果包含原 App 接口、`generated/ara/`、每个服务的 Proxy 和 Skeleton，以及 `metadata/service-model.json`。将完整包交给应用团队，按 [应用手册](../app-guide/ARA_COM.md) 编译。

## 核对示例和错误

- `demo.Perception` 对应 `generated/demo/perception_proxy.h` 和 `generated/demo/perception_skeleton.h`。服务定义包含 frame、health 和 check。部署中的 Service ID、Event ID、Method ID 和传输参数继续按 [SOME/IP 契约](SOMEIP.md) 解释。
- `monitor/perception` 和 `recorder/perception` 均指向 `camera_front/perception` 提供的 front。只按 front 查找无法确定使用哪个本地客户端，应传完整需求端口路径。rear_monitor 则指向 rear。服务配置与映射规则见 [JSON](../reference/JSON.md#服务接口模型)。
- 提供失败时检查 Field 初值、重复实例和路由宿主。启动成功但查找为空时检查对端及所选通知的匹配情况。vSomeIP 同一个本地实例不能同时启动多个独立端口会话，需同时使用多个端口时可以使用保留的 App 接口。
- 此选项生成 R25-11 风格的 C++17 源码接口子集，保留原有载荷和绑定。完整标准差距见 [评估](../development/CM_GAP_ASSESSMENT.md)。
