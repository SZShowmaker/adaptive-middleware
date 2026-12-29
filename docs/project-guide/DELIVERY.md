# 生成、保存和交付工程

本章承接 [GUI 配置](GUI.md)。前提是类型、App、输入输出及部署已经校验通过，本机 Python 与所选组件 SDK 已配置。生成包交给所有应用开发者，源工程由项目配置负责人单独保存。

## 1. 生成完整包

GUI 点击“生成 AmwKit”，执行前核对页面显示的目标路径。也可在仓库根目录运行下面的完整示例：

```bash
./amw validate --project examples/binary/project.cm.json
./amw generate --project examples/binary/project.cm.json
```

成功后得到 `out/delivery/binary_demo/AmwKit/`。自己的工程用 `--project` 指定包外源工程；`--output` 指定完整目标目录本身。GUI 的生成位置设置则指定根目录，工具追加 `<工程ID>/AmwKit`。

同一工程的每位 App 开发者使用同一份包。包内包含全部 App 的接口，但构造某个 App 不会启动其他应用。

## 2. 哪些文件应长期保存

| 内容 | 用途与归属 |
|---|---|
| 包外源工程：工程入口、引用的类型/部署 JSON，或导出的完整 `.amw.json` | 配置负责人维护，放业务仓库版本管理，是下一次修改的来源。 |
| `out/editor/<工程ID>/` | GUI 工作草稿；不是正式备份，不回写原输入目录。 |
| `AmwKit/<工程ID>.amw.json` | 本次生成的完整工程快照，可在 GUI“打开工程包”恢复；继续编辑后保存到包外。 |
| `AmwKit/metadata/service-model.json` | 启用 [兼容接口](ARA_COM.md) 时提供服务声明、端口路径和实例来源，配合 generated 下的服务头文件使用。 |
| `AmwKit/metadata/` | 解析模型、路由、有效策略、字节契约等核对资料；不是程序运行时热加载配置。 |
| `generation-manifest.json` | 包内文件及依赖摘要，用于生成保护与批次追溯；不能代替源工程。 |
| `config.local.json` / 浏览器生成位置偏好 | 本机设置，不随工程分享，不写入项目源配置。 |

GUI 的“导出工程包”用于保存完整工程；“导入类型”只接受类型库，不用它打开完整工程。具体按钮与文件格式见 [GUI 指南](GUI.md#6-保存与下次继续编辑)。

## 3. 交给应用团队什么

交付整个 `AmwKit/`，包括 `generated/`、`runtime/`、`dependencies/`、`cmake/`、`toolchains/`、`metadata/`、`guide/` 以及根目录文件。vSomeIP 另有配置模板。不要只拷贝头文件或某个平台的库后仍把它称为完整生成包。

交付时注明工程 ID、绑定和载荷模式、源工程版本、生成清单摘要、目标工具链及 Binary 编码约定。Raw 的详细类型库只是设计信息，收发双方仍须约定布局、版本和校验方式。

应用团队从包内 README 和 `guide/README.md` 开始；[通用集成手册](../app-guide/INTEGRATION.md)提供 CMake、三平台构建和运行依赖部署。手写业务文件与构建产物必须放在 AmwKit 外。

## 4. 更新和失败处理

改变类型、连接、部署、策略、组件或载荷模式后，重新校验、生成并构建相关应用。改变 JSON 快照不会改变已有程序；切换 binary/typed 需要同步适配接口及应用协议。

生成器先在临时目录完成工作，再整体替换已受控输出。缺少 SDK、校验失败、已有文件被手改或存在未知文件时拒绝发布新包。保留原目录，处理具体错误后重试；不要删清单绕过保护，也不要把业务源码放进生成目录。

更换项目 ID 会得到新的默认目录，已有输出不会自动搬迁。显式 `--output` 可使用自定义目录名。恢复锁、检查残留文件的方法见 [生成排错](TROUBLESHOOTING.md)。
