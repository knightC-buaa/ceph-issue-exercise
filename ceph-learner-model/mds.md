# 主题：MDS（含快照子系统）

> 所属索引：[README.md](README.md)
> 最近更新：2026-12-15

## 当前判断

- 有三条状态 `2`：admin socket 与 `dump inode` 入口；MDLog、journal 与重启回放；启动状态机（能说出 resolve 处理跨 MDS 未决操作、reconnect 处理客户端缓存，rejoin 与 cap 细节待补）。
- 其余 MDS 内部机制（快照域、快照表、线程锁）多为状态 `1` 低置信度，尚未经检查点验证。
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
| 快照 | SnapClient、`cached_version` | 1 | 低 | 2026-12-14 | 复盘 #80530 时讲过初始值为 0 |
| 快照 | snaprealm、`past_parent_snaps` | 1 | 低 | 2026-12-14 | 仅给出过定义；未展开继承与重建机制 |
| 快照 | SnapServer、快照表、MDSTableClient 的状态门控 | 0 | 低 | — | 尚未讲解 |

## 已知误解 / 待澄清

- 2026-12-15：回答「AdminSocket 就绪就能处理 dump inode」遗漏了 `mds_rank != NULL` 这一条件；且 `dump inode` 并不是 AdminSocket 自己处理，而是转入 `MDSRankDispatcher::handle_asok_command` → `command_dump_inode`。主干理解正确，已澄清。

## 待验证检查点

1. 2026-12-16：为什么不能在 `cached_version == 0` 时让 `SnapClient::filter()` 直接返回空集合，而要用断言让进程崩？（对应 SnapClient）
2. 2026-12-14：MDS 已启动并运行很久后，对同一 inode 执行 `dump inode` 是否还会崩？依据哪个值？（对应 `cached_version`）

## 互动日志

| 日期 | 主题 | 证据摘要 | 调整 |
|---|---|---|---|
| 2026-12-14 | issue #80530 页面讲解 | 用户要求重新用通俗风格解释；未答检查点 | 改为分层 + 每层检查点；创建 Ceph Tutor 风格 |
| 2026-12-15 | MDS 简要介绍 | 用户要求先给简要介绍，后要求建立自适应难度机制；未答检查点 | 建立学习者模型；默认每层 1 个新概念、低置信度起步 |
| 2026-12-15 | MDS outline 检查点 | 答对：dump inode 从 AdminSocket 进入，与 MDSRank 启动状态相对独立；遗漏 `mds_rank != NULL` 与转入 MDSRank 处理 | 该概念升到状态 2（置信度中）；下一讲继续第 1 站，保持一次 1–2 个新概念 |
| 2026-12-15 | 第 1 站：mkdir 流程 | 讲解 MDCache 与 MDLog，提出断电检查点；尚未回答 | 等待检查点证据后决定升档或补讲回放 |
| 2026-12-15 | 第 1 站检查点 | 答对：日志已落盘则断电不丢；重启后从日志恢复未刷回 metadata pool 的对象 | MDLog/journal 概念升到状态 2（置信度中）；进入第 2 站启动状态机 |
| 2026-12-16 | 第 2 站检查点 | 答对：resolve 处理跨 MDS 未决操作，reconnect 处理客户端缓存；未展开 rejoin 与 cap 细节 | 启动状态机概念升到状态 2（置信度中）；进入第 3 站 SnapClient |
