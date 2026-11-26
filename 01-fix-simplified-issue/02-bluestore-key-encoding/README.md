# 练习 02 — BlueStore 键编码与排序

**难度：★★** ｜ **预计：45–90 分钟** ｜ **语言：C++17** ｜ **依赖：无**

## 背景

BlueStore 把对象元数据编码成 RocksDB 的 key。一个对象在逻辑上有这些字段：

```
shard, pool, hash, nspace, name, snap, generation
```

RocksDB 只按**字节字典序**排序，但 BlueStore 需要让元数据的迭代顺序和逻辑顺序一致。线上观察到：

1. 快照号或 generation 较大时，对象列举顺序会乱。
2. pool 或 shard 为负时，前缀分组和范围扫描错位。
3. nspace / name 里含 `!`、`#`、`~` 或二进制字节的对象，<span style="color:#ed7b2f">偶发</span>解码失败或互相串。
4. omap 的 offset 跨度大时，范围扫描会漏 key。

这个练习把 BlueStore 的对象键压缩成一个单机 codec。**具体是哪几处实现导致这些现象、根因是什么，需要你自己定位。**

## 你拿到的代码

| 文件                           | 作用                   |
| ------------------------------ | ---------------------- |
| `key_codec.h` / `key_codec.cc` | 骨架实现               |
| `test_public.cc`               | 公开测试，**不要修改** |
| `Makefile`                     | `make test` 编译并运行 |

```bash
cd 01-fix-simplified-issue/02-bluestore-key-encoding
make test
```

现在会失败。失败断言的数量只是当前状态，不代表根因的数量。

## 任务

### 1. 定位并修复 `key_codec.cc`

从失败的行为差异出发，自己判断是哪几处实现有问题、为什么。允许改 `key_codec.cc`，不允许改 `test_public.cc` 和 `key_codec.h` 的公开 API。

修到：

```bash
make test
# all public tests passed
```

### 2. 到真实 Ceph 源码里找同构实现和修复

源码在 `../../../../../openSource/ceph`。这一部分**不给文件、行号或 commit**，你自己找：

- 从“对象键的字节布局 + 字典序”入手，自己决定 grep 什么、看哪些文件。
- 用 `git log` / `git blame` 找改动过这些路径的提交。
- 不要先按提交标题搜结论再倒推；先把 `key_codec.cc` 的根因写清楚，再去 Ceph 里找对应实现。

### 3. 写 `定位.md`

在本目录写 `定位.md`，按现象组织，每个现象回答：

```markdown
## 现象：<一句话>

- 触发条件：
- `key_codec.cc` 里的根因：
- Ceph 对应位置（file:line）：
- 上游修复（commit）：
- 为什么这样修：
```

## 约束

- key 和 name 都是二进制安全的，允许任意字节。
- 不修改 `test_public.cc` 和 `key_codec.h` 的公开 API。
- `make test` 必须全部通过。

## 评分

满分 100：

| 项                                 | 分值 |
| ---------------------------------- | ---- |
| 公开测试全过                       | 60   |
| 隐藏边界用例（我这边跑）           | 25   |
| `定位.md` 的根因分析与源码对照质量 | 15   |

## 岗位映射

- **JD**：分布式元数据管理、RocksDB 加分项、二进制安全。
- **面试**：能讲清为什么整数要用大端、为什么有符号字段要加偏移、字符串为什么要转义、固定前缀长度如何支持范围扫描。
- **线上**：对象列举顺序、omap 范围扫描、元数据 key 冲突或解码失败。

## 提交方式

做完后直接说 **“练习 02 做完了”**。我会跑隐藏用例、审你的 `key_codec.cc` 和 `定位.md`，按评分表给分并指出遗漏。
