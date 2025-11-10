-- 创建数据库
CREATE DATABASE IF NOT EXISTS monitor_db CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;

-- 使用数据库
USE monitor_db;

TRUNCATE TABLE server_disk_detail;
TRUNCATE TABLE server_mem_detail;
TRUNCATE TABLE server_net_detail;
TRUNCATE TABLE server_performance;
TRUNCATE TABLE server_softirq_detail;

DROP TABLE server_disk_detail;
DROP TABLE server_mem_detail;
DROP TABLE server_net_detail;
DROP TABLE server_performance;
DROP TABLE server_softirq_detail;



CREATE DATABASE IF NOT EXISTS monitor_db DEFAULT CHARACTER SET utf8mb4;
USE monitor_db;

-- 主性能概要表：每次采样聚合一行
DROP TABLE IF EXISTS server_performance;
CREATE TABLE server_performance (
	id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	server_name VARCHAR(128) NOT NULL,
	sample_unix_sec BIGINT NOT NULL,
	sample_interval_sec FLOAT NOT NULL,
	cpu_percent FLOAT,
	load_avg_1 FLOAT,
	load_avg_5 FLOAT,
	load_avg_15 FLOAT,
	mem_used_percent FLOAT,
	mem_total_mib FLOAT,
	mem_free_mib FLOAT,
	mem_avail_mib FLOAT,
	net_rcv_bytes_per_sec FLOAT,
	net_snd_bytes_per_sec FLOAT,
	score FLOAT,
	record_time DATETIME NOT NULL,
	INDEX idx_server_time(server_name, record_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 网络接口明细表
DROP TABLE IF EXISTS server_net_detail;
CREATE TABLE server_net_detail (
	id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	server_name VARCHAR(128) NOT NULL,
	net_name VARCHAR(64) NOT NULL,
	sample_unix_sec BIGINT NOT NULL,
	rcv_bytes_per_sec FLOAT,
	snd_bytes_per_sec FLOAT,
	rcv_packets_per_sec FLOAT,
	snd_packets_per_sec FLOAT,
	err_in_per_sec FLOAT,
	err_out_per_sec FLOAT,
	drop_in_per_sec FLOAT,
	drop_out_per_sec FLOAT,
	record_time DATETIME NOT NULL,
	INDEX idx_net(server_name, net_name, record_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 内存明细表（容量 MiB）
DROP TABLE IF EXISTS server_mem_detail;
CREATE TABLE server_mem_detail (
	id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	server_name VARCHAR(128) NOT NULL,
	sample_unix_sec BIGINT NOT NULL,
	total_mib FLOAT,
	free_mib FLOAT,
	avail_mib FLOAT,
	buffers_mib FLOAT,
	cached_mib FLOAT,
	swap_cached_mib FLOAT,
	active_mib FLOAT,
	inactive_mib FLOAT,
	active_anon_mib FLOAT,
	inactive_anon_mib FLOAT,
	active_file_mib FLOAT,
	inactive_file_mib FLOAT,
	dirty_mib FLOAT,
	writeback_mib FLOAT,
	anon_pages_mib FLOAT,
	mapped_mib FLOAT,
	kreclaimable_mib FLOAT,
	sreclaimable_mib FLOAT,
	sunreclaim_mib FLOAT,
	used_percent FLOAT,
	record_time DATETIME NOT NULL,
	INDEX idx_mem(server_name, record_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- SoftIRQ 明细表（累计与速率）
DROP TABLE IF EXISTS server_softirq_detail;
CREATE TABLE server_softirq_detail (
	id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	server_name VARCHAR(128) NOT NULL,
	cpu_name VARCHAR(32) NOT NULL,
	sample_unix_sec BIGINT NOT NULL,
	hi_total BIGINT,
	timer_total BIGINT,
	net_tx_total BIGINT,
	net_rx_total BIGINT,
	block_total BIGINT,
	irq_poll_total BIGINT,
	tasklet_total BIGINT,
	sched_total BIGINT,
	hrtimer_total BIGINT,
	rcu_total BIGINT,
	hi_per_sec FLOAT,
	timer_per_sec FLOAT,
	net_tx_per_sec FLOAT,
	net_rx_per_sec FLOAT,
	block_per_sec FLOAT,
	irq_poll_per_sec FLOAT,
	tasklet_per_sec FLOAT,
	sched_per_sec FLOAT,
	hrtimer_per_sec FLOAT,
	rcu_per_sec FLOAT,
	record_time DATETIME NOT NULL,
	INDEX idx_softirq(server_name, cpu_name, record_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

-- 磁盘明细表
DROP TABLE IF EXISTS server_disk_detail;
CREATE TABLE server_disk_detail (
	id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
	server_name VARCHAR(128) NOT NULL,
	disk_name VARCHAR(64) NOT NULL,
	sample_unix_sec BIGINT NOT NULL,
	`reads` BIGINT,
	`writes` BIGINT,
	sectors_read BIGINT,
	sectors_written BIGINT,
	read_time_ms BIGINT,
	write_time_ms BIGINT,
	io_in_progress BIGINT,
	io_time_ms BIGINT,
	weighted_io_time_ms BIGINT,
	read_bytes_per_sec DOUBLE,
	write_bytes_per_sec DOUBLE,
	read_kib_per_sec DOUBLE,
	write_kib_per_sec DOUBLE,
	read_iops DOUBLE,
	write_iops DOUBLE,
	avg_read_latency_ms DOUBLE,
	avg_write_latency_ms DOUBLE,
	util_percent DOUBLE,
	record_time DATETIME NOT NULL,
	INDEX idx_disk(server_name, disk_name, record_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

