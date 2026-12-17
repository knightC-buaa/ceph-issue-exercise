# Ceph pool 笔记

> 从 [fix-76721.md](fix-76721.md) 拆出；各节事实基准见节首说明。

## ceph pool迁移机制

> 事实基于当前工作树（HEAD `065d8cb97eb` + 本地修改）；行号随上游提交可能变化。

### 术语

- **stub**：被迁出的(**迁移中 和已完成迁移 两种状态都是stub**)、仍保留在 OSDMap 里的源池 `pg_pool_t` 条目。保留 pool id、名字、布局和 `migration_target`，迁移完成后不再持有自己的数据；作用是让仍引用旧 pool id 的客户端把 I/O 转发到当前 tip(tip: 迁移链末端的pool)（[pool-migration-design.rst:545-553](../../../../openSource/ceph/doc/dev/pool-migration-design.rst#L545-L553)、[Objecter.cc:3352-3380](../../../../openSource/ceph/src/osdc/Objecter.cc#L3352-L3380)）。代码判定即 `is_migration_src()` = `migration_target.has_value()`（[osd_types.h:1633](../../../../openSource/ceph/src/osd/osd_types.h#L1633)）。
  - 该状态在**迁移启动时**即成立（[OSDMonitor.cc:9826](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9826)），并终身保持（直到整条链被删除）。因此它同时覆盖"迁移进行中的源池"和"迁移完成后的纯 stub"；`is_migration_src()` 本身不表示数据是否还在搬。
- **tip**：链上最新目标池，只有它持有 `migration_root`。
- 三个字段的定义见 [osd_types.h:1618-1626](../../../../openSource/ceph/src/osd/osd_types.h#L1618-L1626)：

| 字段               | 含义                   | 持有者                | 生命周期                                                             |
| ------------------ | ---------------------- | --------------------- | -------------------------------------------------------------------- |
| `migration_src`    | **正在**迁入本池的源池 | **仅进行中的 target** | 迁移完成即清除                                                       |
| `migration_target` | 本池已被迁往的当前 tip | 每个 stub             | 永久（链延长时改指向新 tip）                                         |
| `migration_root`   | 链首原始源池           | 仅 tip                | 永久（链延长时移到新 tip, **链的中间结点不持有migration_root字段**） |

三个易混判定：

- `pg_pool_t::is_migration_target()` = `migration_src.has_value()`，**只表示进行中**（[osd_types.h:1634](../../../../openSource/ceph/src/osd/osd_types.h#L1634)）。
- `OSDMap::is_pool_migration_target()` = `migration_root.has_value()`，**包含已完成**（[OSDMap.h:1284-1288](../../../../openSource/ceph/src/osd/OSDMap.h#L1284-L1288)）。
- `pg_pool_t::is_migrating()` = `migration_src.has_value() || migration_target.has_value()`（[osd_types.h:1632](../../../../openSource/ceph/src/osd/osd_types.h#L1632)），表示"本池存在指向性迁移关系"，**不表示数据搬运中**，见下节。

### `is_migrating()`：表示"关系"，不是"活动"

源池 a 的阶段演化：

| 阶段                     | a 的字段           | `is_migrating()` |
| ------------------------ | ------------------ | ---------------- |
| 迁移开始前               | 无                 | false            |
| a→b 数据迁移中           | `target=b`         | true             |
| a→b 迁移完成、仅承担转发 | `target=b`（永久） | **true（终身）** |
| 整条链被删除             | 条目消失           | —                |

对称地，迁移完成后的 tip b 只有 `migration_root`、没有 src/target，`is_migrating()` 为 **false**。

各调用点都按"关系"语义使用，而不是"活动"：

- `NOPGCHANGE` 在 `is_migrating()` 期间不可清除，注释为 *"keeps NOPGCHANGE for its whole lifetime"*（[OSDMonitor.cc:11230-11234](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L11230-L11234)）。
- 客户端列表操作对完成后的 stub 仍走 TGT→SRC→TGT 三段读（[Objecter.cc:4557-4617](../../../../openSource/ceph/src/osdc/Objecter.cc#L4557-L4617)）。
- 只要存在 `is_migrating()` 的池，就要求 `SERVER_VAMPIRE` 特性（[OSDMap.cc:2045-2047](../../../../openSource/ceph/src/osd/OSDMap.cc#L2045-L2047)）。

判断"数据是否仍在搬"应使用：

- 源池侧：`!(migrating_pgs.empty() && lowest_migrated_pg == 0)`（反向即完成条件，[OSDMonitor.cc:4532](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L4532)）。
- 目标池侧：`is_migration_target()`（`migration_src` 有值），完成即清除（[OSDMonitor.cc:4536-4541](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L4536-L4541)）。
- 全局权威：tip 的 `migration_src` 是否为空。

### 结论与证据

1. **链式迁移合法，但严格串行**：a→b 完成后才能 b→c；进行中的 target 不能再被迁走。

   - 启动 b→c 时，所有指向 b 的旧 stub 被传递式改指向 c，root 从 b 移到 c（[OSDMonitor.cc:9814-9824](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9814-L9824)、[9829-9830](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9829-L9830)）。
   - 拒绝逻辑：[OSDMonitor.cc:16489-16497](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16489-L16497)（无参数重放 = 幂等 no-op，源 stub 直接报错）、[16717-16727](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16717-L16727)（带参数 → `it is part of an ongoing migration`）。
   - 设计文档同一结论：[pool-migration-design.rst:47-53](../../../../openSource/ceph/doc/dev/pool-migration-design.rst#L47-L53)。

2. **a→b 完成后的字段状态**：

   | 字段 / 判定                          | a（源 stub）  | b（目标）  |
   | ------------------------------------ | ------------- | ---------- |
   | `migration_src`                      | 无            | **已清除** |
   | `migration_target`                   | **b（永久）** | 无         |
   | `migration_root`                     | 无            | a（永久）  |
   | `is_migrating()`                     | true（终身）  | false      |
   | `is_migration_src()`                 | true          | false      |
   | `pg_pool_t::is_migration_target()`   | false         | false      |
   | `OSDMap::is_pool_migration_target()` | false         | true       |

   证据：完成时只 reset 目标的 src（[OSDMonitor.cc:4532-4541](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L4532-L4541)）；全仓库仅新目标创建处 reset `migration_target`（[OSDMonitor.cc:9828](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9828)）；a 的条目在完成时只被写回、指针不变（[OSDMonitor.cc:4567-4570](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L4567-L4570)）。

3. **链延长后指针被压平成单级**：a→b→c 完成后 a 的 target 是 c（不是 b），不会形成指针链。
   证据：[OSDMonitor.cc:9818-9824](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9818-L9824)。

4. **删除规则**：源 stub 不能单独删；删 tip 会级联删除整条链。
   证据：[OSDMonitor.cc:16962-16969](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16962-L16969)、[18818-18833](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L18818-L18833)。

5. **不支持 c→b（多源汇入同一目标）**：目标池永远是新建的，命令没有 target 参数；`migration_src` 是单值 optional。
   证据：[MonCommands.h:1199](../../../../openSource/ceph/src/mon/MonCommands.h#L1199)、[OSDMonitor.cc:16509](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16509)（源改名）、[16911](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16911)（新建目标）、[9827](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9827)（唯一赋值）；合并池明确列为未实现（[pool-migration-design.rst:34-39](../../../../openSource/ceph/doc/dev/pool-migration-design.rst#L34-L39)）。

6. **pool id 单调递增**：target id = `pool_max + 1`，而 `pool_max` 是历史最大值、删除池不回退 → target > source，链上 id 严格升序；代码按"指向 tip 的 stub 中 id 最小者"找 root，依赖此不变式。
   证据：[OSDMonitor.cc:9597-9599](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9597-L9599)、[OSDMap.h:485](../../../../openSource/ceph/src/osd/OSDMap.h#L485)、[OSDMap.cc:2675-2676](../../../../openSource/ceph/src/osd/OSDMap.cc#L2675-L2676)、[OSDMonitor.cc:6611-6617](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L6611-L6617)。

### 例子：a→b→c 的字段演化

设 a 为链首（id 最小），b、c 依次迁入：

| 阶段       | a          | b                    | c                    |
| ---------- | ---------- | -------------------- | -------------------- |
| a→b 进行中 | `target=b` | `src=a`, `root=a`    | —                    |
| a→b 完成   | `target=b` | `root=a`（src 已清） | —                    |
| b→c 进行中 | `target=c` | `target=c`           | `src=b`, `root=a`    |
| b→c 完成   | `target=c` | `target=c`           | `root=a`（src 已清） |

要点：

- c 的 `root` 是 **a**，不是 b：root 只从旧 tip 移到新 tip，值不变。
- b 的 `root` **字段为空**（b→c 启动时交出），但 `OSDMap::get_pool_migration_root(b)` 会顺着 `migration_target` 找到 tip c，解析结果仍是 **a**（[OSDMap.h:1295-1304](../../../../openSource/ceph/src/osd/OSDMap.h#L1295-L1304)）。
- 对应的可见形态：`ceph osd pool ls` 只显示 tip；`--show-all` 能看到 `.migrate-1`（a）、`.migrate-2`（b）和 tip（c），且 id 升序（[pools.rst:168-174](../../../../openSource/ceph/doc/rados/operations/pools.rst#L168-L174)）。

### 一句话总结

单链、串行、只能从 tip 续迁；stub 永久指向当前 tip，tip 永久记录链首 root（链上最小 id），链内 id 严格升序。

## pool迁移中id和name

> 事实基于当前工作树（HEAD `065d8cb97eb`）；行号随上游提交可能变化。

### 名字在迁移启动时即归新池

`osd pool migrate` 的语义就是 "migrate pool to a new pool while keeping the same name"（[MonCommands.h:1231](../../../../openSource/ceph/src/mon/MonCommands.h#L1231)）。实现上不是完成时"转让"，而是在**启动迁移的同一个 proposal** 里完成换名：

1. 源池先被改名为内部名 `.migrate-<N>`：N 从 1 起递增直到 `lookup_pg_pool_name` 与 `pending_inc.new_pool_names` 都不冲突（[OSDMonitor.cc:16462-16476](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16462-L16476)），再经 `_prepare_rename_pool` 写入 pending（[16509](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16509)、[18856-18873](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L18856-L18873)）。
2. 新池直接以用户输入的原名创建，收尾处 `pending_inc.new_pool_names[pool] = name`（[9896](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L9896)）。

于是从迁移开始那一刻起：用户名字属于新池，旧池只能叫 `.migrate-N`。`qa/standalone/mon/osd-pool-create.sh:707` 的测试也按此断言（`.migrate-1` 的 `migration_target` 指向新池）。

### 旧 id 永久可用，并被选作展示与路由的锚

旧池的 OSDMap 条目（stub）不删除、id 不变，只是带上 `migration_target`：

- **旧 id 直接可用**：客户端拿旧 id 发起 op，Objecter 命中 `is_migration_src()` 后按 PG 状态决定去 stub 还是 tip（[Objecter.cc:3353-3412](../../../../openSource/ceph/src/osdc/Objecter.cc#L3353-L3412)）。全部 PG 迁完后仅清除 tip 的 `migration_src`（[OSDMonitor.cc:4532-4541](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L4532-L4541)），stub 仍然继续转发，因此旧 id 在整条链生命周期内一直是有效入口。
- **新 id 会自动回跳**：按名字解析拿到的是 tip 的真实新 id；Objecter 发现 tip 带 `migration_root` 时，会先把 `target_oloc.pool` 改写回 root，让 root 充当单一权威（注释 "single authority"），再走上面的 per-PG 转发（[Objecter.cc:3325-3348](../../../../openSource/ceph/src/osdc/Objecter.cc#L3325-L3348)）。
- **展示也选旧 id**：文本路径 `print_pools` 不带 `--show-all` 时用 root id 替换 tip id（[OSDMap.cc:4897-4918](../../../../openSource/ceph/src/osd/OSDMap.cc#L4897-L4918)）；JSON 路径的注释写明目的是 "so operators see the original pool ID that clients still reference"（[OSDMonitor.cc:6600-6617](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L6600-L6617)）。
- **stub 默认隐藏**：所有 `is_migration_src()` 的池在列表类接口中被跳过（[OSDMap.cc:4858](../../../../openSource/ceph/src/osd/OSDMap.cc#L4858)、[OSDMonitor.cc:6604](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L6604)、[RadosClient.cc:615-617](../../../../openSource/ceph/src/librados/RadosClient.cc#L615-L617)），不用 `--show-all` 看不到 `.migrate-N`。

两条寻址路径（旧 id 直连 stub / 新 id 反跳 root）最终都收敛到同一套 per-PG 转发逻辑，这是"迁移对上层无感"的实现基础。

### 需要 root 身份的元数据也迁就旧 id

快照相关状态不随数据搬到 tip，而是留在 root：

- mon 命令里的原话："snap_seq, snapid allocation and pool-snap metadata live on the root source pool"，命令入口先 `get_pool_migration_root` 跳回 root（[OSDMonitor.cc:16195-16199](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L16195-L16199)）。
- `Objecter::pool_snap_by_name` / `pool_snap_get_info` / `pool_snap_list` 都先做同样的映射（[Objecter.cc:1667-1718](../../../../openSource/ceph/src/osdc/Objecter.cc#L1667-L1718)）。
- neorados 的 `get_self_managed_snaps_mode`、`list_snaps`、`lookup_snap` 等同样先把链上任意 id 解析成 root（[neorados/RADOS.cc:1142 起](../../../../openSource/ceph/src/neorados/RADOS.cc#L1142)）。

所以可以概括为：语义身份（名字、快照、路由锚点）在 root，物理数据最终落在 tip。

### 边界：名字才是稳定句柄，id 不是

| 接口                             | 旧 id（root）                                                                                                                                                                                                       | 新 id（tip）                                                                                                                                                                                                          |
| -------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `Rados::pool_lookup(name)`       | ——                                                                                                                                                                                                                  | 返回 tip 的真实新 id（[RadosClient.cc:75-97](../../../../openSource/ceph/src/librados/RadosClient.cc#L75-L97)，最终查 `name_pool`，[OSDMap.cc:3492-3497](../../../../openSource/ceph/src/osd/OSDMap.cc#L3492-L3497)） |
| `Rados::pool_reverse_lookup(id)` | 返回 `.migrate-N`（[RadosClient.cc:162-183](../../../../openSource/ceph/src/librados/RadosClient.cc#L162-L183)、[librados_cxx.cc:2640-2643](../../../../openSource/ceph/src/librados/librados_cxx.cc#L2640-L2643)） | 返回用户原名                                                                                                                                                                                                          |
| `Rados::pool_list2`（pair 版）   | ——                                                                                                                                                                                                                  | pair 里是 tip 的 id（[RadosClient.cc:607-621](../../../../openSource/ceph/src/librados/RadosClient.cc#L607-L621)）                                                                                                    |
| `rados lspools`                  | 只输出名字，看不到 id 差异（[rados.cc:2365-2376](../../../../openSource/ceph/src/tools/rados/rados.cc#L2365-L2376)）                                                                                                | 同左                                                                                                                                                                                                                  |
| `ceph osd pool ls detail`        | 行首是 root id，名字是 tip 的当前名（[OSDMap.cc:4897-4918](../../../../openSource/ceph/src/osd/OSDMap.cc#L4897-L4918)）                                                                                             | 同左                                                                                                                                                                                                                  |

结论：

- 上层"只认旧 id"在**展示与路由**层面成立，且旧 id 终身可用。
- 但 id 不是稳定的反查句柄：`pool_lookup(名字)` 得到新 id、`pool_reverse_lookup(旧 id)` 得到内部名。只有**名字**在整条链生命周期内保持稳定，这也正是迁移命令 "keep the same name" 的落点。

## 读平衡得分

> 事实基于当前工作树（HEAD `065d8cb97eb`）；行号随上游提交可能变化。

读平衡得分回答一个问题：**primary 是否均匀落在 OSD 上**。读请求只由 primary 服务，primary 集中的 OSD 会先成为读热点。它和容量均衡是两件事：upmap 决定每个 OSD 装多少 PG，读平衡决定每个 OSD 拿多少个 primary。

先把“腿”这个说法定死：一个 PG 有 `size` 条副本，每条落在某个 OSD 上，本章把一个 PG 在某 OSD 上的那一份称为**一条副本腿**。所以池内总腿数 = `pg_num × size`。

- 计算入口：[`OSDMap::calc_read_balance_score()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7539)，只处理 replicated pool，EC 直接返回 `-EPERM`错误码（[7566-7569](../../../../openSource/ceph/src/osd/OSDMap.cc#L7566-L7569)）。
- `osdmaptool --print` / `ceph osd pool ls detail` 行末的 `read_balance_score x.xx` 取的是 `acting_adj_score`（[4833-4835](../../../../openSource/ceph/src/osd/OSDMap.cc#L4833-L4835)）；JSON 里是 `read_balance` 段的 `score_acting` / `score_stable`（[4500-4501](../../../../openSource/ceph/src/osd/OSDMap.cc#L4500-L4501)）。
- `score_stable` 用 up primary，`score_acting` 用 acting primary（peering / 恢复期间实际服务读的那个）。
- 分数 = 最忙 OSD 的指标 / 理想平均值，保留两位小数（`rbi_round`，[OSDMap.h:1588-1590](../../../../openSource/ceph/src/osd/OSDMap.h#L1588-L1590)）。1.00 为理想，大于 1 表示最忙的 OSD 超出平均的比例。

两套算法由 `pool->opts.is_set(READ_RATIO)` 二选一（[7571-7577](../../../../openSource/ceph/src/osd/OSDMap.cc#L7571-L7577)）：

| 分支         | `score_type` 字符串                                                                | 入口                                                                             | 主要输入                                    | 盲区                                    |
| ------------ | ---------------------------------------------------------------------------------- | -------------------------------------------------------------------------------- | ------------------------------------------- | --------------------------------------- |
| fair         | `Fair distribution`（[4490](../../../../openSource/ceph/src/osd/OSDMap.cc#L4490)） | [`calc_rbs_fair()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7271)         | 每个 OSD 的 primary 数、`primary_affinity`  | 不看每个 OSD 装了多少 PG 副本           |
| size-optimal | `OSD size aware`（[4493](../../../../openSource/ceph/src/osd/OSDMap.cc#L4493)）    | [`calc_rbs_size_optimal()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7428) | primary 数、每 OSD 的 PG 腿数、`read_ratio` | 不看 `primary_affinity`（只记 warning） |

### read ratio定义 和举例

**定义。** `read_ratio` 是 pool 级选项：池子全部 I/O 中读请求占的百分比(读/(读+写))，有效取值 1..100（评分 [7478-7486](../../../../openSource/ceph/src/osd/OSDMap.cc#L7478-L7486) 与 osdsize 策略 [6109-6114](../../../../openSource/ceph/src/osd/OSDMap.cc#L6109-L6114) 都按此范围校验），只对 replicated pool 有意义（`ceph osd pool get` 对 EC 池直接报 `variable not applicable`，[OSDMonitor.cc:6888-6894](../../../../openSource/ceph/src/mon/OSDMonitor.cc#L6888-L6894)）。

```bash
ceph osd pool set <pool> read_ratio 70
ceph osd pool get <pool> read_ratio
```

它不参与 CRUSH 选盘，不改变副本落点；只进两处：

1. 评分分流：`is_set(READ_RATIO)` 为真才走 size-optimal（[7571](../../../../openSource/ceph/src/osd/OSDMap.cc#L7571)）。
2. osdsize 策略的负载模型：算 `write_ratio = 100 - read_ratio`（[6115](../../../../openSource/ceph/src/osd/OSDMap.cc#L6115)），再按每个 OSD 的总 I/O 目标反推它该拿多少 primary（[6058-6065](../../../../openSource/ceph/src/osd/OSDMap.cc#L6058-L6065)）。

**默认值。** 全局 `osd_pool_default_read_ratio` 默认 70（[global.yaml.in:2754-2761](../../../../openSource/ceph/src/common/options/global.yaml.in#L2754-L2761)），但 pool 自身的 `read_ratio` 默认是“未设置”：

- 评分只认 `is_set()`，未显式设置 ⇒ 永远走 fair（[7571](../../../../openSource/ceph/src/osd/OSDMap.cc#L7571)）。
- osdsize 期望分布用 `value_or(全局默认)`（[6107](../../../../openSource/ceph/src/osd/OSDMap.cc#L6107)），所以那里未设置时等价于 70。

**负载换算。** 以 `size = 3`、`read_ratio = rr` 为例：

- 写请求发给全部 3 条腿，每条腿承担 `100 - rr`；
- 读请求只发给 primary，primary 额外承担 `rr`；
- 所以 **primary 腿 = (100 - rr) + rr = 100**，**每条副本腿 = 100 - rr**。

| read_ratio | primary 腿 | 副本腿 | 每 PG 对其下所有osd总负载（size=3） | 含义               |
| ----------:| ----------:| ------:| -----------------------------------:| ------------------ |
| 100        | 100        | 0      | 100                                 | 纯读，副本腿无负载 |
| 70（默认） | 100        | 30     | 160                                 | 读多写少           |
| 50         | 100        | 50     | 200                                 | 读写各半           |
| 10         | 100        | 90     | 280                                 | 几乎纯写           |

注意 `primary 腿 - 副本腿 = rr`：rr 越大，primary 的身份越“值钱”；rr 越小，写负载由所有腿平摊，primary 放哪儿越不重要。

**例子。** `size = 3`、`read_ratio = 70`、`pg_num = 50`：

- 每 PG 总负载 = `100 + (3-1) × 30 = 160`
- 池总负载 = `50 × 160 = 8000`
- 若池落在 5 个 OSD 上 → 平均每个 OSD `8000 / 5 = 1600`

某个 OSD 上有 10 个 primary、15 条副本腿（共 25 条腿）：

```text
load = 10 × 100 + 15 × 30 = 1450      （比平均值 1600 低 150）
```

### osd-size-aware策略举例

触发条件：pool 显式设置了 `read_ratio`（[7571-7573](../../../../openSource/ceph/src/osd/OSDMap.cc#L7571-L7573)）。[`calc_rbs_size_optimal()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7428) 先置 `score_type = RBS_SIZE_OPTIMAL`（[7432](../../../../openSource/ceph/src/osd/OSDMap.cc#L7432)），再做四步算术：

1. 每个 PG 的总负载：`load_per_pg = 100 + (size-1) × (100-rr)`（[7487](../../../../openSource/ceph/src/osd/OSDMap.cc#L7487)）。
2. 理想平均：`load_per_osd = load_per_pg × pg_num / num_osds`（[7488-7495](../../../../openSource/ceph/src/osd/OSDMap.cc#L7488-L7495)）。`num_osds` 是承载本池 PG 的 OSD 数，不是集群总数（[7450](../../../../openSource/ceph/src/osd/OSDMap.cc#L7450)）。这里用浮点除法：注释说明整数除法会丢精度，甚至把平均值截成 0，而它后面要当除数（[7493-7494](../../../../openSource/ceph/src/osd/OSDMap.cc#L7493-L7494)）。
3. 每个 OSD 的实际负载：`load = prims × 100 + (npgs - prims) × (100-rr)`（[7503](../../../../openSource/ceph/src/osd/OSDMap.cc#L7503)），`npgs` 是该 OSD 上的 PG 腿数；acting 版本把 `prims` 换成 acting primary 数（[7504](../../../../openSource/ceph/src/osd/OSDMap.cc#L7504)）。
4. 分数：`acting_adj_score = max_acting_load / avg`（[7529](../../../../openSource/ceph/src/osd/OSDMap.cc#L7529)），`adjusted_score = max_load / avg`（[7534](../../../../openSource/ceph/src/osd/OSDMap.cc#L7534)）。

前置校验（任一不满足返回负值，`err_msg` 说明原因）：

- 每条 PG 必须正好有 `size` 条腿（[7466-7475](../../../../openSource/ceph/src/osd/OSDMap.cc#L7466-L7475)）；
- `read_ratio` 必须在 1..100（[7478-7486](../../../../openSource/ceph/src/osd/OSDMap.cc#L7478-L7486)）；
- `primary_affinity` 非默认值只记 warning，不参与计算（[7454-7462](../../../../openSource/ceph/src/osd/OSDMap.cc#L7454-L7462)）。

**例子。** 沿用上一节：`size = 3`、`pg_num = 50`、`read_ratio = 70`。5 个 OSD 容量不同，经 upmap 容量均衡后各 OSD 上的 PG 腿数是 **25 / 25 / 30 / 35 / 35**（总计 150 = 50 × 3），池平均负载 1600。

情况 A：primary 平均分，每个 OSD 10 个。

| OSD   | 腿数 n | primary p | 负载 = 100p + 30(n-p) |
| ----- | ------:| ---------:| ---------------------:|
| osd.0 | 25     | 10        | 1000 + 450 = 1450     |
| osd.1 | 25     | 10        | 1450                  |
| osd.2 | 30     | 10        | 1000 + 600 = 1600     |
| osd.3 | 35     | 10        | 1000 + 750 = **1750** |
| osd.4 | 35     | 10        | **1750**              |

`max_load = 1750`，`score = 1750 / 1600 = 1.09375` → 四舍五入 **1.09**。

fair 看不出问题：它的判据只有 primary 数，10/10/10/10/10 是它的“完美”。但 osd.3 的 25 条非 primary 腿光写负载就有 750，再拿 10 个 primary 就比 osd.0 多 300。

osdsize 策略的目标 primary 数由 [`calc_desired_prims_for_osdsizeopt()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L6058-L6065) 反推：

```text
desired = (iops_per_osd - npgs × write_ratio) / read_ratio
```

其中 `iops_per_osd = 池总负载 / OSD 数 = 1600`（`iops_left` 的初值见 [6130](../../../../openSource/ceph/src/osd/OSDMap.cc#L6130)，每轮取平均见 [6143](../../../../openSource/ceph/src/osd/OSDMap.cc#L6143)），`write_ratio = 30`。代入：

| OSD           | 腿数 | desired primary           |
| ------------- | ----:| -------------------------:|
| osd.0 / osd.1 | 25   | (1600 - 750) / 70 = 12.14 |
| osd.2         | 30   | (1600 - 900) / 70 = 10    |
| osd.3 / osd.4 | 35   | (1600 - 1050) / 70 = 7.86 |

落到整数 primary 后接近 12/12/10/8/8：

| OSD   | 腿数 n | primary p | 负载                 |
| ----- | ------:| ---------:| --------------------:|
| osd.0 | 25     | 12        | 1200 + 390 = 1590    |
| osd.1 | 25     | 12        | 1590                 |
| osd.2 | 30     | 10        | 1600                 |
| osd.3 | 35     | 8         | 800 + 810 = **1610** |
| osd.4 | 35     | 8         | **1610**             |

`score = 1610 / 1600 = 1.00625` → **1.01**。

大 OSD 反而拿更少 primary：它靠副本腿的写负载就已经接近满载，小 OSD 需要多拿 primary 补足读负载。这与 osdsize 策略里的注释一致——大 OSD “fully loaded only with write operations”（[6184](../../../../openSource/ceph/src/osd/OSDMap.cc#L6184)）。

补充：

- 分数分母始终是“全体平均”，不是按容量加权。PG 很少时，即使 primary 已经是最优分配，分数也会大于 1（代码 TODO，[7542-7544](../../../../openSource/ceph/src/osd/OSDMap.cc#L7542-L7544)）。
- JSON 输出里，size-optimal 分支给的是 `average_osd_load` 和 `most_loaded_osd`（`osd` / `pgs` / `primaries` / `load`）（[4509-4524](../../../../openSource/ceph/src/osd/OSDMap.cc#L4509-L4524)）；当 acting 与 stable 的最忙 OSD 不同，额外输出 `most_loaded_acting_osd`（[4517-4524](../../../../openSource/ceph/src/osd/OSDMap.cc#L4517-L4524)）。
- 上游已有覆盖：`rb_osdsize_opt_1small_osd`（[TestOSDMap.cc:3476](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3476)）、`rb_osdsize_opt_mixed_osds`（[3494](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3494)）、`rb_osdsize_opt_1large_osd`（[3511](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3511)，预期失败）、`rb_osdsize_opt_score`（[3541-3606](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3541-L3606)）。其中 `rb_osdsize_opt_score` 完整走了一遍“未设置 read_ratio → FAIR；设置后 → SIZE_OPTIMAL，且分数变化”（[3557-3594](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3557-L3594)），并校验了 `write_ratio = 100 - rr`（[3596-3603](../../../../openSource/ceph/src/test/osd/TestOSDMap.cc#L3596-L3603)）。

### rbs_fair策略举例

触发条件：pool 未显式设置 `read_ratio`（[7574-7576](../../../../openSource/ceph/src/osd/OSDMap.cc#L7574-L7576)）。[`calc_rbs_fair()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7271) 不看 rr、也不看每个 OSD 上有多少条腿，只数 primary：

1. `num_osds = pgs_by_osd.size()`（[7303](../../../../openSource/ceph/src/osd/OSDMap.cc#L7303)），`avg_prims_per_osd = pg_num / num_osds`（[7305](../../../../openSource/ceph/src/osd/OSDMap.cc#L7305)）。
2. 找 `max_prims_per_osd`（[7306](../../../../openSource/ceph/src/osd/OSDMap.cc#L7306)、[7351](../../../../openSource/ceph/src/osd/OSDMap.cc#L7351)）和 `max_acting_prims_per_osd`（[7358](../../../../openSource/ceph/src/osd/OSDMap.cc#L7358)）。
3. `raw_score = max_prims / avg_prims`（[7206](../../../../openSource/ceph/src/osd/OSDMap.cc#L7206)），acting 版在 [7215](../../../../openSource/ceph/src/osd/OSDMap.cc#L7215)。
4. `optimal_score = ceil(pg_num / osd_pa_count) / avg_prims`（[7243-7247](../../../../openSource/ceph/src/osd/OSDMap.cc#L7243-L7247)），其中 `osd_pa_count` 是“primary_affinity 非 0、且承载了本池 PG”的 OSD 数（[7346-7348](../../../../openSource/ceph/src/osd/OSDMap.cc#L7346-L7348)）。
5. `adjusted_score = raw_score / optimal_score`，`acting_adj_score` 同理（[7257-7258](../../../../openSource/ceph/src/osd/OSDMap.cc#L7257-L7258)）。除法用未四舍五入的中间值（[7204-7206](../../../../openSource/ceph/src/osd/OSDMap.cc#L7204-L7206)、[7253-7257](../../../../openSource/ceph/src/osd/OSDMap.cc#L7253-L7257)）。

**为什么需要 `optimal_score`。** 理想情况下 PG 数能被可当 primary 的 OSD 数整除。除不尽时，连“完美分配”也会出现某个 OSD 多一个 primary。例如 7 个 PG、5 个 OSD、PA 全为 1：

- `avg = 7 / 5 = 1.4`
- 最优形态是 2/2/1/1/1，`max = 2`
- `raw = 2 / 1.4 = 1.43`
- `optimal = ceil(7/5) / 1.4 = 2 / 1.4 = 1.43`
- `adjusted = 1.43 / 1.43 = **1.00**`

没有这一步归一化，一个已经无法更均衡的池会被误报成 1.43。

**`primary_affinity` 在 fair 里的作用。** PA 表示该 OSD 被选为 primary 的相对权重，PA=0 表示不接读。fair 用 `osd_pa_count` 当理想值分母，所以 PA 参与评分；这是 size-optimal 分支没有的。

- PA=0 的 OSD 上出现 primary → warning，`acting_raw_score` 改用按 PA 折算的 `max_osd_score`（[7209-7216](../../../../openSource/ceph/src/osd/OSDMap.cc#L7209-L7216)）。
- 全池 PA=0 → `-ERANGE`（[7387-7395](../../../../openSource/ceph/src/osd/OSDMap.cc#L7387-L7395)）。
- 存在所有副本 OSD 的 PA 都为 0 的 PG → `-EINVAL`（[7226-7237](../../../../openSource/ceph/src/osd/OSDMap.cc#L7226-L7237)）。
- 加权平均 PA 低于 `1 / size` → 拒绝评分（[7190-7197](../../../../openSource/ceph/src/osd/OSDMap.cc#L7190-L7197)）。

**例子 1（只看 primary 数）。** 5 个 OSD、50 个 PG、PA 全为 1，`avg = 10`：

| primary 分布   | max | raw  | optimal | adjusted |
| -------------- | ---:| ----:| -------:| --------:|
| 10/10/10/10/10 | 10  | 1.00 | 1.00    | **1.00** |
| 20/10/10/5/5   | 20  | 2.00 | 1.00    | **2.00** |

**例子 2（PA 参与归一化）。** 4 个 OSD，PA = 1/1/1/0，`size = 3`，9 个 PG。primary 只能落在前 3 个 OSD 上，3/3/3/0 已经是能做到的最优：

- `avg = 9 / 4 = 2.25`
- `raw = 3 / 2.25 = 1.33`
- `optimal = ceil(9/3) / 2.25 = 3 / 2.25 = 1.33`
- `adjusted = 1.00`

若不做 PA 归一化，会误判成 1.33。

**例子 3（和 size-optimal 对同一份映射给出不同结论）。** 回到 25/25/30/35/35 的腿数分布、primary 10/10/10/10/10：

- fair：`max 10 / avg 10`，再除以 `optimal 1.0` → **1.00**
- size-optimal（rr=70）：最忙负载 1750 / 平均 1600 → **1.09**

同一份 OSDMap、每个 OSD 的 primary 数完全一样，只因为 `read_ratio` 设不设置，报告的分数就是 1.00 或 1.09。这就是 [7571](../../../../openSource/ceph/src/osd/OSDMap.cc#L7571) 这一行分流带来的可见差异。

**和本 issue 的关系。** fair 路径同样要调 [`get_pgs_by_osd()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7280)，也就是要跑 CRUSH 映射。`map.336` 的 pool 72 正是在这里因为 `size = 0` 拿到空结果，于 [7286-7292](../../../../openSource/ceph/src/osd/OSDMap.cc#L7286-L7292) 返回 `-EINVAL`（不设 `err_msg`），所以 pool 行尾没有 `read_balance_score`。真正的越界写发生在更底层的 CRUSH 工作区（见 [fix-76721.md](fix-76721.md) 的《调用链详解》）。

**两者对照。**

| 维度      | fair                                                                                                                                    | size-optimal                                                                                                     |
| --------- | --------------------------------------------------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------------------------------------- |
| 触发      | `read_ratio` 未显式设置                                                                                                                 | `read_ratio` 显式设置                                                                                            |
| 输入      | primary 数、`primary_affinity`                                                                                                          | primary 数、每 OSD 的 PG 腿数、`read_ratio`                                                                      |
| 公式      | `max_prim / avg_prim ÷ optimal`                                                                                                         | `max_load / avg_load`                                                                                            |
| 理想值    | 1.00（已归一化）                                                                                                                        | 1.00                                                                                                             |
| 盲区      | 不看每 OSD 装了多少 PG → 大 OSD 副本腿写负载高也会判“均衡”                                                                              | 不看 `primary_affinity`；PG 少时最优也 >1                                                                        |
| JSON 字段 | `optimal_score` / `raw_score_*` / `average_primary_affinity*`（[4502-4508](../../../../openSource/ceph/src/osd/OSDMap.cc#L4502-L4508)） | `average_osd_load` / `most_loaded_osd`（[4509-4524](../../../../openSource/ceph/src/osd/OSDMap.cc#L4509-L4524)） |

### upmap容量均衡举例

**这一节补什么。** 前面《osd-size-aware策略举例》直接给出了 `25 / 25 / 30 / 35 / 35` 的腿数，并说它来自“upmap 容量均衡”，但没有展开。本节把这个前提补齐：**upmap 容量均衡决定每块 OSD 背多少条副本腿，读平衡决定这些腿里谁当 primary。** 两件事串行，是因为一条副本腿的写成本和 primary 的读成本不同。

**术语。** 沿用前面的定义：一个 PG 在某 OSD 上的一份副本叫一条腿，池内总腿数 = `pg_num × size`。

**目标公式。** 在线均衡由 balancer 模块的 `do_upmap()`（[module.py:1180](../../../../openSource/ceph/src/pybind/mgr/balancer/module.py#L1180)）驱动，核心计算在 [`OSDMap::calc_pg_upmaps()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L6282)：

```text
total_shards = Σ_pool (pool_size × pg_num)                  // :6720
weight(osd)  = CRUSH weight(osd) × reweight(osd)
target(osd)  = total_shards × weight(osd) / Σ_osd weight(osd)
deviation    = actual_legs(osd) - target(osd)
```

- 腿数由 [`build_pool_pgs_info()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L6693) 统计：遍历每个池的每个 PG，把 up 集里的 OSD 记一条腿（[6693-6722](../../../../openSource/ceph/src/osd/OSDMap.cc#L6693-L6722)）。
- 权重由 [`get_osds_weight()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L6668) 累加：`get_weightf()`（即 REWEIGHT）× 规则归一后的 CRUSH 权重（[6684](../../../../openSource/ceph/src/osd/OSDMap.cc#L6684)）。归一化因子在 `target` 公式上下相消，所以效果就是按 `CRUSH weight × reweight` 分腿。
- [`calc_deviations()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L6738) 算每块 OSD 的 `target`（[6766](../../../../openSource/ceph/src/osd/OSDMap.cc#L6766)）和偏差，并记录最大绝对偏差（[6781-6782](../../../../openSource/ceph/src/osd/OSDMap.cc#L6781-L6782)）。
- 最大偏差 ≤ `upmap_max_deviation`（默认 5，[module.py:320](../../../../openSource/ceph/src/pybind/mgr/balancer/module.py#L320)）就直接返回，认为分布已经够好（[6325](../../../../openSource/ceph/src/osd/OSDMap.cc#L6325)）；否则进入搬腿循环。

**例子。** 一个 replicated 池，`size = 3`、`pg_num = 50`，总腿数 `50 × 3 = 150`。5 块 OSD 容量不同：

| OSD   | 容量  | CRUSH weight | 目标腿数              |
| ----- | -----:| ------------:| ---------------------:|
| osd.0 | 5 TiB | 5            | 150 × 5 / 30 = **25** |
| osd.1 | 5 TiB | 5            | **25**                |
| osd.2 | 6 TiB | 6            | **30**                |
| osd.3 | 7 TiB | 7            | **35**                |
| osd.4 | 7 TiB | 7            | **35**                |

`Σ weight = 30`。如果 CRUSH 初始哈希给出的是 19/25/27/38/41（总和仍是 150）：

| OSD   | 实际腿数 | 目标 | deviation |
| ----- | --------:| ----:| ---------:|
| osd.0 | 19       | 25   | -6        |
| osd.1 | 25       | 25   | 0         |
| osd.2 | 27       | 30   | -3        |
| osd.3 | 38       | 35   | +3        |
| osd.4 | 41       | 35   | +6        |

最大绝对偏差 6 > 5，balancer 开始搬：从 osd.4 上挑一个 up 集里含 osd.4 的 PG，把这条腿改到 osd.0，写成 `pg_upmap_items[pg] = [(4, 0)]`，重复直到最大偏差落回阈值内。默认阈值 5 时，从 osd.4 挪 1 条腿给 osd.0 就够（20/25/27/38/40，偏差 -5/0/-3/+3/+5）；把 `upmap_max_deviation` 调到 1，则继续挪到 **25/25/30/35/35**（osd.4→osd.0 共 6 条，osd.3→osd.2 共 3 条）。

离线路径 `osdmaptool --upmap` 调的是同一个 `calc_pg_upmaps()`（[osdmaptool.cc:630](../../../../openSource/ceph/src/tools/osdmaptool.cc#L630)），只是把结果写成待执行的 CLI 命令，而不是由 mgr 直接应用。

**例外怎么落地。** `pg_upmap_items` 是 OSDMap 里按 PG 索引的例外表：`pg -> [(osd_from, osd_to), ...]`。映射时 [`_apply_upmap()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L3066) 先拿 CRUSH 算出的 raw 集合，再应用这些例外（[3083](../../../../openSource/ceph/src/osd/OSDMap.cc#L3083)）：若 `osd_to` 不在集合里、`osd_from` 在集合里、且 `osd_to` 没有被标记 out，就把对应位置直接替换（[3106](../../../../openSource/ceph/src/osd/OSDMap.cc#L3106)）。代码注释把这种条目叫 “A capacity change upmap”（[3088](../../../../openSource/ceph/src/osd/OSDMap.cc#L3088)）。命令行形态是：

```bash
ceph osd pg-upmap-items 3.17 4 0     # PG 3.17 的 up 集里，把 osd.4 换成 osd.0
```

由此得到几个性质：

- **不动 CRUSH。** 树、规则、权重都不变，只有这个 PG 的 up 集被覆盖；因此能精确到一条腿（±1），代价是每个被调的 PG 在 OSDMap 里多一条例外，PG 多时 OSDMap 会变大。
- **只改 up 集。** 数据要等这个 PG backfill 到新 OSD 才真正搬完；搬完之前 acting 仍可能是旧集合，所以 `osdmaptool --print` 里 up 和 acting 可能不一致。
- **有方向限制。** 同一对 `(from, to)` 不支持双向互换（注释 [3085-3086](../../../../openSource/ceph/src/osd/OSDMap.cc#L3085-L3086)）；目标 OSD 已经在 PG 里时，该条例外被忽略（[3106](../../../../openSource/ceph/src/osd/OSDMap.cc#L3106)）。

**和读平衡的接缝。** 前面《osd-size-aware策略举例》公式里的 `npgs` 就是本节算出的腿数：

```text
load = prims × 100 + (npgs - prims) × (100 - rr)
```

upmap 先把 35 条腿压给 osd.3/osd.4，它们的写底噪 `npgs × (100 - rr)` 就已经很高；读平衡只能少给它们 primary，把总负载拉回平均。这正是“大 OSD 反而拿更少 primary”的来源。反过来，如果 upmap 把腿分得很平均，size-optimal 的 primary 分配也会更平均。

**边界。**

1. **按腿数，不按字节。** `total_shards` 只数 `size × pg_num`（[6720](../../../../openSource/ceph/src/osd/OSDMap.cc#L6720)），同一条腿不管 PG 里存 1 GiB 还是 1 TiB 都记 1。单池、对象大小均匀时腿数正比于字节；多池数据量悬殊时，小池的腿和大池的腿同权，结果可能“腿数均衡、字节不均衡”。
2. **阈值是绝对腿数，不是百分比。** 默认 5 表示每块 OSD 偏离目标 5 条腿以内就算合格；集群越小、PG 越少，这个绝对值的相对误差越大。容量规格不一时，文档建议调到 1（[balancer.rst:119-127](../../../../openSource/ceph/doc/rados/operations/balancer.rst#L119-L127)）。
3. **每轮限量。** balancer 每轮最多改 `upmap_max_optimizations`（默认 10）条，且可用额度受该池 `active+clean` 的 PG 数限制（[module.py:1235](../../../../openSource/ceph/src/pybind/mgr/balancer/module.py#L1235)）；在途搬移比例受 `target_max_misplaced_ratio`（默认 5%）限制。
4. **模式分工。** 默认模式就是 `upmap`（[module.py:305](../../../../openSource/ceph/src/pybind/mgr/balancer/module.py#L305)）；`upmap-read` 在容量均衡之后再跑读均衡，`read` 只做读均衡、不动腿数。只关心写/容量时用 `upmap`，还要压读热点时用 `upmap-read`。

### 低加权平均PA下 得分不可靠

[`set_rbi_fair()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L7148) 里有一道门槛（[7190-7197](../../../../openSource/ceph/src/osd/OSDMap.cc#L7190-L7197)）：

```cpp
if (total_w_pa / total_osd_weight < 1. / float(pool_size)) {
  ...
  return -EINVAL;
}
```

**左边是什么。** `total_w_pa = Σ(oweight × primary_affinity)`（[7343-7345](../../../../openSource/ceph/src/osd/OSDMap.cc#L7343-L7345)），`total_osd_weight = Σ(oweight)`（[7343](../../../../openSource/ceph/src/osd/OSDMap.cc#L7343)）。所以 `total_w_pa / total_osd_weight` 是按 CRUSH 规则份额加权的平均 `primary_affinity`（即 `pa_weighted_avg`，[7201](../../../../openSource/ceph/src/osd/OSDMap.cc#L7201)），范围 0..1。

**右边 1/size 是什么意思。** `pool_size` 是副本数 `size`。两边乘 `size`：

```text
size × 平均 PA < 1
```

一个 PG 有 `size` 条副本，每条副本的 PA 就是它“愿意担任 primary 的概率”。所以 `size × 平均 PA` 表示：平均每个 PG 的 `size` 条副本里，愿意接 primary 的**期望份数**。这个期望值小于 1，就说明大量 PG 要靠 fallback 选主，PA 已经不能正常塑造 primary 分布。

**为什么低 PA 会让分数不可靠。** 选主逻辑在 [`_apply_primary_affinity()`](../../../../openSource/ceph/src/osd/OSDMap.cc#L3159-L3212)：按 up 顺序遍历 PG 的每个副本 OSD，每个 OSD 以 PA 为概率“接受”当 primary（[3188-3190](../../../../openSource/ceph/src/osd/OSDMap.cc#L3188-L3190)），第一个接受的成为 primary；**全部拒绝时 fallback 到 up 列表里的第一个副本**（[3193-3197](../../../../openSource/ceph/src/osd/OSDMap.cc#L3193-L3197)）。

平均 PA 很低时，fallback 成为主要路径。以 `size = 3`、所有 OSD 的 PA 都恰好等于 `1/3` 为例，一个 PG 的三条副本全部拒绝的概率是 `(2/3)³ ≈ 30%`；低于阈值时比例更高。此时 primary 实际上由“谁排在 up 列表第一”决定，而不是由 PA 决定。

而 fair 分数的模型假设是：primary 可以在所有 PA≠0 的 OSD 之间**均匀分配**，再用 `optimal_score` 归一化。PA 低到 fallback 主导后，这个假设不成立，算出来的分数会误导人。代码注释也直说了意图：*"When total system primary affinity is too low ... the score is negative in order to grab the user's attention"*（[7251-7252](../../../../openSource/ceph/src/osd/OSDMap.cc#L7251-L7252)）。
