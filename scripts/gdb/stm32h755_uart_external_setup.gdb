set confirm off
set pagination off
set mem inaccessible-by-default off
monitor arm semihosting disable
monitor reset halt
load
compare-sections
monitor resume
shell sleep 1
monitor halt
if g_external.magic != 0x55415258 || g_external.ready != 1 || g_external.error != 0
  print g_external
  printf "RESULT: FAIL\n"
  quit 1
end
printf "RESULT: PASS\n"
monitor resume
detach
quit
