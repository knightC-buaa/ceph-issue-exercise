# Ceph open状态 issue 练习候选

> 日期：2026-11-22
> 仓库：`../../../../openSource/ceph`
> 说明：本文件只记录 issue 链接、现象、复现条件和筛选理由，不含根因、修复思路或上游 fix。

## 筛选口径

- Redmine API：`status=New` + 未指派 + `created_on` 倒序前 1000 条（2025-07-22 至 2026-11-20）。
- 按崩溃 / 断言 / valgrind 关键词过滤，再人工排除已有 PR、正文含 Cause/分析段，以及 `qa_triage`、`AI Summary`、`Raised by Claude Code` 的条目。
- 截至 2026-11-22，下列三条在 tracker 上均为 `New`、未指派，GitHub 仓库也没有对应 PR。

## 候选 1：#76721 osdmaptool --print 崩溃

- Issue：https://tracker.ceph.com/issues/76721
- 模块：OSDMap / `src/tools/osdmaptool.cc`
- 症状：`osdmaptool --print` 对特定 osdmap 进程 abort；issue 只给了 gdb 栈、复现命令和附件，没有根因分析。
- 复现：
  - 下载附件：https://tracker.ceph.com/attachments/download/8106/map.336
  - 运行：`./build/bin/osdmaptool --print map.336`
- 本地验证：2026-11-22 在 `c9664d9cdfb` 的构建上执行，`exit 134`，复现成立。
- 优点：单文件输入，不需要集群或造数据；适合 gdb / valgrind。
- 注意：需要一定的内存/生命周期调试经验。

## 候选 2：#82488 ceph_test_rados_api_stat_pp abort

- Issue：https://tracker.ceph.com/issues/82488
- 模块：RADOS / librados 测试
- 症状：`ceph_test_rados_api_stat_pp` 的全部用例通过后，进程以 `std::bad_variant_access` abort。
- 复现：
  - 构建：`ninja -C build ceph_test_rados_api_stat_pp`
  - 先起一个可用的 vstart 单机集群，再运行 `build/bin/ceph_test_rados_api_stat_pp`。
- 注意：issue 中只出现过一次，可能是 flaky；先确认本地是否能稳定复现，再投入定位。

## 候选 3：#82737 ceph-fuse 读到旧数据

- Issue：https://tracker.ceph.com/issues/82737
- 模块：CephFS client / ceph-fuse
- 症状：两个挂载点 A、B；A 读过后，B 写入并 `fsync` + `close`，A 再读仍可能返回旧数据。作者在 libfuse 2 下复现 17/20。
- 复现：
  - 起一个可用的 CephFS（vstart 单机即可），准备两个挂载点。
  - 使用链接 libfuse 2 的 ceph-fuse（发行版包通常如此；自行构建时需确认链接版本）。
  - 按 issue 的步骤操作，并用 `fuse_disable_pagecache=true` 和 libfuse 3 做对照。
- 注意：不是纯单测，需要写集成复现脚本；libfuse 2 的环境是主要门槛。

## 建议

优先从 #76721 开始：附件现成、本地已验证复现、无需集群，适合先走完“复现 -> 定位 -> 修复 -> 验证”的完整流程。

## 已有记录

- [tmp-fix-83356-aborted.md](tmp-fix-83356-aborted.md) — #83356，EC recovery 在 `get_sparse_buffer` 中的 abort；当前分支 `fix-83356`，失败测试已就位。
- [fix-76721.md](fix-76721.md) — #76721，`osdmaptool --print map.336` 退出阶段 SIGSEGV；已完成稳定复现，待定位。
