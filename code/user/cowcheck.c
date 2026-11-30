#include <error.h>
#include <stdio.h>
#include <ulib.h>

static volatile int value __attribute__((aligned(4096))) = 11;
static int status __attribute__((aligned(4096))) = -1;

int main(void);

static void check_parent_write(void)
{
    value = 11; // Populate the parent TLB with a writable translation before fork.
    int child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        for (int i = 0; i < 10; i++)
        {
            yield();
        }
        assert(value == 11);
        exit(42);
    }
    value = 22;
    assert(waitpid(child, (int *)main) == -E_INVAL);
    assert(waitpid(child, &status) == 0 && status == 42);
    assert(value == 22);
}

static void check_child_write(void)
{
    int child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        assert(value == 22);
        value = 33;
        assert(value == 33);
        exit(43);
    }
    assert(waitpid(child, &status) == 0 && status == 43);
    assert(value == 22);
    // The peer has exited. This write may promote a singly referenced page.
    value = 44;
    assert(value == 44);
}

static void check_kernel_copyout(void)
{
    int observer = fork();
    assert(observer >= 0);
    if (observer == 0)
    {
        for (int i = 0; i < 20; i++)
        {
            yield();
        }
        assert(status == 43);
        exit(45);
    }
    int child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        exit(46);
    }
    assert(waitpid(child, &status) == 0 && status == 46);
    assert(waitpid(observer, &status) == 0 && status == 45);
}

int main(void)
{
    check_parent_write();
    check_child_write();
    check_kernel_copyout();
    cprintf("cowcheck pass.\n");
    return 0;
}
