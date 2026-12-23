# OSD 与 BlueStore

## 1 OSD 在存储栈里的位置

### 1.1 结论

OSD（object storage daemon，对象存储守护进程）是 RADOS 集群的细胞：一个 OSD 负责一台机器上一部分存储设备，存取 RADOS 对象、与其他 OSD 组成 PG 的主从副本、参与恢复。前面已学过它的「对外行为」：对象 → PG → CRUSH → 主/从，客户端只和主 OSD 说话。本主题把它拆开看「对内」：一台 OSD 内部怎么把对象存到盘上。（事实，RADOS 分工为唤醒旧知，详见 [rados 主题](../ceph-learner-model/rados.md)）

## 2 BlueStore 定位：数据上裸设备，元数据交 KV

### 2.1 词义与结论

BlueStore 是 OSD 的存储引擎，解决「对象和它的元数据最终落在哪、怎么找回」。它的前身 FileStore 的做法是：一个 RADOS 对象 = 本地文件系统（通常是 XFS）上的一个文件，属性放扩展属性。FileStore 的痛点（事实，简述）：每次写要同时伺候文件系统的 journal 与数据落盘（同一份数据可能写两次）；元数据操作（create/fsync 目录等）慢；空间管理受制于通用文件系统。

BlueStore 的答案（事实）：

- **数据**：绕过本地文件系统，直接写裸设备（自研的 `BlueStore` 空间分配与写路径，代码在 `src/os/bluestore/`）。
- **元数据**：对象 → 磁盘位置 (extent) 的映射、对象属性/omap、空闲空间分配表——全部存进**内嵌的 RocksDB**；RocksDB 自己又以 WAL + SST 的形式落在同一块（或另一块）裸设备上。
- 附带收益：一次写只落盘一次；自带数据校验（CRC）；支持按对象压缩。

对照旧经验（RocksDB）：BlueStore 不是「用 RocksDB 存数据」，而是「用 RocksDB 存索引」——数据本体走它自己的裸设备写路径，RocksDB 里躺的是「对象 → 位置」这类小记录，角色接近**文件系统的 inode + 空闲位图**。类比边界：文件系统的 inode 在盘上有固定格式与位置，BlueStore 的「inode」是 RocksDB 里的 KV 记录，随 LSM compaction 移动，靠 WAL 保证崩溃一致。

### 2.2 检查点

BlueStore 要把一个 RADOS 对象写进裸设备。重启之后，它必须依靠哪些持久化的信息，才能把这个对象**原样读出来**？（尽量多列，用你熟悉的文件系统/RocksDB 语言描述）
