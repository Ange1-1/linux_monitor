#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/vmalloc.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/sched.h>
#include <linux/cpumask.h>
#include <linux/kernel_stat.h>
#include <linux/hrtimer.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
#error "This module requires Linux kernel version 5.6 or later"
#endif

#define MAX_CPU 128

struct cpu_stat {
    char cpu_name[16];
    __u32 user;  // 放大1000倍
    __u32 system;
    __u32 idle;
    __u32 nice;
    __u32 io_wait;
    __u32 irq;
    __u32 soft_irq;
    __u32 steal;
    __u32 guest;
    __u32 guest_nice;
};

static struct cpu_stat *g_cpu_stats = NULL;
static struct hrtimer cpu_stat_timer;
static ktime_t ktime;
#define UPDATE_INTERVAL_NS 1000000000L  // 1秒 = 1000000000 纳秒

static void update_cpu_stats(struct cpu_stat *stats) {
    int cpu;
    for (cpu = 0; cpu < MAX_CPU; ++cpu) {
        if (!cpu_possible(cpu)) {
            continue;
        }
        if (!cpu_online(cpu)) {
            memset(&stats[cpu], 0, sizeof(struct cpu_stat));
            continue;
        }
        snprintf(stats[cpu].cpu_name, sizeof(stats[cpu].cpu_name), "cpu%d", cpu);
        {
            u64 *stat = kcpustat_cpu(cpu).cpustat;
            // 直接拷贝时间基数（单位一致），用户态计算差值时比例会相互抵消
            stats[cpu].user       = (__u32)(stat[CPUTIME_USER]);
            stats[cpu].nice       = (__u32)(stat[CPUTIME_NICE]);
            stats[cpu].system     = (__u32)(stat[CPUTIME_SYSTEM]);
            stats[cpu].idle       = (__u32)(stat[CPUTIME_IDLE]);
            stats[cpu].io_wait    = (__u32)(stat[CPUTIME_IOWAIT]);
            stats[cpu].irq        = (__u32)(stat[CPUTIME_IRQ]);
            stats[cpu].soft_irq   = (__u32)(stat[CPUTIME_SOFTIRQ]);
            stats[cpu].steal      = (__u32)(stat[CPUTIME_STEAL]);
            stats[cpu].guest      = (__u32)(stat[CPUTIME_GUEST]);
            stats[cpu].guest_nice = (__u32)(stat[CPUTIME_GUEST_NICE]);
        }
    }
}

static enum hrtimer_restart cpu_stat_timer_callback(struct hrtimer *timer)
{
    update_cpu_stats(g_cpu_stats);
    hrtimer_forward_now(timer, ktime);
    return HRTIMER_RESTART;
}

static int cpu_stat_monitor_mmap(struct file *filp, struct vm_area_struct *vma) {
    unsigned long size = sizeof(struct cpu_stat) * MAX_CPU;
    unsigned long len = vma->vm_end - vma->vm_start;
    if (len > PAGE_ALIGN(size))
        len = PAGE_ALIGN(size);
    #if LINUX_VERSION_CODE >= KERNEL_VERSION(5,10,0)
    vm_flags_set(vma, VM_DONTEXPAND | VM_DONTDUMP);
    #else
    vma->vm_flags |= VM_DONTEXPAND | VM_DONTDUMP;
    #endif
    if (remap_vmalloc_range(vma, (void *)g_cpu_stats, 0) == 0)
        return 0;
    // 回退：逐页插入
    {
        unsigned long i, pages = (len + PAGE_SIZE - 1) >> PAGE_SHIFT;
        for (i = 0; i < pages; ++i) {
            struct page *pg = vmalloc_to_page((void *)((unsigned long)g_cpu_stats + i * PAGE_SIZE));
            if (!pg)
                return -EFAULT;
            if (vm_insert_page(vma, vma->vm_start + i * PAGE_SIZE, pg))
                return -EFAULT;
        }
        return 0;
    }
}

static const struct file_operations cpu_stat_monitor_fops = {
    .owner = THIS_MODULE,
    .mmap = cpu_stat_monitor_mmap,
};

static struct miscdevice cpu_stat_monitor_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "cpu_stat_monitor",
    .fops = &cpu_stat_monitor_fops,
    .mode = 0444,
};

static int __init cpu_stat_monitor_init(void) {
    g_cpu_stats = vzalloc(sizeof(struct cpu_stat) * MAX_CPU);
    if (!g_cpu_stats)
        return -ENOMEM;
    update_cpu_stats(g_cpu_stats);
    
    // 初始化并启动定时器
    ktime = ktime_set(0, UPDATE_INTERVAL_NS);
    hrtimer_init(&cpu_stat_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    cpu_stat_timer.function = &cpu_stat_timer_callback;
    hrtimer_start(&cpu_stat_timer, ktime, HRTIMER_MODE_REL);
    
    misc_register(&cpu_stat_monitor_dev);
    printk(KERN_INFO "cpu_stat_monitor device registered\n");
    return 0;
}

static void __exit cpu_stat_monitor_exit(void) {
    hrtimer_cancel(&cpu_stat_timer);
    misc_deregister(&cpu_stat_monitor_dev);
    if (g_cpu_stats)
        vfree(g_cpu_stats);
    printk(KERN_INFO "cpu_stat_monitor device unregistered\n");
}

module_init(cpu_stat_monitor_init);
module_exit(cpu_stat_monitor_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("CPU Stat Monitor Module with mmap support");