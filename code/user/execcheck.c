#include <elf.h>
#include <error.h>
#include <stdio.h>
#include <ulib.h>
#include <unistd.h>

#define ENTRY 0x900000

/* A small ELF whose entry point calls exit(73). It is supplied from user memory. */
struct executable {
    struct elfhdr elf;
    struct proghdr segment;
    uint32_t text[3];
};

static const struct executable payload = {
    .elf = {
        .e_magic = ELF_MAGIC,
        .e_elf = {2, 1, 1},
        .e_type = 2,
        .e_machine = 243,
        .e_version = 1,
        .e_entry = ENTRY,
        .e_phoff = offsetof(struct executable, segment),
        .e_ehsize = sizeof(struct elfhdr),
        .e_phentsize = sizeof(struct proghdr),
        .e_phnum = 1,
    },
    .segment = {
        .p_type = ELF_PT_LOAD,
        .p_flags = ELF_PF_R | ELF_PF_X,
        .p_offset = offsetof(struct executable, text),
        .p_va = ENTRY,
        .p_filesz = sizeof(payload.text),
        .p_memsz = sizeof(payload.text),
        .p_align = 1,
    },
    .text = {
        (SYS_exit << 20) | 0x513,  // addi a0, zero, SYS_exit
        (73 << 20) | 0x593,        // addi a1, zero, 73
        0x00000073,                // ecall
    },
};

int main(void)
{
    int child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        int pid = getpid();
        assert(exec("invalid address", (const void *)1, sizeof(payload)) == -E_INVAL);
        assert(exec("truncated ELF", &payload, sizeof(struct elfhdr)) == -E_INVAL_ELF);
        assert(getpid() == pid);
        exec("new image", &payload, sizeof(payload));
        panic("valid exec returned");
    }
    int status;
    assert(waitpid(child, &status) == 0 && status == 73);
    cprintf("execcheck pass.\n");
    return 0;
}
