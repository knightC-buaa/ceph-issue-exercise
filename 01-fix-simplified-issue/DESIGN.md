# 出题规范

这份文档给“下一个会话”的 Claude 看：怎么在这个仓库里出一致、可判、不剧透的练习。它不是题面，也不含答案；真实 issue 号、缺陷清单、上游锚点都在 `.hidden-case/<unit>/notes.md`。

## 1. SSOT 分工

| 文件 | 负责什么 |
|---|---|
| `01-fix-simplified-issue/README.md` | 索引、进度、60 分标准、难度口径 |
| `<unit>/README.md` | 题面、约束、评分、岗位映射 |
| `DESIGN.md` | 出题方法、测试规则、不剧透规则 |
| `.hidden-case/<unit>/` | 隐藏用例、参考实现、真实 issue、上游锚点 |

`.hidden-case/` 已加入 `.gitignore`，不进入仓库历史；用户不会看。

## 2. 单元结构

```
NN-topic-slug/
  README.md          题面、约束、评分、岗位映射
  <skeleton>.h/.cc   骨架，可编译、可运行
  test_public.cc     公开测试，用户不能改
  test_fixture.h     单元专用测试数据 / 构造器 / 比较器
  Makefile           make test

common/
  test_util.h        公共测试工具：CHECK / report / bytes
```

- 单元自包含业务逻辑，但测试工具不重复：通用断言放 `common/test_util.h`，单元专用构造器放 `<unit>/test_fixture.h`。
- 公开测试和隐藏测试都复用同一个 fixture + 公共断言，不要在测试文件里再定义 `CHECK`、`failures` 或同名 helper。
- 不要求编译完整 Ceph；用简化模型覆盖目标语义。
- 骨架里的基础设施（如 IO、KV、分配器）必须正确；缺陷只放在用户要修的部分。

## 3. 出题流程

1. **选真实故障**：从 Ceph 源码 / git 历史选一个已经解决过的问题，记录 issue 号。
2. **设计简化模型**：定义 API 和数据结构，确保能覆盖故障语义，但不引入无关复杂度。
3. **埋 2–3 个缺陷**：骨架必须能编译、能运行，公开测试有可读的失败。
4. **写公开测试**：表达契约，命名中性（`case_01`…）；允许一部分初始通过。
5. **写参考实现**：放 `.hidden-case/<unit>/reference/`，先验证题目可解。
6. **写隐藏用例**：放 `.hidden-case/<unit>/hidden_test.cc`；参考实现必须全过，骨架必须失败。
7. **写单元 README**：只写现象、契约、任务、评分、岗位映射；不点函数、行号、commit、根因。
8. **写 notes.md**：issue 号、本地缺陷、参考实现、隐藏用例清单、上游锚点。
9. **更新本目录 README**：索引、状态、难度。
10. **格式化并验证**：用 `../../../../.clang-format`；跑骨架（应失败）和参考（应全过）；用户确认后再提交。

## 4. 不剧透规则

- 题面只给：现象、接口契约、失败测试、验收指标。
- 不写：具体函数名、文件行号、修复 commit、根因结论。
- 骨架注释不写指向缺陷的 `TODO` 或“这里可能有问题”。
- 测试名中性；不写解释性注释。
- issue 号、上游锚点、缺陷清单只放 `.hidden-case/`。
- 源码定位和 `定位.md` 由用户完成；Claude 只在事后审。

## 5. 测试设计规则

- 测试入口统一用 `RUN_TEST(fn)` 调用；失败输出显示当前用例名（`case_XX` / `test_XX`），而不是中间 helper 名。
- 通用断言只在 `common/test_util.h`；单元专用构造器只在 `<unit>/test_fixture.h`；测试文件里不要重复定义 `CHECK`、`failures` 或同名 helper。
- 公开测试是契约；隐藏测试覆盖边界、失败路径、崩溃窗口、随机压力。
- 隐藏测试只依赖公开 API，不依赖内部实现。
- 参考实现必须 public + hidden 全过。
- 骨架失败要可读：循环里的断言聚合成一个 `CHECK`，避免几百条重复输出。
- 性能类用可观测指标（如 `keys_scanned()`），不要靠猜测内部实现。
- 崩溃一致性用“全旧或全新，不能一半旧一半新”这类不变量，容纳多种正确实现。

## 6. 难度与时间

- ★★：45–90 分钟；★★★：90–150 分钟；★★★★：2 小时以上，可选。
- 约 70% 在用户能力内，30% 需要查和想。
- 超过 2 小时、或需要完整编译 Ceph、或要读 10+ 个文件的题，拆小或降级。

## 7. 评分

| 项 | 分值 |
|---|---|
| 公开测试全过 | 60 |
| 隐藏用例 | 25 |
| `定位.md` | 15 |

`定位.md` 按现象组织：

```markdown
## 现象：<一句话>

- 触发条件：
- 本地根因：
- Ceph 对应位置（file:line）：
- 上游修复（commit）：
- 为什么这样修：
```

## 8. 注释语言

- 练习 02/03：中文注释。
- 练习 04 起：英文注释。
- 标识符和公开 API 始终英文；README 中文。

## 9. Git 与隐藏材料

- 只在 `master` 上提交；不要开新分支，除非用户明确要求。
- 提交前先跑测试；只在用户要求时提交。
- `.hidden-case/` 在 `.gitignore` 里，不进入仓库。
- 新会话开始先读：`DESIGN.md` → 本目录 `README.md` → 目标单元的 `.hidden-case/<unit>/notes.md`。

## 10. 新会话检查清单

- [ ] 读了 `DESIGN.md`、本目录 `README.md`、目标单元 `notes.md`
- [ ] 确认 `.hidden-case/` 存在，参考实现能过隐藏用例
- [ ] 没有把 issue / 缺陷 / 上游锚点写进单元 README
- [ ] 骨架 `make test` 有可读失败；参考实现 public + hidden 全过
- [ ] 公开测试命名中性、没有解释性注释
- [ ] 更新了本目录 README 索引和状态
- [ ] 用户确认后才提交

## 11. 单元 README 模板

```markdown
# 练习 NN — <标题>

难度 / 预计时间 / 语言 / 依赖

## 背景
<线上现象，不写根因>

## 你拿到的代码
<文件表>

## 运行
cd 01-fix-simplified-issue/NN-...
make test

## 任务
1. 定位并修复 <skeleton>，make test 全过
2. 到 `../../../../openSource/ceph` 自己定位实现和修复，写 定位.md
3. 约束

## 评分
60 + 25 + 15

## 岗位映射
JD / 面试 / 线上观测

## 提交方式
说“练习 NN 做完了”
```

## 12. 判题材料模板

```
.hidden-case/NN-topic/
  hidden_test.cc
  reference/<skeleton>.cc
  notes.md
  run.sh
```

- 参考实现只放 `.cc`，头文件复用单元目录的 `<skeleton>.h`；不要复制一份头文件，避免两处漂移。
- 隐藏测试复用 `../../common/test_util.h` 和单元 `test_fixture.h`；`run.sh` 用 `-I"$unit"` 找到它们。

`run.sh` 用法（在本目录下执行）：

```bash
./.hidden-case/NN-topic/run.sh              # 判用户当前代码
./.hidden-case/NN-topic/run.sh --reference  # 验证参考实现
```
