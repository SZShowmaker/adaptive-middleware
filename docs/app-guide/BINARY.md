# Fast DDS 二进制通信接入

本章适用于 `deployment.binding=fastdds` 且 `fastdds.payload_mode=binary` 的工程。
省略 fastdds 配置时默认 binary；既有类型化工程需要显式设置 typed 才保留原 DTO API。
切换模式后，所有通信方都必须重新生成、适配和编译；类型化端点不能与二进制端点互通。
vSomeIP 使用独立的类型化接口和载荷契约。

## 完整示例

前提：拿到以 `binary_demo` 契约生成的完整 AmwKit，以及匹配的 Linux x64 编译器和 CMake。在 **AmwKit 根目录**执行，构建目录放到包外：

```bash
cmake -S guide/examples -B ../binary-build \
  -DAMW_GENERATED_DIR="$PWD" -DCMAKE_BUILD_TYPE=Release
cmake --build ../binary-build --parallel 4
cmake --install ../binary-build --prefix "$PWD/../binary-run"
```

得到 `../binary-run/bin/guide_binary` 及依赖库。三个终端均进入该 bin 目录，在 30 秒内分别运行：

```bash
./guide_binary platform 30 127.0.0.1
```

```bash
./guide_binary worker 30 127.0.0.1
```

```bash
./guide_binary observer 10 127.0.0.1
```

预期各进程有接收计数、`invalid=0`、退出码 0。观察者结束后可在其他进程退出前再运行一次。单独启动一个角色没有对端时，退出码 3 表示未收到预期消息。示例 Domain=77，仅回环通信，测试时不要同时运行其他同契约实例；宿主网络限制可能影响收发。

完整源码在 [examples/binary.cpp](examples/binary.cpp)。它固定使用 platform、worker、observer 类及 command/state/result/ack 端点，不适用于任意自定义契约。自己的工程按 [集成指南](INTEGRATION.md) 编写 main 并使用生成头文件中的接口。

Windows 使用同一 CMake 项目和 MSVC x64 Release，运行对应 `.exe`；ARM 增加包内工具链文件，步骤见 [三平台构建](INTEGRATION.md)。编译通过与实际板端通信分别验收。

Fast DDS 包只提供通信，不包含 AMW log/time、日志线程、TinyXML-2 或日志 XML。Fast DDS 自身的诊断输出不属于 AMW 日志模块。

## API 与字节所有权

以下是 **调用片段**，端点名称对应 binary_demo，需放入应用自己的函数中：

```cpp
amw_generated::worker app("worker_instance");
app.on_input_command([&](std::shared_ptr<const amw::cm::Bytes> bytes,
                         amw::cm::SampleInfo) {
    // 应用校验长度、版本、字段；需要异步处理可保留 bytes 的 shared_ptr。
    auto result = app.output_ack.try_publish(*bytes);
    if (!result) { /* 应用处理未运行、超长或队列满 */ }
});
app.on_input_state([](std::shared_ptr<const amw::cm::Bytes>, auto) {});
auto started = app.runtime.start();
if (!started) { /* 处理 started.detail，并停止业务启动 */ }
const uint8_t data[] = {1, 2, 3};
auto accepted = app.output_result.try_publish(data, sizeof data);
// 返回前已复制 data，调用者可复用原内存。
amw::cm::Bytes owned{4, 5, 6};
auto accepted2 = app.output_result.try_publish(std::move(owned));
// 移动交出 vector 所有权；这是进程内减少复制，不是跨进程零拷贝。
auto stopped = app.runtime.stop();
```

空字节消息允许发送；非零长度配空指针、超过载荷上限会返回 invalid_sample。
队列字节预算按 `sizeof(Bytes)+vector.capacity()` 计费，因此保留过大 capacity 的
vector 即使 size 很小也可能被拒绝。指针接口复制、vector 按值接口复制或移动；
接收端提供不可变的独立所有权。调用者仍须检查 Result，内存分配失败可能抛 C++ 异常。
停止不是 flush，尚在队列中的消息会丢弃；回调中只能 request_stop，外部线程完成 stop。
SampleInfo 中的接收/来源时刻是通信元数据，来自标准库/DDS，不依赖独立时间模块。

## 配置与边界

下面是 deployment 中的 **配置片段**，完整配置以包内 `<工程ID>.amw.json` 为准，由工程配置负责人维护：

```json
"fastdds": {
  "payload_mode": "binary",
  "max_payload_bytes": 1048576
}
```

点击 GUI 工程栏中的 Fast DDS 模式按钮，进入“项目网络与默认 QoS”，选择 binary 后可设置单条消息上限。
未填上限默认 1 MiB，可配置 1 字节至 16 MiB，限制包括应用自定义信封头，不含 DDS 的 8 字节封装。
CM 队列预算独立设置，应覆盖单条完整消息及容器开销。
每条输出保持独立 Topic、QoS、发送队列；每条输入有独立队列与回调线程，支持双向多消息通信。
业务类型库保留为工程说明/引用信息，Raw 下不生成其 C++ DTO、递归校验或序列化。
`apps.hpp` 直接包含公共 `amw/cm/bytes.hpp` 并提供端点；每个 App 的实现和私有 QoS 放在
`generated/endpoints/`，静态链接时未使用的 App 不被带入。Raw 不生成根层的
`apps.cpp`、`types.hpp`、`qos.hpp`；CMake 直接编译各 App 端点。

```text
generated/
├── apps.hpp
└── endpoints/
    ├── <AppID>.cpp
    └── <AppID>_qos.hpp
```

应用包含 `apps.hpp`、链接 `amw::app`。若应用自行枚举源文件，应使用实际端点文件；
若直接包含生成的 `types.hpp`，Raw 应改为包含 `apps.hpp` 或公共 `amw/cm/bytes.hpp`。
重新生成会整体替换未手改的受控包，清除已不需要的文件；已有文件被手改时仍拒绝覆盖。

固定 DDS 类型是 `amw::wire::BytesV1`，XCDR1 的无 key 字节序列。
生成包 `metadata/binary-contract.json` 描述封装，业务字节保持原样。
不发送业务 TypeObject；不支持 force_type_validation、Data-sharing 和 XCDR2，校验时拒绝。
普通 SHM Transport 和 UDP 保留，可同时服务本机和远端订阅者。
默认历史内存策略为 dynamic_reusable，避免按消息最大上限预分配每个槽位；
显式改为预分配会增加内存占用。不得将其解释为零拷贝、硬实时或标准 ara::com DDS 互通。

## 结构体与可靠性由谁负责

以下内存布局提示适用于 Raw。字节接口不执行 pack、不转换枚举或大小端、不识别业务 session/msgId/CRC。
直接发送 POD 结构体前，应用必须确认收发两端 sizeof、offsetof、pack、枚举宽度和大小端一致；
禁止直接发送带指针、std::string/vector 或其他进程内地址的结构体内存。
建议应用自定义显式布局并 static_assert，接收先检查长度/版本，再 memcpy 到正确对齐的对象，
不要将字节指针强转成未对齐的结构体。生成类型库不是 ABI 布局协议。

`try_publish()` 成功只是本地接受。DDS 写入失败计入 send_failed；队列满按策略拒绝或替换。
binary 下 Reliable 端点必须使用 `overflow=reject`，避免本地覆盖旧命令；接收队列满仍可能拒绝。
DDS Reliable 不保证业务处理完成、恰好一次、无限重试、持久恢复或跨端点全序。
命令/配置/租约的业务 ACK、超时、重试、去重、session 重启隔离、Hello 握手、配置重放和租约失效
属于应用适配层。matches 只是匹配数，不是业务 ready，也不是 SHM 路径证据。

## 模式变更与排错

类型化接口需要显式 `payload_mode=typed`；Raw 由应用维护业务解析。改变模式应在包外源工程修改，再重新生成、适配并编译所有通信方。不要直接修改受清单保护的文件。

启动失败检查 Result/detail、网卡与端点配置；匹配但无有效数据时检查双方模式、队列计数及应用长度/版本协议。完整排查顺序见 [应用排错](TROUBLESHOOTING.md)。

比较体积时同时统计 App 与必需动态库，使用相同优化等级和 strip 条件；源码包大小不等于运行环境占用。

## AMW Binary V1 与 PCB1

查看交付清单的 `codec`。缺省或 `raw` 使用原始字节。`amw1` 和 `pcb1` 都保留
`apps.hpp` 的字节接口，并提供 `objects.hpp` 的结构体接口。选定一种接口构造本次实例，
在启动前注册所有输入。结构体发布器接受 DTO，回调收到只读共享 DTO。
超限或非法值使发布返回 `invalid_sample`。收包的编码或类型不一致、截断、尾随数据、
非法布尔值、枚举、非有限浮点数和越界长度会导致解码抛出 `amw_binary::ProtocolError`。
结构体回调不会收到这些样本，运行时记录 `callback_failed`。需要保留错误样本时使用字节回调。

以下是使用 amw1_demo 工程的调用片段，已包含头文件。使用生成的
`amw_generated::platform` 可按原始字节方式收发同样的编码结果。

```cpp
#include "objects.hpp"
void send_frame(amw_objects::platform& app) {
    amw_generated::example_Payload frame{};
    frame.frame = 42;
    auto result = app.control_state.try_publish(frame);
    if (!result) throw std::runtime_error(result.detail);
}
```

`amw_binary::encode(value)` 和 `amw_binary::decode<T>(bytes)` 可单独用于字节接口。
头部为四字节 ASCII AMW1 或 PCB1，随后是四字节类型签名。包含头部在内的总长度受
`max_payload_bytes` 限制。签名取根类型和所有引用类型按 ID 排序的 JSON 数组，
使用 Python json.dumps 的键排序、ASCII 转义和紧凑分隔符，取 SHA-256 前四个字节。
AMW1 忽略 description、unit，PCB1 保留。签名只检查类型匹配，不校验数据完整性。

整数和 IEEE 浮点使用小端，布尔值为单字节 0 或 1，枚举为从零开始的 int32 序号。
结构体按字段列表顺序递归编码，无内存填充。数组按顺序连续编码，字符串和变长列表
使用 uint32 字节数和元素数前缀。生成的 `metadata/binary-layout.json` 给出各类型的
签名和不含头的固定长度，0 表示变长。变长字段仍需在发送时检查实际总长。
