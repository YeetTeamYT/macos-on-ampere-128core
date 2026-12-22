// SPDX-License-Identifier: MIT
#pragma once
/* What the bare-metal test programs for QEMU's arm64 virt machine (highmem=off) share: start-up with the MMU on, the
 * serial port, time, exit, and the igb card's config space. */
#include "i210.hpp"

using namespace ravyn;

extern "C" void *memcpy(void *d, const void *s, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<volatile uint8_t *>(d)[i] = static_cast<const uint8_t *>(s)[i];
    return d;
}
extern "C" void *memset(void *d, int c, size_t n) {
    for (size_t i = 0; i < n; ++i) static_cast<volatile uint8_t *>(d)[i] = static_cast<uint8_t>(c);
    return d;
}

namespace {

/* virt with highmem=off: PL011, ECAM, and the start of the PCI memory window */
constexpr uintptr_t kUart = 0x09000000u, kEcam = 0x3F000000u, kWindow = 0x10000000u;

volatile uint32_t &reg(uintptr_t a) { return *reinterpret_cast<volatile uint32_t *>(a); }

void print(const char *s) {
    for (; *s; ++s) reg(kUart) = static_cast<uint8_t>(*s);
}
void print_hex(uint32_t v) {
    for (int i = 28; i >= 0; i -= 4) reg(kUart) = static_cast<uint8_t>("0123456789abcdef"[v >> i & 15u]);
}

[[noreturn]] void finish(const char *what, uint32_t value = 0) {
    print(what);
    print(" ");
    print_hex(value);
    print("\n");
    __asm__ volatile("mov x0, %0\n hvc #0" ::"r"(0x84000008ull) : "x0"); /* PSCI SYSTEM_OFF */
    for (;;) {}
}

uint64_t micros() {
    uint64_t t, f;
    __asm__ volatile("isb\n mrs %0, cntvct_el0\n mrs %1, cntfrq_el0" : "=r"(t), "=r"(f));
    return t * 1000000u / f;
}

/* Finds the igb card on bus 0 and gives BAR 0 the start of the window. Returns its config space's address. */
uintptr_t open_igb() {
    for (uint32_t slot = 0; slot < 32u; ++slot) {
        const uintptr_t cfg = kEcam + (slot << 15);
        if (reg(cfg) != i210::kId) continue;
        reg(cfg + 0x10u) = kWindow;
        return cfg;
    }
    finish("FAIL no igb card");
}

} // namespace

extern "C" [[noreturn]] void test_main();
extern "C" [[noreturn]] void fault(uint64_t esr, uint64_t elr) {
    print("FAIL exception at ");
    print_hex(static_cast<uint32_t>(elr));
    finish(", ESR", static_cast<uint32_t>(esr));
}

/* Identity map, 1 GiB blocks: devices in the first, RAM in the second, cached so that unaligned access works */
extern "C" {
extern const uint64_t boot_table[512];
alignas(4096) const uint64_t boot_table[512] = {0x0060000000000401ull, 0x40000705ull};
}

__asm__(".section .text.start,\"ax\"\n.globl _start\n_start:\n"
        "  ldr x0, =vectors\n  msr vbar_el1, x0\n"
        "  mov x0, #0xff00\n  msr mair_el1, x0\n" /* 0 device, 1 normal */
        "  ldr x0, =0x200803519\n  msr tcr_el1, x0\n"
        "  ldr x0, =boot_table\n  msr ttbr0_el1, x0\n  isb\n  tlbi vmalle1\n  dsb sy\n"
        "  mrs x0, sctlr_el1\n  mov x1, #0x1005\n  orr x0, x0, x1\n  bic x0, x0, #2\n  msr sctlr_el1, x0\n  isb\n"
        "  ldr x0, =stack_top\n  mov sp, x0\n  b test_main\n"
        ".balign 2048\nvectors:\n.rept 16\n.balign 128\n  mrs x0, esr_el1\n  mrs x1, elr_el1\n  b fault\n.endr\n"
        ".bss\n.balign 16\n  .skip 65536\nstack_top:\n.text\n");
