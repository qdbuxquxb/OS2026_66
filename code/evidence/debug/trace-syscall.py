#!/usr/bin/env python3
"""Run both GDBs against the Lab 5 exit program and save the actual stops."""
import os
from pathlib import Path
import re
import signal
import socket
import subprocess
import time

evidence = Path(__file__).resolve().parent
lab = evidence.parents[1]
build = Path(os.environ.get("QEMU_BUILD_ROOT", Path.home() / "tools/qemu-build"))
qemu = build / "build-4.1.1-debug/riscv64-softmmu/qemu-system-riscv64"
bios = build / "qemu-4.1.1/pc-bios/opensbi-riscv64-virt-fw_jump.bin"

subprocess.run(["make", "-s", "build-exit"], cwd=lab, check=True)


def instruction(binary, function, mnemonic):
    output = subprocess.check_output(
        ["riscv64-unknown-elf-objdump", "-d", f"--disassemble={function}", binary],
        cwd=lab, text=True,
    )
    return int(re.search(rf"(?m)^\s*([a-f0-9]+):\s+[a-f0-9]+\s+{mnemonic}\b", output)[1], 16)


ecall = instruction("obj/__user_exit.out", "sys_fork", "ecall")
sret = instruction("bin/kernel", "__trapret", "sret")
retpc = ecall + 4

with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]

host_script = rf"""set pagination off
set confirm off
break trans_ecall if ctx->base.pc_next == {ecall:#x}
commands
  silent
  printf "TCG trans_ecall guest_pc=%#lx\n", ctx->base.pc_next
  bt 3
  continue
end
break trans_sret if ctx->base.pc_next == {sret:#x}
commands
  silent
  printf "TCG trans_sret guest_pc=%#lx\n", ctx->base.pc_next
  disable 2
  continue
end
break helper_raise_exception if exception == 8 && env->pc == {ecall:#x}
commands
  silent
  printf "ecall helper exception=%u priv=%u pc=%#lx a0=%lu\n", exception, env->priv, env->pc, env->gpr[10]
  bt 3
  continue
end
break cpu_helper.c:555 if env->pc == {ecall:#x} && cause == 8
commands
  silent
  printf "S trap branch cause=%lu priv=%u stvec=%#lx medeleg=%#lx\n", cause, env->priv, env->stvec, env->medeleg
  continue
end
break cpu_helper.c:566 if env->sepc == {ecall:#x}
commands
  silent
  printf "S trap pending mode switch scause=%#lx sepc=%#lx target_pc=%#lx\n", env->scause, env->sepc, env->pc
  continue
end
break helper_sret if env->sepc == {retpc:#x} && env->gpr[10] == 3
commands
  silent
  printf "sret helper priv=%u sepc=%#lx status=%#lx a0=%lu\n", env->priv, env->sepc, env->mstatus, env->gpr[10]
  bt 3
  continue
end
break op_helper.c:101 if env->sepc == {retpc:#x} && env->gpr[10] == 3
commands
  silent
  printf "sret finished priv=%u retpc=%#lx status=%#lx\n", env->priv, retpc, env->mstatus
  continue
end
run
"""

guest_script = rf"""set pagination off
set confirm off
file bin/kernel
add-symbol-file obj/__user_exit.out
target remote 127.0.0.1:{port}
hbreak *{ecall:#x}
continue
echo USER BEFORE ECALL\n
x/i $pc
info registers pc a0 sp
delete 1
si
echo SUPERVISOR TRAP ENTRY\n
x/i $pc
info registers pc scause sepc sstatus sscratch
hbreak *syscall
continue
echo KERNEL DISPATCH\n
p/x current->tf->epc
p current->tf->gpr.a0
delete 2
hbreak *{sret:#x} if $sepc == {retpc:#x} && $a0 == 3
continue
echo SUPERVISOR BEFORE SRET\n
x/i $pc
info registers pc a0 sepc sstatus sscratch
delete 3
si
echo USER AFTER SRET\n
x/i $pc
info registers pc a0 sp
detach
"""

(evidence / "host.gdb").write_text(host_script)
(evidence / "guest.gdb").write_text(guest_script)
with (evidence / "host-gdb.log").open("w") as host_log:
    host = subprocess.Popen(
        ["gdb", "-nx", "-batch", "-x", str(evidence / "host.gdb"), "--args",
         str(qemu), "-machine", "virt", "-smp", "1", "-nographic",
         "-bios", str(bios), "-serial", f"file:{evidence / 'qemu.log'}",
         "-monitor", "none", "-device", "loader,file=bin/ucore.img,addr=0x80200000",
         "-gdb", f"tcp:127.0.0.1:{port}", "-S"],
        cwd=lab, stdout=host_log, stderr=subprocess.STDOUT, start_new_session=True,
    )
    try:
        # /proc shows the listening socket without consuming the GDB connection.
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and host.poll() is None:
            sockets = Path("/proc/net/tcp").read_text().splitlines()[1:]
            if any(line.split()[1].endswith(f":{port:04X}") and line.split()[3] == "0A"
                   for line in sockets):
                break
            time.sleep(0.05)
        else:
            raise RuntimeError("QEMU GDB listener was not ready")

        with (evidence / "guest-gdb.log").open("w") as guest_log:
            subprocess.run(
                ["riscv64-unknown-elf-gdb", "-nx", "-batch", "-x", str(evidence / "guest.gdb")],
                cwd=lab, stdout=guest_log, stderr=subprocess.STDOUT, timeout=25, check=True,
            )
        if host.wait(timeout=10) != 0:
            raise RuntimeError("host GDB did not finish cleanly")
    finally:
        if host.poll() is None:
            os.killpg(host.pid, signal.SIGTERM)
            host.wait(timeout=5)

host_log = (evidence / "host-gdb.log").read_text()
guest_log = (evidence / "guest-gdb.log").read_text()
qemu_log = (evidence / "qemu.log").read_text()
assert "TCG trans_ecall" in host_log and "TCG trans_sret" in host_log
assert "ecall helper exception=8 priv=0" in host_log and "S trap branch cause=8" in host_log
assert "sret helper priv=1" in host_log and "sret finished priv=0" in host_log
assert "SUPERVISOR TRAP ENTRY" in guest_log and "USER AFTER SRET" in guest_log
assert "exit pass." in qemu_log and "init check memory pass." in qemu_log
