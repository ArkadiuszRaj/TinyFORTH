// Timing of TinyForth on STM32, measured in core cycles on the board.
// Prints a report on the ST-Link VCP and ends with the hwver sentinel,
// so SafeEmbeddedLibrary/tools/hwver_run.py can flash it and capture the result.
#include "TinyForth.hpp"

#include <array>
#include <cstdint>
#include <new>

#if defined(STM32G0B1xx) || defined(STM32G071xx)
#include "stm32g0xx.h"
#define BENCH_G0 1
#else
#include "stm32h5xx.h"
#endif

// The startup code calls newlib's constructor runner. No C library is linked
// here, and the image has no global constructors.
extern "C" void __libc_init_array() {}

namespace {

// ── Cycle counter: DWT on Cortex-M33, 32-bit TIM2 at HCLK on Cortex-M0+ ──
void counterInit() {
#if BENCH_G0
    RCC->APBENR1 |= RCC_APBENR1_TIM2EN;
    (void)RCC->APBENR1;
    TIM2->PSC = 0;
    TIM2->ARR = 0xFFFFFFFFu;
    TIM2->EGR = TIM_EGR_UG;
    TIM2->CR1 = TIM_CR1_CEN;
#else
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif
}
inline uint32_t cycles() {
#if BENCH_G0
    return TIM2->CNT;
#else
    return DWT->CYCCNT;
#endif
}

// ── VCP UART, 460800 8N1, raw writes like the hwver BSP ──
constexpr uint32_t Baud = 460800;
#if BENCH_G0
USART_TypeDef* const Uart = USART2;  // PA2 TX, AF1
void uartInit() {
    RCC->IOPENR |= RCC_IOPENR_GPIOAEN;
    RCC->APBENR1 |= RCC_APBENR1_USART2EN;
    RCC->CCIPR &= ~RCC_CCIPR_USART2SEL;
    (void)RCC->APBENR1;
    GPIOA->MODER = (GPIOA->MODER & ~(3u << 4)) | (2u << 4);
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(0xFu << 8)) | (1u << 8);
#else
#if defined(STM32H503xx)
USART_TypeDef* const Uart = USART3;  // PA4 TX, AF13
constexpr uint32_t Tx = 4, Af = 13;
#else
USART_TypeDef* const Uart = USART2;  // PA2 TX, AF7
constexpr uint32_t Tx = 2, Af = 7;
#endif
void uartInit() {
    RCC->AHB2ENR |= RCC_AHB2ENR_GPIOAEN;
#if defined(STM32H503xx)
    RCC->APB1LENR |= RCC_APB1LENR_USART3EN;
    RCC->CCIPR1 &= ~RCC_CCIPR1_USART3SEL;
#else
    RCC->APB1LENR |= RCC_APB1LENR_USART2EN;
    RCC->CCIPR1 &= ~RCC_CCIPR1_USART2SEL;
#endif
    (void)RCC->APB1LENR;
    GPIOA->MODER = (GPIOA->MODER & ~(3u << (2 * Tx))) | (2u << (2 * Tx));
    GPIOA->AFR[Tx / 8] = (GPIOA->AFR[Tx / 8] & ~(0xFu << (4 * (Tx % 8)))) | (Af << (4 * (Tx % 8)));
#endif
    // A ROM bootloader may have left the USART configured: reset it fully.
    Uart->CR1 = 0;
    Uart->CR2 = 0;
    Uart->CR3 = 0;
    Uart->PRESC = 0;
    Uart->BRR = (SystemCoreClock + Baud / 2) / Baud;  // APB prescalers are /1.
    Uart->CR1 = USART_CR1_TE | USART_CR1_UE;
}
void putc(char c) {
    while (!(Uart->ISR & USART_ISR_TXE_TXFNF)) {}
    Uart->TDR = static_cast<uint8_t>(c);
}
void puts(const char* s) { while (*s) putc(*s++); }
void putu(uint32_t v) {
    char b[11];
    int i = 10;
    b[i] = 0;
    do b[--i] = static_cast<char>('0' + v % 10); while (v /= 10);
    puts(b + i);
}
// Tenths of a microsecond at the measured core clock.
void putus(uint32_t cyc) {
    const uint64_t tenths = (uint64_t(cyc) * 10u * 1000000u + SystemCoreClock / 2) / SystemCoreClock;
    putu(uint32_t(tenths / 10));
    putc('.');
    putc(char('0' + tenths % 10));
}

// ── Data memory for CREATE, VARIABLE and the loop stack ──
alignas(4) uint8_t ram[512];
bool fetch(uint32_t a, uint32_t& v, size_t n) {
    if (a > sizeof ram - n || (n == 4 && (a & 3))) return false;
    v = n == 4 ? *reinterpret_cast<uint32_t*>(ram + a) : ram[a];
    return true;
}
bool store(uint32_t a, uint32_t v, size_t n) {
    if (a > sizeof ram - n || (n == 4 && (a & 3))) return false;
    if (n == 4) *reinterpret_cast<uint32_t*>(ram + a) = v;
    else ram[a] = static_cast<uint8_t>(v);
    return true;
}
void emit(char) {}  // Output cost is excluded on purpose.

// All Forth text is in FLASH, as in a real firmware.
constexpr char core[] =
#include "core.inc"
;
constexpr char definitions[] =
    "VARIABLE X 5 X ! "
    ": BL 200 BEGIN DEC DUP 0= UNTIL DROP ; "
    ": DL 200 0 DO LOOP ; "
    ": BC 200 BEGIN ( comment of forty characters in here ) DEC DUP 0= UNTIL DROP ;";

// "0 IF" followed by 200 x "DUP DROP " and "THEN": a 1800-byte skipped branch.
constexpr auto skipText = [] {
    constexpr char head[] = "0 IF ", body[] = "DUP DROP ", tail[] = "THEN";
    std::array<char, 5 + 200 * 9 + 4> a{};
    size_t n = 0;
    for (char c : std::string_view(head)) a[n++] = c;
    for (int i = 0; i < 200; ++i) for (char c : std::string_view(body)) a[n++] = c;
    for (char c : std::string_view(tail)) a[n++] = c;
    return a;
}();

using Forth = TinyForth<>;
alignas(Forth) uint8_t storage[sizeof(Forth)];
unsigned failures = 0;

void fail(const char* what) {
    ++failures;
    puts("FAIL ");
    puts(what);
    puts("\r\n");
}

void row(const char* name, uint32_t cyc) {
    puts(name);
    puts(" | ");
    putu(cyc);
    puts(" | ");
    putus(cyc);
    puts("\r\n");
}

// Average cycles of one eval(text), less the cost of an empty eval.
uint32_t evalCost(Forth& f, Forth::View text) {
    constexpr int runs = 64;
    for (int pass = 0;; ++pass) {
        uint32_t t0 = cycles();
        for (int i = 0; i < runs; ++i) f.eval(" ");
        const uint32_t empty = cycles() - t0;
        if (!f.eval(text)) { fail("eval"); return 0; }
        t0 = cycles();
        for (int i = 0; i < runs; ++i) f.eval(text);
        const uint32_t full = cycles() - t0;
        if (pass) return (full - empty) / runs;  // First pass warms the cache.
    }
}

// Runs a program by step(1) and reports the longest and the average step.
void stepStats(Forth& f, const char* name, Forth::View text) {
    uint32_t t0 = cycles();
    const uint32_t overhead = cycles() - t0;
    uint32_t longest = 0, total = 0, steps = 0;
    if (!f.start(text)) { fail(name); return; }
    for (;;) {
        t0 = cycles();
        const auto status = f.step(1);
        const uint32_t spent = cycles() - t0 - overhead;
        total += spent;
        ++steps;
        if (spent > longest) longest = spent;
        if (status != Forth::Status::Running) break;
    }
    if (f.status() != Forth::Status::Done) fail(name);
    puts(name);
    puts(": steps ");
    putu(steps);
    puts(", total ");
    putus(total);
    puts(" us\r\n");
    row("  average step", total / steps);
    row("  longest step", longest);
}

} // namespace

int main() {
    __disable_irq();
#if BENCH_G0
    FLASH->ACR |= FLASH_ACR_ICEN | FLASH_ACR_PRFTEN;
#endif
    uartInit();
    counterInit();
    puts("\r\n### TINYFORTH BENCH ###\r\n");
    puts("clock ");
    putu(SystemCoreClock);
    puts(" Hz, FLASH->ACR 0x");
    for (int s = 28; s >= 0; s -= 4) putc("0123456789ABCDEF"[(FLASH->ACR >> s) & 0xF]);
#if defined(__OPTIMIZE_SIZE__)
    puts(", -Os\r\n");
#else
    puts(", -O3\r\n");
#endif

    auto& f = *new (storage) Forth(emit, fetch, store, 0, sizeof ram);
    stepStats(f, "core library load", {core, sizeof core - 1});
    if (!f.eval(definitions)) fail("definitions");

    puts("fragment | cycles | us\r\n");
    row("empty eval", [&] { uint32_t t0 = cycles(); f.eval(" "); return cycles() - t0; }());
    struct { const char* name; const char* text; } const fragments[] = {
        {"DUP DROP", "1 DUP DROP DROP"},
        {"1 2 - 0< DROP", "1 2 - 0< DROP"},
        {"1 2 = DROP", "1 2 = DROP"},
        {"1 2 < DROP", "1 2 < DROP"},
        {"X @ DROP", "X @ DROP"},
        {"1 IF THEN", "1 IF THEN"},
        {"0 IF DUP x10 THEN", "0 IF DUP DUP DUP DUP DUP DUP DUP DUP DUP DUP THEN"},
        {"comment, 40 chars", "( comment of forty characters in here   )"},
        {"1000 7 MOD DROP", "1000 7 MOD DROP"},
    };
    for (const auto& [name, text] : fragments) row(name, evalCost(f, text));

    puts("loop | cycles per iteration | us\r\n");
    struct { const char* name; const char* text; } const loops[] = {
        {"BEGIN DEC DUP 0= UNTIL", "BL"},
        {"empty DO LOOP", "DL"},
        {"BEGIN with a comment", "BC"},
    };
    for (const auto& [name, text] : loops) {
        const uint32_t t0 = cycles();
        if (!f.eval(text)) fail(name);
        row(name, (cycles() - t0) / 200);
    }

    stepStats(f, "BL DL", "BL DL");
    stepStats(f, "skipped branch, 1800 bytes", {skipText.data(), skipText.size()});

    puts("### HWVER DONE failed=");
    putu(failures);
    puts(" ###\r\n");
    for (;;) __WFI();
}
