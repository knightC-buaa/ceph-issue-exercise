# MDS 元数据路

## 1 一次 lookup：路径解析发生在哪

### 1.1 结论

打开 `/a/b/c` 这类路径时，客户端先用**本地的 dentry 缓存**逐分量解析，命中的分量不问任何人；未命中的剩余路径装进一条 MClientRequest 发给 MDS，MDS 沿目录树从父到子逐级查 `CDentry`，找到目标 `CInode` 后随 reply 把 cap 一并授给客户端。（事实，简述）

- 动机：每次解析都找 MDS 会把元数据服务器打成瓶颈——与 cap 同一个思路：**MDS 下放权力换性能**，这里下放的是「目录树长什么样」的缓存权。
- 缓存不能无限信任：dentry 能不能缓存、缓存多久、何时失效，由 MDS 发的 **dentry 租约（lease，词义「租赁」：MDS 临时授权客户端在一段时间内缓存此目录项的凭证，到期或被撤销即失效）** 说了算——[04 笔记第 8 节](04-cephfs一次完整的读写.md#82-流程失联驱逐路径)驱逐流程里清理的 lease 就是它，对应 7.2 节的 `L`（link）域。失效机制见第 2 节。

### 1.2 检查点

进程**第二次** `open` 刚打开过的 `/a/b/c`（期间没人动过这个目录树）：会向 MDS 发请求吗？为什么？

#### 1.2.1 回答摘要（2026-12-24）

答：不会向 MDS 发请求，因为有缓存了。判定：**正确**——命中本地 dentry 缓存，解析全程不问 MDS。补充前提：这成立依赖缓存还有效，有效期由第 2 节的租约保证。

## 2 缓存何时失效：dentry 租约

### 2.1 机制：授予、续约、召回

结论（事实，已核对代码）：租约不是「被动等过期」，而是和 cap 同构的一套**发放—续约—召回（revoke，词义「撤销」：把发出去的授权收回来）**协议：MDS 随 lookup 回复发放，客户端在租期内放心用缓存；但 MDS **要修改这个目录项之前，必须先收回租约**，收齐确认才动目录。「别人改了目录而我的缓存还信旧的」这个窗口，靠的是 MDS 提交改动前的强制召回关上，不是靠客户端碰运气。

消息与代码链：

- 授予：lookup 的 reply 里每个 dentry 可带一份 lease（mask + duration_ms），发放点在 [Locker.cc:4701](../../../../openSource/ceph/src/mds/Locker.cc#L4701)（`dn->add_client_lease(session)`，挂在 `CDentry` 上）。租期硬编码在 [MDCache.h:1230](../../../../openSource/ceph/src/mds/MDCache.h#L1230)：`client_lease_durations{5.0, 30.0, 300.0}`，路径解析固定用第 2 档 **30 秒**（旁边还留着 `// fixme.. do something smart!`）。
- 续约与到期（事实，已核对客户端代码，勘误上一版）：协议里保留了 `CEPH_MDS_LEASE_RENEW` 续约动作，MDS 也有对应处理（[Locker.cc:4596](../../../../openSource/ceph/src/mds/Locker.cc#L4596)），**但上游客户端不发 RENEW**——只在提前丢弃 dentry 时发 RELEASE（[Client.cc:3958](../../../../openSource/ceph/src/client/Client.cc#L3958)）。到期也不是后台定时器主动清，而是**用时惰性检查**：每次走路径时 `_dentry_valid` 检查 `lease_ttl > now`（[Client.cc:8105](../../../../openSource/ceph/src/client/Client.cc#L8105)），过期即视为缓存未命中、重新向 MDS 请求。
- 召回：目录项要被改（unlink/rename 等）时，`Locker::revoke_client_leases` 给每个持有者发 `CEPH_MDS_LEASE_REVOKE`（[Locker.cc:4727](../../../../openSource/ceph/src/mds/Locker.cc#L4727)）；客户端 `Client::handle_lease` 收到后丢掉这条 dentry 缓存、回 `REVOKE_ACK`（[Client.cc:3915](../../../../openSource/ceph/src/client/Client.cc#L3915)，开头就断言只认 REVOKE 这一种动作）；MDS 收到 ACK/RELEASE 才 `remove_client_lease` 放行（[Locker.cc:4635](../../../../openSource/ceph/src/mds/Locker.cc#L4635)）。
- 动作常量表：[ceph_fs.h:994-997](../../../../openSource/ceph/src/include/ceph_fs.h#L994-L997)，REVOKE/RELEASE/RENEW/REVOKE_ACK 四个动作和方向一目了然。

对照 cap（边界）：cap 管「inode 的**内容与属性**缓存」，租约管「目录项**长什么样**」（名字在不在、指向谁）；两者都是 MDS 授权、MDS 收回，对应 cap 串的 `F` 域与 `L` 域。区别：租约有明确时长、到期自动失效、客户端可续约；cap 没有时长概念，只能被显式收回。

### 2.2 检查点

另一个客户端删掉了 `/a/b/c`。此后你的进程第二次 `open /a/b/c`：会发生什么？你的 dentry 缓存在这个场景里靠什么机制失效？

#### 2.2.1 回答摘要（2026-12-24）

答：第二个客户端删掉目录**之前**，MDS 会 revoke 撤销第一个客户端的租约，所以第二次 open 时缓存已失效，需要向 MDS 发请求。判定：**正确**——抓住了「先撤销、后改动」这个次序；补充：重新请求后 MDS 会返回 `ENOENT`。

### 2.3 检查点（场景升级）

你的进程 `open` 着 `/a/b/c`（fd 一直没关），30 秒租约到期、期间无人改动。此后继续用这个 fd `read`：会向 MDS 发元数据请求吗？租约的过期影响的到底是什么？

#### 2.3.1 回答摘要（2026-12-24）

答：会向 MDS 发元数据请求；租约过期后 MDS 与客户端都不再信任该 dentry 缓存，允许被他人修改。判定：**后半句对，前半句是概念错误**——`read(fd)` 不走路径解析，dentry 租约管不到它，见 2.4。

### 2.4 澄清：fd 的 read 与 dentry 无关

**分界一句话：dentry 租约只约束「名字 → inode」的翻译这一步；open 完成后，fd 用的是翻译产物，不再翻译。**

- `open("/a/b/c")` 那一刻做了两件事：用 dentry 租约完成路径解析；拿到 `Inode` 并被授予 cap。fd（`Fh`）里存的就是产物——它直接持有 Inode。
- 之后 `read(fd)`：从 fd 表拿到 `Fh`，第一步就是 `Inode *in = fh->inode.get()`（[Client.cc:4214-4216](../../../../openSource/ceph/src/client/Client.cc#L4214-L4216)），查的是该 Inode 上**已持有的 cap**——cap 无时限，无人召回就一直有效。数据来自页缓存或 OSD，全程不碰 dentry、不发 MClientRequest。
- 2.3 答对的那一半：「过期后双方都不再信任这条 dentry、允许被改」——对 dentry 本身完全正确；它只是约束不到已打开的 fd。
- 什么时候 fd 的 read 才会重新碰 MDS：**cap 被召回时**（比如另一个客户端要写这个文件），不是租约过期时——这正是第 3 节的引子。

### 2.5 检查点（重讲后验证）

另一个客户端把 `c` 改名为 `x`（文件还在），你 `open` 着的 fd 继续 `read`：受影响吗？这个场景里谁需要重新翻译名字？

#### 2.5.1 回答摘要（2026-12-24）

答：不受影响，因为已经拿到了 inode；这个场景谁都不需要重新翻译名字。判定：**正确**。边界补充两点：改名的客户端自己要先解析路径才能执行 rename；rename 改动的是两个 dentry，其他缓存了旧名的客户端会被 MDS revoke 租约——唯独动不了你手里的 fd。

## 3 cap 的家：授予与存放

### 3.0 grant revoke

- **变大(扩位  置1)（GRANT）**：某些位从 0 置 1——多发了权限；
- **变小(缩位  置0)（REVOKE）**：某些位从 1 清成 0——收回了权限。

### 3.1 全景

结论（事实，已核对代码）：cap 随 lookup/open 的回复第一次授予，之后作为一张 issued 位掩码住在客户端的 Inode 上；MDS 随时可以用一条独立消息改这张掩码。围绕这张掩码只有三个动作，第 4、5 节各讲一个：

```
MDS ──GRANT/REVOKE──▶ Inode.issued 掩码（客户端内存）
                          ▲
read/write ──get_caps 查──┘
```

- 授予：首次随 MClientReply（open/lookup 的回复）一起到；后续增减走独立消息 MClientCaps。全部 op 的清单在 [ceph_fs.h:918-925](../../../../openSource/ceph/src/include/ceph_fs.h#L918-L925)，要用时再查。
- 存放：Inode 上按来源 MDS 各存一个 Cap 对象，核心就是 issued 位掩码——[04 笔记 7.2](04-cephfs一次完整的读写.md#72-cap-串怎么读) 读的 cap 串就是它的渲染。
- 与租约对照（边界，一句话）：租约挂 CDentry、30 秒时限、管路径解析；cap 挂 Inode、无时限、管内容与属性。fd 直达 Inode（见 2.4），所以 `read` 只吃 cap 的约束。

（验证锚点：掩码的读取处 [Client.cc:4214](../../../../openSource/ceph/src/client/Client.cc#L4214)；MDS 发放点 `Locker::issue_caps` [Locker.cc:1502](../../../../openSource/ceph/src/mds/Locker.cc#L1502)。）

### 3.2 检查点

你 `open` 一个文件拿到 fd：cap 的首次授予搭的是哪条消息的车？之后这张掩码住在谁的内存里、挂在什么结构上？

#### 3.2.1 回答摘要（2026-12-25）

答：首次 MClientReply；客户端内存；挂在 Inode 的 Cap 对象里的 issued。判定：**正确**（三问全对）。

### 3.3 词义：issue / issued

issue 本义「发出去、签发」（拉丁词根 ex-「出」+ ire「走」：走出去 → 流出 → 发放）；作名词的「问题、议题」是引申义（流出来的东西 → 结果 → 待决之事 → 问题）。Ceph 全用本义：MDS 侧发放函数叫 `Locker::issue_caps`（[Locker.cc:1502](../../../../openSource/ceph/src/mds/Locker.cc#L1502)），客户端读掩码的函数叫 `caps_issued`——一发一收，同一个词。

最小例子：签证。MDS 是签证机关，cap 是一枚签证章，issued 掩码 = 护照上仍有效的签证集合，revoke = 吊销。**类比不成立的地方**：签证有有效期，cap 没有——只能被吊销、不会过期，这正是它与 30 秒 dentry 租约（第 2 节）的分界。

## 4 使用：get_caps 是权限闸门

### 4.1 语义

语义：**阻塞地确保这个 inode 至少持有 `need` 这些位，不够就等到够**——一道前置权限闸门（acquire），不是查询。

结论（事实，已核对代码）：**不要望文生义**。`get_caps` 的名字像一个「读取当前 cap」的访问器，实际语义如上。函数签名 `int Client::get_caps(Fh *fh, int need, int want, int *phave, loff_t endoff)` 没有 `const`，入参 `fh` 可变，本身就提示它有副作用（[Client.cc:4214](../../../../openSource/ceph/src/client/Client.cc#L4214)）。

- 它不做什么：不直接改 `cap->issued`——掩码只在收到 MDS 的 `MClientCaps` 后由 `handle_cap_grant` 整包安装（第 5 节）；正常「位不够」时不发请求，只 `wait`。它也不是只读函数：命中路径写簿记，非命中路径还可能改 inode、刷盘、主动发请求（见 4.2 机制）。
- 评价（判断，judge-flag）：按「看名字就能想到内容」的标准，它不算一个好函数名（`wait_for_caps` / `acquire_caps` 更贴切）；职责也混——读路径的权限闸门，和写路径专属的 `wanted_max_size` 协商、`cap_snaps` 刷盘放在同一个函数里。

### 4.2 机制

结论（事实，已核对代码）：read/write 真正「用」cap 的地方是 `get_caps`——本地比对需要的位（read 是 `Fr`，write 是 `Fw`）和已持有的掩码；够就放行，不够就睡，**不为此向 MDS 发请求**。骨架（干净缩进版，只留主线行；函数起 [Client.cc:4214](../../../../openSource/ceph/src/client/Client.cc#L4214)，循环 [Client.cc:4285-4330](../../../../openSource/ceph/src/client/Client.cc#L4285-L4330)）：

```
get_caps(fh, need, want):             # want = 顺带想保留的位，主线用不到
    in = fh->inode                    # fd 直达 Inode，路径名在此不存在（见 2.4）
    loop:
        have = in.issued              # 已持有的位
        if (have & need) == need:
            return 0                  # 子集测试成立：need 的每个 1 位 have 里都有 → 放行，零网络请求

        if 掩码被整包丢弃:             # I_CAP_DROPPED
            _renew_caps(in)           # 唯一主动找 MDS 的分支：要回需要的位
            continue
        wait(in.waitfor_caps)         # 睡；唤醒者 = 第 5 节的安装消息
```

对照旧经验：`wait` ≙ 条件变量 wait，第 5 节的安装 ≙ 改完状态的线程 notify。**类比不成立的地方**：唤醒信号跨机器，由 MDS 的消息触发。

`(have & need) == need` 是位掩码「子集测试」习惯用法（need ⊆ have）；别和「交集测试」`(have & need) != 0` 混淆——后者只要求重合一位。真实代码在 `return 0` 前还有三小步，骨架省略了：把实际持有的位写回出参 `*phave`、给这根 cap 记引用 `get_cap_ref`、统计一次 `cap_hit()`（[Client.cc:4292-4295](../../../../openSource/ceph/src/client/Client.cc#L4292-L4295)）。

写副作用（骨架省略了前两条；都是「不是只读函数」的实证）：

- 命中路径的三小步是写，但不改掩码：`*phave`、`in->get_cap_ref(need)`、`cap_hit()`；`cap->issued` 本身纹丝不动。
- 改 inode 字段：写路径大偏移时更新 `in->wanted_max_size`，必要时 `check_caps(in, 0)` 向 MDS 报 max_size（[Client.cc:4255-4259](../../../../openSource/ceph/src/client/Client.cc#L4255-L4259)）。
- 触发刷盘：`cap_snaps` 里有脏数据时调 `_flush` 刷出去再等 commit（[Client.cc:4277-4280](../../../../openSource/ceph/src/client/Client.cc#L4277-L4280)）。
- 主动找 MDS：`I_CAP_DROPPED`（掩码被整包丢弃，如 session 重连后 MDS 没重签）且 MDS 侧 `mds_wanted` 不够时调 `_renew_caps`（[Client.cc:4311-4321](../../../../openSource/ceph/src/client/Client.cc#L4311-L4321)），它或者 `check_caps` 告诉 MDS 想要什么，或者重发一条 `CEPH_MDS_OP_OPEN`（[Client.cc:11545-11580](../../../../openSource/ceph/src/client/Client.cc#L11545-L11580)）。`renew` 这个名字也名不副实：cap 没有过期时间，这里是「重新申请」。

### 4.3 检查点

`get_caps` 发现需要的位不在掩码里：它会向 MDS 发请求吗？接下来会发生什么？

#### 4.3.1 回答摘要（2026-12-25）

答：不会，会直接 wait。判定：**正确**——不发请求，睡在 `waitfor_caps` 上。醒来靠谁正是第 5 节的内容；唯一例外是掩码被整包丢弃时 `_renew_caps` 会主动找 MDS（骨架里已标）。

## 5 `_handle_caps`

### 5.1 机制

语义：**把一条 `MClientCaps` 消息里的完整新掩码整包安装到客户端 Inode 的 cap 上，刷新权威元数据并唤醒等待者**——GRANT 与 REVOKE 载荷同构，所以共用同一个函数 `handle_cap_grant`。

结论（事实，已核对代码）：GRANT（掩码变大）和 REVOKE（掩码变小）的载荷**完全同构**——一份完整的新掩码 + 各共享域的最新值；客户端处理也一样：装掩码、刷字段、唤醒等待者。所以两个 op 共用同一个处理函数，函数名叫 `handle_cap_grant`，干的活是「安装掩码」。

- 入口：所有 MClientCaps 进 `_handle_caps`（[Client.cc:6000](../../../../openSource/ceph/src/client/Client.cc#L6000)）。开头有个兜底：手里根本没有这个 cap 时，无论 GRANT 还是 REVOKE，都立即回一条 release（[Client.cc:6059](../../../../openSource/ceph/src/client/Client.cc#L6059)），不让 MDS 干等。
- 分发（[Client.cc:6080-6085](../../../../openSource/ceph/src/client/Client.cc#L6080-L6085)）：TRUNC/EXPORT/FLUSH_ACK 等各走专门函数；IMPORT/REVOKE/GRANT 三个 case 标签叠放（C++ fallthrough）同进 `handle_cap_grant`（[Client.cc:6399](../../../../openSource/ceph/src/client/Client.cc#L6399)）。
- 安装时顺手刷新权威值（整块 [Client.cc:6426-6465](../../../../openSource/ceph/src/client/Client.cc#L6426-L6465)）：AUTH 域→mode/uid/gid，LINK 域→nlink（为 0 即文件已删），XATTR，读域→时间戳，文件域→layout/size。**一条消息 = 新掩码 + 一份元数据快照。**
- 装完把第 4 节睡在 `waitfor_caps` 上的读者叫起重查：睡点在 get_caps 循环尾 `wait_on_context_list(in->waitfor_caps)`（[Client.cc:4328](../../../../openSource/ceph/src/client/Client.cc#L4328)）；唤醒在 `handle_cap_grant` 尾部（[Client.cc:6567-6571](../../../../openSource/ceph/src/client/Client.cc#L6567-L6571)）调 `signal_caps_inode`（[Client.cc:4853-4861](../../../../openSource/ceph/src/client/Client.cc#L4853-L4861)）。
- 收回要多一步还债：掩码变小的部分(说人话 就是 权限被收走的部分)，先按 [04 笔记 7.4](04-cephfs一次完整的读写.md#74-仲裁规则) 的仲裁把脏数据 flush 才算还清（客户端侧 FLUSH/DROP 何时发，待读——待验证）。

### 5.2 结构问题：`_handle_caps` 的双 switch

语义：`_handle_caps` 是 MDS 发来的所有 `MClientCaps` 消息的统一入口，按 `op` 把消息分发到各专门处理器（[Client.cc:6000-6090](../../../../openSource/ceph/src/client/Client.cc#L6000-L6090)）。名字诚实但泛：`handle_` 说明是处理函数，没说清管七种 op、也没说是分发器。

结构问题（判断，judge-flag）：不算好函数，不必通读，按需查路由即可。

- **同一个 op 被 switch 两次**：第一段 [Client.cc:6031](../../../../openSource/ceph/src/client/Client.cc#L6031)、第二段 [Client.cc:6079](../../../../openSource/ceph/src/client/Client.cc#L6079)，完整路由要拼两张表才看得清。最绕的是 `IMPORT` 故意不写 `return`（注释 `/* no return */`，[Client.cc:6073](../../../../openSource/ceph/src/client/Client.cc#L6073)），先调 `handle_cap_import` 添加/更新 cap，再掉进第二段 switch 进 `handle_cap_grant` 安装掩码——第一次读几乎必漏。
- **职责混杂**：OSD epoch barrier、subvolume tracker 统计等消息级簿记穿插在分发之前，和「路由到哪个处理器」不是一回事。
- 横向对照：比第 4 节的 `get_caps` 好一点（名字不误导），但两个都算不上好函数——`get_caps` 败在名字和职责，`_handle_caps` 败在结构。
