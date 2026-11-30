set pagination off
set confirm off
set remotetimeout 5
file bin/kernel
add-symbol-file obj/__user_cowcheck.out
target remote 127.0.0.1:12541
hbreak *resolve_cow if ($a1 & ~0xfff) == 0x801000 || ($a1 & ~0xfff) == 0x802000
commands
  silent
  set $va = (unsigned long)$a1
  set $dir = ((struct mm_struct *)$a0)->pgdir
  set $offset = (unsigned long)0xffffffff40000000
  set $middle = (pde_t *)(($dir[($va >> 30) & 511] >> 10) * 4096 + $offset)
  set $leaf = (pte_t *)(($middle[($va >> 21) & 511] >> 10) * 4096 + $offset)
  set $pte = $leaf[($va >> 12) & 511]
  printf "COW pid=%d va=%#lx pte=%#lx ppn=%#lx refs=%d\n", current->pid, $va, $pte, $pte >> 10, (pages + (($pte >> 10) - nbase))->ref
  bt 3
  continue
end
hbreak kern/process/proc.c:795
continue
echo USER TESTS RETIRED\n
detach
