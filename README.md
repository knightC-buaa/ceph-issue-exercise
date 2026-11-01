# BlueStore / RocksDB 练习集

动手练习仓库。每个目录是一个自包含的练习单元，按主题编号平铺。

## 目录约定

- `NN-topic-slug/`：一个练习单元，编号递增，slug 说明主题。
- 每个单元自带 `README.md`、源码、公开测试和 `Makefile`。
- 单元内的 `README.md` 是题面、约束和评分的唯一来源。
- 练习索引和进度只在本文件维护。

## 练习索引

| # | 单元 | 主题 | 难度 | 状态 |
|---|---|---|---|---|
| 01 | [01-rocksdb-prefix-iteration](01-rocksdb-prefix-iteration/) | RocksDB 前缀迭代 | ★★ | 进行中 |

## 运行

```bash
cd 01-rocksdb-prefix-iteration
make test
```

## 格式化

使用父目录的 `/home/archer/code/.clang-format`（clang-format 16+）。

## 后续方向

- BlueStore 元数据键编码与排序
- 分配器空闲区间合并
- BlueFS 日志重放与并发
- 写路径覆盖与延迟写
- 共享 Blob 与快照删除

## 版本控制

本目录是 git 仓库根。构建产物不入库，见 `.gitignore`。
