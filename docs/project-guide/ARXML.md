# 交换 SOME/IP 服务工程

适用于启用 `project.ara_com` 的 vSomeIP 工程。使用 R25-11 的 AUTOSAR_00054 和 AMW-1 单文件子集。先在仓库根目录用自带示例验证。在 Linux 上安装 Python 和 jsonschema，按[启动指南](START.md)配置外部 SDK。交换文件无需另装 XML 库。选择一个新的输出目录，避免覆盖上次结果。

```bash
d=$(mktemp -d)
./amw export-arxml --project examples/someip/ara.cm.json --output "$d/ara.arxml"
./amw validate --project "$d/ara.arxml"
./amw import-arxml --input "$d/ara.arxml" --output "$d/ara.amw.json"
./amw generate --project "$d/ara.amw.json" --output "$d/AmwKit"
cmp "$d/ara.arxml" "$d/AmwKit/metadata/service-model.arxml"
```

示例校验应得到 3 个类型、2 个 App 和 5 个部署实例，cmp 无输出。导入和导出命令只创建新文件。validate、gui、generate、build 的 --project 也可直接加载 .arxml。交付目录包含服务清单 `metadata/service-model.json`、交换文件 `metadata/service-model.arxml` 和[线上契约](SOMEIP.md#外部应用互通)。生成的可执行文件无需读取 ARXML。

## 工作台操作

运行 `./amw gui --project examples/someip/ara.cm.json`。进入“工程 → 导出 ARXML”下载当前通过校验的工程。用“工程 → 打开工程包或 ARXML”选取下载的文件，检查服务定义、实例和“SOME/IP 与队列 → 载荷编码”。打开成功后可撤销。保存仍产生工作台工程草稿，需再次导出才得到更新后的 ARXML。文件包含网络和部署信息，交给外部前应核对目标环境与共享范围。

## 交换范围

| 对象 | 表达和限制 |
|---|---|
| 类型 | STD-CPP-IMPLEMENTATION-DATA-TYPE、SW-BASE-TYPE、COMPU-METHOD 描述结构、基础类型、容器与连续枚举。字段顺序按契约保留。 |
| 服务 | SERVICE-INTERFACE 下的 Event、Field 和 Method。每个方法只接收一个请求结构体、返回一个响应结构体。Field 有通知、Getter 和可选 Setter。 |
| 部署 | SOMEIP-SERVICE-INTERFACE-DEPLOYMENT 描述服务 ID、版本、事件组、传输与访问器。Event 和 Notifier 的 XML ID 加 32768 得到线上 ID，Method ID 保持不变。发送间隔以秒表示，精确到整毫秒。 |
| 编码 | AP-SOMEIP-TRANSFORMATION-PROPS 描述数值字节序、8 位对齐与长度宽度。定长和动态数组共用宽度时输出 SIZE-OF-ARRAY-LENGTH-FIELD，两者不同时分别保存在 AMW 扩展中。 |
| 部署实例 | Adaptive Application 的 P/R 端口、Provided/Required SOME/IP 实例、端口映射及部署版本。相同接口不同次版本可对应多个部署。 |
| 专有信息 | ADMIN-DATA/SDGS 下的 AMW-1 保存工程连接、逻辑标识、主机与端口配置、队列、发现策略、类型版本、容量和字段注解等额外信息。交换文件保留这些信息才能还原可生成的工程。 |

## 编辑和排错

可用外部工具编辑本子集的标准字段。例如将所有版本的 `<EVENT-ID>1</EVENT-ID>` 改为 `<EVENT-ID>3</EVENT-ID>`，再校验并检查生成契约中 frame 的线上 ID 为 32771。修改某个提供实例 ID 时同步修改对应的需求实例 ID。保留包路径、元素顺序、引用 DEST、AMW 扩展及各版本的相同成员映射。引用断裂、重复路径、相互矛盾的冗余声明、非法编码上界或未知结构会导致导入失败，先根据报错定位元素，再从原始文件重新核对。支持 UTF-8 单文件，最大 8 MiB，拒绝 DTD 与自定义实体。

该子集不接收无 AMW 扩展的任意供应商工程、多文件引用、完整机器与执行清单或 DDS Manifest。Fast DDS 和 PCB1 工程继续使用 JSON。独立解析方法见[维护验证](../development/TESTING.md#服务交换与序列化)，条款和偏差见[追溯表](../development/CM_TRACEABILITY.json)。
