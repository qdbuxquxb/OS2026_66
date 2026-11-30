#include <unistd.h>
#include <proc.h>
#include <syscall.h>
#include <trap.h>
#include <stdio.h>
#include <pmm.h>
#include <error.h>
#include <vmm.h>

//lab5 function1 2411963
static int sys_exit(uint64_t arg[])
{
    return do_exit((int)arg[0]);
}

static int sys_fork(uint64_t arg[])
{
    return do_fork(0, current->tf->gpr.sp, current->tf);
}

static int sys_wait(uint64_t arg[])
{
    return do_wait((int)arg[0], (int *)arg[1]);
}

static int sys_exec(uint64_t arg[])
{
    return do_execve((const char *)arg[0], arg[1], (unsigned char *)arg[2], arg[3]);
}

static int sys_yield(uint64_t arg[])
{
    return do_yield();
}

static int sys_kill(uint64_t arg[])
{
    return do_kill((int)arg[0]);
}

static int sys_getpid(uint64_t arg[])
{
    return current->pid;
}

static int sys_putc(uint64_t arg[])
{
    cputchar((int)arg[0]);
    return 0;
}

static int sys_pgdir(uint64_t arg[])
{
    print_pgdir();
    return 0;
}

static int sys_console_write(uint64_t arg[])
{
    const char *buf = (const char *)arg[0];
    size_t len = arg[1];
    if (len == 0)
    {
        return 0;
    }
    if (len > CONSOLE_WRITE_MAX ||
        !user_mem_check(current->mm, (uintptr_t)buf, len, 0))
    {
        return -E_INVAL;
    }
    // A bounded chunk stays together because a syscall runs with SIE clear.
    for (size_t i = 0; i < len; i++)
    {
        cputchar((unsigned char)buf[i]);
    }
    return (int)len;
}

static int (*const syscalls[])(uint64_t arg[]) = {
    [SYS_exit] = sys_exit,
    [SYS_fork] = sys_fork,
    [SYS_wait] = sys_wait,
    [SYS_exec] = sys_exec,
    [SYS_yield] = sys_yield,
    [SYS_kill] = sys_kill,
    [SYS_getpid] = sys_getpid,
    [SYS_putc] = sys_putc,
    [SYS_pgdir] = sys_pgdir,
    [SYS_console_write] = sys_console_write,
};

void syscall(void)
{
    struct trapframe *tf = current->tf;
    uint64_t num = tf->gpr.a0;
    uint64_t args[] = {tf->gpr.a1, tf->gpr.a2, tf->gpr.a3, tf->gpr.a4, tf->gpr.a5};
    int ret = -E_INVAL;
    if (num < sizeof(syscalls) / sizeof(syscalls[0]) && syscalls[num] != NULL)
    {
        ret = syscalls[num](args);
    }
    tf->gpr.a0 = ret;
}
