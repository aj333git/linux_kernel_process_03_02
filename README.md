# Linux Kernel Module: Process Memory Monitor (RSS / VSZ / CPU)

## Overview

This project implements a Linux Kernel Module (LKM) that monitors system memory and process-level statistics. It provides a `/proc` interface to view:

- System memory usage (total, free, used RAM)
- Per-process details:
  - PID, PPID, Name
  - RSS (Resident Set Size)
  - VSZ (Virtual Memory Size)
  - CPU time
  - Task state (RUN, SLEEP, etc.)

It also supports runtime filtering:
- Top-N processes by memory usage
- Specific PID lookup

Compatible with Linux kernel versions 4.x to 6.x.

---

## Key Concepts

### Resident Set Size (RSS)

**Definition:**  
The portion of a process's memory that is currently held in RAM.

**Includes:**
- Code segments (instructions)
- Data segments (global + heap)
- Stack

**Excludes:**
- Swapped-out memory
- Memory mapped but not currently loaded into RAM

**Units:** Kilobytes (KB)

---

### Virtual Size (VSZ)

**Definition:**  
Total virtual memory allocated to a process.

**Includes:**
- Code, data, stack
- Shared libraries
- Memory-mapped files
- Swapped memory

---

### RSS vs VSZ

| Metric | Description | Includes | Excludes | Notes |
|-------|------------|----------|----------|------|
| RSS | Physical memory in RAM | Code, data, stack in RAM | Swapped pages, unused mapped memory | Real memory usage |
| VSZ | Total virtual memory | All allocated memory | None | Usually larger than RSS |
| Swap | Disk memory | Swapped-out pages | Pages still in RAM | RSS + Swap ≤ VSZ |

---

## Sample Output

```
PID   PPID  NAME       RSS(KB)  VSZ(KB)  CPU      STATE
1234  120   firefox    153420   500000   123456   RUN
```

---

## Memory Allocation

```c
list = kmalloc_array(MAX_TASKS, sizeof(*list), GFP_KERNEL);
if (!list)
    return -ENOMEM;
```

### Explanation

- `kmalloc_array`  
  Allocates memory for an array of structures.

- `MAX_TASKS`  
  Maximum number of processes to store (e.g., 1024).

- `GFP_KERNEL`  
  Standard allocation flag (can sleep).

- Returns `-ENOMEM` if allocation fails.

---

## Process Iteration and Data Collection

```c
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
```

### Explanation

- `rcu_read_lock()` / `rcu_read_unlock()`  
  Protects process list traversal using RCU.

- `for_each_process(task)`  
  Iterates over all processes.

- `if (!task->mm)`  
  Skips kernel threads (no memory context).

- Filters:
  - `filter_pid` → specific PID
  - `MAX_TASKS` → prevent overflow

- `task->comm`  
  Process name.

- RSS calculation:
  ```
  get_mm_rss(task->mm) << (PAGE_SHIFT - 10)
  ```
  Converts pages → KB.

- VSZ calculation:
  ```
  task->mm->total_vm << (PAGE_SHIFT - 10)
  ```

- CPU:
  - User time + System time

- State:
  - Running, Sleeping, etc.

---

## Sorting by Memory Usage

```c
if (top_n > 0)
    sort(list, count, sizeof(*list), compare_rss, NULL);
```

### Explanation

- Sorts processes in descending order of RSS
- Used when user requests top-N processes

---

## Features Summary

- Reads system memory info
- Captures all user-space processes
- Computes RSS, VSZ, CPU usage, state
- Supports sorting (top-N)
- Supports PID filtering
- Exposes data via `/proc`

---

## Build and Installation

### Compile the Module

```bash
make
```

---

### Sign the Module (Required for Secure Boot)

```bash
sudo /usr/src/linux-headers-$(uname -r)/scripts/sign-file sha256 \
~/kernel_keys/MOK.key ~/kernel_keys/MOK.crt lkp.ko
```

---

### Insert the Module

```bash
sudo insmod lkp.ko
```

---

### Verify Kernel Logs

```bash
dmesg | tail -n 10
```

---

## Usage

### Read Process and Memory Info

```bash
cat /proc/proc_mem_info
```

---

### Show Top-N Processes by RSS

```bash
echo "top=5" | sudo tee /proc/proc_mem_info
cat /proc/proc_mem_info
```

---

### Filter by Specific PID

```bash
echo "pid=1" | sudo tee /proc/proc_mem_info
cat /proc/proc_mem_info
```

---

## Remove the Module

```bash
sudo rmmod lkp
```

---

## Learning Outcomes

By studying this module, students will understand:

- Linux process structures (`task_struct`)
- Memory management (RSS vs VSZ)
- Kernel memory allocation (`kmalloc`)
- RCU synchronization
- `/proc` filesystem interface
- Kernel-user space interaction
- Writing portable kernel code

---

## Notes

- Designed for educational purposes
- Safe for read-only inspection of system processes
- Does not modify system behavior

---

## Future Improvements

- Add per-core CPU usage
- Include thread-level statistics
- Export data in JSON format
- Integrate with user-space visualization tools


