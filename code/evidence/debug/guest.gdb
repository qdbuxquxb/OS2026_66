set pagination off
set confirm off
file bin/kernel
add-symbol-file obj/__user_exit.out
target remote 127.0.0.1:52985
hbreak *0x800160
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
hbreak *0xffffffffc0200d70 if $sepc == 0x800164 && $a0 == 3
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
