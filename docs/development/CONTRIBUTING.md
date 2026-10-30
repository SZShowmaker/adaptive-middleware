# 仓库协作与提交

公开 main 维护通用源码、格式、示例和文档。企业配置、个人路径、依赖产物与业务工程单独管理；不能把私有分支整体合入公共历史。先按 [启动指南](../project-guide/START.md) 准备环境。

## 1. 文件归属

| 内容 | 位置与规则 |
|---|---|
| CM、绑定、GUI、生成器、schema、构建规则 | `include/`、`src/`、`ui/`、`tools/`、`schemas/`、`cmake/`，提交。 |
| 通用示例、正式测试及测试输入 | `examples/`、`tests/`，提交；不能忽略整个 tests。 |
| 文档、模板、依赖声明、许可 | `docs/`、根目录配置模板、锁定文件、`third_party/`，提交。 |
| 个人路径与 IDE 设置 | `config.local.json`、`config.<名称>.local.json`、IDE/虚拟环境目录，忽略。 |
| 业务配置与个人实验 | `local/` 或独立业务仓库；要共享的业务源文件放业务仓库。 |
| 草稿、生成包、构建、验证证据、解压缓存 | `out/`、`.deps/` 等，忽略。自定义输出推荐放仓库外、out 或 local。 |

根目录下载的 `.amw.json` 会忽略，但不按 JSON 扩展名全局忽略业务文件。忽略不是备份，不要只在草稿里保存唯一源工程。已跟踪源码的修改仍会显示；临时源码实验使用分支或工作树，不用 assume-unchanged/skip-worktree 隐藏。

## 2. 修改时同步哪些内容

- 模型/配置变化：schema、共享校验、默认值、GUI、生成映射、示例和 JSON 参考一起更新。
- API/队列/生命周期变化：同步应用手册和有意义的失败、并发测试；不要将待实现目标写成可调用接口。
- 增删随包页面：更新 `GUIDE_FILES`，检查所有手册文件原样交付，编译固定示例。
- 入口、路径、产物或支持范围变化：同步 [文档导航](../README.md)、使用指南、[支持范围](../reference/SUPPORT.md)和 [当前开发基线](../../DEVELOPMENT_CONTEXT.md)。

文档直接描述当前行为，旧方案和开发讨论不保留。公共操作不重复维护多份解释；应用手册是接口与运行语义的权威位置。需求、实现、测试证据分开表达。

## 3. 提交检查

在仓库根目录执行：

```bash
git status --short --untracked-files=all
git diff --check
git diff --stat
git ls-files -ci --exclude-standard
git check-ignore -v config.local.json local/projects/example/project.cm.json out/editor/demo/project.cm.json
```

`git ls-files -ci` 正常无输出；若出现冲突，逐项判断归属，不能批量清空索引或删除真实业务文件。忽略规则不阻止强制添加，也不能识别源码中混入的个人数据。

根据 [验证方法](TESTING.md) 完成对应检查，再逐项暂存本次文件，执行 `git diff --cached --check`、`git diff --cached --stat` 并阅读实际差异。确认无无关业务代码、账号信息、抓包、测试日志和本机路径，再 commit。

## 4. 推送边界

推送前核对远程地址，只指定准备发布的分支，不使用 `--all` 或 `--mirror`。分支名和 `.gitignore` 都不是访问控制；同时审查文件、提交信息及 main 可达的历史，避免带入企业配置、设备代号、个人路径或二进制依赖。

生成包的分享边界另行审查：其中包含工程定义及依赖信息，Git 忽略不控制 AmwKit 的内容。业务包不作为公共示例上传。
