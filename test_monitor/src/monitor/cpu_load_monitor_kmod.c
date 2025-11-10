#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mm.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/vmalloc.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/sched/loadavg.h>
#include <linux/hrtimer.h>
#include <linux/ktime.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 6, 0)
#error "This module requires Linux kernel version 5.6 or later"
#endif

struct cpu_load {
    __u32 load_avg_1;  // 放大1000倍，使用unsiged int,uint_32 和float都是4字节，可以避免结构体大小不一致导致错乱。
    __u32 load_avg_3;  //负载范围一般不超过200，不用担心放大1000倍溢出，10000被都可以
    __u32 load_avg_15;
};

static struct cpu_load *g_cpu_load = NULL;

static void update_cpu_load(struct cpu_load *info) {
    info->load_avg_1 = (avenrun[0] * 1000) / FIXED_1;
    info->load_avg_3 = (avenrun[1] * 1000) / FIXED_1;
    info->load_avg_15 = (avenrun[2] * 1000) / FIXED_1;
}

static int cpu_load_monitor_mmap(struct file *filp, struct vm_area_struct *vma) {
    unsigned long size = sizeof(struct cpu_load);
    unsigned long len = vma->vm_end - vma->vm_start;
    if (len > PAGE_ALIGN(size))
        len = PAGE_ALIGN(size);

    #if LINUX_VERSION_CODE >= KERNEL_VERSION(5,10,0)
    vm_flags_set(vma, VM_DONTEXPAND | VM_DONTDUMP);
    #else
    vma->vm_flags |= VM_DONTEXPAND | VM_DONTDUMP;
    #endif
    // 将 vmalloc 的内核缓冲映射到用户空间
    if (remap_vmalloc_range(vma, (void *)g_cpu_load, 0) == 0)
        return 0;
    // 回退：逐页插入
    {
        unsigned long i, pages = (len + PAGE_SIZE - 1) >> PAGE_SHIFT;
        for (i = 0; i < pages; ++i) {
            struct page *pg = vmalloc_to_page((void *)((unsigned long)g_cpu_load + i * PAGE_SIZE));
            if (!pg)
                return -EFAULT;
            if (vm_insert_page(vma, vma->vm_start + i * PAGE_SIZE, pg))
                return -EFAULT;
        }
        return 0;
    }
}

static const struct file_operations cpu_load_monitor_fops = {
    .owner = THIS_MODULE,
    .mmap = cpu_load_monitor_mmap,
};

static struct miscdevice cpu_load_monitor_dev = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "cpu_load_monitor",
    .fops = &cpu_load_monitor_fops,
    .mode = 0444,
};

static struct hrtimer cpu_load_timer;
static ktime_t ktime;
#define UPDATE_INTERVAL_NS 1000000000L  // 1秒 = 1000000000 纳秒

static enum hrtimer_restart cpu_load_timer_callback(struct hrtimer *timer)
{
    update_cpu_load(g_cpu_load);
    hrtimer_forward_now(timer, ktime);
    return HRTIMER_RESTART;
}

static int __init cpu_load_monitor_init(void) {
    g_cpu_load = vzalloc(sizeof(struct cpu_load));
    if (!g_cpu_load)
        return -ENOMEM;
    update_cpu_load(g_cpu_load);
        
    // 初始化并启动定时器
    ktime = ktime_set(0, UPDATE_INTERVAL_NS);
    hrtimer_init(&cpu_load_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
    cpu_load_timer.function = &cpu_load_timer_callback;
    hrtimer_start(&cpu_load_timer, ktime, HRTIMER_MODE_REL);
    
    misc_register(&cpu_load_monitor_dev);
    printk(KERN_INFO "cpu_load_monitor device registered\n");
    return 0;
}

static void __exit cpu_load_monitor_exit(void) {
    hrtimer_cancel(&cpu_load_timer);
    misc_deregister(&cpu_load_monitor_dev);
    if (g_cpu_load)
        vfree(g_cpu_load);
    printk(KERN_INFO "cpu_load_monitor device unregistered\n");
}

module_init(cpu_load_monitor_init);
module_exit(cpu_load_monitor_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Your Name");
MODULE_DESCRIPTION("CPU Load Monitor Module with mmap support");


