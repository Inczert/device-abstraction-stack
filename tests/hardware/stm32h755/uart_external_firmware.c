// SPDX-License-Identifier: Apache-2.0
/* CM7-only external TTL qualification, never linked into production. */
#include <das/board_resources.h>
#include <das/clock.h>
#include <das/time.h>
#include <das/uart.h>
#include "stm32h755xx.h"
#include <stdint.h>
#include <stddef.h>

#define RX_SIZE 256u
#define LOAD_SIZE 32768u
#define OVERFLOW_SIZE 384u
#define RECOVERY_SIZE 512u
#define TX_SIZE 4096u
#define TIMEOUT_MS 15000u

static das_uart_t uart;
static uint8_t storage[RX_SIZE];

typedef struct {
    uint32_t magic, ready, complete, error, core_hz, baud;
    uint32_t rx_checked, tx_sent, overflow_stored, overflow_dropped;
    uint32_t recovery_checked, after_error_checked, hardware_errors, peak_sample;
    uint32_t load_ms, load_irq_calls, load_irq_cycles, load_irq_max;
    uint32_t load_stored, load_dropped, load_errors, load_remaining;
    uint32_t load_fg_cycles, load_fg_max;
    uint32_t load_stack_sample_bytes;
} external_evidence_t;
volatile external_evidence_t g_external = {.magic = UINT32_C(0x55415258)};
static volatile uint32_t irq_calls, irq_cycles, irq_max, irq_min_msp;
extern uint8_t __StackTop, __StackLimit;
static uint32_t fg_min_msp;

/* Explicit fixture-only override: forward every event to the real DAS
 * backend. Measured interval excludes exception entry/exit and includes
 * instrumentation overhead and any higher-priority preemption. */
extern void das_stm32h755_uart1_rx_service(void);
void USART1_IRQHandler(void) {
    const uint32_t begin = DWT->CYCCNT;
    const uint32_t msp = __get_MSP();
    if (msp < irq_min_msp) irq_min_msp = msp;
    das_stm32h755_uart1_rx_service();
    const uint32_t elapsed = DWT->CYCCNT - begin;
    ++irq_calls;
    irq_cycles += elapsed;
    if (elapsed > irq_max) irq_max = elapsed;
}

static void fail(uint32_t code) {
    g_external.error = code;
    for (;;) { __NOP(); }
}
void HardFault_Handler(void) { fail(0xdead); }

static void check(das_result_t result, uint32_t code) {
    if (result != DAS_OK) fail(code);
}

static uint8_t pattern(uint32_t i, uint32_t seed) {
    return (uint8_t)((i * 73u) ^ (i >> 8u) ^ (i >> 16u) ^ seed);
}

static das_uart_rx_stats_t stats(void) {
    das_uart_rx_stats_t s;
    check(das_uart_rx_buffer_stats(uart, &s), 2u);
    return s;
}

static void send_bytes(uint32_t count, uint32_t seed, int patterned) {
    const uint32_t start = das_time_now_ms();
    for (uint32_t i = 0; i < count;) {
        const uint8_t b = patterned ? pattern(i, seed) : (uint8_t)seed;
        size_t n = 0;
        check(das_uart_try_write(uart, &b, 1u, &n), 3u);
        i += (uint32_t)n;
        if (patterned) g_external.tx_sent = i;
        if (das_time_elapsed_ms(start) >= TIMEOUT_MS) fail(4u);
    }
    /* No unbounded flush: host receipt proves final physical shift-out. */
}

static void ack(uint8_t b) { send_bytes(1u, b, 0); }

static void receive(uint32_t count, uint32_t seed,
                    volatile uint32_t* checked, int measure) {
    const uint32_t start = das_time_now_ms();
    uint8_t data[64];
    *checked = 0u;
    while (*checked < count) {
        const uint32_t begin = DWT->CYCCNT;
        if (measure) {
            const uint32_t msp = __get_MSP();
            if (msp < fg_min_msp) fg_min_msp = msp;
        }
        const das_uart_rx_stats_t s = stats();
        if (measure && s.bytes_available > g_external.peak_sample)
            g_external.peak_sample = (uint32_t)s.bytes_available;
        size_t limit = count - *checked;
        if (limit > sizeof(data)) limit = sizeof(data);
        size_t n = 0;
        check(das_uart_rx_buffer_read(uart, data, limit, &n), 5u);
        for (size_t j = 0; j < n; ++j) {
            if (data[j] != pattern(*checked, seed)) fail(6u);
            ++*checked;
        }
        if (measure) {
            const uint32_t cost = DWT->CYCCNT - begin;
            g_external.load_fg_cycles += cost;
            if (cost > g_external.load_fg_max) g_external.load_fg_max = cost;
        }
        if (das_time_elapsed_ms(start) >= TIMEOUT_MS) fail(7u);
        if (n == 0u) __WFI(); /* SysTick also guarantees a bounded wake. */
    }
}

static void restart_ring(void) {
    check(das_uart_rx_buffer_stop(uart), 8u);
    check(das_uart_rx_buffer_start(uart, storage, sizeof(storage)), 9u);
}

int main(void) {
    check(das_clock_set_frequency(400000000u), 10u);
    uint32_t hz = 0u, baud = 0u;
    check(das_clock_get_core_frequency(&hz), 11u);
    g_external.core_hz = hz;
    if (hz != 400000000u) fail(12u);
    check(das_time_init(), 13u);
    const das_uart_config_t cfg = {
        .baud_rate = 115200u, .data_bits = DAS_UART_DATA_BITS_8,
        .parity = DAS_UART_PARITY_NONE, .stop_bits = DAS_UART_STOP_BITS_1
    };
    check(das_board_uart_init(DAS_BOARD_UART_ARDUINO, &cfg, &uart), 14u);
    check(das_uart_get_baud_rate(uart, &baud), 15u);
    g_external.baud = baud;
    if (baud < 112896u || baud > 117504u) fail(16u);
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    for (volatile uint32_t i = 0u; i < 128u; ++i) __NOP();
    if (DWT->CYCCNT == 0u) fail(17u);
    check(das_uart_rx_buffer_start(uart, storage, sizeof(storage)), 18u);
    g_external.ready = 1u;
    uint32_t sync = 0u;
    receive(1u, 0xa1u, &sync, 0);
    restart_ring();
    irq_calls = irq_cycles = irq_max = 0u;
    irq_min_msp = fg_min_msp = UINT32_MAX;
    const uint32_t begin = das_time_now_ms();
    ack(0xa1u);
    receive(LOAD_SIZE, 0x31u, &g_external.rx_checked, 1);
    das_uart_rx_stats_t s = stats();
    g_external.load_ms = das_time_elapsed_ms(begin);
    g_external.load_irq_calls = irq_calls;
    g_external.load_irq_cycles = irq_cycles;
    g_external.load_irq_max = irq_max;
    const uint32_t min_msp = irq_min_msp < fg_min_msp ? irq_min_msp : fg_min_msp;
    const uint32_t stack_top = (uint32_t)(uintptr_t)&__StackTop;
    if (min_msp >= stack_top || min_msp < (uint32_t)(uintptr_t)&__StackLimit) fail(29u);
    g_external.load_stack_sample_bytes = stack_top - min_msp;
    g_external.load_stored = s.bytes_stored;
    g_external.load_dropped = s.bytes_dropped;
    g_external.load_errors = s.hardware_errors;
    g_external.load_remaining = (uint32_t)s.bytes_available;
    if (s.bytes_stored != LOAD_SIZE || s.bytes_dropped ||
        s.hardware_errors || s.bytes_available ||
        !g_external.load_irq_calls || !g_external.load_irq_cycles ||
        !g_external.load_ms) fail(19u);
    /* 32 KiB at 115200 8N1 requires ~2844 ms on the wire. Reject
     * implausibly fast and overly paced transfers, not just data loss. */
    if (g_external.load_ms < 2700u || g_external.load_ms > 3500u) fail(30u);

    restart_ring();
    ack(0xa2u);
    const uint32_t overflow_start = das_time_now_ms();
    do {
        s = stats();
        if (s.hardware_errors ||
            das_time_elapsed_ms(overflow_start) >= TIMEOUT_MS) fail(20u);
        if (s.bytes_stored + s.bytes_dropped < OVERFLOW_SIZE) __WFI();
    } while (s.bytes_stored + s.bytes_dropped < OVERFLOW_SIZE);
    g_external.overflow_stored = s.bytes_stored;
    g_external.overflow_dropped = s.bytes_dropped;
    if (s.bytes_stored != RX_SIZE || s.bytes_dropped != OVERFLOW_SIZE - RX_SIZE ||
        s.bytes_available != RX_SIZE) fail(21u);
    uint32_t preserved = 0u;
    receive(RX_SIZE, 0x52u, &preserved, 0);
    /* Recover without restarting the ring or resetting the loss counters. */
    ack(0xa3u);
    receive(RECOVERY_SIZE, 0x63u, &g_external.recovery_checked, 0);
    s = stats();
    if (s.bytes_stored != RX_SIZE + RECOVERY_SIZE ||
        s.bytes_dropped != OVERFLOW_SIZE - RX_SIZE || s.hardware_errors ||
        s.bytes_available) fail(22u);

    ack(0xa4u);
    const uint32_t error_start = das_time_now_ms();
    do {
        s = stats();
        if (das_time_elapsed_ms(error_start) >= TIMEOUT_MS) fail(23u);
        if (!s.hardware_errors) __WFI();
    } while (!s.hardware_errors);
    /* Host holds BREAK for 30 ms, then releases it. Allow 150 ms quiet
     * settling before draining any residual data; do not reset the ring. */
    check(das_delay_ms(150u), 24u);
    uint8_t discard[64];
    size_t n = 0;
    do {
        check(das_uart_rx_buffer_read(uart, discard, sizeof(discard), &n), 25u);
    } while (n != 0u && das_time_elapsed_ms(error_start) < TIMEOUT_MS);
    if (n != 0u) fail(26u);
    s = stats();
    g_external.hardware_errors = s.hardware_errors;
    const uint32_t dropped = s.bytes_dropped, stored = s.bytes_stored;
    ack(0xa5u);
    receive(RECOVERY_SIZE, 0x74u, &g_external.after_error_checked, 0);
    s = stats();
    if (s.hardware_errors != g_external.hardware_errors ||
        s.bytes_dropped != dropped || s.bytes_stored - stored != RECOVERY_SIZE ||
        s.bytes_available) fail(27u);
    ack(0xa6u);
    send_bytes(TX_SIZE, 0x85u, 1);
    check(das_uart_rx_buffer_stop(uart), 28u);
    g_external.complete = 1u;
    for (;;) { __WFI(); }
}
