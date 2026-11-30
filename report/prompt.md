# Lab 5 提示词汇总

以下为本实验的四段式提示词。工作目录为交付根目录 `lab5/`。Lab 2–4 的参考代码取各次提交版本，迁移时以 Lab 5 的结构和接口为准。

按 P1、P2、P3–P5、P6、P7 的顺序推进。P3–P5 需要联合编译，先约定 `do_fork`、`do_wait`、`do_exit` 和 `load_icode` 的衔接，再整体验证。共有约束是直接修改实际文件，保留了课程的 `lab5 functionN` 注释，每人按对应分工替换学号，并保持官方评分脚本、注入器和评分断言。

## P1 前序实验代码迁移

负责人为国轩（2414132）。

```text
[PROMPT]
补齐 code/ 中 lab2、lab3、lab4 标记的依赖，实现后运行内核自检。Trap 的双态恢复由 P2 负责。

[RELY]
参考 Lab 2 的 DTB 页初始化和 Best-Fit、Lab 3 的时钟处理、Lab 4 的页映射和调度。以本实验的 Page、进程树字段和 Sv39 启动页表为准。

[GUARANTEE]
实现 page_init、Best-Fit、page_insert/page_remove、schedule、proc_run 和 switch_to。为 P2 提供时钟续设和抢占标记。

[SPECIFICATION]
只把 DTB 探测到的可管理完整页交给 PMM，排除固件、内核和页描述符。Best-Fit 选择最小可用块并合并相邻空闲块。映射覆盖或删除时维持引用计数和 TLB 一致性。启动检查识别根级大页。时钟续设并推动调度。切换时更新 current 和 satp，保留 Lab 4 的上下文约定。以启动时各项自检为验收。
```

## P2 Trap 和系统调用

负责人为孟子玉（2411963）。

```text
[PROMPT]
补齐 code/kern/{trap,syscall} 与 code/user/libs 的系统调用闭环。以 hello、pgdir 和官方 Syscall 检查验收。

[RELY]
读取 trapframe、SAVE_ALL、libs/unistd.h、用户库和 proc.h。a0 为调用号，a1–a5 为参数，结果写回 a0。sscratch 在内核执行时为 0。

[GUARANTEE]
实现 __alltraps、RESTORE_ALL、exception_handler、syscall 和规定的 sys_* 处理器，提供用户态 exec 封装。

[SPECIFICATION]
从 U 态陷入使用内核栈。返回 U 态前在 sscratch 存入内核栈顶，返回 S 态时清零，最后恢复 sp。用户 ecall 将 epc 加 4。无效编号返回 -E_INVAL。用户指针检查交给调用语义层。可恢复的 COW 写缺页交给 P6，其他用户异常终止对应进程。用户端明确寄存器输入和输出，避免读取未传入的变参。短格式化消息使用有长度上限的控制台写入块，检查用户缓冲区并保留 putc，避免抢占打散评分所需的一行输出。
```

## P3 启动与执行用户程序

负责人为韩东儒（2411185）。

```text
[PROMPT]
实现首个用户程序的启动和程序映像替换。在 code/kern/process/proc.c 接通 idleproc、initproc、user_main 与现有 TEST 构建入口。

[RELY]
参考 Makefile 的二进制嵌入符号、libs/elf.h、U 栈布局、mm_map、page_insert 和 forkrets。等待与收尾和 P5 联调。

[GUARANTEE]
完成 alloc_proc、proc_init、kernel_thread、init_main、user_main、kernel_execve、do_execve、load_icode。

[SPECIFICATION]
验证 ELF 头、段范围及可执行入口，按 PT_LOAD 装载并清零 BSS，给用户栈保留保护页。构造 trapframe，使 sp、sepc 和 SPP/SPIE 符合首次返回 U 态的条件。从内核线程启动时显式进入公共 sret 路径。用户 exec 期间保持 ELF 输入可读，新映像就绪后再切换并释放旧 mm，失败回收临时资源。通过 exit、testbss 和用户 exec 测试。
```

## P4 复制用户进程

负责人为国轩（2414132）。

```text
[PROMPT]
补全 code/kern/process/proc.c 的 fork、copy_mm 和 MM 层的 VMA、映射复制。先建立逐页复制基线。

[RELY]
复用 setup_kstack、copy_thread、set_links、get_pid、dup_mmap 接口、页引用计数和 exit_mmap。与 P5 共用进程树及回收规则。

[GUARANTEE]
实现 do_fork、copy_mm、dup_mmap、copy_range。保留 CLONE_VM 和无用户 mm 的内核线程路径。

[SPECIFICATION]
子进程取得独立 PCB、内核栈和 trapframe。用户地址空间复制保留 VMA 范围和页权限，跳过未映射页。父进程返回子 PID，子进程返回 0。资源齐全后在中断保护下登记父子关系和 PID，再唤醒。失败释放子进程已分配的资源。使用 fork 压测、wait 和页数守恒检查闭环。
```

## P5 退出、等待、让出与终止

负责人为韩东儒（2411185）。

```text
[PROMPT]
完成 code/kern/process/proc.c 的进程收尾，把状态修改和唤醒接到调度器。以 exit、yield、spin、waitkill、forktree 验收。

[RELY]
使用 PROC_ZOMBIE、WT_CHILD、WT_INTERRUPTED、PF_EXITING、wakeup_proc、schedule、copy_to_user 和进程树接口。

[GUARANTEE]
实现 do_exit、do_wait、do_yield、do_kill，联通 trap 返回前的退出和重调度检查。

[SPECIFICATION]
exit 释放用户地址空间，记录退出码并通知父进程，遗留子进程交给 initproc。wait 仅回收当前进程的僵尸子进程，先校验及写回退出码，再释放 PCB 和内核栈。睡眠和唤醒应配对。yield 请求调度，kill 标记退出并唤醒可中断等待。内存检查须区分 SLOB 整页缓存和仍被占用的页。
```

## P6 写时复制扩展

负责人为国轩（2414132）。

```text
[PROMPT]
在复制基线上实现 COW，保留可切换的逐页复制，并补充防护回归用例。

[RELY]
使用 Sv39 软件保留位、VMA 写权限、页引用计数、copy_range、copy_to_user、用户 store page fault 和 sfence.vma。本实验为单 hart。

[GUARANTEE]
实现 COW 建立、解除、退出释放和内核写回。提供 cowcheck，用有符号 GDB 核对页引用计数和写回路径。

[SPECIFICATION]
fork 共享页，只有原来可写的页变为只读 COW，并刷新父进程对应 TLB。写入时同时检查 VMA 与 PTE，引用多于 1 则复制，引用为 1 则原地恢复可写。内核写回也遵循此规则。真实只读页拒绝写入，失败路径维持合法映射和引用计数。分别验证父写、子写、内核写回、只读拒写和退出后的空闲页守恒。
```

## P7 评分、补充用例与双 GDB

负责人为孟子玉（2411963），国轩和韩东儒分别复核 COW 与进程用例。

```text
[PROMPT]
在交付源码上执行正式评分和补充用例，保存原始记录。用双 GDB 追踪 exit 程序中一次 fork 从 ecall 到 sret 的完整路径。

[RELY]
使用 QEMU 4.1.1（宿主调试需要带符号的构建）、官方 make grade、bin/kernel 和 obj/__user_exit.out。QEMU 源码关注 trans_ecall、trans_sret、riscv_cpu_do_interrupt 和 helper_sret。

[GUARANTEE]
保留 build、qemu、grade、用户 exec/COW/进程测试、客户机和宿主机 GDB 的实际输出，供 report/ 引用。

[SPECIFICATION]
正常 make qemu 确认 exit、wait 和内存检查。记录官方总分和测试返回码。GDB 加载用户 ELF 符号，定位真实 ecall 和 sret 指令。客户机核对 sepc、scause、a0，宿主机核对 TCG 翻译与实际特权切换。使用执行结果区分测试失败、工具链差异和调试器读寄存器限制。
```
