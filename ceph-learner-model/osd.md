# 主题：OSD

> 所属索引：[README.md](README.md)
> 最近更新：2026-12-23

## 当前判断

- 「OSD 与 BlueStore」主题已开讲；OSD 对外行为（对象 → PG → CRUSH → 主/从）在 rados 主题已有状态 1 基础，本主题从 OSD 对内职责与 BlueStore 引擎切入，笔记见 [05-OSD与BlueStore.md](../notes/05-OSD与BlueStore.md)。

## 概念状态表

| 概念 | 状态 | 置信度 | 最后验证 | 证据/备注 |
|---|---|---:|---|---|
| OSD 对外行为：对象 → PG → CRUSH → 主/从副本 | 1 | 低 | 2026-12-23 | rados 主题状态 1 唤醒；cephfs-io 复述中已能正确使用该链路（未单独验证） |

## 已知误解 / 待澄清

- 暂无。

## 待验证检查点

- 暂无（当前检查点在 [bluestore.md](bluestore.md)）。

## 互动日志

| 日期 | 主题 | 证据摘要 | 调整 |
|---|---|---|---|
| 2026-12-23 | 主题开讲 | 用户选定「OSD 与 BlueStore」为下一主题 | 新笔记 05 建立；OSD 对外行为登记为状态 1（唤醒）；深入从 BlueStore 定位开始 |
