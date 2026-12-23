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
