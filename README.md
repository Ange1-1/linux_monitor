# 项目简介

本项目是一个服务器性能与资源监控系统，覆盖内核级采样、用户态数据整合、标准化指标上报、持久化存储以及可视化展示。核心组件如下：

1. 采集层（Kernel / eBPF）
- 三个内核模块：CPU负载（`cpu_load_monitor_kmod`）、CPU统计（`cpu_stat_monitor_kmod`）、SoftIRQ统计（`cpu_softirq_monitor_kmod`），通过 `hrtimer` 每秒刷新并使用 `vmalloc` + mmap（失败回退到 `vm_insert_page`）共享数据。
- 网络使用 eBPF / tracepoints 汇总发送、接收、丢包、错误与速率。
- 磁盘与内存指标来自 proc 解析与差分计算。

2. 用户态采集与聚合
- 各监控模型位于 `display_monitor/` 与 manager，定期读取内核/系统数据，统一单位：内存 MiB，网络 B/s，磁盘 KiB/s 与 IOPS，延迟 ms，利用率 %，事件/包按每秒。
- 百分比类指标已做 clamp，避免噪声越界。

3. 数据协议（proto）
- 统一 Protobuf Schema：`CpuLoad`、`CpuStat`、`SoftIrq`、`MemInfo`、`NetInfo`、`DiskInfo`、`MonitorInfo`。
- 已冻结：加入 `schema_version`、`schema_tag` 与保留字段，保证后续兼容。
- 字段命名明确包含单位（如 `mem_total_mib`, `rcv_bytes_per_sec`, `avg_write_latency_ms`）。

4. 传输与管理
- gRPC 管理端：聚合当前快照，通过 `MonitorInfo` 上报。
- 管理模块写入 MySQL（`init_server_performance.sql` 定义多张明细表：性能总览、网络、内存、SoftIRQ、磁盘），支持历史分析与扩展索引。

5. 展示与交互
- 显示模块（`display_monitor/`）用于后续 UI（当前待适配新字段命名）。
- 具备扩展空间：可新增告警策略与趋势分析。

6. 可靠性设计
- 内核 mmap 失败自动回退策略。
- 统一时间戳（`sample_unix_sec`, `sample_interval_sec`）便于时序对齐。
- 单位规范减少跨层换算错误。
- SQL 列与 Proto 字段对齐，降低维护成本。

7. 目录概览
- proto：协议定义（已冻结）
- manager：采集 + gRPC + 入库
- `display_monitor/`：展示与模型适配
- `ebpf_test/`：网络 eBPF 采样实验
- test_monitor：测试脚本与验证
- `module_test/`：内核模块简单示例
- `CMakeLists.txt`：主构建入口

8. 使用场景
- 服务器性能画像（CPU/内存/软中断/网络/磁盘）
- 异常流量与突发 IO 诊断
- 资源利用率优化与容量规划
- 指标统一抽象后的多集群扩展

9. 扩展建议（后续可选）
- 增加磁盘队列深度与分区级统计
- 增加 cgroup / 容器维度
- 增加告警规则（阈值 + 趋势）
- 增加持久化压缩与归档策略

10. 当前状态
- 采集逻辑与协议已稳定
- 数据库结构与字段一致
- README 已含详细数据字典
- 待完成：显示模块字段适配、`schema_version` 赋值（建议设为 1）与 `schema_tag` 设置（如 “2025-11-freeze”）

简要价值总结
该项目提供一套端到端的资源监控链路：高频低侵扰采样、语义清晰的指标协议、可靠存储与分析基础，适合作为企业级性能平台或更大监控系统的核心采集子模块。



# 监控系统说明与数据字典（Agent/Manager/Display/DB/Proto）

## 总览
- 采集频率：内核模块每 1s 刷新快照（mmap），Agent 用户态每 ~3s 聚合一次上报。
- 传输：Agent 通过 gRPC 将 `MonitorInfo` 发送给 Manager；Manager 将关键信息入库 MySQL。
- 展示：Display 模块（Qt）读取最新数据进行表格展示（需要适配当前 Proto 字段）。

组件一览：
- 内核模块（`test_monitor/src/monitor/*_kmod.c`）：提供 CPU Load / CPU Stat / SoftIRQ 的只读 mmap 共享内存；hrtimer 1s 刷新。
- Agent 采集（`test_monitor/src/monitor/*.cpp`）：
	- `cpu_load_monitor.cpp`：读取 1/3/15 分钟负载。
	- `cpu_stat_monitor.cpp`：按 CPU 计算各时间占比（%）。
	- `cpu_softirq_monitor.cpp`：读取软中断累计计数（后续由 Manager 计算速率）。
	- `mem_monitor.cpp`：解析 `/proc/meminfo`（MiB 单位）。
	- `net_monitor.cpp`：eBPF/BCC 采集 per-IF 累计字节/包/错误/丢弃，用户态差分成速率（B/s, pps）。
	- `disk_monitor.cpp`：解析 `/proc/diskstats`，计算吞吐、IOPS、延迟、利用率。
- Manager（`manager/agent_manager.cpp`）：接收 gRPC、计算评分、写入 MySQL（见下方表结构）。

注意：eBPF/BCC 采集需要 root 权限与 libbcc 环境；否则 NetInfo 可能为空。

## 数据流与单位
- CPU Load：无单位（负载值）。
- CPU Stat：所有 `*_percent` 为 0–100 浮点百分比；由 Agent 差分计算。
- SoftIrq：Agent 上报累计次数（float 承载 count）；Manager 使用 `sample_interval_sec` 计算每秒速率入库。
- MemInfo：所有容量以 MiB 上报（`*_mib`）；`used_percent` 为 %。
- NetInfo：`*_bytes_per_sec` 为 B/s，`*_packets_per_sec` 为 pps，错误/丢弃为 events/s。
- DiskInfo：吞吐 B/s（附带 KiB/s 便于展示）、IOPS、平均延迟 ms、util %。
- 时间：`sample_unix_sec`（秒）与 `sample_interval_sec`（秒）附加在顶层 `MonitorInfo`。

## Proto 字段（关键消息）
- `CpuLoad`：`load_avg_1`, `load_avg_3`, `load_avg_15`。
- `CpuStat`：`cpu_name`, `cpu_percent`, `usr_percent`, `system_percent`, `nice_percent`, `idle_percent`, `io_wait_percent`, `irq_percent`, `soft_irq_percent`, `steal_percent`, `guest_percent`, `guest_nice_percent`。
- `SoftIrq`：`cpu`, `hi`, `timer`, `net_tx`, `net_rx`, `block`, `irq_poll`, `tasklet`, `sched`, `hrtimer`, `rcu`（累计，Manager 计算速率）。
- `MemInfo`（单位：MiB）：`total_mib`, `free_mib`, `avail_mib`, `buffers_mib`, `cached_mib`, `swap_cached_mib`, `active_mib`, `inactive_mib`, `active_anon_mib`, `inactive_anon_mib`, `active_file_mib`, `inactive_file_mib`, `dirty_mib`, `writeback_mib`, `anon_pages_mib`, `mapped_mib`, `kreclaimable_mib`, `sreclaimable_mib`, `sunreclaim_mib`, `swap_used_mib`, `swap_total_mib`, `commit_mib`, `commit_limit_mib`, 以及 `used_percent`。
- `NetInfo`：`name`, `rcv_bytes_per_sec`, `snd_bytes_per_sec`, `rcv_packets_per_sec`, `snd_packets_per_sec`, `err_in_per_sec`, `err_out_per_sec`, `drop_in_per_sec`, `drop_out_per_sec`。
- `DiskInfo`：原始计数（`reads`, `writes`, `sectors_read`, `sectors_written`, `read_time_ms`, `write_time_ms`, `io_in_progress`, `io_time_ms`, `weighted_io_time_ms`）与派生（`read_bytes_per_sec`, `write_bytes_per_sec`, `read_kib_per_sec`, `write_kib_per_sec`, `read_iops`, `write_iops`, `avg_read_latency_ms`, `avg_write_latency_ms`, `util_percent`）。
- `MonitorInfo`：`name`, `soft_irq[]`, `cpu_load`, `cpu_stat[]`, `mem_info`, `net_info[]`, `disk_info[]`, `sample_unix_sec`, `sample_interval_sec`。

## 数据库表结构与字段说明（`manager/init_server_performance.sql`）
已创建以下表（如不存在会新建）：

1) server_performance（系统概要，每次采样一行）
- server_name：主机名/标识。
- sample_unix_sec：采样时间戳（s）。
- sample_interval_sec：与上次采样间隔（s）。
- cpu_percent：CPU 利用率（取第一个 CPU 代表整体）。
- load_avg_1 / load_avg_5 / load_avg_15：系统负载。
- mem_used_percent：内存使用率（%）。
- mem_total_mib / mem_free_mib / mem_avail_mib：内存容量（MiB）。
- net_rcv_bytes_per_sec / net_snd_bytes_per_sec：网络吞吐（B/s）。
- score：综合评分（0–100）。
- record_time：入库时间（DATETIME）。

2) server_net_detail（网卡明细，按接口）
- net_name：接口名。
- sample_unix_sec：采样时间戳。
- rcv_bytes_per_sec / snd_bytes_per_sec：B/s。
- rcv_packets_per_sec / snd_packets_per_sec：pps。
- err_in_per_sec / err_out_per_sec / drop_in_per_sec / drop_out_per_sec：events/s。
- record_time：入库时间。

3) server_mem_detail（内存明细，MiB）
- total_mib, free_mib, avail_mib, buffers_mib, cached_mib, swap_cached_mib,
	active_mib, inactive_mib, active_anon_mib, inactive_anon_mib,
	active_file_mib, inactive_file_mib, dirty_mib, writeback_mib,
	anon_pages_mib, mapped_mib, kreclaimable_mib, sreclaimable_mib,
	sunreclaim_mib, used_percent。
- sample_unix_sec, record_time。

4) server_softirq_detail（软中断明细，按 CPU）
- hi_total, timer_total, net_tx_total, net_rx_total, block_total, irq_poll_total,
	tasklet_total, sched_total, hrtimer_total, rcu_total（累计）。
- hi_per_sec, timer_per_sec, net_tx_per_sec, net_rx_per_sec, block_per_sec,
	irq_poll_per_sec, tasklet_per_sec, sched_per_sec, hrtimer_per_sec, rcu_per_sec（速率）。
- sample_unix_sec, record_time。

5) server_disk_detail（磁盘明细，按设备）
- 原始：`reads`, `writes`, `sectors_read`, `sectors_written`, `read_time_ms`, `write_time_ms`, `io_in_progress`, `io_time_ms`, `weighted_io_time_ms`。
- 派生：`read_bytes_per_sec`, `write_bytes_per_sec`, `read_kib_per_sec`, `write_kib_per_sec`, `read_iops`, `write_iops`, `avg_read_latency_ms`, `avg_write_latency_ms`, `util_percent`。
- sample_unix_sec, record_time。

注：`reads`/`writes` 为关键字，SQL 中使用了反引号包裹（`reads`）。

## 构建与运行（概述）
前置：
- 编译工具链（g++, CMake），Qt 开发包（用于 display 模块）。
- eBPF/BCC（libbcc）运行环境与 root 权限（用于 NetInfo）。
- MySQL 实例，执行 `manager/init_server_performance.sql` 初始化表结构。

编译：
- 顶层 `CMakeLists.txt` 已配置编译各子模块（Agent/Manager/Display/Proto）。
- 如果你修改了 `proto/*.proto`，请确保重新生成并全量编译（工程已集成 proto 目标）。

运行：
- 启动前请先安装载入cpu*内核模块
- 先启动 rpc的server。
- 再sudo启动 monitor。
- 启动 manager（接收并入库）。
- display 模块按需适配当前 Proto 字段进行展示（网络/磁盘等视图可按下述字段对照实现）。

## 故障排查（常见）
- mmap EINVAL（22）：用户态长度需页对齐；内核侧已降级为 vm_insert_page 回退；确认模块已加载且 `/dev/*_monitor` 存在。
- NetInfo 为空：检查是否 root、是否安装 libbcc；确认网卡名未被过滤（`lo`/`veth*`/`docker*`/`br-*`/`virbr*` 默认忽略）。
- MySQL 语法错误：确认 `record_time` 用单引号包裹；`reads`/`writes` 需反引号；确保表结构与字段名一致（见上文）。
- Proto 不匹配：修改了 proto 后需重新生成并同时更新 Agent/Manager/Display 的字段名。

## Display 模块适配建议
- CPU 视图：直接使用 `CpuStat` 的百分比字段；可显示每核与均值。
- 内存视图：使用 `MemInfo` 的 `*_mib` 与 `used_percent`。
- 网络视图：每接口展示 `rcv_bytes_per_sec`/`snd_bytes_per_sec` 与 pps；可加错误/丢弃速率列。
- 磁盘视图（新增）：展示 `read_kib_per_sec`/`write_kib_per_sec`、`read_iops`/`write_iops`、`avg_*_latency_ms`、`util_percent`；可按设备列表刷新。

## 版本与兼容
- 本仓库已将单位规范化：容量 MiB、速率 B/s 或 KiB/s、百分比 %、延迟 ms。
- Proto 字段名调整未改变字段编号；需重新生成代码后使用新名称。

## 术语
- jiffies：内核的时间片计数单位。
- IOPS：每秒 IO 次数。
- util：磁盘利用率，近似占用时间占比。


