# 常见问题：按失败发生的阶段排查

先确认失败在哪一步：读取配置、校验模型、生成、编译，还是运行通信。保留完整错误文本、执行命令及所用配置，通常比只截最后一句“失败”更容易定位。

## 1. 启动工具或 doctor 失败

先确认已安装 Python/jsonschema、配置 SDK，再检查 [环境指南](START.md#4-常见启动问题)。显式 `--config` 覆盖时，核对配置中的三平台 SDK、typed 所需 Java/Gen 及预处理器路径。相对路径以配置文件为基准，不能只检查另一个终端中的工具版本。

缺失 SDK 时从团队或对应 build-kit 取得完整安装产物，不混拷其他版本的库。Windows 原生生成仍需自行安装 Python 及相关工具，不能将 Windows C++ 构建验证等同于生成工具链验收。

## 2. JSON 校验失败

先核对 `--project` 是否传了 project.cm.json。类型库 `.cmtypes.json` 和界面导出的 `.amw.json` 都不能直接作为该参数。

典型类型错误见 [类型指南的排错表](../reference/JSON.md#6-常见问题与排查方法)。连接和部署错误还要检查：

- App 的输入/输出端口是否存在，引用的服务接口名和版本是否一致。
- 输入是否选择了一个合法来源，部署选择是否符合逻辑连接。
- 修改 App 或端口后，部署中的 provides/requires 是否一起更新。
- Reader 要求可靠传输时，来源 Writer 是否也提供 reliable；历史数据策略是否兼容。

界面可以保存未通过校验的草稿，但重新打开时会先校验。若打不开，使用文本编辑器修复源文件，或恢复已验证的旧版本；“打开工程包”也不能绕过校验。

## 3. 校验通过，但生成失败

校验只检查模型，不会实际调用 Gen。所有模式都需要对应的三平台交付 SDK；仅 Fast DDS typed 还调用 Java/Gen 和预处理器。

| 现象 | 检查和处理 |
|---|---|
| Fast DDS-Gen failed | 查看后面的完整输出；检查 IDL 生成错误、Java 和预处理器是否可用。Windows 使用 VS Developer PowerShell。 |
| each demo app needs at least one deployment instance | 虽然错误文本带 demo，这条规则也适用于自建工程；为每个 App 添加至少一个部署实例。 |
| refusing to overwrite unmanaged output directory | 目标不是本工具完整生成的目录；换一个尚不存在的输出路径。不要将生成目标指向手写业务目录。 |
| generated file was edited | 文件内容与清单不一致。先保留手改内容，将需要的业务修改移出生成目录或落实到源 JSON，再选择新目录生成。 |
| output contains unmanaged files or symlinks | 检查额外文件、编辑器备份或符号链接；保留它们后使用干净的新目录。 |
| generation lock exists | 同一输出已有任务，或异常退出留下了同名 .lock。先确认是否仍有生成进程，不要在任务运行时移走锁。 |
| previous generation backup exists | 输出旁存在 .previous 备份，可能上次替换中断；先检查、备份旧结果，不要直接删除。 |

恢复时最简单的办法是保留异常目录，用 CLI 指定一个新的 --output。只有确认没有正在运行的任务、且已保留需要的文件后，才人工整理旧锁和备份。GUI 可在“生成位置设置”选择新的根目录，工具会追加工程 ID 和 AmwKit。

## 4. 编译或运行失败

转到 [应用排错](../app-guide/TROUBLESHOOTING.md)。生成成功不等于应用已编译，也不等于端点已经在目标环境收发。

## 5. 向维护者提供什么信息

提供仓库提交、操作系统/编译器、SDK 和 Gen 版本、完整命令及错误文本；模型错误附最小复现 JSON，通信问题附相关实例的 routes.json、端点统计和网络配置。路径配置可去掉本机用户名等无关部分。优先保留第一次失败时的输出，避免在不明原因时重复覆盖生成物。


## QoS 配置或启动失败

先在“QoS / 默认策略 / 网络”查看参数当前值与继承值。`history.depth` 错误通常表示 KEEP_LAST 深度超过资源容量；Reader RELIABLE / Writer BEST_EFFORT、Deadline 或分区错误需要检查连线两端的最终策略。“未知流量控制器”需检查实例继承到的 Participant 控制器列表及异步发布模式。

生成前的校验不能替代目标环境检查。DDS 端点创建失败时记录 `runtime.start().detail`，核对 `metadata/qos.effective.json`、内存、线程权限、共享目录和网络地址。不要修改生成头文件或元数据来试图热更新。完整操作见 [QoS 指南](FAST_DDS.md)。
