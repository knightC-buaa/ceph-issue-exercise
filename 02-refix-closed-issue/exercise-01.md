# 练习 01：allocator 区间删除（BtreeAllocator / Btree2Allocator）

> 日期：2026-11-16
> 仓库：`../../../../openSource/ceph`
> 构建目录：`build` -> 本地构建目录（软链目标）
> Issue：80417

## 0. 练习约束（来自 README）

做题期间遵守：

1. 不执行 `git log --all`、`git branch -a --contains`、`git show <上游修复>`。
2. 不提前读 tracker issue 的 description 和评论。
3. 不读测试文件里的解释性注释，只看代码和失败输出。
4. 完成后再回去对照上游修复。

> 过程记录：本次在读取 `src/test/objectstore/Allocator_test.cc` 时，误把 1466–1505 行的解释性注释一并读了进来，注释中直接给出了根因和修法，违反了第 3 条。后文仍会从失败输出和实现代码独立推导，但这次污染会如实保留在这里。是否重做 1A 的定位环节由本人决定。

## 1. 环境与起跑点

- 起始分支：`main`（`c9664d9cdfb`），工作区干净（仅有未跟踪的 `src/qatlib`、`src/qatzip`）。
- 1A 起跑点：`a15904c273c`
- 1B 起跑点：`51c63ca190d`
- checkout 使用静默方式，避免 commit subject 泄露信息：

```bash
git switch --detach a15904c273c >/dev/null 2>&1 || git switch --detach a15904c273c
git rev-parse --short HEAD

# >/dev/null 2>&1  把标准输出丢到 /dev/null，2>&1 把标准错误也重定向到同一个地方。
#       效果：这条命令什么也不打印。原因就是「避免 commit subject 提前泄露信息」 
# || git switch --detach a15904c273c, 前者exit code不为0 才执行后者, 意思就是
#       静默切换失败就直接切换, 方便我看到错误原因是什么
```

## 2. 1A：BtreeAllocator

### 2.1 复现与初步定位

**构建**

```bash
ninja -C build unittest_alloc
```

构建日志：`ex01a_build.log`（本地临时文件）

**运行**

```bash
build/bin/unittest_alloc --gtest_filter='BtreeAllocator.*'
```

**失败输出**

```plaintext
src/test/objectstore/Allocator_test.cc:1487: Failure
    src/test/objectstore/Allocator_test.cc:1488: Failure
    src/test/objectstore/Allocator_test.cc:1489: Failure
    src/test/objectstore/Allocator_test.cc:1520: Failure
    src/test/objectstore/Allocator_test.cc:1527: Failure
    src/test/objectstore/Allocator_test.cc:1528: Failure
```

**调试环境准备**（基本也是交给 claude 完成的）

- `.vscode/{launch.json, tasks.json}` 使得可以一键 F5 图形化界面调试

- `.vscode/c_cpp_properties.json` 解决 F12 跳转问题：

  - `compileCommands` 默认路径是 **`${workspaceFolder}/compile_commands.json`**，但是 ceph 的在 `./build/compile_commands.json`，显式配置一下路径即可

**粗略定位**

```bash
BtreeAllocator.try_remove_run_starting_before_query
```

### 2.2 BtreeAllocator机制简单理解

- 管理BlueStore OSD 的数据块设备空闲空间

- 是 `Allocator` 接口（Allocator.h）的一个实现，负责 OSD 的 block device 上空闲区域的登记与分配。它不管文件系统元数据、也不管整个物理盘——只管"这块设备上哪些字节区间现在是空的"。同一接口还有 `AvlAllocator`、`HybridAllocator` 等实现，可以通过 `bluestore_allocator` 配置切换

- 内部**两棵 B 树**同时维护同一批空闲段，只是排序维度不同：

  | 树                               | 键              | 用途                                                              |
  | -------------------------------- | --------------- | ----------------------------------------------------------------- |
  | `range_tree`（`btree_map`）      | `start → end`   | 按**偏移**排序，找"从 cursor 往后第一个放得下的"（**first-fit**） |
  | `range_size_tree`（`btree_set`） | `{size, start}` | 按**大小**排序，找"刚好放得下的最小空闲段"（**best-fit**）        |

  关键约束：两棵树必须**段数永远一致**，任何增删都要成对操作

- **空间充裕**且碎片少时，用偏移树做 **first-fit**：连续分配，落盘局部性好，`lbas[]` 数组就是按 2 的幂大小的 cursor，让同类大小的分配聚在同一片区域（_allocate）。

- **空间紧张**或碎片严重时（`max_size < range_size_alloc_threshold` 或 `free_pct < range_size_alloc_free_pct`），切到大小树做 **best-fit**，尽量不浪费大空洞（BtreeAllocator.cc:276-288）

### 2.3 用例语义与 collect() 定位

**测试场景**

```plaintext
# 截至collect()之前的空闲空间分布

device_size = 1 GiB = 16384 × 64KiB        坐标单位: _64k (64 KiB)

0                100        200      300   350                      16384
|----------------|//////////|--------|/////|-------------------------|
     未登记           FREE     未登记    FREE          未登记
                  [100,200)          [300,350)
                   len=100            len=50
                       ↑
                    query [150,180) 即将从这里发起
                   (由 collect() 的 start=150, size=30 决定)

# collect(a, 150, 30)之后预期结果

0                100   150  180  200      300   350                     16384
|----------------|/////|xxxx|/////|--------|/////|------------------------|
      未登记        FREE  已删除  FREE    未登记  FREE         未登记
                 [100,150)    [180,200)      [300,350)
                   len=50      len=20         len=50
                     ↑           ↑
                 原 [100,200) 被查询 [150,180) 从中间挖开，变成两个独立 run
                 
    # run: 连续段 / 区间段
    #     历史上这个词来自磁盘/文件系统的 “extent run”：一段物理相邻的块
    #     同义词在本项目里还有 range / segment / extent
```

结论: 问题发生在collect()

**`collect()` / `_try_remove_from_tree()`**

- collect()基本没干啥事 就调用了一下_try_remove_from_tree()

- _try_remove_from_tree() 

  - auto rs = range_tree.find(start); 这一行 断不住 因为存在着编译器优化 O2级别, 但是可以观察后续行为, 后续命中了if (rs == range_tree.end() || rs->first >= end), <span style="color:#2ea121">**这里已经不符合预期了, 所以find()存在问题**</span>

  - tips:  <span style="color:#3370ff">应对编译器优化</span>, 可选的方式有很多, a 显式打印想看的东西(参见章节 6 cpp tips) b 关闭指定函数的优化

    ```cpp
    __attribute__((optimize("O0")))
    void target_func() {
        //...
    }
    ```

### 2.4 range_tree.find(start) (语义问题)

- 这一层 模板套模板 很不好调试

- ```cpp
  // 以下是处理过的 调用顺序
  btree_container::find<Key>(key)
  range_tree_t::find<Key>(key)       //  <--- 到这一层先停下来看一下 函数语义:
             // Finds the iterator corresponding to a key or 
             // returns end() if the key is not present.
  range_tree_t::internal_find<Key>(key)
  // ...
  
  // 好在claude很擅长帮我把冗余信息处理得干净漂亮   BtreeAllocator.h:117
  // range_tree_t = btree::internal::btree<btree::internal::map_params<...>>
  // range_tree_t取代后面这一大坨 栈帧就看起来更加清晰了 ⬆️
  ```

- range_tree_t::find<Key>(key)       Finds the iterator corresponding to a key or returns end() if the key is not present.    查找与给定 key 对应的迭代器；若该 key 不存在，则返回 end()

  - <span style="color:#ed7b2f">**这里是find的精确语义  我反应迟钝了, 其实这就是经典的 {find  lower_bound  upper_bound}三兄弟中的find(精确查找)**</span>, 而这里显然应该使用lower_bound, 再处理rs的各种情况

### 2.5 修复三处failure 还剩三处待修

**主要的修复就是将find换成了lower_bound() 再处理了一些边界情况**

```cpp
  // 做完以下动作 rs 是地址序上 第一段与 [start, end) 相交的空闲 run;
  //    start 仍然是原始查询起点，尚未被夹到 run 边界
  auto rs = range_tree.lower_bound(start);

  // 覆盖 start 的 run 可能起点在 start 之前；lower_bound() 只返回
  // 起点 >= start 的第一段 run，所以当前驱的终点伸进查询区间时，
  // 需要回退一步。
  if (rs != range_tree.begin()) {
    auto prev = std::prev(rs);
    if (prev->second > start) {
      rs = prev;
    }
  }
  // 没有任何 run 与 [start, end) 相交：整个查询区间都上报为非空闲。
  if (rs == range_tree.end() || rs->first >= end) {
    cb(start, size, false);
    return;
  }
```

```bash
# 剩余的failure

src/test/objectstore/Allocator_test.cc:1520: Failure
src/test/objectstore/Allocator_test.cc:1527: Failure
src/test/objectstore/Allocator_test.cc:1528: Failure
```

**相较于 2.1 的粗略定位 原有的6处failure 已经降低至3处**

### 2.6 剩余三处failure 修完 全绿

```cpp
// 先翻译一下测试函数的语义
/*
 * Btree：后继迭代器在调用 _process_range_removal() 之前被缓存了下来，
 * 而该函数会对 range_tree 执行 erase / emplace 操作，从而使这个迭代器失效。
 * 修复方案是：等 _process_range_removal() 完成它的所有修改之后，
 * 再通过 range_tree.lower_bound(end) 重新获取迭代器。
 *
 * 测试场景：存在区间 [0,10)、[20,30)、[40,50)，查询范围是 [0,45)。
 * 由于查询起点恰好落在第一个区间上，所以不涉及（区间）查找。
 * [0,10) 被整体 erase 掉后，btree 叶子节点中剩余的槽位会整体下移一格：
 * 此时缓存的"后继迭代器"就会落在 [40,50) 上，跳过 [20,30)，
 * 错误地把 [20,30) 报告为"空闲"。
 */
```

- 基本定位了 就是下面这一陀代码出的问题, 我其实不是很理解

- next_rs 只是一个副本, 随后也并未传入_process_range_removal()

- _process_range_removal() 在某些case下 erase了rs, rs后移了, 但是next_rs也会后移

  - 因为这是b树的特性  

  - **特定分支**下 改法很简单 那就是rs = range_tree.erase(rs); 同时删掉next_rs, 不再需要它来辅助步进;

  - <span style="color:#2ea121">**改完就所有测例通过了**</span>, 但是<span style="color:#ed7b2f">**并不是所有的分支我都确定改对了, 参见下一节 补充更全面的测例 来保障测试覆盖率**</span>

**以下是问题代码**

```cpp
    auto next_rs = rs;
    ++next_rs;

    if (start < rs->first) {
      cb(start, rs->first - start, false);
      start = rs->first;
    }
    auto range_end = std::min(rs->second, end);
    _process_range_removal(start, range_end, rs); // 就像240行注释所说的 此处的rs被erase 会连带影响next_rs
    cb(start, range_end - start, true);
    start = range_end;

    rs = next_rs;
```

### 2.7 测例全面覆盖-揪出两个失败测例(ai)

**(claude来执行 我只提供大纲 思路)**

> 动机：2.6 的改法让原有 3 条测例通过了，但"通过"只证明了**整段 erase**这一条路径正确。
> 本节从 `_process_range_removal()` 的分支结构出发设计测例，目标是：分支覆盖 × 边界语义 × 树规模，三个维度都补齐。
> 只改测试文件 `src/test/objectstore/Allocator_test.cc`，不动实现。

#### 2.7.1 设计依据：先数分支

`_process_range_removal(start, end, rs)`（`src/os/bluestore/BtreeAllocator.cc:124`）对单个 run 有 4 种处理方式。
注意这里的 `start/end` 是**本轮 子区间**的边界，不是整个查询：

```cpp
bool left_over  = (rs->first  != start);
bool right_over = (rs->second != end);
```

| 分支                                        | 条件                 | 树操作（BtreeAllocator.cc:134-162）        | 返回后 `rs` 的状态                                |
| ------------------------------------------- | -------------------- | ------------------------------------------ | ------------------------------------------------- |
| **`!left_over && !right_over`**（整段删除） | 两者都为 false       | `rs = range_tree.erase(rs)`                | 下一个 run，**有效**                              |
| **`left_over && !right_over`**（只裁左边）  | `left_over` 为 true  | `rs->second = start`（原地改）             | 被裁短的左半段，**没有前进**                      |
| **`!left_over && right_over`**（只裁右边）  | `right_over` 为 true | `erase(rs)` + `emplace(右段)`              | **悬空**（第 155 行没有把 erase 返回值赋回 `rs`） |
| **`left_over && right_over`**（双侧裁剪）   | 两者都为 true        | 原地改 `rs->second` + `emplace_hint(右段)` | 左半段；`emplace_hint` 若导致节点分裂则**失效**   |

而外层循环（`BtreeAllocator.cc:238-260`）每一轮结束后都**无条件继续使用 `rs`**：

```cpp
} while (rs != range_tree.end() && rs->first < end && start < end);
```

<span style="color:#ed7b2f">**核心结论：只有 `!left_over && !right_over`（整段删除）的 `rs` 是"合法后继"。现有 3 条测例恰好只走到了 `!left_over && !right_over`、`!left_over && right_over`、`left_over && right_over`，`left_over && !right_over` 完全没被覆盖，所以 2.6 的改法看起来全绿，实际上是不完整的。**</span>

#### 2.7.2 覆盖矩阵

现有测例 = 2.2 之前就存在的 3 条；新增测例 = 本节添加的 18 条（12 条单叶 + 6 条多节点/分裂）。

| 维度 / 分支                                            | 现有测例                                                           | 新增测例                                                                                                                                                                                                                                                                                                       |
| ------------------------------------------------------ | ------------------------------------------------------------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 早退 `rs == end()`（查询在所有 run 之后）              | `try_remove_entirely_past_free_runs`                               | —                                                                                                                                                                                                                                                                                                              |
| 早退 `rs->first >= end`（查询落在两个 run 之间的 gap） | 无                                                                 | `try_remove_query_inside_gap`、`try_remove_query_touching_run_end`、`try_remove_query_touching_run_start`                                                                                                                                                                                                      |
| `prev()` 回退（run 起点 < 查询起点）                   | `try_remove_run_starting_before_query`                             | `try_remove_inside_last_run`（`lower_bound` 返回 `end()` 后的回退）、`try_remove_query_spanning_many_nodes`（跨叶回退）                                                                                                                                                                                        |
| 前导 gap（查询起点 < run 起点）                        | 无                                                                 | `try_remove_query_starting_before_run`、`try_remove_whole_run_with_gaps_on_both_sides`、`try_remove_query_ending_at_run_end`、`try_remove_query_spanning_both_runs`、`try_remove_all_free_space`                                                                                                               |
| `!left_over && !right_over` 整段 erase                 | `try_remove_iterator_stays_valid_across_removal`                   | `try_remove_exact_run`、`try_remove_whole_run_with_gaps_on_both_sides`、`try_remove_query_ending_at_run_end`、`try_remove_query_spanning_both_runs`、`try_remove_all_free_space`、`try_remove_across_root_split`、`try_remove_spanning_leaves`、`try_remove_emptying_a_leaf`、`try_remove_across_three_levels` |
| `left_over && !right_over`（只裁左）+ 继续             | 无                                                                 | `try_remove_query_extending_past_run`（**会挂**，见 2.7.4）、`try_remove_query_spanning_many_nodes`（首段 `left_over && !right_over`，**会挂**）                                                                                                                                                               |
| `!left_over && right_over`（只裁右）                   | `try_remove_iterator_stays_valid_across_removal`（末段 `[40,45)`） | `try_remove_query_starting_before_run`、`try_remove_query_spanning_many_nodes`（末段 `!left_over && right_over`）                                                                                                                                                                                              |
| `left_over && right_over`（双侧裁剪）                  | `try_remove_run_starting_before_query`                             | `try_remove_inside_last_run`（命中最后一个 run）、`try_remove_inside_run_forcing_leaf_split`（满叶 + `left_over && right_over`）                                                                                                                                                                               |
| 迭代器失效（`emplace_hint` 后）                        | 无                                                                 | `try_remove_inside_run_forcing_leaf_split`（15 run 填满根叶，插入触发分裂；旧 `rs++` 越界读）                                                                                                                                                                                                                  |
| 循环结束后的尾部 gap                                   | 无                                                                 | `try_remove_whole_run_with_gaps_on_both_sides`、`try_remove_query_spanning_both_runs`、`try_remove_query_extending_past_run`                                                                                                                                                                                   |
| 半开区间精确边界                                       | 无                                                                 | `try_remove_query_touching_run_end`、`try_remove_query_touching_run_start`、`try_remove_query_ending_at_run_end`、`try_remove_exact_run`                                                                                                                                                                       |
| 空树                                                   | 无                                                                 | `try_remove_on_empty_tree`                                                                                                                                                                                                                                                                                     |
| 全删空 + 复用                                          | 无                                                                 | `try_remove_all_free_space`（单叶，删空后重新 `init_add_free`）                                                                                                                                                                                                                                                |
| 多叶 / 跨内部节点                                      | 无                                                                 | `try_remove_across_root_split`（16 run，根分裂后跨两叶）、`try_remove_spanning_leaves`（40 run，跨叶）、`try_remove_across_three_levels`（250 run，三层）、`try_remove_inside_run_forcing_leaf_split`（15 run 根叶分裂）、`try_remove_query_spanning_many_nodes`（2000 run，**会挂**）                         |
| 节点下溢 / 合并                                        | 无                                                                 | `try_remove_emptying_a_leaf`（连续删除 16 段 > 单节点容量 15）                                                                                                                                                                                                                                                 |
| 根节点塌缩                                             | 无                                                                 | `try_remove_across_root_split`（16 run 删到剩 8，根塌缩回单叶）、`try_remove_across_three_levels`（3 层降到 2 层）                                                                                                                                                                                             |
| `range_size_tree` 与 `range_tree` 一致性               | 无                                                                 | `try_remove_across_three_levels`、`try_remove_inside_run_forcing_leaf_split`、`try_remove_query_spanning_many_nodes` 末尾调用 `allocate()`                                                                                                                                                                     |

#### 2.7.3 测试基础设施

新增三个 helper（`Allocator_test.cc:1423`、`:1434`、`:1443`）：

- `init_two_runs(a)`：统一 fixture `[100,200)` + `[300,350)`（单位 `_64k`），12 条单叶测例共用。
- `init_alternating_runs(a, n)`：造 `n` 个 64K 空闲 run 与 64K 占用间隔交错，run i 位于 `[2i*_64k, (2i+1)*_64k)`。
- `runs_except(n, lo, hi)`：返回该布局删除 run `[lo, hi]` 后应剩的空闲段，供多节点测例断言 `extents()`。

强化了 `collect()`（`Allocator_test.cc:1393`）——这是**所有**测例（包括 Avl）的公共出口，新增了"回调记录必须铺满查询"的不变量：

```cpp
// 记录必须有序、非空、首尾相接，且恰好铺满 [start, start + size)
uint64_t next = start;
for (const auto& r : recs) {
  EXPECT_EQ(next, r.offset) << "records must be contiguous and ordered";
  EXPECT_GT(r.length, 0u) << "zero-length callback record";
  next += r.length;
}
EXPECT_EQ(start + size, next) << "records must cover the whole query";
```

这个校验的价值在 2.7.4 会体现：`left_over && !right_over` 分支的下溢会产生天文数字长度的记录，`next` 立刻对不上。

#### 2.7.4 新增测例与实测结果

**单叶测例（12 条，`Allocator_test.cc:1597` 起）**：

| 测例                                           | 场景        | 覆盖点                                                                        |
| ---------------------------------------------- | ----------- | ----------------------------------------------------------------------------- |
| `try_remove_query_starting_before_run`         | `[50,150)`  | 前导 gap + `!left_over && right_over` 右裁剪                                  |
| `try_remove_whole_run_with_gaps_on_both_sides` | `[80,210)`  | 前导 gap + `!left_over && !right_over` 整段删 + 尾部 gap                      |
| `try_remove_query_inside_gap`                  | `[210,220)` | 早退 `rs->first >= end`                                                       |
| `try_remove_query_extending_past_run`          | `[150,250)` | **`left_over && !right_over`（只裁左）+ 继续** + 尾部 gap                     |
| `try_remove_query_touching_run_end`            | `[200,300)` | 半开区间，恰好贴住下一个 gap（早退）                                          |
| `try_remove_query_touching_run_start`          | `[50,100)`  | 半开区间，恰好贴住 run 头（早退）                                             |
| `try_remove_exact_run`                         | `[300,350)` | 精确整段（非首个 run）                                                        |
| `try_remove_query_ending_at_run_end`           | `[50,200)`  | 前导 gap + `!left_over && !right_over` 整段删 + 终点恰好对齐 run 尾           |
| `try_remove_inside_last_run`                   | `[320,330)` | `lower_bound` → `end()` + `prev` 回退 + `left_over && right_over`（双侧裁剪） |
| `try_remove_query_spanning_both_runs`          | `[50,400)`  | 一次调用跨两个 run + 中间 gap + 尾部 gap                                      |
| `try_remove_on_empty_tree`                     | 空树        | 空树早退                                                                      |
| `try_remove_all_free_space`                    | `[0,400)`   | 全删空（多个 `!left_over && !right_over`）+ 重新 `init_add_free` 可复用       |

**多节点测例（6 条，`Allocator_test.cc:1845` 起）**：

规模依据：`btree_map<uint64_t, uint64_t>` 的 `kValueSize = 16`，`TargetNodeSize = 256`
（`src/include/cpp-btree/btree_map.h:74`、`btree.h:404-416`），每节点约 **15 个元素**，两层最多 `16 × 15 = 240` 个。
所以 16 个 run 会让根节点分裂成两叶，40 个 run 有多个叶，250 个 run 需要三层树，**2000 个 run 必然是多层树**。

| 测例                                       | 场景                                            | 覆盖点                                                                                                                                                       |
| ------------------------------------------ | ----------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| `try_remove_across_root_split`             | 16 run，删除 run 4~11（跨两叶）                 | 根分裂后的跨叶 erase；删到剩 8 个 run，根节点塌缩回单叶                                                                                                      |
| `try_remove_spanning_leaves`               | 40 run，删除 run 10~19                          | 跨叶 `erase`，迭代器在节点间跳转                                                                                                                             |
| `try_remove_emptying_a_leaf`               | 40 run，连续删除 run 12~27（16 段 > 单节点 15） | 叶节点被删空，触发下溢 / 合并                                                                                                                                |
| `try_remove_across_three_levels`           | 250 run，删除 run 50~199                        | 三层树跨内部节点（3 层降到 2 层）；结束后 `allocate()` 校验两棵树一致                                                                                        |
| `try_remove_inside_run_forcing_leaf_split` | 15 run（填满根叶），查询完整落在 run 14 内      | `left_over && right_over`（双侧裁剪）+ 根叶分裂；旧 `rs++` 在分裂后越界读（valgrind: 8 bytes past a 256-byte block）                                         |
| `try_remove_query_spanning_many_nodes`     | 2000 run，查询从 run 500 中间到 run 1500 中间   | `prev()` 跨叶、首段 `left_over && !right_over` 分支 + 继续、末段 `!left_over && right_over` 分支、erase 跨叶；结束后 `allocate()` 校验两棵树一致（**会挂**） |

**运行结果**：

```bash
ninja -C build unittest_alloc

# 跑除两条已知会挂的用例之外的 Btree 测例
build/bin/unittest_alloc --gtest_filter='BtreeAllocator.*-BtreeAllocator.try_remove_query_extending_past_run:BtreeAllocator.try_remove_query_spanning_many_nodes'
# => 19 tests PASSED（18 条新增 + 3 条原有 - 2 条排除）

build/bin/unittest_alloc --gtest_filter='AvlAllocator.*'
# => 2 tests PASSED（collect() 的不变量对 Avl 同样成立）
```

另外两条**超时挂死**：

```bash
timeout 10 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.try_remove_query_extending_past_run'
echo $?   # 124，即超时
```

### 2.8 ai修复测例

要求: 自己修复, 修复完写文档说清楚你的修复思路 过程 和修改了哪些东西, 修复完把你改掉的代码恢复原样, 我自己重新古法debug

#### 2.8.1 复现：确认是死循环，不是断言失败

```bash
ninja -C build unittest_alloc
timeout 10 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.try_remove_query_extending_past_run'
# 10 秒内没有出现 [ OK ]，进程被 timeout 杀掉
```

现象与 2.7.4 的推断一致：**没有任何断言失败，就是外层 `do/while` 死循环**。每轮还会
`recs.push_back()` 一条长度是天文数字的记录，内存持续增长。所以复现时务必用
`timeout` 或 `--gtest_filter`，不要直接跑整个 `unittest_alloc`。

#### 2.8.2 根因：`left_over && !right_over` 分支之后 `rs` 根本没有前进

测试场景：fixture `[100,200)` + `[300,350)`（单位 `_64k`），查询 `[150,250)`。

| 轮次 | `rs` 进入   | `start` | `range_end`        | 命中分支                             | 本轮结束后                                                                                                                          |
| ---- | ----------- | ------- | ------------------ | ------------------------------------ | ----------------------------------------------------------------------------------------------------------------------------------- |
| 1    | `[100,200)` | 150     | `min(200,250)=200` | `left_over && !right_over`（只裁左） | `rs` 原地缩成 `[100,150)`，**没有后继**；`start = 200`                                                                              |
| 2    | `[100,150)` | 200     | `min(150,250)=150` | `left_over && !right_over`           | `range_end(150) < start(200)`：`num_free -= (150-200)` 发生 uint64 下溢；`rs->second` 被写回 200 变回 `[100,200)`；`start` 退回 150 |
| 3    | `[100,200)` | 150     | `min(200,250)=200` | `left_over && !right_over`           | 与第 1 轮完全相同 → 死循环                                                                                                          |

根因一句话：<span style="color:#e64340">**每轮结束后 `rs` 都必须指向“下一个与剩余查询相交的 run”，但 `_process_range_removal()` 的 4 个分支没有一个是无条件满足这一点的；2.6 的 `rs = range_tree.erase(rs)` 只覆盖 `!left_over && !right_over` 分支，对 `left_over && !right_over` 分支完全无效（`left_over && !right_over` 分支连 erase 都不调用）。**</span>

另外注意：`left_over && !right_over` 分支在 `range_end < start` 时会把 `rs->second` 写回一个更大的值，并让 `num_free` 下溢，
所以死循环不是“原地空转”，而是带着状态倒退的空转——这也解释了为什么内存会持续涨。

#### 2.8.3 修复：不跨调用持有迭代器，每轮统一重新 `lower_bound`

修改前（2.6 之后的代码）：

```cpp
    // 因为b树的特性 erase(rs) 会影响到next_rs, 所以步进不应该由next_rs来保障, 而应该由erase(rs)的返回值保障
    // auto next_rs = rs;
    // ++next_rs;

    if (start < rs->first) {
      cb(start, rs->first - start, false);
      start = rs->first;
    }
    auto range_end = std::min(rs->second, end);
    _process_range_removal(start, range_end, rs);
    cb(start, range_end - start, true);
    start = range_end;

    // rs = next_rs;
  } while (rs != range_tree.end() && rs->first < end && start < end);
```

修改后（`src/os/bluestore/BtreeAllocator.cc:238-260`）：

```cpp
    if (start < rs->first) {
      cb(start, rs->first - start, false);
      start = rs->first;
    }
    auto range_end = std::min(rs->second, end);
    _process_range_removal(start, range_end, rs);
    cb(start, range_end - start, true);
    start = range_end;

    // _process_range_removal() may shrink (in place) or erase rs, so no
    // iterator held across the call is a valid successor. Re-acquire the
    // first run starting at or after the position just processed.
    rs = range_tree.lower_bound(start);
  } while (rs != range_tree.end() && rs->first < end && start < end);
```

有效改动只有 1 行（新增 `rs = range_tree.lower_bound(start);`），并删除了 5 行已经过时的
`next_rs` 草稿注释。执行到这里时 `start == range_end`，即“已处理部分的右边界”。

> 原 `FIXME: this is apparently wrong since _process_range_removal might invalidate
> existing iterators` 描述的正是这个 bug，修复后已经解决；为保持 diff 最小，本次没有动它。

#### 2.8.4 为什么 `lower_bound(start)` 对 4 个分支都成立

记当前 run 为 `R = [R.first, R.second)`，本轮移除 `[start, range_end)`，其中
`range_end = min(R.second, end)`，并在调用前已把 `start` 夹到 `R.first`。

| 分支                                        | 条件                                | `range_end` 取值 | 调用后树的变化                                     | `lower_bound(start)` 指向           | 循环行为                      |
| ------------------------------------------- | ----------------------------------- | ---------------- | -------------------------------------------------- | ----------------------------------- | ----------------------------- |
| **`!left_over && !right_over`**（整段删除） | `left_over=false, right_over=false` | `R.second`       | 删除 `R`                                           | 下一个 run（`first > start`）       | 继续或退出                    |
| **`left_over && !right_over`**（只裁左）    | `left_over=true, right_over=false`  | `R.second`       | `R` 原地变成 `[R.first, start)`                    | 下一个 run（`first > start`）       | 继续或退出                    |
| **`!left_over && right_over`**（只裁右）    | `left_over=false, right_over=true`  | `end`            | 删除 `R`，插入右段 `[end, R.second)`               | 右段本身（`first == end == start`） | `rs->first < end` 为假 → 退出 |
| **`left_over && right_over`**（双侧裁剪）   | 两者都为 true                       | `end`            | 左半段 `[R.first, start)` + 右段 `[end, R.second)` | 右段本身（`first == end == start`） | 退出                          |

- 关键不变量：每轮结束时 `start` 就是“已处理部分的右边界”。所有 run 互不重叠且按地址有序，
  所以“下一个待处理 run”恰好是地址序上第一个 `first >= start` 的 run —— 这正是 `lower_bound(start)` 的定义。
- `!left_over && right_over` / `left_over && right_over` 情况下右段从 `end` 开始，`lower_bound` 确实会找到它，但 `rs->first < end` 为假，
  循环直接退出，不会重复处理；剩余查询为空，尾部 `if (start < end)` 也不会再回调。
- 复杂度：每访问一个 run 做一次 O(log n) 的 `lower_bound`，整体 O(k log n)，与原来同阶，无性能退化。
- 为什么不继续用 `erase()` 的返回值？只有 `!left_over && !right_over` 会 erase；`left_over && !right_over` 是原地改、`!left_over && right_over` 需要把返回值赋回、`left_over && right_over` 是
  `emplace_hint`。三套机制各管一段，正是 2.7.1 表里列出的坑。重新 `lower_bound` 把“如何步进”
  从 4 个分支收敛成 1 条规则，不再依赖任何跨调用的迭代器。

修复后的执行轨迹（fixture `[100,200)` + `[300,350)`，查询 `[150,250)`）：

| 轮次 | `rs` 进入                        | `start` | `range_end` | 分支                       | 本轮结束后                                                      |
| ---- | -------------------------------- | ------- | ----------- | -------------------------- | --------------------------------------------------------------- |
| 1    | `[100,200)`                      | 150     | 200         | `left_over && !right_over` | `cb(150,50,true)`；树变为 `{[100,150), [300,350)}`；`start=200` |
| —    | `lower_bound(200)` → `[300,350)` |         |             |                            | `rs->first(300) < end(250)` 为假 → 退出循环                     |
| 尾部 | —                                | 200     | —           | —                          | `cb(200,50,false)`，恰好是 gap `[200,250)`                      |

结果：`recs = {(150,50,true), (200,50,false)}`，`get_free()` 减少 `50 * _64k`，剩余
`extents = {[100,150), [300,350)}`，与测例期望完全一致。

#### 2.8.5 具体修改了哪些东西

| 文件                                     | 位置                                                     | 改动                                                                     |
| ---------------------------------------- | -------------------------------------------------------- | ------------------------------------------------------------------------ |
| `src/os/bluestore/BtreeAllocator.cc`     | `_try_remove_from_tree()` 的 `do/while`（第 238-260 行） | 新增 `rs = range_tree.lower_bound(start);`；删除 5 行 `next_rs` 草稿注释 |
| `src/test/objectstore/Allocator_test.cc` | —                                                        | **未做任何修改**（验证多节点测例时临时取消过注释，验证后已恢复）         |

#### 2.8.6 验证

```bash
ninja -C build unittest_alloc

# 目标测例
timeout 30 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.try_remove_query_extending_past_run'
# [ RUN      ] BtreeAllocator.try_remove_query_extending_past_run
# [       OK ] BtreeAllocator.try_remove_query_extending_past_run (0 ms)
# [  PASSED  ] 1 test.

# 全部 Btree + Avl 测例（修复前这里会挂死）
timeout 300 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.*:AvlAllocator.*'
# [==========] 22 tests from 2 test suites ran. (0 ms total)
# [  PASSED  ] 22 tests.
```

额外验证了另一条已知会挂的多节点测例 `try_remove_query_spanning_many_nodes`（2000 个 run，
跨越约 1000 个 run，首段 `left_over && !right_over` 分支 + 末段裁剪，末尾用 `allocate()` 检查 `range_size_tree`
与 `range_tree` 一致）。它是 2.7.4 之前被注释掉的，本次临时取消注释运行：

```bash
timeout 120 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.try_remove_query_spanning_many_nodes'
# [       OK ] ... (0 ms)
# [  PASSED  ] 1 test.
```

<span style="color:#2ea121">**结论：两条红灯（单叶 `left_over && !right_over` 分支 + 多节点跨叶）同时转绿，22 条 Btree/Avl 测例全绿。**</span>
验证完成后，`Allocator_test.cc` 已恢复原样（`git diff --stat` 仍是 `495 insertions(+)`）。

#### 2.8.7 代码已恢复原样

按本节要求，验证完成后已撤回 AI 的修复：`src/os/bluestore/BtreeAllocator.cc` 已恢复到
AI 介入前的状态（保留 2.5 的 `lower_bound` 前半段、2.6 的 `rs = range_tree.erase(rs)`、
以及调试用的 `__attribute__((optimize("O0")))`）。`Allocator_test.cc` 与 AI 介入前一致。

也就是说：**工作区现在仍然会在 `try_remove_query_extending_past_run` 上挂死**，可以按
2.8.2 的轨迹自己重新古法 debug；修复代码见 2.8.3。

### 2.9 自己修复失败测例并补全 `_process_range_removal()` 语义

**自己修复失败测例**

- 前提: 我手动修复是在 {ai修复过一遍, 又回退改动了, 但是我没看ai改的代码/文档} 的前提下修复的

- 其实也比较简单, 那两个超时的测例 就是把_process_range_removal()的left_over分支 对rs进行++即可

- 改完两个失败的测例都通过了, <span style="color:#2ea121">**一言以蔽之: 就是btree的迭代器失效问题**</span>

- 但是现在仍存在问题

  - 1 _process_range_removal() 语义不明朗

  - 2 right_over有关的两个分支 我并未check

**补全 `_process_range_removal()` 语义**

- 1 证明 另外两个我没有调试过的分支 是正确的 [不够优雅 但是正确的修复]

  - left_over && right_over 分支

  - right_over分支

  - 二者有一个共同点, 那就是right_over == true, 这意味着 rs右界 > end

  - 也就意味着 本轮删除已结束, so, rs返回什么并不重要(不处理rs 只是不够优雅而已)

  - **证明完毕**

- 2 在1的基础上 补全_process_range_removal()语义

  - _process_range_removal()整个仓库**只有两处调用**, 两次次都确保了rs覆盖 [start, end), 所以我将这个写入该函数的语义, 事实也确实应该如此, 因为两个接口其实语义分工很明确 

    - _try_remove_from_tree() 负责 尝试从range_tree出发 分配这么多空闲区间, 至于实际上 目标区间内有些碎片本来就不是空闲的, 这些也就无法被分配

    - _process_range_removal() 要做的就是从迭代器rs这里 把一段空闲空间分配掉, 要做成这件事情 其实就隐含了 rs所指向的空间 要包含 目标空间

- 3 明确语义后 我们可以进行优雅地修复

  - 把所有分支涉及到迭代器的语句进行人工检查  并用 2.7 小节的测例 针对这两个分支进行人工debug, 双重保险

### 2.10 我的修改与claude的修复对比(ai)

对比对象：

- **Claude 的修复（2.8.3）**：`_process_range_removal()` 完全不动，只在 `_try_remove_from_tree()` 的 do-while 末尾加一行 `rs = range_tree.lower_bound(start);`，每轮重新取迭代器。有效改动 1 行。
- **我的修复（2.9 / 2.11）**：把「返回后继」写成 `_process_range_removal()` 的后置条件，在 4 个分支内各自推进 `rs`；调用方不再重查。

#### 2.10.1 代码对照

```cpp
// Claude：步进规则收敛到循环末尾，1 条规则覆盖 4 个分支
_process_range_removal(start, range_end, rs);
cb(start, range_end - start, true);
start = range_end;
rs = range_tree.lower_bound(start);          // 新增的唯一一行
} while (rs != range_tree.end() && rs->first < end && start < end);
```

```cpp
// 我：每个分支自己把 rs 推到后继，调用方直接复用
// if (left_over && right_over)
rs->second = start;
range_tree.emplace_hint(rs, seg_after.start, seg_after.end);
rs++;                                        // <- 隐患在这
// else if (left_over)
rs->second = start; ...; rs++;
// else if (right_over)
rs = range_tree.erase(rs);
auto ret = range_tree.emplace(seg_after.start, seg_after.end);
rs = ret.first;
// else
rs = range_tree.erase(rs);
```

#### 2.10.2 分维度对比

| 维度               | Claude：循环末尾 `lower_bound`                                                  | 我：函数内推进 `rs`                                                                                                                                                                                          | 胜者               |
| ------------------ | ------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------ | ------------------ |
| 改动量             | 1 行                                                                            | ~15 行（4 分支）+ 前后置注释 + assert                                                                                                                                                                        | Claude             |
| 当前测例           | 2.8.6 记录 22 条全绿                                                            | 当前最终版实测 22 条全绿（20 Btree + 2 Avl）                                                                                                                                                                 | 平                 |
| 正确性（所有输入） | 不依赖分支内部实现，任意规模安全                                                | **`left_over && right_over` 分支在节点分裂时有 UB**（见 2.10.3）                                                                                                                                             | Claude             |
| 复杂度             | 每轮一次 `lower_bound` + 一次按 key 的 `range_size_tree.erase`，整体 Θ(k log n) | 每轮同样以按 key 的 `range_size_tree.erase` 的 Θ(log n) 打底，4 个分支只额外追加 O(1) 次下降（`left_over` 仅首轮、`right_over` 仅末轮），整体 Θ(k log n)；比 Claude 版少每轮一次 `lower_bound`，常数约小一半 | 同阶，我的常数更小 |
| 迭代器生命周期     | 不跨调用持有，最稳                                                              | 依赖每个分支正确推进，`left_over && right_over` 最脆弱                                                                                                                                                       | Claude             |
| 函数契约           | 函数语义不变，只改调用方                                                        | 明确后置条件，接口自洽                                                                                                                                                                                       | 我                 |
| 可维护性           | 一条规则；以后改分支不会破坏步进                                                | 改分支必须同步维护 `rs` 推进                                                                                                                                                                                 | Claude             |
| 适用场景           | `_try_remove_from_tree` 不在热路径，小补丁优先                                  | 热路径 / 长期维护内部 API                                                                                                                                                                                    | 各有所长           |

#### 2.10.3 关键差异：`left_over && right_over` 分支的 `rs++` 是隐患

`_process_range_removal()` 自己的原有注释就写着（`BtreeAllocator.cc:152-153`）：

```cpp
// this should be done before calling any emplace/emplace_hint
// on range_tree since they invalidate rs iterator.
```

cpp-btree 的契约更直接（`src/include/cpp-btree/btree.h:33-42`）：

> Insertions and deletions on a btree can cause splitting, merging or
> rebalancing of btree nodes. And even without these operations, insertions
> and deletions ... can invalidate iterators pointing to values other than the
> one being inserted/deleted.

我在 `left_over && right_over` 分支的顺序是：`range_tree.emplace_hint(rs, ...)` → `rs++`。一旦这次插入触发 `rebalance_or_split()`（`btree.h:2217`：会搬动同节点内的 value，甚至把 `node` 换成兄弟节点），`rs` 指向的是「被插入值之外的另一个值」，此时已经失效，再 `rs++` 就是未定义行为。

- **为什么当前测例没抓到**：`left_over && right_over` 分支只被 `try_remove_run_starting_before_query` / `try_remove_inside_last_run` 覆盖，二者都是 2~3 个 run 的单叶树，插入不会分裂。
- **真正会踩中的场景**：多节点树里，查询完整落在某一个空闲 run 内部（左右两边都裁，命中 `left_over && right_over`），且该 run 所在叶子已满。
- **`!left_over && right_over` 分支没有这个问题**：它用的是 `erase()` 和 `emplace()` 的**返回迭代器**，两者都是失效后重新给出的有效迭代器。

#### 2.10.4 结论：孰高孰低（已采纳）

- **只看当前测例**：平手，都全绿。
- **看正确性**：**Claude 更高**。每轮 `lower_bound(start)` 重新取迭代器，不依赖任何分支的副作用，对所有规模都成立；我的 `left_over && right_over` 分支存在测例覆盖不到的 UB。
- **看性能与契约**：原判「我的方向更高」，理由是保持约 O(k)——<span style="color:#ed7b2f">**该理由不成立：两者同为 Θ(k log n)**。每轮真正的下限成本是 `range_size_tree.erase` 的按 key Θ(log n) 下降，不是 O(1)；我的版本只是省掉 Claude 每轮多出的一次 `lower_bound`，常数约小一半。</span>契约上我仍更高（后置条件写清楚）；Claude 的版本没有修 `!left_over && right_over` 分支的悬空迭代器（只是循环里不再读它）。
- **综合评价（当时）**：以「正确性优先」评，**Claude 的修复更高**；我的方案是更好的长期设计，但实现上还差一步。
- **后续（已采纳）**：采纳 2.10.5 的融合版——`left_over && right_over` 分支改用 `emplace_hint()` 的返回值，并补了回归测例 `try_remove_inside_run_forcing_leaf_split`（见 2.7.4）。**至此「正确性」这一项也补齐了。**

#### 2.10.5 融合版（已采纳）

保留我的后置条件与「每轮少一次 `lower_bound`」的常数优势，只用返回迭代器替掉 `left_over && right_over` 分支的 `rs++`：

```cpp
if (left_over && right_over) {
  rs->second = start;
  range_size_tree.emplace(seg_whole.start, start);

  range_seg_t seg_after{end, seg_whole.end};
  // emplace_hint 返回新插入右段的迭代器；不要再用可能失效的 rs++
  rs = range_tree.emplace_hint(rs, seg_after.start, seg_after.end);
  range_size_tree.emplace(seg_after);
}
```

这样 4 个分支的步进都只依赖「树操作返回的有效迭代器」：

| 分支                                    | 步进来源                             |
| --------------------------------------- | ------------------------------------ |
| `!left_over && !right_over`（整段删除） | `erase()` 的返回值                   |
| `left_over && !right_over`（只裁左）    | 本分支不改 `range_tree`，`rs++` 安全 |
| `!left_over && right_over`（只裁右）    | `erase()` + `emplace()` 的返回值     |
| `left_over && right_over`（双侧裁剪）   | `emplace_hint()` 的返回值            |

再补一条测例：多节点树 + 查询完整落在单个 run 内（`left_over && right_over` 分支 + 叶分裂），即可堵住这个盲区。

**已采纳并落地**：`left_over && right_over` 分支改写为 `rs = range_tree.emplace_hint(...)`；回归测例 `try_remove_inside_run_forcing_leaf_split`（`Allocator_test.cc:1977`）用 15 个 run 恰好填满根叶，查询落在 run 14 内部，插入右段时根叶分裂、run 14 被提升到父节点，旧 `rs` 失效。

验证方式（正常构建下旧代码也能“碰巧”跑对，因为失效迭代器只在 `start == end` 的循环条件里被读一次；必须用 valgrind / ASan 才能抓到）：

```bash
# 旧实现（emplace_hint 后 rs++）
valgrind build/bin/unittest_alloc --gtest_filter='BtreeAllocator.try_remove_inside_run_forcing_leaf_split'
# Invalid read of size 8
#    at BtreeAllocator::_try_remove_from_tree (BtreeAllocator.cc:291)  (循环条件里的 rs->first)
#    Address ... is 0 bytes after a block of size 256  (根叶节点)

# 采用返回迭代器后：0 invalid reads，测试 PASSED
```

### 2.11 final diff (1A)

本节只整理**实现文件** `src/os/bluestore/BtreeAllocator.cc` 的最终改动。所有新增/强化的测例、测试 helper 与 `collect()` 不变量统一见 [2.7 测例全面覆盖](#27-测例全面覆盖-揪出两个失败测例ai)，本节不重复展开。

#### 2.11.1 改动总览

| 位置                       | 改动                                                            | 目的                                                                                   |
| -------------------------- | --------------------------------------------------------------- | -------------------------------------------------------------------------------------- |
| `_process_range_removal()` | 明确前/后置条件；4 个分支只用树操作返回的有效迭代器推进 `rs`    | 消除调用方对「`rs` 是否失效 / 是否前进」的猜测                                         |
| `_try_remove_from_tree()`  | `find(start)` → `lower_bound(start)` + 前驱回退；删除 `next_rs` | `find()` 是精确查找，查不到就返回 `end()`，无法处理「起点在查询之前 / 落在 gap」等情形 |
| `Allocator_test.cc`        | 新增测例 + 三个 helper + 强化 `collect()`                       | 见 [2.7](#27-测例全面覆盖-揪出两个失败测例ai)                                          |

#### 2.11.2 `_process_range_removal()`：把迭代器推进写进语义

**前置条件**（调用方保证）：`rs` 指向的 run `[rs->first, rs->second)` 完整覆盖本轮要摘除的 `[start, end)`，即 `rs->first <= start < end <= rs->second`。只有在此前提下，`left_over` / `right_over` 用 `!=` 才分别等价于 `<`。

**后置条件**（`rs` 是 in/out 参数）：返回后 `rs` 指向地址序上第一个起点 `>= end` 的 run；不存在则为 `end()`。这样 `_try_remove_from_tree()` 的 do-while 每轮都能从下一个待处理 run 继续。

| 分支                                    | 条件         | 树操作                       | `rs` 如何推进                                                     |
| --------------------------------------- | ------------ | ---------------------------- | ----------------------------------------------------------------- |
| `!left_over && !right_over`（整段删除） | 无裁剪       | erase                        | `rs = range_tree.erase(rs)`                                       |
| `left_over && !right_over`（只裁左）    | `left_over`  | 原地改 `rs->second`          | 原地改完后 `rs++`                                                 |
| `!left_over && right_over`（只裁右）    | `right_over` | erase + 插入右段             | `rs = range_tree.erase(rs)`，插入右段后 `rs = ret.first`          |
| `left_over && right_over`（双侧裁剪）   | 两者都成立   | 原地改 + `emplace_hint` 右段 | `rs = range_tree.emplace_hint(rs, ...)`，直接用返回的新右段迭代器 |

```cpp
// 关键行（省略说明注释）
ceph_assert(rs != range_tree.end() && rs->first <= start && start < end &&
            end <= rs->second);

if (left_over && right_over) {
  rs->second = start;
  range_size_tree.emplace(seg_whole.start, start);
  range_seg_t seg_after{end, seg_whole.end};
  // emplace_hint 可能使 rs 失效（节点分裂/重平衡），必须用它的返回值
  rs = range_tree.emplace_hint(rs, seg_after.start, seg_after.end);
  range_size_tree.emplace(seg_after);
} else if (left_over) {
  rs->second = start;
  range_size_tree.emplace(seg_whole.start, start);
  rs++;
} else if (right_over) {
  rs = range_tree.erase(rs);
  range_seg_t seg_after{end, seg_whole.end};
  auto ret = range_tree.emplace(seg_after.start, seg_after.end);
  ceph_assert(ret.second);
  rs = ret.first;          // 新插入的右段 [end, ...)，即第一个起点 >= end 的 run
  range_size_tree.emplace(seg_after);
} else {
  rs = range_tree.erase(rs);
}
```

**`left_over && right_over` 分支为什么用返回值而不是 `rs++`**：cpp-btree 的插入可能触发节点分裂或重平衡，使指向其他元素的迭代器失效（`src/include/cpp-btree/btree.h:33-42`，`rebalance_or_split()` 见 `btree.h:2217`）。`emplace_hint()` 返回新插入右段 `[end, seg_whole.end)` 的有效迭代器，直接赋回 `rs`，既满足后置条件，又不依赖可能失效的旧 `rs`。这也是 [2.10.5 融合版（已采纳）](#2105-融合版已采纳) 的落地结果。该路径由回归测例 `try_remove_inside_run_forcing_leaf_split` 覆盖：15 个 run 恰好填满根叶，`left_over && right_over` 分支插入右段时根叶分裂；旧 `rs++` 在 valgrind 下报 `Invalid read of size 8`，改用返回迭代器后 0 invalid reads。测例见 2.7.4。

#### 2.11.3 `_try_remove_from_tree()`：定位 + 依赖后置条件步进

```cpp
// 1) 定位：第一个与 [start, end) 相交的 run
auto rs = range_tree.lower_bound(start);      // 第一个 F >= start
if (rs != range_tree.begin()) {
  auto prev = std::prev(rs);
  if (prev->second > start) rs = prev;        // 前驱伸进查询区间则回退
}
if (rs == range_tree.end() || rs->first >= end) {
  cb(start, size, false);                     // 无交叠：整段上报非空闲
  return;
}

// 2) 逐段处理；不再用 next_rs，rs 由 _process_range_removal() 负责推进
do {
  if (start < rs->first) {                    // 先上报 run 前的 gap
    cb(start, rs->first - start, false);
    start = rs->first;
  }
  auto range_end = std::min(rs->second, end);
  _process_range_removal(start, range_end, rs);   // 后置：rs 指向后继
  cb(start, range_end - start, true);
  start = range_end;
} while (rs != range_tree.end() && rs->first < end && start < end);
if (start < end) cb(start, end - start, false);   // 尾部 gap
```

定位改动的核心是 `find(start)` → `lower_bound(start)`，`prev()` 回退负责「run 起点在查询起点之前」的情形；删除 `next_rs` 后，步进完全交给 `_process_range_removal()` 的后置条件。

#### 2.11.4 调试残留（提交前需清理）

diff 里还包含本地调试手段，不属于修复本身：

- `__attribute__((optimize("O0")))`（两个函数）：见 2.3，用于绕开 O2 优化。
- `ceph_assert(...)`：显式校验前置条件，是否保留视上游风格而定。
- 「TEMP: 本地练习用的语义草稿」注释块、case 1~4 的大段推演注释：练习用，提交前删除。
- 还有中文注释 需要全面切换成为英文注释

### 2.12 对比一下原始issue的原始修复方案

> 练习已结束，按 0.4 解禁。以下内容来自 `git show c73db22c88a` / `git show ba713563015`。

#### 2.12.1 上游修复是什么

Issue 80417 的上游提交共 4 个，恰好覆盖 1A/1B 的「测例 + 修复」组合：

| 提交          | 内容                                                                                                                   |
| ------------- | ---------------------------------------------------------------------------------------------------------------------- |
| `a15904c273c` | 测试脚手架：把 `BtreeAllocator::_try_remove_from_tree()` 改为 protected，并加 3 条 Btree 回归测例（正是 2.1 的起跑点） |
| `c73db22c88a` | **BtreeAllocator 修复**：`find()` → `lower_bound()` + 前驱回退；删除 `next_rs`，改由调用方每轮重取迭代器               |
| `ba713563015` | **Btree2Allocator 修复**：收紧前驱回退条件；`left_over` 重插残余段后要越过它                                           |
| `51c63ca190d` | Btree2 回归测例                                                                                                        |

上游对 `BtreeAllocator` 的实际改动只有 2 个文件、19 insertions / 15 deletions：

```cpp
// 1) 定位：与我们 2.5 / 2.11.3 的写法逐字等价（只差变量名 prev_rs / prev）
auto rs = range_tree.lower_bound(start);
if (rs != range_tree.begin()) {
  auto prev_rs = std::prev(rs);
  if (prev_rs->second > start) {
    rs = prev_rs;
  }
}
```

```cpp
// 2) 步进：_process_range_removal 的 iterator& 改成按值 iterator
void _process_range_removal(uint64_t start, uint64_t end,
  BtreeAllocator::range_tree_t::iterator rs)
```

```cpp
// 3) 调用方每轮重新 lower_bound；next_rs 与 FIXME 一并删除
    auto range_end = std::min(rs->second, end);
    _process_range_removal(start, range_end, rs);
    // _process_range_removal() may erase from / emplace into range_tree,
    // invalidating rs - re-acquire the range following the removed one.
    rs = range_tree.lower_bound(range_end);
    cb(start, range_end - start, true);
    start = range_end;
```

```cpp
// 4) 顺手补了 num_free 下溢断言（对应我们 2.8.2 观察到的 uint64 下溢）
  auto length = end - start;
  ceph_assert(num_free >= length);
  num_free -= length;
```

一句话概括上游思路：**不让任何迭代器跨过 `_process_range_removal()`，每轮用 `lower_bound(range_end)` 重新定位**；并且通过「参数按值」把「本函数不负责返回后继」这件事写进了函数签名。这正是 2.10 里 Claude 方案的做法，上游还多走了一步——连引用都不给了。

上游 Btree2 的修复（1B 的直接参照）也印证了我们独立推出来的两点：

- 前驱回退必须判 `prev->second > start`（上游 fix #1）；
- `left_over` 分支重插残余段后必须越过它，否则下一轮用 `range_end < start` 重复处理（上游 fix #2 的 `++rt_p`，等价于我们 `left_over && !right_over` 分支的 `rs++`）。

#### 2.12.2 与当前工作区改动的逐项对照

| 维度                                                                   | 上游 `c73db22c88a`                                                                                            | 我们 2.11 的最终版                                                                                                 | 评价                                                                              |
| ---------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------ | --------------------------------------------------------------------------------- |
| 定位逻辑                                                               | `lower_bound` + `prev->second > start` 回退                                                                   | 完全相同                                                                                                           | 平                                                                                |
| 步进机制                                                               | 调用方每轮 `lower_bound(range_end)` 重取                                                                      | 把「返回后继」写成 `_process_range_removal()` 的后置条件，4 个分支各自推进 `rs`                                    | 上游更简单；我们的契约更显式                                                      |
| 接口形状                                                               | `iterator` **按值**，调用方的 `rs` 不会被函数改写                                                             | `iterator&` in/out，依赖后置条件                                                                                   | 上游把「函数不返回迭代器」写进签名，更不易误用                                    |
| `_remove_from_tree()` 的影响                                           | 完全不动（它也不需要后继）                                                                                    | 额外执行 4 个分支的推进语句（无害）                                                                                | 上游零成本                                                                        |
| `!left_over && right_over`、`left_over && right_over` 分支的失效迭代器 | 不修复，但因为调用方立刻重取，不会被解引用                                                                    | 显式修复：`!left_over && right_over` 用 `erase/emplace` 返回值，`left_over && right_over` 用 `emplace_hint` 返回值 | 两者都安全；上游靠「不用」规避，我们靠「修正」规避                                |
| 防御性断言                                                             | `ceph_assert(num_free >= length)`                                                                             | `ceph_assert` 前置条件（`rs` 覆盖 `[start,end)`）                                                                  | **互补，各自缺对方那条**                                                          |
| 复杂度                                                                 | 每轮一次 `lower_bound` + 一次按 key 的 `range_size_tree.erase`（Θ(log n)）                                    | 每轮同样以按 key 的 `range_size_tree.erase` 的 Θ(log n) 打底，分支只额外追加 O(1) 次下降，整体 Θ(k log n)          | **同阶，都是 Θ(k log n)**；我们少每轮一次 `lower_bound`，常数约小一半，见下方更正 |
| 是否热路径                                                             | 否：唯一调用点 `HybridAllocatorBase::init_rm_free()`（`HybridAllocator_impl.h:103`），Btree 目前不参与 hybrid | 同左                                                                                                               | 性能不构成选型依据                                                                |
| 测试覆盖                                                               | `a15904c` 只有 3 条 Btree 回归测例                                                                            | 18 条新增 + `collect()` 不变量 + valgrind 叶分裂用例                                                               | **我们明显更全**                                                                  |
| diff 规模 / 上游对齐                                                   | 2 文件，+19/−15                                                                                               | 实现 1 文件 +89/−16，测试 +495                                                                                     | 上游更易 review / cherry-pick                                                     |
| 可维护性                                                               | 一条规则；以后改分支不需要同步维护步进                                                                        | 改任一分支都必须维护「返回后继」的后置条件                                                                         | 上游更稳                                                                          |

<span style="color:#ed7b2f">**口径更正（2.10.2 的复杂度行）**</span>：当时写我们「整体约 O(k)」是不严谨的。每轮真正的下限成本是 `_process_range_removal()` 开头的 `range_size_tree.erase(seg_whole)`——它按 key 查找（`erase_unique` → `internal_find`），每次都是 Θ(log n)，与 `range_tree` 的 erase/emplace 同量级；而 `left_over` 只可能出现在首轮（之后 `start` 一定被夹到当前 run 起点）、`right_over` 只可能出现在末轮（处理完 `start == end`），所以 4 个分支的额外下降总共只有 O(1) 次。结论：两种写法同为 Θ(k log n)，我们省下的只是每轮一次 `lower_bound` 的根→叶下降，常数约小一半，不是数量级。**2.10.2 里「性能」这一栏应改判为平手（我的常数更小）。**

#### 2.12.3 实测：把上游实现换进来跑我们的测例

为了确认「两版是否只是风格差异」，临时把 `BtreeAllocator.{cc,h}` 换成 `c73db22c88a` 的版本，保留工作区的 `Allocator_test.cc`：

```bash
# 备份 → 换入上游实现 → 增量构建（约 11s）
ninja -C build unittest_alloc

# 我们的 21 条 Btree + 2 条 Avl 测例
timeout 300 build/bin/unittest_alloc --gtest_filter='BtreeAllocator.*:AvlAllocator.*'
# [==========] 23 tests from 2 test suites ran.
# [  PASSED  ] 23 tests.

# `left_over && right_over` 分支叶分裂 + 旧 rs++ 会越界读的那一条
valgrind -q build/bin/unittest_alloc \
  --gtest_filter='BtreeAllocator.try_remove_inside_run_forcing_leaf_split'
# [  PASSED  ] 1 test.   （无 Invalid read）
```

之后已按备份的 SHA1 恢复 `BtreeAllocator.{cc,h}` 并重新构建，`git diff` 与实测前一致。

结论：**在我们的全部测例下，上游版与我们的最终版行为一致**。区别不在「谁能通过」，而在契约、鲁棒性和测试资产。

#### 2.12.4 结论：孰优孰劣

| 评判项              | 胜者                   | 理由                                                                                                                                                           |
| ------------------- | ---------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 正确性              | 平手                   | 实测 23/23 全绿；两侧迭代器使用都合法                                                                                                                          |
| 鲁棒性 / 可维护性   | **上游**               | 不跨调用持有迭代器、参数按值；未来改分支不需要同步维护步进规则                                                                                                 |
| 性能                | 平手（但我的常数略小） | 两者同为 Θ(k log n)：每轮的 Θ(log n) 下限来自按 key 的 `range_size_tree.erase`；我们少每轮一次 `lower_bound`，常数约小一半。但该函数不在热路径，不构成选型依据 |
| 防御性              | **互补**               | 上游有 `num_free` 下溢断言，我们有前置条件断言，各自都缺对方那条                                                                                               |
| 测试覆盖            | **我们**               | 18 条新增 + `collect()` 铺满查询的不变量 + valgrind 叶分裂用例；上游只有 3 条回归                                                                              |
| 上游对齐 / 可合并性 | **上游**               | 2 文件 +19/−15，review 与 backport 成本最低                                                                                                                    |

**总评**：作为「修复」本身，上游方案更优——它用更小的改动把根因（迭代器失效 + 错误查找语义）一次性收敛掉，且不引入需要长期维护的新契约。我们方案的价值集中在另外两处：**显式的前/后置条件文档**与**覆盖 4 个分支 × 树规模的测试网**；而当初用来支撑选择的「性能更优」论据不成立。

#### 2.12.5 取长补短：建议的最终 patch 形态

如果目标是给上游提一个补丁，推荐「上游骨架 + 我们的增量」：

1. **实现层回到上游骨架**：`_process_range_removal(..., iterator rs)` 按值；调用方每轮 `rs = range_tree.lower_bound(range_end);`；`!left_over && right_over`、`left_over && right_over` 分支恢复原样（不需要返回值）。这样 diff 直接与 `c73db22c88a` 对齐，只剩下面两条增量。
2. **保留我们的前置条件断言**：`ceph_assert(rs != range_tree.end() && rs->first <= start && start < end && end <= rs->second);`。上游没有这条；`left_over/right_over` 用 `!=` 判断，一旦将来调用方违反覆盖前提就会静默算错，正属于本 issue 的 bug 类别。这条是我们相对上游的净增量，值得单独提。
3. **吸收上游的 `num_free` 下溢断言**：`ceph_assert(num_free >= length);`。它把 2.8.2 观察到的 uint64 下溢从「死循环 + 天文数字记录」降级为「立刻 assert」，成本为零。
4. **测试作为独立 commit 保留**：18 条新增 + `collect()` 不变量 + `try_remove_inside_run_forcing_leaf_split` 的 valgrind 用例。上游的 3 条测例挡不住 `left_over && !right_over` 分支回归（`try_remove_query_extending_past_run` 就是新增的红灯），这是本次练习最有价值、也最容易被上游接受的产出。
5. **清理本地练习残留**：删除两处 `__attribute__((optimize("O0")))`、`TEMP` 语义草稿块、case 1~4 推演注释，中文注释整体改为英文，保持与上游 commit message/注释风格一致。

如果确实想保留「函数内推进」的设计（例如未来要在别的分配器复用这套契约），建议再进一步改成**返回值**而不是 in/out 引用，与 `Btree2Allocator::_remove_from_tree(rt_p, ...)` 返回后继迭代器的风格一致：

```cpp
range_tree_t::iterator _process_range_removal(
    uint64_t start, uint64_t end, range_tree_t::iterator rs);
// 调用方：rs = _process_range_removal(start, range_end, rs);
```

这样既保留 O(1) 的 `left_over && !right_over` 分支推进和显式契约，又不会留下「引用别名被悄悄改写」的隐患；同时仍需用 `try_remove_inside_run_forcing_leaf_split` 守住 `left_over && right_over` 分支的 `emplace_hint` 返回值。但在当前调用点下，这套收益只有「少一次 `lower_bound`」，**没有 benchmark 支撑时不应作为对外理由**。

#### 2.12.6 两版共同留下的作业

- 上游 BtreeAllocator 的测试只有 3 条单叶场景，`left_over && !right_over` 分支（只裁左后继续）完全没有回归保护；我们的测例应视为对上游的必要补充。
- Btree2Allocator 的两个 bug 上游已修（`ba713563015`），与 2.9 的独立推导一致。1B 可以直接用我们的测例验证上游 Btree2 修复，而不是重复发明修法。
- 两版都没有把 `_process_range_removal()` 的「前/后置条件」写进头文件；若采用第 1 条的骨架，前置条件 assert 就是这段契约唯一的机器可检查形式，更应保留。

## 3. 1B：Btree2Allocator

### 3.1 起跑点与环境

- 1B 起跑点：`51c63ca190d`（含 1A 修复与 Btree2 回归测例，不含 Btree2 修复提交）
- 切换（同样静默，避免 commit subject 泄露）：

```bash
git switch --detach 51c63ca190d >/dev/null 2>&1 || git switch --detach 51c63ca190d
git rev-parse --short HEAD
```

- 1A 成果保存位置（切 1B 前已从工作区清理）：
  - 分支 `ex01a-work`（本地 + Gitee）：基于 `a15904c273c`，提交 `a95d95c8c57`，含 BtreeAllocator 修复与全部测例
  - 分支 `ex01a-backup`（本地 + Gitee，orphan 分支）：提交 `606c6729855`，含本文件与 `patches/ex01a_worktree.patch`
  - Gitee remote：`git@gitee.com:archer-buaa/ceph.git`（SSH）
  - 临时 stash 已删除；删除前已核对 stash 的 diff 与 `ex01a-work` 逐字一致（sha256 相同）
  - 临时补丁：`ex01a_worktree.patch`（系统临时目录下的本地文件，重启会清空，以以上两个分支为准）
- `.vscode/launch.json` 只保留 1B 相关配置：`unittest_alloc: Btree2Allocator.*` 与自定义 gtest filter（默认 `Btree2Allocator.*`）；`tasks.json` 的 `build unittest_alloc` 任务两题通用，未改动。

### 3.2 复现

```bash
ninja -C build unittest_alloc
build/bin/unittest_alloc --gtest_filter='Btree2Allocator.*'
```

**失败输出**：两条用例均失败（不是挂死，秒出结果）

```shell-session
archer@home-ubuntu:ceph$ build/bin/unittest_alloc --gtest_filter='Btree2Allocator.*' | grep Failure

src/test/objectstore/Allocator_test.cc:1434: Failure
src/test/objectstore/Allocator_test.cc:1605: Failure
src/test/objectstore/Allocator_test.cc:1608: Failure
src/test/objectstore/Allocator_test.cc:1609: Failure
src/test/objectstore/Allocator_test.cc:1434: Failure
src/test/objectstore/Allocator_test.cc:1637: Failure
src/test/objectstore/Allocator_test.cc:1643: Failure
src/test/objectstore/Allocator_test.cc:1644: Failure
```







## 5 what is more

- Q: 为什么要用模板 直接用基类不就行了么?

```cpp
// Allocator_test.cc
template <class Alloc>
std::vector<cb_rec_t> collect(Alloc& a, uint64_t start, uint64_t size){}
```

- A: 因为collect() 调用了`_try_remove_from_tree` 而这个接口不在基类里 回答完毕

## 6 cpp tips

### 6.1 复杂的结构体(with template) 怎么watch特定成员

- 以rs为例 

  - `rs` 的 <span style="color:#ed7b2f">`operator*` / `operator->` 在内联的模板里，gdb 不执行 C++ 重载运算符</span>

  - 所以没法直接看 rs->first,   rs->second

- 解决方案  调试控制台打印真实类型 然后强转

  - ```cpp
    # step 1 把rs的类型打印出来
    -exec whatis rs  # 这个在调试控制台执行
    
    type = btree::internal::btree_iterator<btree...>
    
    # step 2 查看一下btree_iterator定义
        // 里面就俩数据成员
        {
            Node *node = nullptr; // b树超级节点指针
            int position = -1;    // 节点在超级节点的下标
        }
    
    # step 3 知道数据成员 就把node的类型打印出来
    -exec whatis rs.node
    
    type = btree::internal::btree_node<..> *
    
    # step 4 查看btree_node定义细节 因为用btree_node强转rs.node watch失败
      template<auto MemPtr>
      auto& GetField() {
        return reinterpret_cast<internal_fields*>(this)->*MemPtr;
      }
      
    (*(btree::internal::btree_node<..>*)rs.node) 没法查看叶子节点
    (*(btree::internal::btree_node<..>::leaf_fields*)rs.node) 得手动cast才能查看叶子节点
    
    # step 5 继续看叶子节点的 子节点类型
        # 注意这里要用ptype 而不要用whatis, ptype打印真实类型名, whatis打印tpedef
        # 为啥不在leaf_fields的源码里面直接追values类型名? 因为都是模板套模板, 剪不断理还乱
    
    -exec ptype (((*(btree::internal::btree_node<..>::leaf_fields*)rs.node)).values)[0]
    
    type = union btree::internal::map_slot_type<...>
    
    # step 6 知道map_slot_type之后 就好搞了
        using value_type = std::pair<const K, V>;
        using mutable_value_type = std::pair<K, V>;
    
        value_type value;
        mutable_value_type mutable_value;
        
    (btree::internal::btree_node<..>::leaf_fields*)rs.node)).values)[0].value 就可以正常看 这段区间了
    
    为什么不继续展开至...[0].value.first呢?  请参见6.2 6.3 6.4小节
    ```

### 6.2 调试控制器 设置别名 <--不好用

```shell
-exec set $rs_val = &(((*(btree::internal::btree_node<..>::leaf_fields*)rs.node)).values)[rs.position].node

# 随后在watch添加 $rs_val->first即可

存在问题, GDB 的variable 保存的是“值”，并非“表达式”
即便都用上取址符号 但是rs这个迭代器会步进, 然后rs.position rs.node其实都是"过期值"
    当然了 在我们的场景rs.node运气比较好 维持不变, 但是position是会变的
```

你肯定很好奇 我为什么要多此一举 设置别名, 因为微软它不干人事

Issue #141665（Wrap content in variables and watch views）仍在跟踪，但一直没实现

Issue #109707（Word wrap for variables in Watch view）被微软明确关闭：*"We will not do this. You can drag and drop the WATCH view to the horizontal panel for more space."*

`(((*(btree::internal::btree_node<btree::internal::map_params<unsigned long, unsigned long, std::less<unsigned long>, mempool::pool_allocator<(mempool::pool_index_t)1, std::pair<unsigned long, unsigned long> >, 256, false> >::leaf_fields*)rs.node)).values)[0].value.first = 0`  <span style="color:#e64340">**这表达式太长了, 最后的=0看不见,  vscode不给任何解决方案, 滚动条? 没有!   把表达式掐掉中间用省略号替代, 也不实现**</span>

> 1. **官方建议**：把 WATCH 视图拖到**底部面板**（横向宽得多），或者把侧边栏拉宽。
> 2. **缩小调试面板字体**：`debug.console.fontSize` / `debug.console.lineHeight` 同时作用于 Watch/Variables，字小了能多看几个字符。
> 3. **悬停看 tooltip**、或右键 **Copy Value**，能拿到完整值，不受布局影响。

### 6.3 给调试窗口添加横向滚动条<--不好用

```json
// .vscode/settings.json

{
    // 当你设置了一个特别长的变量进入debug的watch窗口时 看不到值 可以临时解开这个注释, 但是有性能损失
    "workbench.list.horizontalScrolling": true
}
```

但是说实话 这种方式 并不是很优雅, 很长的模板嵌套会导致这个变量名巨长无比, 需要你滚动好几秒, 而且<span style="color:#ed7b2f">**滚动到后面去,  你看不到前面的那些短变量的值了, 属于顾头不顾腚**</span>

### 6.4 直接启用pretty-printer

- 直接交给claude 让他为你定制一个漂亮打印,  尤其适用于平时需要<span style="color:#2ea121">**大量反复观察的复杂变量**</span>

```json
{
  "version": "0.2.0",
  "configurations": [
    {
      // ...
      "setupCommands": [
        {
          "description": "Enable gdb pretty printing",
          "text": "-enable-pretty-printing",
          "ignoreFailures": true
        },
        {
          "description": "Load cpp-btree pretty printer",
          "text": "source ${workspaceFolder}/.vscode/btree_printer.py",
          "ignoreFailures": true
        }
      ]
    }
  ]
  //...
}
```
