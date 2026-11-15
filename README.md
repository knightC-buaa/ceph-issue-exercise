# BlueStore / RocksDB 练习集

动手练习仓库。目标不是把 Ceph 学成专家，而是：

- 以 RocksDB 为支点，把已有认知迁移到 BlueStore / Ceph；
- 对 Ceph 和分布式达到 **60 分**：入职后能接住日常开发与排障；
- 每题落在最近发展区：约 70% 在能力内、30% 需要查和想，45–150 分钟可完成。

JD 见 [`../jd-星辰天合.md`](../jd-星辰天合.md)，差距分析见 [`../gap-analysis-星辰天合.md`](../gap-analysis-星辰天合.md)。

## 60 分标准

能走完「现象 → 根因 → 修复 → 线上怎么观测」的闭环：

1. 画出 `object → PG → OSD → BlueStore →（RocksDB 元数据 | 块设备数据）` 的写路径，说清每层一致性边界。
2. 解释 onode / blob / pextent / extent map、WAL / deferred、allocator / freelist 的职责和典型失效模式。
3. 解释副本 vs EC、PG peering/recovery、MON quorum 的基本权衡。
4. 在日志和 perf counter 里定位写放大、延迟抖动、ENOSPC、启动重放、快照删除。
5. 不要求：手写 CRUSH、实现 Paxos、深入内核或文件系统源码。

边界：Raft/Paxos、副本 vs EC、文件系统 I/O 仍是面试生死线。60 分是“能讲清安全性和权衡”，不是“能实现”。

## 目录约定

- `NN-topic-slug/`：一个练习单元，编号递增，slug 说明主题。
- 每个单元自带 `README.md`、骨架源码、公开测试、`test_fixture.h` 和 `Makefile`。
- `common/test_util.h`：公共测试工具（`CHECK` / `report` / `bytes`），所有单元和隐藏用例共用。
- 单元 `README.md` 是题面、约束和评分的唯一来源。
- 练习索引和进度只在本文件维护。
- 注释语言：练习 02/03 用中文注释，04 起用英文；标识符和公开 API 保持英文。
- 出题规范见 [`DESIGN.md`](DESIGN.md)；判题材料在 `.hidden-case/`（gitignored，用户不要看）。

## 判题材料

- `DESIGN.md`：出题方法、测试规则、不剧透规则、新会话检查清单。
- `.hidden-case/`：隐藏用例、参考实现、issue 的详细映射与上游锚点。已加入 `.gitignore`，不进入仓库历史。

## 练习索引

| #    | 单元                                                                  | 主题                        | 难度 | Ceph issue          | 状态                 |
| ---- | --------------------------------------------------------------------- | --------------------------- | ---- | ------------------- | -------------------- |
| 01   | [01-rocksdb-prefix-iteration](01-rocksdb-prefix-iteration/)           | RocksDB 前缀迭代            | ★★   | 58463, 58274        | 代码完成（定位待补） |
| 02   | [02-bluestore-key-encoding](02-bluestore-key-encoding/)               | BlueStore 键编码与排序      | ★★   | 43174               | 待做                 |
| 03   | [03-bluestore-write-path-deferred](03-bluestore-write-path-deferred/) | BlueStore 写路径与 deferred | ★★★  | 64443, 68060        | 待做                 |
| 04   | 04-bluestore-allocator-coalescing                                     | 分配器合并与碎片            | ★★   | 61949, 62815, 75028 | 未开始               |
| 05   | 05-bluefs-log-replay                                                  | BlueFS 日志重放与并发       | ★★★  | 70747, 69481        | 未开始               |
| 06   | 06-rocksdb-tuning-cf-sharding                                         | RocksDB 调优与列族分片      | ★★★  | 64511, 70390, 71609 | 未开始               |
| 加练 | 07-shared-blob-snapshot                                               | 共享 Blob 与快照删除        | ★★★★ | 70390（部分）       | 可选                 |

难度口径：★★ 45–90 分钟；★★★ 90–150 分钟；★★★★ 2 小时以上，可选。

issue 号对应 `~/code/openSource/ceph` 中已修复的问题；详细映射（本地缺陷、上游 file:line、commit）见 `.hidden-case/<unit>/notes.md`。

## 两条线

- **动手线（本仓库）**：BlueStore / RocksDB，发挥 RocksDB 强项。
- **理论线（[`../面试-Ceph-RocksDB-Paxos.md`](../面试-Ceph-RocksDB-Paxos.md)）**：只补三个 60 分必答点——Raft/Paxos 安全性、副本 vs EC、Ceph 数据路径与 peering；不展开实现。

每道单元题包含一个「岗位映射」小节：对应 JD 哪条、面试怎么讲、线上看什么指标。

## 运行

```bash
cd 01-rocksdb-prefix-iteration
make test
```

## 格式化

使用父目录的 `/home/archer/code/.clang-format`（clang-format 16+）。

## 版本控制

本目录是 git 仓库根。构建产物不入库，见 `.gitignore`。
