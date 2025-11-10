#pragma once

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
#endif

// 保证结构体字节对齐一致
#define MONITOR_PACKED __attribute__((packed))

// 内存信息

  struct mem_info {
    int64_t total;
    int64_t free;
    int64_t avail;
    int64_t buffers;
    int64_t cached;
    int64_t swap_cached;
    int64_t active;
    int64_t in_active;
    int64_t active_anon;
    int64_t inactive_anon;
    int64_t active_file;
    int64_t inactive_file;
    int64_t dirty;
    int64_t writeback;
    int64_t anon_pages;
    int64_t mapped;
    int64_t kReclaimable;
    int64_t sReclaimable;
    int64_t sUnreclaim;
  }MONITOR_PACKED;


// CPU统计
struct cpu_stat {
    char cpu_name[16];
    unsigned int user;  // 放大1000倍
    unsigned int system;
    unsigned int idle;
    unsigned int nice;
    unsigned int io_wait;
    unsigned int irq;
    unsigned int soft_irq;
    unsigned int steal;
    unsigned int guest;
    unsigned int guest_nice;
} MONITOR_PACKED;
// CPU负载
struct cpu_load {
    unsigned int load_avg_1;
    unsigned int load_avg_3;
    unsigned int load_avg_15;
}MONITOR_PACKED;

// 软中断统计
struct softirq_stat {
    char cpu_name[16];
    unsigned int hi;
    unsigned int timer;
    unsigned int net_tx;
    unsigned int net_rx;
    unsigned int block;
    unsigned int irq_poll;
    unsigned int tasklet;
    unsigned int sched;
    unsigned int hrtimer;
    unsigned int rcu;
} MONITOR_PACKED;


// 网络统计
struct net_stat {
    char name[32];
    uint64_t rcv_bytes;
    uint64_t rcv_packets;
    uint64_t err_in;
    uint64_t drop_in;
    uint64_t snd_bytes;
    uint64_t snd_packets;
    uint64_t err_out;
    uint64_t drop_out;
} MONITOR_PACKED;

#undef MONITOR_PACKED
