# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab 5 用户程序 |
| **小组成员** | 2414132-国轩、2411963-孟子玉、2411185-韩东儒 |
| **完成日期** | 2026-11-30 |

### 小组分工

| 成员 | 实验任务 | 报告任务 |
| --- | --- | --- |
| 国轩（2414132） | 前序实验迁移、进程复制、COW 和源码整合 | 实验主线、物理与虚拟内存衔接、复制与 COW、全文整合 |
| 孟子玉（2411963） | 双态 Trap、系统调用、双 GDB 调试 | 系统调用、QEMU 与 TCG 调试、官方评分核对 |
| 韩东儒（2411185） | 首个用户程序启动、ELF 装载、进程退出与等待 | 实验环境、用户进程生命周期、补充用例与截图核对 |

### 实验文件组织

```text
lab5 分支
├── code/
│   ├── kern/、libs/、user/、tools/、Makefile
│   └── evidence/        构建、评分、程序测试及 GDB 原始记录
└── report/
    ├── report.md        本报告
    ├── prompt.md        四段式提示词汇总
    └── images/          本报告引用的终端截图
```

下文命令均在 `code/` 下执行，编译、测试和调试日志保存在 `code/evidence/`。

## 一、实验目的

1. 从 Lab 4 的内核线程出发，建立用户地址空间并启动第一个 U 态程序。
2. 理解 `ecall`、Trap 入口、系统调用分发和 `sret` 如何连接用户库和内核。
3. 用 `fork`、`exec`、`exit`、`wait`、`yield` 和 `kill` 验证用户进程的完整生命周期。
4. 用写时复制验证页表权限、引用计数、TLB 失效和内核写回之间的一致性，并用双 GDB 对照观察 QEMU 的实现。

## 二、实验环境

| 项目 | 配置 |
| --- | --- |
| 宿主环境 | Ubuntu 22.04.5 LTS，WSL2，x86_64 |
| 编译器 | `riscv64-unknown-elf-gcc` 15.1.0 |
| 模拟器及固件 | QEMU 4.1.1，`virt`，单 hart，默认 128 MiB，OpenSBI v0.4 |
| 调试器 | RISC-V GDB 16.3.90.20250610-git，宿主 GDB 12.1，宿主调试使用带符号的 QEMU 4.1.1 |

本次实验使用的工具版本见原始记录。[版本记录](../code/evidence/versions.txt)

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 2414132-国轩 | Codex（VS Code 插件） | GPT-6 | 辅助迁移前序代码，检查进程复制和 COW 的实现 |
| 2411963-孟子玉 | Claude（VS Code 插件） | DeepSeek-V4-Flash | 辅助分析 Trap 和系统调用，梳理双 GDB 的断点 |
| 2411185-韩东儒 | DeepSeek Harness | DeepSeek-V4-Flash | 辅助分析 ELF 装载和进程回收，整理补充测试结果 |

## 三、实验整体逻辑分析

### 3.1 从内核线程到用户进程

前四次实验依次实现了内核启动、物理页分配、中断处理和内核线程调度。本实验从 Lab 4 的内核线程出发，为用户程序建立地址空间，并通过 `sret` 进入 U 态。用户程序需要内核服务时，用 `ecall` 陷入内核。进程退出时先释放用户地址空间，再由父进程取走退出码并回收剩余资源。

### 3.2 实现顺序

1. 复用前序实验的物理页分配、页表操作和调度代码，为创建进程及装载用户程序准备环境。
2. 补齐 U/S 态 Trap 和系统调用接口。首次进入 U 态与系统调用返回共用同一套寄存器恢复代码。
3. 从内核镜像中的 ELF 数据装载首个用户程序，再实现进程复制、退出、等待和终止。
4. 在逐页复制的基础上实现 COW，测试父子进程的写入是否隔离，并核对进程退出后的空闲页数。

```text
首次启动
  kern_init → proc_init → cpu_idle → schedule → init_main
  init_main 创建 user_main 内核线程
  user_main → kernel_execve → do_execve → load_icode（准备地址空间和 trapframe）
  kernel_execve → forkrets → __trapret → sret → U 态 _start

用户系统调用
  U 态 ecall → __alltraps → trap → exception_handler → syscall
  普通返回 → __trapret → sret
  进程退出 → schedule
```

## 四、实验内容与实现

本实验共使用七份提示词，分别用于前序代码衔接、Trap 与系统调用、用户程序装载、进程复制、进程退出与等待、写时复制以及测试与调试。[提示词汇总](./prompt.md)

### 4.1 前序实验衔接（P1，国轩）

`page_init()` 从 DTB 获取物理内存范围，再按内核设定的物理内存管理上限截断。固件、内核和 `Page` 数组所在区域先保留，剩余的完整页交给 Best-Fit。Best-Fit 从空闲块中选择满足请求的最小块，并在释放时合并相邻块。启动页表使用 Sv39 根级的一个 1 GiB 叶子项建立内核直映，`check_boot_pgdir()` 直接验证该大页的物理基址、权限和覆盖范围。

`page_insert()` 和 `page_remove()` 维护 `Page.ref`，更新映射时失效对应的 TLB 项。调度器在就绪进程中轮转，`proc_run()` 先切换 `current` 和 `satp`，再刷新 TLB 并由 `switch_to` 恢复内核上下文。时钟中断续设下一次事件并置 `need_resched`，用户态 Trap 返回前检查该标记。`spin` 用例中的子进程一直忙等，父进程仍能在时钟中断触发调度后重新获得 CPU。[物理页和映射](../code/kern/mm/pmm.c) · [调度](../code/kern/schedule/sched.c) · [P1 提示词](./prompt.md#p1-前序实验代码迁移)

### 4.2 功能模块一：Trap 与系统调用（P2，孟子玉）

用户库把调用号放进 `a0`，把参数放进 `a1` 到 `a5`。从 U 态陷入时，`SAVE_ALL` 交换 `sp` 和 `sscratch`，换到内核栈。用户栈指针从 `sscratch` 取出后存入 trapframe 的 `x2` 槽位，取值的指令同时清零 `sscratch`。因此，从 S 态再次陷入时可以沿用当前内核栈。返回 U 态前，恢复代码把内核栈顶写回 `sscratch`，供下次 Trap 使用。返回 S 态时保持 `sscratch` 为零。

`exception_handler()` 将 U 态 `ecall` 的 `epc` 加 4，避免再次执行同一条指令。`syscall()` 读取 `current->tf`，验证编号及表项，分发给 `sys_*` 并把结果写回 `a0`。非法编号返回 `-E_INVAL`。涉及用户指针的调用在读写之前检查 VMA、PTE 和访问方向。COW 写缺页处理成功后，CPU 会重试触发缺页的写指令。无法处理的用户异常会使当前进程退出。

逐字符调用 `putc` 时，时钟抢占可能让两个进程的输出混在同一行。我们保留 `putc` 接口，并让 `cprintf` 改用 `SYS_console_write`，每次最多提交 256 字节。内核先检查缓冲区是否可读，再连续输出这一块。较长的输出仍可能在块之间交错。[Trap 汇编](../code/kern/trap/trapentry.S) · [异常分发](../code/kern/trap/trap.c) · [系统调用](../code/kern/syscall/syscall.c) · [P2 提示词](./prompt.md#p2-trap-和系统调用)

### 4.3 功能模块二：首个用户进程与 ELF 装载（P3，韩东儒）

`proc_init()` 建立 PID 0 的 `idleproc` 和 PID 1 的 `initproc`。后者创建运行 `user_main` 的内核线程。默认启动 `exit`，可用 `make build-<程序名>` 切换要运行的用户程序。构建时用户 ELF 以二进制数据链接进内核，通过 `_binary_obj___user_*_out_start` 等符号定位。QEMU 加载内核镜像时，这些字节随镜像一起进入物理内存。`load_icode()` 再按 `PT_LOAD` 指定的地址和权限，把程序段装入新进程。由于本实验尚未实现文件系统，内核直接读取镜像中的 ELF。通常的操作系统会从文件系统打开可执行文件，并可在首次访问时按需装入相应页面。

`load_icode()` 校验 ELF 类型、程序头、文件范围及可执行入口，按段设置权限，把文件字节复制到页中，清零 BSS，并为栈底留下一个未映射的保护页。用户态 `exec` 提供的 ELF 数据可能位于旧映像中，因此先在旧地址空间可用时完成加载。加载成功后，内核切换到新页表并释放旧 `mm`。加载失败时，内核撤销临时映射，原程序仍可继续执行。

首次启动用户程序时，CPU 仍在 S 态，手头没有从 U 态进入 Trap 时保存的现场。内核先构造 trapframe，再调用 `forkrets()`，复用已有的 Trap 返回代码。帧中将 `epc` 设为 ELF 入口，`sp` 设为 `USTACKTOP`。`sret` 根据 `SPP=0` 返回 U 态，并用 `SPIE=1` 恢复 `SIE`。[装载与首次返回](../code/kern/process/proc.c) · [用户 exec 测试](../code/user/execcheck.c) · [P3 提示词](./prompt.md#p3-启动与执行用户程序)

### 4.4 功能模块三：复制用户进程（P4，国轩）

`do_fork()` 为子进程准备 PCB、内核栈和地址空间，并在内核栈顶构造 trapframe。资源齐备后，内核在关中断的状态下分配 PID，将子进程加入哈希表和进程树，然后唤醒子进程。用户态调用 `fork` 时，父进程的 `a0` 由系统调用分发器写成子进程的 PID，子进程的 `a0` 在构造 trapframe 时置为 0。两者都从 `ecall` 的下一条用户指令继续执行。创建失败时，内核释放此前为子进程分配的资源。

内核线程没有用户 `mm`。指定 `CLONE_VM` 时，`copy_mm()` 让两个进程共享同一个 `mm`，并增加引用计数。普通 `fork` 由 `dup_mmap()` 逐 VMA 建立子进程的虚拟区间，再由 `copy_range()` 处理实际映射。默认采用 COW，定义 `LAB5_EAGER_FORK` 时，可用同一测试对照逐页复制路径。[进程复制](../code/kern/process/proc.c) · [VMA 复制](../code/kern/mm/vmm.c) · [页复制](../code/kern/mm/pmm.c) · [P4 提示词](./prompt.md#p4-复制用户进程)

### 4.5 功能模块四：退出、等待、让出与终止（P5，韩东儒）

`do_exit()` 切回启动页表，减少旧 `mm` 的引用计数。计数降为零时，内核回收该地址空间的用户页和页表。进程随后成为 `ZOMBIE` 并记录退出码，同时唤醒等待子进程的父进程，把遗留子进程交给 `initproc`。

`do_wait()` 接收正 PID 时等待指定子进程，接收 0 时等待任一子进程。如果没有符合条件的僵尸子进程，但还有子进程可等，父进程便设置 `WT_CHILD` 并睡眠。目标成为僵尸后，父进程先检查和写回退出码，再从进程树和哈希表摘除对象并释放内核栈及 PCB。如果写回地址无效，父进程可以换一个有效地址再次调用 `waitpid()`，此时仍能取得子进程的退出码。`do_yield()` 设置 `need_resched`，用户态系统调用返回前检查该标记并调度。`do_kill()` 设置目标的 `PF_EXITING`。如果目标正在可中断地等待，会先被唤醒，再在恢复等待或返回 U 态前退出。最终 `initproc` 核对进程链表和空闲页数，再请求关机。[进程管理](../code/kern/process/proc.c) · [P5 提示词](./prompt.md#p5-退出等待让出与终止)

### 4.6 扩展练习：写时复制（P6，国轩）

普通 `fork` 先共享父进程的物理页。对原本可写的页，内核临时撤销写权限，用 `PTE_COW` 标记这类映射。后续写入根据页的引用计数决定是否复制。

| 当前状态 | 事件与条件 | 页表和引用变化 |
| --- | --- | --- |
| 私有可写 | 普通 `fork` | 父子映射同一物理页，清 `PTE_W`、置 `PTE_COW`，增加页引用并失效父映射的 TLB |
| 共享 COW，`ref > 1` | 用户写入触发缺页，或内核向用户地址写回 | 先检查 VMA 可写和 PTE 的 COW 标记。复制一页，写入者得到私有可写映射，原页减引用 |
| COW，`ref = 1` | 唯一持有该页的进程写入 | 原地恢复 `PTE_W`，清 `PTE_COW`，刷新 TLB |
| 原本只读 | `fork` 或尝试写入 | `fork` 可共享页而保持只读。写入校验失败，映射和权限保持原样 |
| 任一映射 | 退出或解除映射 | 清除映射，减引用，引用计数降为零时释放物理页 |

分配新页失败时保留原映射。复制地址空间若在中途失败，回收子进程已建立的映射。父进程中已经标记为 COW 的页可继续使用。若回收子进程映射后只剩一个引用，下一次写入时便可原地恢复写权限。

写时复制还需要处理来自内核的写入。以 `waitpid` 为例，内核在关中断的状态下通过 `copy_to_user()` 写回退出码。它先检查 VMA 和 PTE，再根据引用计数处理 COW。针对 Dirty COW 提出的权限问题，我们在单 hart 的 uCore 上用两个用例检查这条写回路径。目标是只读代码页时，系统调用返回错误。目标是父子进程共享的可写数据页时，另一个进程仍读到原值。[COW 实现](../code/kern/mm/vmm.c) · [回归用例](../code/user/cowcheck.c) · [P6 提示词](./prompt.md#p6-写时复制扩展)

### 4.7 实现中遇到的问题

| 现象 | 原因与解决办法 | 提示词中补充的约束 |
| --- | --- | --- |
| GCC 15 拒绝编译 SLOB 的 `kva2page(kva)` | 框架传入整数地址，形参为 `void *`。补全地址转换 | 迁移时按当前工具链和函数签名编译验证 |
| 初版 `divzero` 输出 `value is 0.` | C 整数除零属于未定义行为。改用实际 RV64 `div` 指令来观察硬件定义的 `-1` | 测试应直接执行被验证的指令，避免 C 层优化改变语义 |
| `forktree` 结束后空闲页断言失败 | 进程已回收，SLOB 仍缓存完全空闲的页。核对前先归还 SLOB 中完整空闲页 | 区分空闲缓存与仍被占用的页 |
| 复跑评分时 `forktest` 偶发缺少 `I am child 31` | 串口日志显示进程和内存回收检查通过，但两条输出交错，评分脚本无法匹配完整的一行。将短消息放在一次系统调用内输出 | 短消息需要一次提交，兼顾抢占和完整输出 |
| 双 GDB 初次读取 U 态 `sstatus` 失败 | QEMU 4.1.1 的客户机 GDB 接口在该状态下无法读出所请求的 CSR。客户机 GDB 取 PC 和通用寄存器，特权级和关键 CSR 由宿主机相应停点核对 | 用客户机 GDB 检查指令和通用寄存器，用宿主 GDB 观察特权级与关键 CSR |

发生输出交错时，`forktest pass.` 和 `init check memory pass.` 仍在日志中，缺失的是一行完整的 `I am child 31`。[初次评分日志](../code/evidence/grade-initial-output-interleaved.log) · [穿插的原始串口输出](../code/evidence/forktest-initial-output-interleaved.log)

## 五、测试与验证

### 5.1 编译与正常启动

```bash
make clean
make -j8
make qemu
```

启动后，`kernel_execve` 装入默认程序 `exit`。终端输出 `waitpid 3 ok.` 和 `exit pass.`，说明父进程成功取得子进程的退出码。所有用户进程退出后，内核检查进程链表和空闲页数并正常关机。编译时 `testbss.c` 有一条数组越界警告，因为该用例故意写到 BSS 数组的边界之外。[构建日志](../code/evidence/build.log) · [启动日志](../code/evidence/qemu-exit.log)

![QEMU 启动与默认用户程序运行结果](./images/boot.png)

### 5.2 官方评分

修正输出交错后，两次运行 `make grade` 均得 **130/130**。13 个用户用例的结果检查和框架输出检查全部通过。[评分日志](../code/evidence/grade.log) · [复测日志](../code/evidence/grade-repeat.log)

![终端截图，官方评分全部通过](./images/grade.png)

### 5.3 补充测试与 COW 调试

| 用例 | 实测结果 |
| --- | --- |
| `execcheck` | 无效地址和截断 ELF 返回错误，旧映像可继续执行。合法 ELF 替换后由父进程收到退出码 73 |
| `waitkill` | 一个子进程先终止正在等待的父进程，再终止另一个正在忙等的子进程 |
| `forktree` | 进程树运行到第四层。父进程提前退出后，遗留的子进程由 `initproc` 接管并回收，空闲页检查通过 |
| `cowcheck` | 父进程或子进程写入后，另一方仍读到原值。内核写回退出码时也保持这种隔离，并拒绝写入代码页。逐页复制模式下同一用例通过 |

```bash
make build-cowcheck && make qemu
make build-execcheck && make qemu
make build-waitkill && make qemu
make build-forktree && make qemu
```

在逐页复制的对照中，编译时定义 `LAB5_EAGER_FORK`，再运行同一个 `cowcheck`。两种模式都通过了数据断言和空闲页检查。

默认 COW 模式下，GDB 记录到 PID 2 第一次因写入 `0x802000` 触发缺页时，映射的页号是 `0x804cb`，引用计数为 2，内核需要分配新页。后来同一虚拟地址再次触发写缺页时，页号已经变为 `0x805d4`，该页只剩一个引用，所以可以直接恢复写权限。写回退出码时，内核也经 `copy_to_user()` 处理了 `0x801000` 上引用计数为 2 的 COW 页。[COW 原始记录](../code/evidence/cow/guest-gdb.log) · [对照运行](../code/evidence/qemu-eager.log)

![终端截图，补充用例通过](./images/extra.png)

![终端截图，COW 引用计数和内核写回观测](./images/cow.png)

### 5.4 双 GDB 观察 `ecall` 和 `sret`（P7，孟子玉）

客户机 GDB 跟踪 `exit` 程序中一次 `fork` 的陷入与返回，宿主 GDB 同时跟踪 QEMU 4.1.1 的对应处理函数。客户机 GDB 加载 `bin/kernel` 后，再用 `add-symbol-file obj/__user_exit.out` 加载用户程序符号。我们从反汇编中确定 `ecall` 和 `sret` 的实际地址，在客户机侧核对寄存器，在宿主侧查看翻译函数和运行时调用栈。

| 停点 | 实测寄存器或行为 |
| --- | --- |
| U 态 `sys_fork` 即将执行 `ecall` | `pc=0x800160`，`a0=2`，对应 `SYS_fork` |
| 进入 S 态 Trap | `scause=8`，`sepc=0x800160`。QEMU 将 PC 指向 `stvec=0xffffffffc0200ca0` |
| 内核分发 | 调用号仍为 2，trapframe 中的 `epc` 已更新为 `0x800164` |
| `sret` 前后 | 执行 `sret` 前 `sepc=0x800164`，返回 U 态后 `pc=0x800164`、`a0=3`，父进程收到子 PID |

宿主日志中的 `trans_ecall` 和 `trans_sret` 是 TCG 翻译时的停点。用户程序第一次运行前，内核已执行过 `sret`，因此截图中的 `trans_sret` 先出现。跟踪这次 `fork` 时，`code_gen_buffer` 中的宿主机代码先调用 `helper_raise_exception`。随后 `riscv_cpu_do_interrupt` 根据异常委托位处理原因 8，写入 `scause`、`sepc` 和状态位，再切到 S 态。返回时，`helper_sret` 读取 `SPP`，将特权级由 1（S 态）改回 0（U 态）。

Lab 2 的页表追踪也发生在 QEMU 的 TCG 执行环境里。普通访存可以走软 TLB 快速路径，未命中时才查页表。本次的 `ecall` 和 `sret` 也经过 TCG，但我们观察的是生成代码如何调用 QEMU 的异常和返回处理函数。[客户机 GDB 日志](../code/evidence/debug/guest-gdb.log) · [宿主机 GDB 日志](../code/evidence/debug/host-gdb.log) · [P7 提示词](./prompt.md#p7-评分补充用例与双-gdb)

![终端截图，客户机 GDB 中的系统调用路径](./images/guest.png)

![终端截图，宿主机 GDB 中的 TCG 翻译及特权切换](./images/host.png)

重跑时，从 `code/` 执行 `python3 evidence/debug/trace-syscall.py`。环境变量 `QEMU_BUILD_ROOT` 指向调试环境的根目录，其中应有 `qemu-4.1.1/` 源码目录和 `build-4.1.1-debug/` 构建目录。[调试脚本](../code/evidence/debug/trace-syscall.py)

## 六、实验总结与收获

### 对操作系统的理解

做完这次实验，我们对“一个进程正在运行”有了更具体的认识。一段程序装进内存以后，CPU 还要知道用哪张页表、从哪里执行、用哪个栈、以什么特权级运行。首次启动用户程序时，这些条件都由内核准备。调试普通系统调用时，我们又看到其中一部分状态由硬件记录，剩下的由内核入口代码保存。把首次启动和一次正常的系统调用返回放在一起看，才能理解为什么它们可以共用一套恢复代码。

我们以前说“子进程退出后由父进程回收”，容易把退出和回收当成一件事。做完 `exit` 和 `wait` 才发现，子进程已经不能继续运行时，父进程可能还没来取退出码，所以内核需要保留这份信息。COW 也有类似的资源归属问题。对于一张共享的物理页，退出的进程撤销自己的映射，其他进程仍然可以使用这张页。进程状态说明执行是否结束，引用计数说明资源是否还有使用者。

### AI 协作开发的经验

这次我们发现，给 AI 说明失败后应该留下什么，比单列要实现的函数更有帮助。比如 `waitpid` 写回退出码失败时，子进程的退出记录还应该保留，父进程换一个有效地址就能重试。把这种情况写成用例，才有办法检验生成的代码有没有按正确的顺序改状态和释放资源。

检查 COW 时，父子进程各自读到了正确的值，但这个结果在逐页复制模式下也能得到。我们又用 GDB 查看缺页时的物理页号和引用计数，才确认默认模式确实共享过页面，并且走过复制新页和原地恢复写权限两条路径。这次以后，我们会先想清楚测试能证明什么，再用它判断 AI 给出的实现。


## 七、答辩补充问题

### 7.1 COW 实现后，第一次写入时的处理逻辑在代码的什么位置？

主要涉及 `kern/trap/trap.c` 中的 `exception_handler()`（第 114～118 行）和 `kern/mm/vmm.c` 中的 `resolve_cow()`（第 242～275 行）。

在 `fork` 时，`kern/mm/pmm.c` 中的 `copy_range()` 会让父子进程共享原来的物理页，并将原本可写的页面清除 `PTE_W`、设置 `PTE_COW`。这样读操作可以正常进行，但父子进程中的任意一方第一次尝试写入该共享页时，就会触发写缺页异常。

`exception_handler()` 判断异常类型为 `CAUSE_STORE_PAGE_FAULT` 后，将当前进程的 `mm` 和 `tf->tval`（发生异常的虚拟地址）传给 `resolve_cow()`。该函数先检查对应的虚拟内存区域是否允许写入，以及页表项是否满足 COW 的条件，然后根据物理页的引用计数分两种情况处理：

- 如果引用计数大于 1，就申请一个新的物理页，通过 `memcpy()` 复制原页的内容，再通过 `page_insert()` 将当前进程的虚拟地址映射到新页，恢复写权限，同时减少原页的引用计数。另一个进程仍然使用原来的物理页。
- 如果引用计数等于 1，说明已经没有其他映射共享这个物理页，不需要再复制，直接清除 `PTE_COW`、恢复 `PTE_W` 并刷新 TLB 即可。

处理成功后，异常处理函数直接返回，不修改 `epc`，因此 CPU 返回用户态后会重新执行刚才失败的写指令，此时页面已经可写，写入就能正常完成。这与系统调用处理时将 `epc` 加 4 的做法不同。

### 7.2 双 GDB 调试时，为什么知道 `0x800160` 是 `ecall` 的地址？

我们调试的是 `exit` 用户程序中的 `fork()` 系统调用。查看 `user/libs/syscall.c` 可以发现，`sys_fork()` 最终会通过 `syscall()` 中的内联汇编执行 `ecall`。由于这里的 `syscall()` 被内联到了 `sys_fork()` 中，所以可以在编译完成后直接对用户程序的 ELF 文件进行反汇编，找到 `sys_fork` 中的 `ecall` 指令。项目中的 `evidence/debug/trace-syscall.py` 也是通过这种方法获取地址的，使用的命令为：

```bash
riscv64-unknown-elf-objdump -d --disassemble=sys_fork obj/__user_exit.out
```

这样就能在实际运行之前确定本次编译得到的 `ecall` 地址为 `0x800160`。这个地址不是固定的，如果源码或编译选项发生变化，需要重新反汇编确认。

在实际演示中，我们先在客户机 GDB 中通过 `add-symbol-file obj/__user_exit.out` 加载用户程序的符号表，再使用 `thbreak *0x800160` 设置临时硬件断点。停下来后执行 `x/i $pc`，得到：

```text
=> 0x800160 <sys_fork+12>:      ecall
```

此时 `a0` 的值为 2，对应 `SYS_fork`，进一步确认了这是我们要观察的那一次系统调用。宿主机 GDB 因此可以提前在 `helper_raise_exception` 中设置条件断点，要求 `exception == 8 && env->pc == 0x800160`，避免被其他异常或系统调用干扰。由于 `ecall` 指令占 4 字节，正常处理完毕后的返回地址就是 `0x800164`，这也是后面设置 `sret` 条件断点时使用的地址。
