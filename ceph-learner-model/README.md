# Ceph 学习者模型索引

> 本目录是「用户 Ceph 掌握程度」的 SSOT（唯一权威来源），由 Ceph Tutor 在每次检查点后维护。
> 讲解规则见 [../.claude/output-styles/ceph-tutor.md](../.claude/output-styles/ceph-tutor.md)，理论依据见 [../notes/03-自适应学习理论.md](../notes/03-自适应学习理论.md)。
> 本索引只放全局画像、更新约定和主题索引；每个组件的具体状态放在各自独立的主题文件里。

## 更新约定

- 最近更新：2026-12-21
- 状态等级：
  - `0` 未接触：没讲过或没听过。
  - `1` 有印象：听过定义、看过词表，但还没答对过检查点。
  - `2` 能复述：能用自己的话解释，检查点答对一次。
  - `3` 能预测/应用：能在新场景里预测行为或定位到代码，不同场景答对至少两次。
  - `4` 能迁移：能独立调试、设计取舍或纠正别人的错误解释。
- 置信度：`低`（只有一次弱证据）/ `中`（一次强证据或两次弱证据）/ `高`（两次以上强证据）。
- 证据原则：只有检查点回答、主动提问/补充的准确内容、实际动手结果算证据；「好的」「明白了」不算。
- 遗忘处理：`2` 级及以上超过 14 天没有新证据，置信度记「待复查」，下次用到前先快速验证一次。
- 记录方式：每次检查点后更新对应主题文件中的概念行，并在该文件的「互动日志」追加一行；不记录人格评价，只记录可回到出处的证据。
- 拆分规则：新主题在「主题索引」登记并复制 [_template.md](_template.md)；单个主题文件超过约 150 行或概念过杂时，按子主题拆出新文件。

## 全局画像

- 背景（用户自述）：约 6 年 C++/存储引擎经验（RocksDB、Redis、Pika 等）；分布式存储与 Ceph 从零开始学；目标是在 Ceph 上游拿到一次能合入的提交，同时建立可独立调试的 Ceph 理解。
- 可借用的旧经验钩子：LSM/WAL/compaction、RocksDB 元数据存储选型、C++ 调试、文件系统 inode/dentry 概念、有限域与纠删码数学（已写笔记）。
- 讲解偏好：引导式、先通俗后严谨、分层讲解、每层一个检查点；宁可绕路也要跟上思路；被一次性代劳会失去参与感。
- 理解新概念习惯：先弄清单词本身的含义及与相关词的联系/区别（如 `subvolume` 与 `volume`、`stub`、`is_migrating()`、`epid`/`epdata`、`rs`、`rule_type_is_msr`），再结合一个最小例子抓住核心机制语义；不求细节面面俱到。
- 横向迁移偏好：优先把新机制对照到已熟悉的组件（如 MDS `mkdir` 的“内存 → 日志 → 回复 → 异步刷 metadata pool”对照 RocksDB 的“memtable → WAL → ACK → 异步 flush SST”），并说明类比在哪里成立、哪里不成立。
- 当前任务：CephFS MDS issue #80530（`dump inode` 在启动早期触发 `SnapClient::filter` 断言），以及后续 MDS 机制学习。

## 主题索引

| 主题 | 文件 | 当前摘要 | 最近更新 |
|---|---|---|---|
| MDS（含快照子系统） | [mds.md](mds.md) | 当前主攻；SnapClient、snaprealm/past_parent_snaps 到状态 3，subvolume 到状态 2；#80530 已按方案 B 实现并提交，两个回归用例已在本地 `vstart_runner.py` 通过，待上游 PR/CI | 2026-12-21 |
| CephFS | [cephfs.md](cephfs.md) | 元数据与数据分离：状态 1，待验证 | 2026-12-15 |
| RADOS 与集群角色 | [rados.md](rados.md) | 对象、OSD、PG、MON、MGR、MDS 分工：状态 1，待验证 | 2026-12-15 |
| OSD | [osd.md](osd.md) | 尚未讲解 | — |
| CRUSH | [crush.md](crush.md) | 尚未讲解 | — |
| BlueStore | [bluestore.md](bluestore.md) | 尚未讲解 | — |

## 当前焦点

- 主题：MDS（[mds.md](mds.md)）
- 进行中的检查点：其他调用 `get_subvolume_ino()` 的路径如果发生在 replay 早期，是否仍可能触发同样的断言？本次为什么只把 `CInode::dump` 解耦？
