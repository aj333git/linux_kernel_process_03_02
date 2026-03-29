#include <linux/init.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/sched/signal.h>
#include <linux/sched/mm.h>
#include <linux/mm.h>
#include <linux/mm_types.h>
#include <linux/sysinfo.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/sort.h>
#include <linux/version.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Portable Version");
MODULE_DESCRIPTION("Portable Process & Memory Monitor (Kernel 4.x → 6.x)");
MODULE_VERSION("3.0");

#define PROC_NAME "proc_mem_info"
#define MAX_TASKS 1024

/* ==== FILTERS ==== */
static pid_t filter_pid = -1;
static int top_n = 0;

/* ==== TASK SNAPSHOT ==== */
struct task_info {
    pid_t pid;
    pid_t ppid;
    char name[TASK_COMM_LEN];
    unsigned long rss;   // KB
    unsigned long vsz;   // KB
    unsigned long cpu;   // jiffies
    long state;
};

/* ==== PORTABLE STATE ACCESS ==== */
static inline long get_task_state(struct task_struct *task)
{
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
    return READ_ONCE(task->__state);
#else
    return READ_ONCE(task->state);
#endif
}

/* ==== STATE STRING ==== */
static const char *get_state_str(long state)
{
    if (state == TASK_RUNNING)
        return "RUN";
    if (state & TASK_INTERRUPTIBLE)
        return "SLEEP";
    if (state & TASK_UNINTERRUPTIBLE)
        return "WAIT";
#ifdef __TASK_STOPPED
    if (state & __TASK_STOPPED)
        return "STOP";
#endif
#ifdef EXIT_ZOMBIE
    if (state & EXIT_ZOMBIE)
        return "ZOMB";
#endif
    return "UNK";
}

/* ==== SORT BY RSS ==== */
static int compare_rss(const void *a, const void *b)
{
    const struct task_info *t1 = a;
    const struct task_info *t2 = b;

    if (t1->rss < t2->rss)
        return 1;
    else if (t1->rss > t2->rss)
        return -1;
    return 0;
}

/* ==== PROC SHOW ==== */
static int proc_show(struct seq_file *m, void *v)
{
    struct sysinfo info;
    struct task_struct *task;
    struct task_info *list;
    int count = 0, i;
    unsigned long total_mb, free_mb, used_mb;

    /* ==== MEMORY ==== */
    si_meminfo(&info);
    total_mb = (info.totalram * info.mem_unit) >> 20;
    free_mb  = (info.freeram * info.mem_unit) >> 20;
    used_mb  = total_mb - free_mb;

    seq_printf(m, "=== Memory Info ===\n");
    seq_printf(m, "Total: %lu MB | Used: %lu MB | Free: %lu MB\n\n",
               total_mb, used_mb, free_mb);

    list = kmalloc_array(MAX_TASKS, sizeof(*list), GFP_KERNEL);
    if (!list)
        return -ENOMEM;

    /* ==== COLLECT TASKS ==== */
    rcu_read_lock();
    for_each_process(task) {

        if (!task->mm)
            continue;

        if (filter_pid != -1 && task->pid != filter_pid)
            continue;

        if (count >= MAX_TASKS)
            break;

        list[count].pid  = task->pid;
        list[count].ppid = task->real_parent->pid;

        strncpy(list[count].name, task->comm, TASK_COMM_LEN);

        list[count].rss = get_mm_rss(task->mm) << (PAGE_SHIFT - 10);
        list[count].vsz = task->mm->total_vm << (PAGE_SHIFT - 10);

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 0, 0)
        list[count].cpu = task->utime + task->stime;
#else
        list[count].cpu = cputime_to_usecs(task->utime + task->stime);
#endif

        list[count].state = get_task_state(task);

        count++;
    }
    rcu_read_unlock();

    /* ==== SORT ==== */
    if (top_n > 0)
        sort(list, count, sizeof(*list), compare_rss, NULL);

    /* ==== PRINT ==== */
    seq_printf(m, "PID   PPID  NAME                 RSS(KB)   VSZ(KB)   CPU      STATE\n");
    seq_printf(m, "----------------------------------------------------------------------------\n");

    for (i = 0; i < count; i++) {

        if (top_n > 0 && i >= top_n)
            break;

        seq_printf(m, "%-5d %-5d %-20s %-9lu %-9lu %-8lu %s\n",
                   list[i].pid,
                   list[i].ppid,
                   list[i].name,
                   list[i].rss,
                   list[i].vsz,
                   list[i].cpu,
                   get_state_str(list[i].state));
    }

    kfree(list);
    return 0;
}

/* ==== WRITE ==== */
static ssize_t proc_write(struct file *file, const char __user *buffer,
                          size_t count, loff_t *pos)
{
    char cmd[64];

    if (count >= sizeof(cmd))
        return -EINVAL;

    if (copy_from_user(cmd, buffer, count))
        return -EFAULT;

    cmd[count] = '\0';

    filter_pid = -1;
    top_n = 0;

    if (sscanf(cmd, "pid=%d", &filter_pid) == 1) {
        pr_info("Filter PID=%d\n", filter_pid);
    }
    else if (sscanf(cmd, "top=%d", &top_n) == 1) {
        pr_info("Top N=%d\n", top_n);
    }
    else {
        pr_info("Unknown command\n");
    }

    return count;
}

/* ==== OPEN ==== */
static int proc_open(struct inode *inode, struct file *file)
{
    return single_open(file, proc_show, NULL);
}

/* ==== OPS ==== */
static const struct proc_ops proc_fops = {
    .proc_open    = proc_open,
    .proc_read    = seq_read,
    .proc_write   = proc_write,
    .proc_lseek   = seq_lseek,
    .proc_release = single_release,
};

/* ==== INIT ==== */
static int __init proc_init(void)
{
    if (!proc_create(PROC_NAME, 0666, NULL, &proc_fops)) {
        pr_err("proc_mem_info: create failed\n");
        return -ENOMEM;
    }

    pr_info("proc_mem_info loaded\n");
    return 0;
}

/* ==== EXIT ==== */
static void __exit proc_exit(void)
{
    remove_proc_entry(PROC_NAME, NULL);
    pr_info("proc_mem_info unloaded\n");
}

module_init(proc_init);
module_exit(proc_exit);
