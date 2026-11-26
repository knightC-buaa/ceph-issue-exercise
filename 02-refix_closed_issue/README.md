# BlueStore / RocksDB / blk 复现练习题

> 本文件只给症状、起跑点和复现方式，不包含根因、修复思路或上游 fix。
>
> 做题期间请遵守：
>
> 1. 不要执行 `git log --all`、`git branch -a --contains`、`git show <上游修复>`。
> 2. 不要提前读 tracker issue 的 description 和评论，里面可能有根因分析。
> 3. 不要读测试文件里的解释性注释，只看代码和失败输出。
> 4. 完成后再回去对照上游修复。

## 通用信息

- 仓库：`../../../../openSource/ceph`
- 构建目录：`build` 是指向本地构建目录的软链。只构建需要的 target，不要全量构建。
- 每题流程：checkout 起跑点 -> 跑失败用例 -> 记录输出 -> 自己定位和修改 -> 跑测试 -> 保存 `git diff`。
- checkout 时建议静默，避免 commit subject 提前泄露信息：

```bash
git switch --detach <起跑点> >/dev/null 2>&1 || git switch --detach <起跑点>
git rev-parse --short HEAD
```

- 做完一题后回到原分支：`git switch -`
- 本文件不含上游 fix commit；做完一题后再找 Claude 要对照，或自己在完成后查询。

---

## 题目 1：allocator 区间删除（两个子题）— src/os/bluestore/

**Issue**：80417

**症状**：`BtreeAllocator` 和 `Btree2Allocator` 的单元测试中，部分用例失败。失败信息会给出预期的回调和实际回调序列。

### 1A. BtreeAllocator

- 起跑点：`a15904c273c`
- 构建：

```bash
ninja -C build unittest_alloc
```

- 运行：

```bash
build/bin/unittest_alloc --gtest_filter='BtreeAllocator.*'
```

- 预期：部分用例失败。
- 注意：不要读测试文件里的注释，也不要看 checkout 时的 commit subject。

### 1B. Btree2Allocator

- 起跑点：`51c63ca190d`
- 构建：

```bash
ninja -C build unittest_alloc
```

- 运行：

```bash
build/bin/unittest_alloc --gtest_filter='Btree2Allocator.*'
```

- 预期：部分用例失败。
- 注意：不要读测试文件里的注释，也不要看 checkout 时的 commit subject。

> 两个子题使用不同起跑点，分别运行对应 allocator 的用例，互不依赖。

---

## 题目 2：blob merge 断言 — src/os/bluestore/

**Issue**：72848

**症状**：clone/merge blob 的单元测试在断言处 abort。根据 abort 的调用栈和断言信息定位。

- 起跑点：`b7e55dcbd0e`
- 构建：

```bash
ninja -C build unittest_bluestore_types
```

- 运行：

```bash
build/bin/unittest_bluestore_types --gtest_filter='ExtentMapFixture.merge_blob*'
```

- 预期：有测试用例 abort。
- 注意：先记录 abort 栈；不要读测试文件里的注释，也不要提前看上游修复。

---

## 题目 3：16K page 主机上的 BlueFS 启动失败 — src/os/bluestore/

**Issue**：79141

**症状**：page size 为 16K 的主机上，OSD 启动时 BlueFS 断言失败并 abort；4K page 主机正常。

- 起跑点：`8c4e1ceef37`
- 复现：父提交没有现成用例。需要自己构造一个模拟 16K page 的 BlueFS WAL 小写入测试，触发断言。
- 构建：

```bash
ninja -C build ceph_test_bluefs
```

- 运行示例（运行你新增的用例）：

```bash
build/bin/ceph_test_bluefs --gtest_filter='BlueFS_wal.*'
```

- 说明：这题的重点是构造 repro，复现成本高于前两题。不要在父提交里找现成测试，也不要去当前 HEAD 抄测试；HEAD 的测试带有后续解释。

---

## 题目 4：小尺寸块设备关闭时崩溃 — src/blk/

**Issue**：76354

**症状**：`ceph-bluestore-tool` 打开一个尺寸异常小的块设备时，关闭阶段断言失败并 abort，日志形如 `is_valid_io 0~1000 block_size 1000 size 0`；正常尺寸的设备不受影响。

- 起跑点：`5937363e433`
- 复现：父提交没有现成用例。需要自己构造一个尺寸远小于 `bdev_block_size`（默认 4K）的 bdev，例如 512 字节；可复用 `src/test/objectstore/test_bdev.cc` 里已有的 `TempBdev`，`open()` 成功后销毁设备，观察 abort。
- 构建：

```bash
ninja -C build unittest_bdev
```

- 运行示例（运行你新增的用例）：

```bash
build/bin/unittest_bdev --gtest_filter='KernelDevice.<你的用例名>'
```

- 预期：关闭设备时断言失败。
- 注意：不要在父提交里找现成测试，也不要去当前 HEAD 抄测试；只根据代码和失败输出定位。

---

## 暂未收录的模块

本次没有收录 `src/mds/` 和 `src/crimson/` 的题目：

- `src/mds/`：目前找到的可复现案例都是 2024 年的 quiesce 相关修复，起跑点比现有题目老很多，且 pin 的子模块版本与当前工作区不一致，首次构建成本高；暂不作为练习题。
- `src/crimson/`：当前构建目录未启用 `WITH_CRIMSON`，且宿主机缺少 seastar 的构建依赖（如 `ragel`、`libhwloc-dev`），暂时无法构建 crimson 测试。

---

## 完成后的对照

1. 保存自己的修改：

```bash
git diff > refix_<题号>.patch
```

2. 回到原分支：

```bash
git switch -
```

3. 上游 fix commit 没有写在本文件里。做完一题后再找 Claude 要对照，或自己在完成后查询。
