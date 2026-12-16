# 工程评审与维护优先级

本页区分已复现并修复的问题、尚待进一步验证的风险和可选改进。产品能力以 [支持范围](../reference/SUPPORT.md) 为准，操作语义以 [运行手册](../app-guide/RUNTIME.md) 为准。测试通过不等于所有并发时序或所有平台均已验证。

## 1. 已复现问题及修复状态

| 问题 | 当前状态 | 回归约束 |
|---|---|---|
| QoS 示例未显式 typed，落入 binary 可靠队列限制 | 已修复：明确 typed | 四示例校验；qos_delivery 实际检查晚加入历史和失败清理。 |
| 未部署 App、Windows 保留工程名校验遗漏 | 已修复：公共模型拒绝 | test_review_regressions；校验不承诺 SDK、权限、磁盘等环境条件。 |
| 1e400 转为 inf，写出非法 Infinity | 已修复：严格输入及输出 | 非有限数和保存失败不改变旧工程的测试。 |
| 示例共用工程 ID，默认路径冲突 | 已修复：demo、qos_demo、someip_demo、binary_demo | 唯一路径检查及四示例生成。 |
| 草稿并发写同名临时文件，多文件读取混合 | 已修复：不可变快照与入口原子切换 | HTTP 并发保存、并发读写、替换失败注入；不完整草稿可以保存并重新载入。 |
| SOME/IP 生命周期与 QoS 测试未进入常规入口 | 已接入 CTest network 标签 | tools/regression.py --network 运行；不是跨机验收。 |
| 配置错误分类与接收失败诊断不足 | 已修复：invalid_configuration、receive_failed、last_error | CM 配置失败；真实 DDS 解码失败后继续收取；Fast DDS 不引入日志依赖。 |
| 配置注册锁范围不完整、setup 软停可能被覆盖 | 已修复：完整注册加锁、启动取消序号 | 配置/start 并发、工厂暂停期间 request_stop、回调配置拒绝。 |
| 软停后直接 start 可能保留旧绑定 | 已明确拒绝，返回 invalid_configuration | CM 与真实 DDS 测试；完整 stop 后可以重启。 |
| typed legacy Policy 与有效 QoS 不一致 | reliable/durability 已从有效 QoS 派生 | typed 生成覆盖回归；实际 DDS 实体原本已使用有效 QoS。 |

生成进程被强制终止后仍可能留下 `.lock` 或 `.previous`，当前保持保守拒绝和人工检查恢复，**自动恢复未实现**。不要把此次草稿原子保存误解为生成目录自动恢复。

## 2. 待验证风险与证据边界

| 风险 | 已有证据 | 未证明的范围 |
|---|---|---|
| Fast DDS listener 裸指针生命周期 | delete_datareader 包含库内同步；真实流量下暂停转换并停止、反复重建/查询测试通过 | 未复现 UAF；这不是所有线程时序无缺陷的证明，第三方 SDK 未重编插桩。升级 SDK 必须重跑。 |
| vSomeIP 捕获 this、超时回滚与状态回调 | 保持 stop/join 生命周期；事件首次发布使用 call_once；真实超时回滚、重复实例、停止查询与重启通过 | 尚未枚举所有路由宿主异常/迟到状态回调时序；本次未做跨机重验。 |
| 多标签编辑同一工程 | 保存文件一致，但最后完成的保存生效 | 不提供自动合并或乐观版本冲突提示；不同标签仍可能覆盖彼此的业务修改。 |

原评审不能仅凭裸指针认定 UAF，也不能将缺少 CTest 注册等同于从未做过真实绑定测试。新增测试覆盖明确失败场景，不替代原有跨机和设备验证。

## 3. 工程化状态与可选改进

已完成的维护措施：

- `dependencies.lock.json` 统一工具与通信 SDK 版本，Python、CMake 和交付包读取同一来源；doctor 版本检查使用显式异常。
- 四份独立 schema 从 bundle 的公共 definitions 同步，QoS/绑定字段从 Python 目录生成；`--check` 检查漂移。保留离线独立 schema，无外部解析依赖。
- UI 使用 catalogue 的 legacy 映射、网络/载荷 schema 和默认值，清除部署按钮重复绑定；Node 对比所有实体在 binary/typed 下的预览结果与后端。
- 自动回归入口记录提交、工作区、SDK 版本、本地 SDK 配置摘要、命令、退出码及日志；CI 执行器仍需单独配置，仓库脚本不代表服务器流水线已部署。
- CMake 安装导出采用配置的 include 目录。

可后续评估：

- 跨平台生成锁/备份恢复协议。恢复前检查归属和清单，不能直接删除未知文件或只采用 Unix flock。
- 停止丢弃与入队拒绝分开计数；当前 rejected 包含两者是明确的语义。discard_oldest 不返回 queue_full 是预期行为。
- Topic 缓存增加底层防御。模型已拒绝同名 Topic 的 QoS 冲突；同名不同类型应拒绝，不能简单用二元缓存键创建两个同名 Topic。
- vSomeIP 的异步传输错误可观测性。notify 返回 void，没有可检查的送达返回值；无订阅者不等于发送错误。
- 更多标识符规则的 schema/语义一致性、版本发布策略、草稿快照清理与多标签冲突提示。当前 schema 结构校验不能替代完整模型校验。

## 4. 保持的产品约定

首次 start 尝试冻结配置（包括失败）；一个类型 ID 一个版本；Fast DDS 不引入 AMW log/time；草稿允许未完成；发送成功仅表示本地入队。多版本共存、重链不重编、binary 改为 typed 投影不属于此次修复。

公开源码通过忽略的 config.local.json 引用外部 SDK；不携带预编译 SDK、工具链或部署环境配置。依赖准备见 [依赖维护](DEPENDENCIES.md)。

## 5. 验证结果

本次本机回归：72 项 Python 测试通过（含 HTTP 和 Node 预览对比）；binary/typed/vSomeIP/QoS 的 CTest 分别为 6/6、6/6、7/7、1/1；三模式生成包的手册示例编译通过；文档及 schema 同步检查通过。

证据保存在被忽略的 `out/verification/regression/summary.json` 及分步日志。命令见 [验证方法](TESTING.md)。本次没有 Windows、ARM/板端或跨机重验；浏览器交互测试单独运行，覆盖范围见 [GUI 验证记录](../reference/SUPPORT.md)。
