# Ceph / BlueStore 练习与 issue 实战

本仓库是动手练习与真实 issue 处理的工作区，按「简化练习 → 重做已修复 issue → 攻克未修复 issue」三条线组织。

| 目录                                                 | 定位                                                                                                                                                  | 入口                                                                                         |
| ---------------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------- |
| [01-fix-simplified-issue/](01-fix-simplified-issue/) | 从 Ceph 已修复 issue 抽象出的自包含 C++ 练习（01–03 已出题，04–06 规划中）                                                                            | [README](01-fix-simplified-issue/README.md)                                                  |
| [02-refix-closed-issue/](02-refix-closed-issue/)     | 在真实 Ceph 仓库重做已修复 issue：只给症状与起跑点，自己做复现 → 定位 → 修复                                                                          | [README](02-refix-closed-issue/README.md)                                                    |
| [03-fix-open-issue/](03-fix-open-issue/)             | 上游仍 open 的 issue：复现、定位与修复方案记录                                                                                                        | 例如[fix-80530](03-fix-open-issue/fix-80530.md)、[fix-76721](03-fix-open-issue/fix-76721.md) |
| [notes/](notes/)                                     | 支撑理论笔记：[有限域](notes/01-伽罗瓦域有限域.md)、[RAID 与 Ceph 纠删码](notes/02-RAID与Ceph纠删码.md)、[自适应学习理论](notes/03-自适应学习理论.md) | —                                                                                            |
| [ceph-learner-model/](ceph-learner-model/README.md)  | 学习者 Ceph 掌握程度的状态记录，按组件/主题分文件（讲解与检查点后更新）                                                                               | [索引](ceph-learner-model/README.md)                                                         |

## 快速开始

练习单元无外部依赖，只需 g++（C++17）：

```bash
cd 01-fix-simplified-issue/01-rocksdb-prefix-iteration
make test
```

判隐藏用例（`--reference` 验证参考实现）：

```bash
cd 01-fix-simplified-issue
./.hidden-case/01-rocksdb-prefix-iteration/run.sh --reference
```

02-refix-closed-issue 的题目需要在 `../../../openSource/ceph` 中构建并运行，具体起跑点与命令见该目录 README。

## 约定

- `exercise/` 是 git 仓库根；构建产物与 `.hidden-case/` 不入库，见 [.gitignore](.gitignore)。
- 练习索引、进度、难度口径以 [01-fix-simplified-issue/README.md](01-fix-simplified-issue/README.md) 为准；题面与评分以各单元 README 为准。
- 跨仓库引用统一用相对路径（如 `../../../../openSource/ceph/src/...`），从本仓库或 Ceph 仓库的 `.vscode/fix-open-issue` 软链打开均可解析。
