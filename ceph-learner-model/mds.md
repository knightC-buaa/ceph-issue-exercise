# 主题：MDS（含快照子系统）

> 所属索引：[README.md](README.md)
> 最近更新：2026-12-21

## 当前判断

- 有状态 `2`：admin socket 与 `dump inode` 入口；MDLog、journal 与重启回放；启动状态机。
- SnapClient 到状态 `3`：能说清第 2→3 站时间线联系，并说明 `cached_version == 0` 时不能返回空集合的原因（未初始化状态无法判断结果，不能拿空集合冒充正确答案）。
- snaprealm、`past_parent_snaps` 到状态 `3`：能判断跨域 rename 后旧父域快照 `s2` 进入 `past_parent_snaps`、自己的快照 `s1` 留在 `srnode.snaps`；能预测 `s2` 已删除但名单残留时，重建缓存会经 `filter()` 把 `s2` 过滤掉。
- subvolume 与快照域关系到状态 `2`：判断 `is_subvolume` 应直接看快照域锚点与 `srnode.is_subvolume()`，并识别 `SnapClient` 同步与否不影响该判断；主动关注历史嵌套 subvolume 兼容和其他 `get_subvolume_ino()` 调用方边界。
- #80530 已完成方案 B 实现并提交：Ceph 提交 `3b7cc95c91c`；vstart 中 replay 场景不再崩溃且 `active` 结果正确；两个 teuthology 回归测试已通过本地 `vstart_runner.py` 实际执行，待上游 PR/CI。
- 其余 MDS 内部机制（快照域、线程锁）多为状态 `1` 低置信度，尚未经检查点验证。
- 下一步默认策略：每层只讲 1 个新概念；术语先挂到旧经验上；每个概念讲完用预测题验证，不默认已掌握。

## 概念状态表

| 领域 | 概念 | 状态 | 置信度 | 最后验证 | 证据/备注 |
|---|---|---:|---|---|---|
| MDS | rank、active/standby、MDSMap | 1 | 低 | 2026-12-15 | 2026-12-15 讲解；检查点未答 |
| MDS | 启动状态机（replay/resolve/reconnect/rejoin/active） | 2 | 中 | 2026-12-16 | 答对：resolve 处理未完成的跨 MDS 操作，reconnect 处理客户端缓存；rejoin 合并缓存与 cap 汇报细节待补 |
| MDS | MDCache（CInode、CDir、CDentry） | 1 | 低 | 2026-12-15 | 2026-12-15 简要介绍；未验证 |
| MDS | MDLog、journal 与重启回放 | 2 | 中 | 2026-12-15 | 答对断电场景：日志落盘后不丢，重启读日志重建未刷回 metadata pool 的对象并刷回；细节补充：回放先重建 MDCache 内存状态，之后按正常刷盘路径写回 metadata pool |
| MDS | admin socket（asok）与 `dump inode` 命令入口 | 2 | 中 | 2026-12-15 | 能指出 dump inode 经 AdminSocket 进入且不等 active；补充细节：需 `mds_rank != NULL`，命令随后转入 `MDSRankDispatcher::handle_asok_command`，不检查 replay/active 状态 |
| MDS | `ceph_assert` 断言与崩溃行为 | 1 | 低 | 2026-12-14 | 复盘 #80530 时讲过 |
| MDS | MDS 线程模型与 `mds_lock` | 0 | 低 | — | 只提过 `admin_socket` 线程；锁与并发尚未讲 |
| 快照 | SnapClient、`cached_version` | 3 | 中 | 2026-12-16 | 场景一：说清与启动状态机的联系（AdminSocket 只查 `mds_rank` 非空，状态机推进并完成同步后 `cached_version` 才非零）。场景二：说清 `cached_version == 0` 表示未初始化、filter 无法判断结果，不能返回空集合瞎猜 |
| 快照 | snaprealm、`past_parent_snaps` | 3 | 中 | 2026-12-18 | 场景一：答对最小例子（`s2` 进入 moved_y 的 `past_parent_snaps`，`s1` 留在自己的 `srnode.snaps`）。场景二：答对删除场景（`s2` 已删除但名单残留时，重建缓存经 `filter()` 过滤掉 `s2`） |
| 快照 | SnapServer、快照表、MDSTableClient 的状态门控 | 1 | 低 | 2026-12-16 | 知道 SnapServer 是权威服务端；MDSTableClient 在状态低于 RESOLVE 时挂起/丢弃应答已讲解但未单独验证 |
| 快照 | subvolume（子卷）与快照域的关系 | 2 | 中 | 2026-12-20 | 能判断 `is_subvolume` 直接看快照域锚点 + `srnode.is_subvolume()`；理解 `SnapClient` 同步进度不影响该判断；主动判断旧 `dump` 对内层 subvolume 根输出 `false` 不符合字段语义；经提示后修正时间线（2020-08 才引入 `ceph.dir.subvolume` 标记） |
| MDS | #80530 修复方案（方案 B）与验证 | 2 | 中 | 2026-12-21 | 拒绝 A 的临时误报；选择修正版 B；明确决定保留新语义 `true`、不为嵌套 subvolume 旧输出做兼容；完成提交 `3b7cc95c91c` 与 vstart 前后对比验证；两个 teuthology 用例已在本地 `vstart_runner.py` 通过，待上游 CI |

## 已知误解 / 待澄清

- 2026-12-15：回答「AdminSocket 就绪就能处理 dump inode」遗漏了 `mds_rank != NULL` 这一条件；且 `dump inode` 并不是 AdminSocket 自己处理，而是转入 `MDSRankDispatcher::handle_asok_command` → `command_dump_inode`。主干理解正确，已澄清。

## 待验证检查点

1. 2026-12-19：其他调用 `get_subvolume_ino()` 的路径如果发生在 replay 早期，是否仍可能触发同样的断言？本次为什么只把 `CInode::dump` 解耦？（对应修复范围）

## 互动日志

| 日期 | 主题 | 证据摘要 | 调整 |
|---|---|---|---|
| 2026-12-14 | issue #80530 页面讲解 | 用户要求重新用通俗风格解释；未答检查点 | 改为分层 + 每层检查点；创建 Ceph Tutor 风格 |
| 2026-12-15 | MDS 简要介绍 | 用户要求先给简要介绍，后要求建立自适应难度机制；未答检查点 | 建立学习者模型；默认每层 1 个新概念、低置信度起步 |
| 2026-12-15 | MDS outline 检查点 | 答对：dump inode 从 AdminSocket 进入，与 MDSRank 启动状态相对独立；遗漏 `mds_rank != NULL` 与转入 MDSRank 处理 | 该概念升到状态 2（置信度中）；下一讲继续第 1 站，保持一次 1–2 个新概念 |
| 2026-12-15 | 第 1 站：mkdir 流程 | 讲解 MDCache 与 MDLog，提出断电检查点；尚未回答 | 等待检查点证据后决定升档或补讲回放 |
| 2026-12-15 | 第 1 站检查点 | 答对：日志已落盘则断电不丢；重启后从日志恢复未刷回 metadata pool 的对象 | MDLog/journal 概念升到状态 2（置信度中）；进入第 2 站启动状态机 |
| 2026-12-16 | 第 2 站检查点 | 答对：resolve 处理跨 MDS 未决操作，reconnect 处理客户端缓存；未展开 rejoin 与 cap 细节 | 启动状态机概念升到状态 2（置信度中）；进入第 3 站 SnapClient |
| 2026-12-16 | 第 3 站：SnapClient | 在副对话中概括了四点主线（本地缓存、权威服务端、sync 回填 cached_version、filter 断言）；随后指出尚未确认第 3 站、未答检查点，且第 2、3 站联系未读通 | 撤回直接进入第 4 站；SnapClient 暂保持状态 1 待验证；规则新增「抓主线、少抠细节」；重讲第 2→3 站时间线 |
| 2026-12-16 | 第 2→3 站时间线检查点 | 答对：AdminSocket 只检查 `mds_rank` 非空、不管启动状态；MDSRank 状态机逐步推进，到快照同步完成后 `cached_version` 才非零 | SnapClient 升到状态 2（置信度中）；继续答断言设计意图检查点 |
| 2026-12-16 | 第 3 站断言设计意图检查点 | 答对：`cached_version == 0` 表示本地快照版本未初始化，filter 无法确定应返回什么集合，不能瞎猜 | SnapClient 升到状态 3（置信度中）；第 3 站完成，进入第 4 站 snaprealm |
| 2026-12-18 | 第 4 站例子检查点 | 答对：`s2` 进 `past_parent_snaps`，`s1` 留在自己的 `srnode.snaps`；用户请求用更具体的例子解释 `build_snap_set` 调用 `filter` 这一段 | snaprealm、past_parent_snaps 升到状态 2（置信度中）；用「s2 被删除后 filter 核实」具体例子重讲 filter |
| 2026-12-18 | 第 4 站删除场景检查点 | 答对：`s2` 已删除时不会出现在可见快照集合，因为 `filter` 会过滤掉它 | snaprealm、past_parent_snaps 升到状态 3（置信度中）；第 4 站完成，进入第 5 站三条件合流与修复方案选择 |
| 2026-12-18 | `dump inode` 调用栈逐层语义 | 主动发现概览链在 `CInode::dump` 与 `SnapRealm::check_cache` 之间漏了 `get_subvolume_ino` 一层；调用栈与每层语义已写入 fix-80530.md | 维持现有状态；未答新检查点（`past_parent_snaps` 为空时停在哪层） |
| 2026-12-18 | 检查点：`past_parent_snaps` 为空 | 答对：停在 `build_snap_set`，不做 `filter`；补充：`check_cache` 仍会读 `SnapClient` 的 `last_created`/`last_destroyed`，但这两个 getter 不触发断言 | snaprealm 链检查点通过；用户自述 snaprealm 不牢固、不熟悉 subvolume，转入 subvolume 与快照域关系讲解 |
| 2026-12-19 | subvolume 与快照域关系讲解 | 用户评价首版「不够清晰直接明了生动、没有阅读欲望」；未答检查点 | 改用具体场景重讲；先结论与人话场景，少贴源码链接 |
| 2026-12-19 | 修复方案 A 讨论 | 用户指出 A 本质是提前拦截、避免走到 `filter()`，代价是 `is_subvolume` 可能临时输出错误值；方向判断正确 | 确认并补充：`cached_subvolume_ino` 计算本身不依赖 SnapClient，错误来自跳过整个 `get_subvolume_ino()`；待决定是否接受该窗口误差 |
| 2026-12-19 | 修复方向取舍 | 用户拒绝方案 A：状态误报不符合 `dump` 语义；要求解释方案 B | 转入方案 B 解释，重点说明 `realm->srnode.is_subvolume()` 的子孙误报陷阱与修正写法 |
| 2026-12-19 | 修复方案文档更新 | 用户要求把「否定 A 的理由」和「修正版 B」写入 fix-80530.md 的 2.5.1 | 2.5.1 已更新：A 标记已否定，B 改为锚点检查 + `srnode.is_subvolume()` 并标推荐；待最终定稿 |
| 2026-12-19 | 修复方案定案与实现 | 追问 `SnapClient` 未同步时能否给出正确 `is_subvolume`，关注历史嵌套 subvolume 与其他 `get_subvolume_ino()` 调用方边界；确定方案 B；完成提交（后续并入嵌套用例后为 `3b7cc95c91c`）、vstart 复验与 teuthology 用例新增 | subvolume 概念升到状态 2（置信度中）；修复方案检查点通过；下一步在 CI 运行回归测试并完成上游 PR |
| 2026-12-20 | 历史嵌套 subvolume 与兼容性决策 | 判断旧 `dump` 对内层 subvolume 根输出 `false` 是错误；修正时间线为 2020-08 标记引入后才可能嵌套；追问具体构造方式并决定保留新语义 `true`；要求将“先内后外手工写 vxattr 可造出嵌套、概率极低”写入 `fix-80530.md` 2.5.3 | 维持 subvolume 状态 2（置信度中，证据增强）；嵌套构造与决策已写入文档 |
| 2026-12-21 | 本地 vstart_runner 运行 80530 回归测试 | 安装 teuthology（uv + 清华镜像）并解决本地 FUSE/helper/setfattr 环境问题；两个用例 `test_dump_inode_nested_subvolume`、`test_dump_inode_during_replay` 均实际运行通过 | 回归测试证据补全；待创建上游 PR/CI |
