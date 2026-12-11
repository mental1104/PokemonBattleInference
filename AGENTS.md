# PokemonBattleInference 工程约定

## Mac mini 开发与 Apple 构建

- 在 Mac mini 内置 SSD 的 `~/Developer/PokemonBattleInference` 维护包含 `core/`、`server/`、`web/` 和 `ios/`。在 `dev` 日常开发，`main` 保存已整合并验证的版本。工作区使用区分大小写的 APFS 映像，用户登录后挂载，以完整检出固定版本的 common 子模块。Makefile 默认使用固定子模块，确需验证其他 common 版本时显式指定 `COMMON_ROOT`，并记录该版本。开始前核对分支、提交、子模块及工作区改动。NAS 的生产发布工作树按 Homelab 配置保留。
- 遵循 `.codex/skills/pokemonbattleinference-project/SKILL.md` 的验证入口。共用 C++ Core 及 `contracts/c/pbi_core.h`，检查 Go/CGO 和 Swift 桥接。使用原生 Xcode，按 `ios/README.md` 和 `tools/migration/build-apple-core.sh` 分别构建设备和模拟器的静态库，按改动范围运行 Swift 测试及 iPhone、iPad 模拟器验收。在线流程使用独立 Go/PostgreSQL 测试栈和固定样本。签名及真机安装遵循现有授权，当前真机安装暂停。
- 将构建目录、交付物和测试报告放在内置 SSD，按组件、平台和配置隔离，生成物排除出 Git。并行 Xcode 构建各用独立 DerivedData，同一台设备的安装测试串行执行。保留可复用缓存和必要证据，清理失效的临时产物。
- 本地跨平台测试按节点可用性执行。macOS 用 Mac mini，Linux 可用 NAS 的隔离环境，Windows 用 Windows 主机。离线节点对应的验收标为未验证，其余工作继续。日常编译和发布镜像构建安排在 Mac mini。

## Linux 交叉构建与 NAS 发布

- 在 Mac mini 准备 `linux/amd64` 构建环境，使用 `deploy/Dockerfile.go` 的 `server`、`db-init` 阶段和 `web/Dockerfile`。固定 Go/C++ 工具链、子模块和数据输入。CGO 与 Core 静态库须在相同目标架构和 ABI 下构建。验证实际目标平台、ELF 和相关运行路径。既有 `tools/deploy/build-nas-images.sh` 依赖 NAS 的 BuildKit，仅作原构建流程参考。迁移构建工具时，保留 Dockerfile 所需的工具链输入与来源记录。
- 在 Mac mini 将 OCI 镜像转换成 NAS Docker 可通过 `docker load` 导入的归档，可使用 `regctl` 保留镜像配置和层。交付时记录源码 HEAD、工作区状态、子模块和工具链版本、目标平台、镜像标识及归档 SHA-256。先用隔离栈核对镜像、API、Core 和任务队列。
- NAS 负责生产容器、共享 PostgreSQL、知识数据和图片。获授权上线时，校验传输摘要、导入归档并核对平台，经 Homelab 的 `nas-manage.sh` 无构建地更新涉及的服务。按 `docs/nas-deployment.md` 核对当前 Compose、镜像和持久挂载，记录回退镜像与配置，并验收实际运行镜像、后端健康、HTTPS 和受影响的客户端流程。
- 单独确认数据库迁移、知识数据重导和回退范围。沿用当前独立业务库和已有挂载，保护生产数据与共享基础设施。凭据和用户数据留在主机私有目录。源码归档、开发机迁移及构建验收各自记录，生产变更按部署授权执行。

## iPhone 与 iPad 效果展示

- 涉及 iOS 或 iPadOS 的改动，完成后除 commit 和 push 外，还必须在标准输出（交付回复）中直接展示 iPhone 和 iPad 改动后的实际运行效果截图，并注明设备和场景；不能仅提供截图文件路径或文字说明。

## Worktree 与临时分支收尾

- 为提高多个聊天并发开发的效率，各聊天可按需创建独立 Git worktree，并自行从 `dev` 拉出临时分支进行开发和验证，无需为此另行请求授权；各会话在各自 worktree 内修改，避免相互覆盖或干扰构建验证。
- 每轮聊天的工作全部完成并结束前，必须将本轮临时分支的改动合回 `dev`；如有冲突，须完成冲突解决及必要验证，并提交、推送 `dev`，不得把未合并分支当作已完成交付。
- 本轮临时分支合入本地 `dev` 后，必须确认改动已完整合入，并删除本轮创建的本地临时分支；如对应 worktree 仍占用该分支，先确认无未提交内容并安全移除该 worktree，再删除分支，保护其他会话的分支和文件。
- 严禁将任何临时开发或验证分支推送到远端；本轮改动通过 `dev` 提交、推送。不得使用 `git push --all`、`git push --mirror` 或其他会发布临时分支的操作。
- 合并时保护其他会话的工作区、暂存及未暂存改动，不自动提交、stash 或丢弃其他会话的内容。确有阻塞而无法完成合并时，必须如实说明阻塞及未完成状态，不能宣称本轮工作已完成。
