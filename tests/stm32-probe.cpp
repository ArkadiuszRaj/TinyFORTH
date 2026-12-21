// Minimal link-only fixture. This is not a board startup file.
#if defined(PROBE_STARTUP)
using Fn = void (*)();
extern "C" {
extern unsigned data_start[], data_end[], data_load[], bss_start[], bss_end[];
extern Fn init_array_start[], init_array_end[];
extern unsigned stack_top;
void Reset_Handler();
bool tinyforth_probe();
__attribute__((section(".vectors"), used))
const __UINTPTR_TYPE__ vectors[] = {
    reinterpret_cast<__UINTPTR_TYPE__>(&stack_top),
    reinterpret_cast<__UINTPTR_TYPE__>(&Reset_Handler)
};
volatile unsigned probe_result;
void Reset_Handler() {
    for (auto *dst = data_start, *src = data_load; dst != data_end;)
        *dst++ = *src++;
    for (auto *dst = bss_start; dst != bss_end;)
        *dst++ = 0;
    for (auto *fn = init_array_start; fn != init_array_end; ++fn)
        (*fn)();
    probe_result = tinyforth_probe() ? 0x602D : 0xBAD;
    for (;;) asm volatile("wfi");
}
}
#elif defined(PROBE_BASELINE)
extern "C" bool tinyforth_probe() { return true; }
#else
#include "TinyForth.hpp"
using Forth = TinyForth<>;
static Forth forth;
static constexpr char core[] =
#include "core.inc"
;
static constexpr char workload[] = "5 QUAD 6 SQUARE";

static bool execute(Forth::View text) {
    if (!forth.start(text)) return false;
    while (forth.status() == Forth::Status::Running)
        forth.step(1);
    return forth.status() == Forth::Status::Done;
}

extern "C" bool tinyforth_probe() {
    Forth::Cell n = 0;
    return execute({core, sizeof(core) - 1})
        && execute({workload, sizeof(workload) - 1})
        && forth.pop(n) && n == 36
        && forth.pop(n) && n == 625
        && forth.depth() == 0;
}
#endif
