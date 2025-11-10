#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/vmalloc.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/hrtimer.h>
#include <linux/kernel_stat.h>


#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
#error "This module requires Linux kernel version 5.6 or later"
#endif

#define MAX_CPU 128

struct softirq_stat {
    char cpu_name[16];
    __u32 hi;
    __u32 timer;
    __u32 net_tx;
    __u32 net_rx;
    __u32 block;
    __u32 irq_poll;
    __u32 tasklet;
    __u32 sched;
    __u32 hrtimer;
    __u32 rcu;
};

static struct softirq_stat *g_softirq_stats = NULL;
static struct hrtimer softirq_timer;
static ktime_t ktime;
#define UPDATE_INTERVAL_NS 1000000000L  // 1秒 = 1000000000 纳秒

static void update_softirq_stats(struct softirq_stat *stats) {
    int cpu;
    for (cpu = 0; cpu < MAX_CPU; ++cpu) {
        if (!cpu_possible(cpu)) {
            continue;
        }
        if (!cpu_online(cpu)) {
            memset(&stats[cpu], 0, sizeof(struct softirq_stat));
            continue;
        }
    snprintf(stats[cpu].cpu_name, sizeof(stats[cpu].cpu_name), "cpu%d", cpu);
    stats[cpu].hi      = (u32)kstat_softirqs_cpu(HI_SOFTIRQ, cpu);
    stats[cpu].timer   = (u32)kstat_softirqs_cpu(TIMER_SOFTIRQ, cpu);
    stats[cpu].net_tx  = (u32)kstat_softirqs_cpu(NET_TX_SOFTIRQ, cpu);
    stats[cpu].net_rx  = (u32)kstat_softirqs_cpu(NET_RX_SOFTIRQ, cpu);
    stats[cpu].block   = (u32)kstat_softirqs_cpu(BLOCK_SOFTIRQ, cpu);
#ifdef IRQ_POLL_SOFTIRQ
    stats[cpu].irq_poll= (u32)kstat_softirqs_cpu(IRQ_POLL_SOFTIRQ, cpu);
#else
    stats[cpu].irq_poll= 0;
#endif
    stats[cpu].tasklet = (u32)kstat_softirqs_cpu(TASKLET_SOFTIRQ, cpu);
    stats[cpu].sched   = (u32)kstat_softirqs_cpu(SCHED_SOFTIRQ, cpu);
    stats[cpu].hrtimer = (u32)kstat_softirqs_cpu(HRTIMER_SOFTIRQ, cpu);
    stats[cpu].rcu     = (u32)kstat_softirqs_cpu(RCU_SOFTIRQ, cpu);
    }
}

static enum hrtimer_restart softirq_timer_callback(struct hrtimer *timer)
{
    update_softirq_stats(g_softirq_stats);
    hrtimer_forward_now(timer, ktime);
    return HRTIMER_RESTART;
}

static int cpu_softirq_monitor_mmap(struct file *filp, struct vm_area_struct *vma) {
    unsigned long size = sizeof(struct softirq_stat) * MAX_CPU;
    unsigned long len = vma->vm_end - vma->vm_start;
    if (len > PAGE_ALIGN(size))
        len = PAGE_ALIGN(size);
    #if LINUX_VERSION_CODE >= KERNEL_VERSION(5,10,0)
    vm_flags_set(vma, VM_DONTEXPAND | VM_DONTDUMP);
    #else
    vma->vm_flags |= VM_DONTEXPAND | VM_DONTDUMP;
    #endif
    if (remap_vmalloc_range(vma, (void *)g_softirq_stats, 0) == 0)
        return 0;
    // 回退：逐页插入
    {
        unsigned long i, pages = (len + PAGE_SIZE - 1) >> PAGE_SHIFT;
        for (i = 0; i < pages; ++i) {
            struct page *pg = vmalloc_to_page((void *)((unsigned long)g_softirq_stats + i * PAGE_SIZE));
            if (!pg)
                return -EFAULT;
            if (vm_insert_page(vma, vma->vm_start + i * PAGE_SIZE, pg))
                return -EFAULT;
        }
        return 0;
    }
}

static const struct file_operations cpu_softirq_monitor_fops = {
    .owner = THIS_MODULE,
    .mmap = cpu_softirq_monitor_mmap,
};

static struct miscdevice cpu_softirq_monitor_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "cpu_softirq_monitor",
    .fops = &cpu_softirq_monitor_fops,
    .mode = 0444,
};

static int __init cpu_softirq_monitor_init(void) {
    g_softirq_stats = vzalloc(sizeof(struct softirq_stat) * MAX_CPU);
    if (!g_softirq_stats)
        return -ENOMEM;
    update_softirq_stats(g_softirq_stats);
    
    // 初始化并启动定时器
    ktime = ktime_set(0, UPDATE_INTERVAL_NS);
    hrtimer_init(&softirq_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    softirq_timer.function = &softirq_timer_callback;
    hrtimer_start(&softirq_timer, ktime, HRTIMER_MODE_REL);
    
    misc_register(&cpu_softirq_monitor_dev);
    printk(KERN_INFO "cpu_softirq_monitor device registered\n");
    return 0;
}

static void __exit cpu_softirq_monitor_exit(void) {
    hrtimer_cancel(&softirq_timer);
    misc_deregister(&cpu_softirq_monitor_dev);
    if (g_softirq_stats)
        vfree(g_softirq_stats);
    printk(KERN_INFO "cpu_softirq_monitor device unregistered\n");
}

module_init(cpu_softirq_monitor_init);
module_exit(cpu_softirq_monitor_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("CPU SoftIRQ Monitor Module with mmap support");