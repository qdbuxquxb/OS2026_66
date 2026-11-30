set pagination off
set confirm off
break trans_ecall if ctx->base.pc_next == 0x800160
commands
  silent
  printf "TCG trans_ecall guest_pc=%#lx\n", ctx->base.pc_next
  bt 3
  continue
end
break trans_sret if ctx->base.pc_next == 0xffffffffc0200d70
commands
  silent
  printf "TCG trans_sret guest_pc=%#lx\n", ctx->base.pc_next
  disable 2
  continue
end
break helper_raise_exception if exception == 8 && env->pc == 0x800160
commands
  silent
  printf "ecall helper exception=%u priv=%u pc=%#lx a0=%lu\n", exception, env->priv, env->pc, env->gpr[10]
  bt 3
  continue
end
break cpu_helper.c:555 if env->pc == 0x800160 && cause == 8
commands
  silent
  printf "S trap branch cause=%lu priv=%u stvec=%#lx medeleg=%#lx\n", cause, env->priv, env->stvec, env->medeleg
  continue
end
break cpu_helper.c:566 if env->sepc == 0x800160
commands
  silent
  printf "S trap pending mode switch scause=%#lx sepc=%#lx target_pc=%#lx\n", env->scause, env->sepc, env->pc
  continue
end
break helper_sret if env->sepc == 0x800164 && env->gpr[10] == 3
commands
  silent
  printf "sret helper priv=%u sepc=%#lx status=%#lx a0=%lu\n", env->priv, env->sepc, env->mstatus, env->gpr[10]
  bt 3
  continue
end
break op_helper.c:101 if env->sepc == 0x800164 && env->gpr[10] == 3
commands
  silent
  printf "sret finished priv=%u retpc=%#lx status=%#lx\n", env->priv, retpc, env->mstatus
  continue
end
run
