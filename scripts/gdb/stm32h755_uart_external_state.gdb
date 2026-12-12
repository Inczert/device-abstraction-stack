set confirm off
set pagination off
set mem inaccessible-by-default off
monitor halt
print g_external
if g_external.magic == 0x55415258 && g_external.complete == 1 && g_external.error == 0 && g_external.rx_checked == 32768 && g_external.tx_sent == 4096 && g_external.overflow_stored == 256 && g_external.overflow_dropped == 128 && g_external.recovery_checked == 512 && g_external.after_error_checked == 512 && g_external.hardware_errors > 0 && g_external.load_irq_calls > 0 && g_external.load_irq_cycles > 0 && g_external.load_irq_max > 0 && g_external.load_fg_cycles > 0 && g_external.load_stack_sample_bytes > 0 && g_external.load_ms >= 2700 && g_external.load_ms <= 3500 && g_external.load_stored == 32768 && g_external.load_dropped == 0 && g_external.load_errors == 0 && g_external.load_remaining == 0
  printf "RESULT: PASS\n"
else
  printf "RESULT: FAIL\n"
  quit 1
end
monitor reset halt
detach
quit
