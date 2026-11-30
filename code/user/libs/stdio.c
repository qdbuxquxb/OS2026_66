#include <defs.h>
#include <stdio.h>
#include <syscall.h>
#include <unistd.h>

struct print_buffer {
    char data[CONSOLE_WRITE_MAX];
    size_t len;
    int written;
    int error;
};

static void flush_print_buffer(struct print_buffer *out)
{
    if (out->len != 0 && out->error == 0)
    {
        int ret = sys_console_write(out->data, out->len);
        if (ret < 0)
        {
            out->error = ret;
        }
        else
        {
            out->written += ret;
        }
    }
    out->len = 0;
}

static void cputch(int c, void *arg)
{
    struct print_buffer *out = arg;
    out->data[out->len++] = c;
    if (out->len == sizeof(out->data))
    {
        flush_print_buffer(out);
    }
}

int vcprintf(const char *fmt, va_list ap)
{
    struct print_buffer out = {.len = 0, .written = 0, .error = 0};
    vprintfmt(cputch, &out, fmt, ap);
    flush_print_buffer(&out);
    return out.error < 0 ? out.error : out.written;
}

int cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int ret = vcprintf(fmt, ap);
    va_end(ap);
    return ret;
}

int cputs(const char *str)
{
    return cprintf("%s\n", str);
}
