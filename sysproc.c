#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0;  // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if(t == SBRK_EAGER || n < 0) {
    if(growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if(addr + n < addr)
      return -1;
    if(addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if(n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while(ticks - ticks0 < n){
    if(killed(myproc())){
      release(&tickslock);
      return -1;
    }
    sleep(&ticks, &tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

// Return priority of current/caller process. 
// No argument is passed.
uint64
sys_get_priority(void)
{
  return myproc()->priority;
}

// Set priority of current/caller process with user-passed argument.
// Returns nothing.
// uint64 
// sys_set_priority(int priority)
// {
//   if (priority >= 0 && priority <= 2) {
//     myproc()->priority = priority;
//     return 1; // return 1 if passed argument is valid and priority has been set
//   }
//   return 0;  // return 0 if invalid priority is passed
// }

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
    yield();    // as default priority is 0, yield() has to be called
                // if user changes process to a lower priority level
    return 1;   // return 1 if passed argument is valid and priority has been set
  }
  return 0;   // return 0 if invalid priority is passed
}
