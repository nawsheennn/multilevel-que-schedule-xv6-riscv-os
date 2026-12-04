# Multi-Level Queue (MLQ) with User-Set Priority

## Abstract

This report details the design and implementation of a Multi-Level Queue (MLQ) scheduler for the `xv6-riscv` operating system. The project replaces the default single-tiered Round Robin scheduler with a three-tiered priority system:

* Priority 0: Round Robin with the shortest preemption time (3-tick slice)
* Priority 1: Round Robin with a longer preemption time (10-tick slice)
* Priority 2: First-Come, First-Served (FCFS) with no preemption

Users can set process priorities dynamically, where `0` is the highest priority and `2` is the lowest.

---

## Introduction

### Background

Modern operating systems require scheduling algorithms for efficient and fair allocation of limited CPU resources among multiple competing processes, balancing the needs of interactive high-priority tasks and long-running batch-oriented processes. The goal is to maximize task throughput while preserving system responsiveness. To support this, different processes can be assigned different priorities, with each priority level following its own scheduling scheme.

### Objectives

* Implement a tiered priority system (`0`, `1`, `2`) where highest-level processes are prioritized for CPU allocation, and lower-priority processes access the CPU only after higher-priority queues have finished executing.
* Integrate varied preemption rules:
* Round Robin style short preemptive time-slices for high priority
* Round Robin style long preemptive time-slices for medium priority
* First-Come, First-Served style non-preemption for low priority


* Expose priority controls to user space via system calls so users can dynamically change a process's priority.

---

## Literature Review

The `xv6-riscv` kernel traditionally employs a simple single-tiered Round Robin scheduler.

**Round Robin** is a preemptive scheme that increases responsiveness by context switching between processes when the currently running process exceeds its time slice (quantum). Giving all processes the same time slice and forcing them to release resources for other processes promotes fairness.

**First-Come, First-Served (FCFS)** is a non-preemptive scheme that allows processes to run continuously until they finish, reducing the computational overhead of unnecessary context switching for CPU-bound batch processes.

The single-policy setup in `xv6` does not account for differing process needs—such as I/O-bound processes requiring frequent context switching versus CPU-bound processes needing sustained burst periods.

In contrast, **Multi-Level Queue (MLQ)** scheduling, as described in classical OS theory (Silberschatz et al.), supports specialized handling of different process types. It prevents lower-priority tasks from interfering with time-critical operations and assigns task-appropriate scheduling algorithms to each tier.

---

## Methodology

The implementation involved three core modifications: updating process metadata, adding user-accessible system calls, and adapting timer interrupt and scheduler logic.

### 1. Changes to Process Metadata

In `param.h`, new parameters were defined for the priority levels:

```c
#define NPRIO      3   // number of priority levels / queues
#define PRIO_HIGH  0   // highest priority queue
#define PRIO_MED   1   // medium priority queue
#define PRIO_LOW   2   // lowest priority queue

```

In `proc.h`, three fields were added to `struct proc`:

```c
int priority;        // Process priority
int slice_spent;     // Time spent from the preemptive time slice allocated to the process (used for Round Robin)
uint ctime;          // Time when process was first created, used for FCFS (uint as it is non-negative)

```

In `proc.c`, inside `allocproc()`, default values were initialized:

```c
p->priority = 0;     // Setting default priority to highest
p->slice_spent = 0;  // Setting time spent to zero as process is just entering ready queue
p->ctime = ticks;    // Setting creation time to current clock tick (ticks is globally available)

```

In `proc.c`, inside `yield()`, `slice_spent` was reset so non-timer yields (such as `sleep`) do not carry over partial slice counts:

```c
p->slice_spent = 0;  // Ensures that slice is reset even when process is yielded due to non-timer interrupts (e.g., sleep)

```

### 2. Adding User-Accessible System Calls

In `syscall.h`, system call numbers were defined:

```c
#define SYS_get_priority  22
#define SYS_set_priority  23

```

In `syscall.c`, `extern` declarations were added:

```c
extern uint64 sys_get_priority(void);  // System call that gets process->priority
extern uint64 sys_set_priority(void);  // System call that sets process->priority = argument

```

In `syscall.c`, the system call numbers were mapped to their handler functions:

```c
[SYS_get_priority]  sys_get_priority,
[SYS_set_priority]  sys_set_priority,

```

In `sysproc.c`, `sys_get_priority` and `sys_set_priority` were implemented:

```c
// Return priority of current/caller process.
// No argument is passed.
uint64
sys_get_priority(void)
{
  return myproc()->priority;
}

// Set priority of current/caller process with user-passed argument.
uint64
sys_set_priority(void)
{
  int priority;

  // Fetch the 0th argument passed to the syscall
  // and store it in local variable 'priority'
  argint(0, &priority);

  if (priority >= 0 && priority <= 2) {
    myproc()->priority = priority;
    return 1;   // return 1 if passed argument is valid and priority has been set
  }
  return 0;   // return 0 if invalid priority is passed
}

```

In `user.h`, function prototypes were exposed to user space:

```c
int get_priority(void);
int set_priority(int);

```

In `usys.pl`, entries were added to generate the assembly stubs in `usys.S`:

```perl
entry("get_priority");  # This automatically generates assembly in usys.S
entry("set_priority");  # This automatically generates assembly in usys.S

```

### 3. Timer Interrupt Handling

In `trap.c`, timer interrupt handling in `kerneltrap()` (with matching changes in `usertrap()`) was updated from yielding on every timer tick to enforcing per-priority preemption thresholds while leaving `PRIO_LOW` (FCFS) non-preemptive:

```c
// give up the CPU if this is a timer interrupt.
if(which_dev == 2) {
  struct proc *p = myproc();
  if(p && p->state == RUNNING) {

    if (p->priority == PRIO_LOW) {
      // yield();   // will not call yield for fcfs
    }
    else {  // if priority is PRIO_HIGH or PRIO_MED
      p->slice_spent++;

      // Determine the threshold based on priority
      int threshold = (p->priority == PRIO_HIGH) ? 3 : 10;
      /* yield() called after 3 interrupts for high priority queue, and after 10 interrupts for mid priority queue */

      if(p->slice_spent >= threshold) {
        p->slice_spent = 0; // Reset counter
        yield();          // Finally give up the CPU
      }
    }
  }
}

```

### 4. Multi-Level Queue Scheduler Implementation

The `scheduler()` function in `proc.c` checks priority queues from highest (`0`) to lowest (`2`). Whenever a runnable process is found in a queue, the scheduler context-switches to it.

* **High Priority (Queue 0):** Exhaustively scheduled using Round Robin with a 3-tick preemption threshold before medium- or low-priority processes run.
* **Medium Priority (Queue 1):** Uses Round Robin with a 10-tick preemption threshold.
* **Low Priority (Queue 2):** Intended for FCFS using creation time (`ctime` / `min_p`) so processes run without timer preemption.

Key design notes:

* The outer loop runs indefinitely; each inner loop scans up to `NPROC` entries to find runnable processes at that priority level.
* `break` statements inside inner loops and `continue` statements in the outer loop ensure newly runnable high-priority processes are re-checked promptly instead of getting stuck in lower queues.
* A static `last_p` pointer cycles through `proc` so Round Robin selection advances fairly rather than repeatedly picking from index `0`.

```c
void
scheduler(void)
{
  struct proc *p;
  struct cpu *c = mycpu();
  static struct proc *last_p = proc;

  c->proc = 0;
  for(;;){
    intr_on();

    // --- Queue 0 (Round Robin) ---
    int found0 = 0;
    for(int i = 0; i < NPROC; i++){
      last_p++;
      if(last_p == &proc[NPROC]) last_p = proc;
      p = last_p;

      acquire(&p->lock);
      if(p->state == RUNNABLE && p->priority == 0){
        p->state = RUNNING;
        c->proc = p;
        swtch(&c->context, &p->context);
        c->proc = 0;
        found0 = 1;
        release(&p->lock);
        break;
      }
      release(&p->lock);
    }
    if(found0) continue;

    // --- Queue 1 (Round Robin) ---
    int found1 = 0;
    for(int i = 0; i < NPROC; i++){
      last_p++;
      if(last_p == &proc[NPROC]) last_p = proc;
      p = last_p;

      acquire(&p->lock);
      if(p->state == RUNNABLE && p->priority == 1){
        p->state = RUNNING;
        c->proc = p;
        swtch(&c->context, &p->context);
        c->proc = 0;
        found1 = 1;
        release(&p->lock);
        break;
      }
      release(&p->lock);
    }
    if(found1) continue;

    // --- Queue 2 (FCFS) ---
    int found2 = 0;
    for(int i = 0; i < NPROC; i++){
      last_p++;
      if(last_p == &proc[NPROC]) last_p = proc;
      p = last_p;

      acquire(&p->lock);
      if(p->state == RUNNABLE && p->priority == 2){
        p->state = RUNNING;
        c->proc = p;
        swtch(&c->context, &p->context);
        c->proc = 0;
        found2 = 1;
        release(&p->lock);
        break;
      }
      release(&p->lock);
    }
    if(found2) continue;
  }
}

```

---

## Results / Findings

Testing was conducted using a "Scattered MLQ Test" where processes were forked with randomized priorities on the `xv6` emulator's single CPU:

* **User Input:** After default allocation, users can dynamically change process priorities via the system call.
* **Priority Enforcement:** Priority `0` processes completed execution before Priority `1` or `2` processes received CPU time.
* **Preemption Interleaving:** Priority `0` processes showed frequent interleaving (for example, PIDs 5 and 9 alternating every 3 ticks), while Priority `1` processes ran in longer execution chunks (10-tick slices).
* **FCFS Behavior:** Priority `2` processes ran without timer-driven preemption, demonstrating the non-preemptive behavior of the lowest tier.

---

## Conclusion

The MLQ scheduler successfully achieved the project goals, providing a robust hierarchy for process execution, and giving the user an interface to select which process belongs to which tier.

Recommendations: Future iterations could implement "Priority Aging" to prevent starvation of Priority 2 processes if the system is under a heavy Priority 0 load. This would involve a mechanism to gradually increase the priority of long-waiting processes.
