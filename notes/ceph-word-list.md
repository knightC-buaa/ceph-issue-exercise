# Ceph 生词表

> 范围：`src/client/`、`src/mds/`、`src/os/bluestore/`、`src/crimson/`、`src/blk/`、`src/rocksdb/`
> 筛选：上述目录中高频出现，且大概率超出高考英语范围的词与缩写
> 频率：数字为「提及该词的文件数」或「出现次数」，缩写统计大小写不敏感；包含注释与测试代码，仅用于排序参考
> 分类：A 底层机制术语 / B 工程通用词 / 领域缩写 / 缩写再组合 / 固定搭配 / 易混词 / 零碎注释与源码翻译

使用建议：先过 A 类和领域缩写，再看 B 类补语感；「易混词」单独复习，这些词按日常义理解会跑偏。

---

## A 类：底层机制术语

### A1 存储引擎（BlueStore / RocksDB / BlueFS / blk）

| 词 | 频率 | 代码里的意思 |
|---|---:|---|
| compaction | 358 | 合并多个 SST、丢弃被覆盖或删除的 key；写放大/读放大的根源 |
| blob | 306 | 写入时切出的一段连续大块数据，再映射成 extents |
| shard | 270 | 分片；把整体按 key 拆开，各自加锁，降低竞争 |
| snapshot | 265 | 快照；某一时刻数据的只读视图 |
| checksum | 262 | 校验和；BlueStore 按 blob 维护校验 |
| memtable | 234 | 内存中的有序表（跳表），写先到这里，满了再 flush 成 SST |
| extent | 177 | 磁盘上一段连续的块区间；不是日常义「程度」 |
| aligned | 176 | 对齐的；块设备 I/O 要求地址/长度按扇区或块大小对齐 |
| replay | 170 | 重放；启动时重放日志恢复状态 |
| allocator | 147 | 空间分配器；管理空闲 extent |
| manifest | 144 | RocksDB 的 MANIFEST：记录 SST 集合与版本变更 |
| tombstone | 127 | 删除标记；LSM 里删除是写一条标记，compaction 时才真正清除 |
| obsolete | 117 | 已淘汰、不再被引用的文件 |
| ingest | 107 | 摄入；把外部生成的 SST 直接导入 DB |
| journal | 104 | 日志；记录尚未落盘的变更 |
| discard | 101 | 告知块设备哪些块已废弃、可回收 |
| onode | 72 | object node；对象元数据节点（BlueStore / SeaStore） |
| trim | 67 | 与 discard 同义，块设备回收提示 |
| segment | 62 | 段；日志或存储按段组织 |
| bloom filter | 60 | 布隆过滤器；快速判断 key 不存在 |
| fsync | 57 | 把文件数据和元数据刷到持久介质 |
| readahead | 42 | 预读 |
| stall | 36 | 停顿；如 write stall，写入被限流卡住 |
| checkpoint | 35 | 检查点；某一时刻的一致持久化点 |
| barrier | 19 | 屏障；保证屏障前的写操作先完成 |
| writeback | 11 | 回写；缓存中的脏数据写回后端 |
| freelist | 11 | 空闲块链表/管理器 |
| sector | 8 | 扇区；块设备最小读写单位之一 |

### A2 MDS / 客户端（元数据）

| 词 | 频率 | 代码里的意思 |
|---|---:|---|
| epoch | 162 | 版本号；OSDMap / MDSMap 每次变更递增 |
| session | 148 | 会话；客户端与 MDS 之间的连接状态 |
| rank | 118 | MDS 实例编号（0..N-1），不是「排名」 |
| purge | 116 | 清理；删除 inode 后回收其残留资源 |
| inode | 108 | 索引节点；文件的元数据对象 |
| dispatch | 101 | 分发、派发请求 |
| resolve | 83 | 解析；MDS 恢复阶段，确定各节点权威归属 |
| dentry | 70 | 目录项；目录名到 inode 的映射 |
| cap / caps | 64 / 42 | capability，权限位/能力集，不是「帽子」 |
| stale | 63 | 陈旧的；如 stale session / stale cap |
| stripe | 38 | 条带；文件在对象上的分布布局 |
| subtree | 36 | 子树；某个 MDS rank 管辖的目录范围 |
| reconnect | 35 | 重连；MDS 恢复阶段，客户端重新连回 |
| dirfrag | 34 | 目录分片（directory fragment） |
| xattr | 31 | 扩展属性（extended attribute） |
| snaprealm | 29 | 快照域；一组共享快照语义的 inode |
| flock / fcntl | 27 / 37 | 两种 POSIX 文件锁接口 |
| migration | 25 | 迁移；目录/子树在不同 rank 间移动 |
| standby | 21 | 备用的；standby MDS |
| rejoin | 20 | 重新加入；MDS 恢复阶段 |
| scatterlock | 17 | 分散锁；MDS 的一种锁类型 |
| dirfragtree | 15 | 目录分片树；dirfrag 组成的 radix 树 |
| beacon | 15 | 信标；MDS 定期向 MON 上报状态 |
| laggy | 14 | 滞后的；客户端处理跟不上 |
| open file table | 11 | 打开文件表；记录哪些客户端打开了哪些文件 |
| lease | 9 | 租约；capability 的有效期约定 |
| failover | 8 | 故障切换 |
| snaplock | 7 | 快照锁 |
| auth | — | 在 MDS 代码里通常指 authority（权威归属），不是 authentication |

### A3 Crimson / OSD

| 词 | 频率 | 代码里的意思 |
|---|---:|---|
| shard | 270 | 分片；也指 Crimson 的 per-core 分片 |
| seastar | 256 | 基于 future 的高性能 C++ 框架，Crimson 的运行基础 |
| interval | 214 | PG 的稳定区间：up/acting 不变的一段时间 |
| recovery | 190 | 恢复；补齐副本数据 |
| core | 180 | CPU 核；seastar 每个核跑一个 reactor |
| seastore | 162 | Crimson 原生对象存储后端 |
| delta | 98 | 增量变更；SeaStore 记录字段级修改 |
| replica | 76 | 副本 |
| acting | 70 | acting set；当前实际承载 PG 的 OSD 集合 |
| futurize | 64 | 把同步调用包装成 future |
| peering | 43 | PG 对等/协商，确定 PG 状态的过程 |
| interruptor | 39 | 可中断执行器；用于取消/打断长操作 |
| reactor | 35 | 事件循环；seastar 每核一个 |
| paddr / laddr | 34 / 43 | 物理地址 / 逻辑地址（SeaStore） |
| gate | 29 | 操作闸门；把操作串行化 |
| degraded | 23 | 降级；副本数不足 |
| backfill | 20 | 回填；把缺失副本整体补齐 |
| cleaner | 18 | 段清理器；回收 SeaStore segment |
| ool | 14 | out-of-line，数据存放在 onode 之外 |
| alien | 8 | 外来的；AlienStore 把经典 BlueStore 包进来 |
| alienstore | 8 | 包装 BlueStore 的兼容后端 |
| remapped | 6 | 重映射 |
| cross-core | 6 | 跨核（通信/调用） |
| past_intervals | 5 | 历史 interval 集合 |
| cyanstore | 4 | 内存版测试后端 |
| pg_temp | 3 | PG 临时映射 |

### A4 blk（块设备层）

| 词 | 频率 | 代码里的意思 |
|---|---:|---|
| lba | 36 | logical block address，逻辑块地址 |
| bdev | 16 | block device，块设备 |
| iov | 15 | I/O vector，分散/聚集 I/O 的缓冲区数组 |
| ioc | 13 | I/O context，一次 I/O 的上下文 |
| aio | 10 | asynchronous I/O，异步 I/O |
| io_uring | 9 | Linux 的新一代异步 I/O 接口 |
| nvme | 9 | Non-Volatile Memory Express，NVMe 设备/协议 |
| iops | 8 | I/O operations per second |
| spdk | 3 | Storage Performance Development Kit，用户态存储框架 |
| pmem | 2 | persistent memory，持久内存 |
| dio | 2 | direct I/O，直接 I/O |

---

## B 类：工程通用词

| 词 | 频率 | 代码里的意思 |
|---|---:|---|
| persist | 239 | 持久化、落盘，进程重启后还在 |
| concurrent | 192 | 并发（重叠进行，不等于同时发生） |
| prefetch | 159 | 预取 |
| truncate | 138 | 截断（文件、日志、区间） |
| invalidate | 127 | 使失效（缓存、映射），不是形容词「无效」 |
| evict | 101 | 逐出缓存项 |
| throttle | 56 | 限流、节流 |
| suppress | 30 | 抑制（日志、异常、告警） |
| reclaim | 27 | 回收 |
| dedup | 18 | 去重 |
| idempotent | 16 | 幂等：执行一次和多次结果相同 |
| coalesce | 7 | 合并 |

---

## 领域缩写

### 核心缩写（Ceph 全局）

| 缩写 | 全称 | 文件数 | 说明 |
|---|---|---:|---|
| OSD | Object Storage Daemon | 177 | 对象存储守护进程 |
| MDS | Metadata Server | 122 | 元数据服务器 |
| PG | Placement Group | 99 | 放置组；对象分布的中间层 |
| MDSMap | MDS Map | 39 | MDS 集群地图 |
| CephFS | Ceph File System | 37 | Ceph 文件系统 |
| OSDMap | OSD Map | 33 | OSD 集群地图 |
| MON | Monitor | 27 | 监视器；维护集群地图 |
| MGR | Manager | 24 | Ceph 管理器 |
| RADOS | Reliable Autonomic Distributed Object Store | 17 | Ceph 的对象存储底座 |
| PGMap | PG Map | 17 | PG 状态地图 |
| EC | Erasure Coding | 14 | 纠删码 |
| CRUSH | Controlled Replication Under Scalable Hashing | 12 | 数据分布算法 |
| PGLog | PG Log | 10 | PG 操作日志，用于恢复 |
| MonMap | Monitor Map | 6 | Monitor 地图 |
| RBD | RADOS Block Device | 5 | RADOS 块设备 |
| RGW | RADOS Gateway | 2 | RADOS 对象网关 |
| pg_temp | PG Temporary Map | 3 | PG 临时映射 |

### MDS / 客户端缩写

| 缩写 | 全称 | 文件数 | 说明 |
|---|---|---:|---|
| MDSRank | MDS Rank | 80 | 一个 MDS rank 的运行时对象 |
| CInode | Ceph Inode | 46 | Ceph 的 inode 对象；`C` 前缀表示 Ceph 类 |
| MDCache | Metadata Cache | 40 | 元数据缓存 |
| CDir | Ceph Directory | 36 | Ceph 的目录对象 |
| CDentry | Ceph Dentry | 29 | Ceph 的目录项对象 |
| MDLog | Metadata Log | 28 | 元数据日志 |
| MDSTable | MDS Table | 6 | MDS 持久化表（如 inode table） |
| ino | inode number | — | inode 编号 |
| dirfrag | directory fragment | 34 | 目录分片 |
| snaprealm | snapshot realm | 29 | 快照域 |
| cap / caps | capability / capabilities | 64 / 42 | 权限位、能力集 |
| xattr | extended attribute | 31 | 扩展属性 |
| auth | authority / authoritative | — | MDS 里指权威归属，不是认证 |

### 存储引擎缩写

| 缩写 | 全称 | 文件数 | 说明 |
|---|---|---:|---|
| SST | Sorted String Table | 221 | 磁盘上的有序键值文件 |
| CF | Column Family | 153 | 列族；一组 key 的命名空间 |
| WAL | Write-Ahead Log | 124 | 预写日志 |
| KV | Key-Value | 67 | 键值；BlueStore 用 KeyValueDB 存元数据 |
| LSM | Log-Structured Merge tree | 50 | 日志结构合并树 |
| LBA | Logical Block Address | 36 | 逻辑块地址 |
| CRC | Cyclic Redundancy Check | 29 | 循环冗余校验 |
| LRU | Least Recently Used | 28 | 最近最少使用 |
| BDEV | Block Device | 16 | 块设备 |
| OOL | Out-Of-Line | 14 | 数据存放在主体之外 |
| AIO | Asynchronous I/O | 10 | 异步 I/O |
| NVMe | Non-Volatile Memory Express | 9 | NVMe 协议/设备 |
| IOPS | I/O Operations Per Second | 8 | 每秒 I/O 次数 |
| SPDK | Storage Performance Development Kit | 3 | 用户态存储框架 |
| PMEM | Persistent Memory | 2 | 持久内存 |

### RocksDB 目录里的文件

`ls` 一个 RocksDB 数据目录时看到的就是这几类：

| 文件名 | 含义 |
|---|---|
| CURRENT | 只有一行，指向最新的 MANIFEST |
| MANIFEST-xxxxxx | 版本日志：当前 DB 有哪些 SST、版本如何变更 |
| OPTIONS-xxxxxx | 打开 DB 时的配置快照 |
| xxxxxx.sst | SST 数据文件 |
| xxxxxx.log | WAL 文件 |

---

## 缩写再组合

缩写进入变量名后会连写，认识核心缩写就能直接拆。

### Ceph 侧

| 标识符 | 拆解 | 出现次数 |
|---|---|---:|
| mdcache | MD + cache | 1250 |
| seastore | Sea + store | 902 |
| laddr | logical + address | 604 |
| paddr | physical + address | 512 |
| dirfrag | directory + fragment | 402 |
| mdsmap | MDS + map | 386 |
| mdlog | MD + log | 343 |
| snaprealm | snapshot + realm | 302 |
| lba | logical + block + address | 234 |
| osdmap | OSD + map | 202 |
| ioc | I/O + context | 189 |
| iov | I/O + vector | 123 |
| seastore_cache | SeaStore + cache | 79 |
| seastore_onode | SeaStore + object node | 78 |
| lba_manager | LBA + manager | 67 |
| futurize | future + -ize | 49 |
| monmap | MON + map | 24 |
| pglog | PG + log | 10 |

### RocksDB 侧

| 标识符 | 拆解 | 出现次数 |
|---|---|---:|
| cfd | ColumnFamilyData | 2111 |
| cfh | ColumnFamilyHandle | 755 |
| db_options | DB + options | 563 |
| sst_file_writer | SST + file + writer | 541 |
| cf_options / cf_opts | Column Family + options | 509 / 475 |
| db_impl | DB + implementation | 475 |
| cf_id / cf_name | Column Family + id / name | 401 / 375 |
| cf_handle | ColumnFamilyHandle | 329 |
| wal_dir | WAL + directory | 258 |
| cfs / cfds | 多个 Column Family / ColumnFamilyData | 220 / 172 |
| sst_files_dir_ | SST + files + directory | 165 |
| wals | 多个 WAL | 158 |
| cf_meta | Column Family + metadata | 148 |

---

## 固定搭配

| 搭配 | 含义 |
|---|---|
| write amplification | 写放大 |
| read amplification | 读放大 |
| space amplification | 空间放大 |
| write stall | 写入停顿（被限流卡住） |
| memtable flush | memtable 落盘成 SST |
| SST ingestion | 外部 SST 直接导入 DB |
| WAL replay | 重放 WAL 恢复数据 |
| compaction filter | compaction 时过滤 key 的回调 |
| block cache | 块缓存 |
| write-ahead log | 预写日志 |
| past intervals | PG 的历史稳定区间集合 |
| standby-replay | 热备 MDS，持续重放日志 |
| open file table | 打开文件表 |
| scatter lock | 分散锁 |
| snapshot realm | 快照域 |
| directory fragment | 目录分片 |
| capability lease | 能力租约 |
| placement group | 放置组 |
| erasure coding | 纠删码 |
| object storage daemon | 对象存储守护进程 |
| logical / physical address | 逻辑地址 / 物理地址 |
| out-of-line | 数据存放在主体之外 |

---

## 易混词 / 假朋友

按日常义理解会跑偏的词，单独列：

| 词 | 在 Ceph 里的意思 | 不是 |
|---|---|---|
| auth | authority，权威归属（AuthPin / is_auth） | authentication 认证 |
| cap / caps | capability，权限位 | 帽子、盖子 |
| rank | MDS 实例编号 | 排名 |
| acting | PG 的 acting set | 表演 |
| up | PG 的 up set | 向上 |
| stale | 陈旧、过期 | 稳定 |
| laggy | 处理滞后的 | 缓慢的（带贬义） |
| trim | 告知块设备可回收 | 修剪 |
| discard | 同上，块回收提示 | 丢弃（日常义） |
| stall | write stall，写停顿 | 摊位 |
| epoch | map 版本号 | 纪元 |
| interval | PG 的稳定区间 | 普通时间间隔 |
| gate | 串行化闸门 | 大门 |
| alien | 外来的（AlienStore） | 外星人 |
| manifest | 版本清单文件 | 明显的 |
| extent | 连续块区间 | 程度 |
| blob | 大块数据 | 斑点 |
| pool | 资源池 | 水池 |
| object | 存储对象 | 反对 |
| CRUSH | 数据分布算法名 | 压碎 |
| PG | Placement Group | PostgreSQL |
| OSD | Object Storage Daemon | 操作系统 |
| MDS | Metadata Server | 医学 |
| MON | Monitor | 星期一 |
| CF | Column Family | CompactFlash |
| LBA | Logical Block Address | — |
| OOL | Out-Of-Line | — |
| DIO | Direct I/O | — |
| BDEV | Block Device | — |

---

## 零碎注释 / 源码翻译

零散的单条注释、低频词与源码解释放这里，不与上面的高频词汇混在一起。

### 低频 / 语境词

| 词 | 语境 | 意思 |
|---|---|---|
| standalone | 通用 | 独立的；不属于任何迁移链等分组 |
| tip | pool | 迁移链的末端，即最终目标 pool；不是「提示 / 小费 / 尖端」 |
| upmap | balancer | PG→OSD 映射的显式覆盖（pg_upmap），balancer 靠它挪动 PG |
| deviation | balancer | 偏差；各 OSD 间 PG 数量的差距 |

### 逐条翻译

| 位置 | 原文 | 翻译 | 生词 |
|---|---|---|---|
| src/osd/OSDMap.cc:4868 | Resolve the tip: if this pool is a src use its migration_target, otherwise it is already the tip (or standalone). | 确定迁移链的链尾：若该 pool 是迁移源（src），链尾即其 migration_target；否则它本身已是链尾（也可能是一个独立 pool，不参与任何迁移链）。 | tip、standalone（见上表） |
| src/pybind/mgr/balancer/module.py:320 | desc: deviation below which no optimization is attempted; long_desc: If the number of PGs are within this count then no optimization is attempted | 说明：偏差低于此值便不再尝试优化。详细说明：若各 OSD 的 PG 数量之差在该范围内，则不再尝试优化。 | upmap、deviation（见上表） |

---

## 自测清单

只看词，回忆含义；想不起来再回上面的表。

- 存储引擎：compaction、blob、shard、snapshot、checksum、memtable、extent、aligned、replay、allocator、manifest、tombstone、obsolete、ingest、journal、discard、trim、bloom filter、segment、fsync、readahead、stall、checkpoint、barrier、writeback、freelist、onode、sector
- MDS / 客户端：epoch、session、rank、inode、purge、resolve、dentry、stale、dispatch、subtree、stripe、reconnect、dirfrag、xattr、snaprealm、flock、migration、standby、rejoin、scatterlock、beacon、laggy、lease、failover、snaplock、open file table、dirfragtree、cap、auth
- Crimson / OSD：seastar、core、recovery、interval、replica、acting、peering、interruptor、reactor、gate、degraded、backfill、cleaner、futurize、alien、alienstore、cyanstore、seastore、remapped、cross-core、past_intervals、pg_temp、delta、ool、paddr、laddr
- blk：aio、io_uring、spdk、nvme、pmem、iops、lba、bdev、ioc、iov、dio
- B 类：persist、concurrent、prefetch、truncate、invalidate、evict、throttle、suppress、reclaim、dedup、idempotent、coalesce
- 缩写：OSD、MDS、PG、MDSMap、CephFS、OSDMap、MON、MGR、RADOS、PGMap、EC、CRUSH、PGLog、MonMap、RBD、RGW、SST、CF、WAL、KV、LSM、LBA、CRC、LRU、BDEV、OOL、AIO、NVMe、IOPS、SPDK、PMEM、CInode、CDir、CDentry、MDCache、MDLog、MDSRank、MDSTable

---

## 数据口径

- 频率来自对上述六个目录中 `*.cc` / `*.h` 的检索，包含注释、测试和同名局部变量，只用于判断「是否常见」。
- 缩写统计大小写不敏感；像 `MON`、`EC`、`PG` 这类短缩写可能混入少量其他含义，未逐条人工剔除。
- 「出现次数」一列用于缩写再组合，统计的是标识符出现次数，不是文件数。
