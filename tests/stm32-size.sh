#!/bin/sh
# Compare two linked ELFs using the same startup for each CPU/optimization.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
sel=${SEL_DIR:-$root/../SafeEmbeddedLibrary}
build=$(mktemp -d "${TMPDIR:-/tmp}/tinyforth-stm32.XXXXXX")
cleanup() {
    if [ "${KEEP_BUILD:-0}" = 1 ]; then
        printf 'ELF, map and stack reports: %s\n' "$build" >&2
    else
        rm -rf -- "$build"
    fi
}
trap cleanup EXIT
cxx=${ARM_CXX:-arm-none-eabi-g++}
size=${ARM_SIZE:-arm-none-eabi-size}
nm=${ARM_NM:-arm-none-eabi-nm}
probe="$root/tests/stm32-probe.cpp"

{
    printf 'R"forth('
    cat "$root/TinyForth-core.fth"
    printf ')forth"\n'
} > "$build/core.inc"

compile() {
    "$cxx" -std=c++23 -mcpu="$cpu" -mthumb -mfloat-abi=soft "$opt" \
        -ffreestanding -fno-exceptions -fno-rtti \
        -fno-unwind-tables -fno-asynchronous-unwind-tables \
        -ffunction-sections -fdata-sections -fstack-usage \
        \
        -I"$root" -I"$sel/include" -I"$build" -c "$probe" "$@"
}
link() {
    output=$1
    shift
    "$cxx" -mcpu="$cpu" -mthumb -mfloat-abi=soft -nostdlib \
        -T "$root/tests/stm32-probe.ld" -Wl,--gc-sections,-Map="$output.map" \
        "$dir/startup.o" "$@" "$dir"/sel_*.o -lgcc \
        -o "$output.elf"
    undefined=$("$nm" -u "$output.elf")
    test -z "$undefined"
}
"$cxx" --version | sed -n '1p'
printf '%-12s %-4s %12s %12s %12s %12s\n' 'CPU' 'Opt' 'Flash ELF' 'Flash delta' 'SRAM ELF' 'SRAM delta'
for cpu in cortex-m0 cortex-m33; do
    # The mem/string functions come from SEL, not from a C library.
    stdlib="$sel/src/arch/arm/m-profile"
    case $cpu in
        cortex-m0) set -- "$stdlib/m0/lib.mem.cpp" ;;
        *) set -- "$stdlib/thumb2/stdlib/lib.mem.S" "$stdlib/thumb2/stdlib/lib.string.S" ;;
    esac
    for opt in -Os -O3; do
        dir="$build/$cpu${opt}"
        mkdir "$dir"
        compile -DPROBE_STARTUP -o "$dir/startup.o"
        compile -DPROBE_BASELINE -o "$dir/base.o"
        compile -o "$dir/full.o"
        for src in "$@"; do
            "$cxx" -std=c++23 -mcpu="$cpu" -mthumb -mfloat-abi=soft -Os \
                -ffreestanding -fno-exceptions -fno-rtti -ffunction-sections \
                -I"$sel/include" -c "$src" -o "$dir/sel_$(basename "$src").o"
        done
        link "$dir/base" "$dir/base.o"
        link "$dir/full" "$dir/full.o"
        sections=$("$size" -A "$dir/base.elf" "$dir/full.elf")
        printf '%s\n' "$sections" |
            awk -v cpu="$cpu" -v opt="$opt" '
                $1 ~ /\.elf$/ { ++elf }
                $1 ~ /^\.(vectors|text|ARM\.exidx|init_array|data)$/ { flash[elf] += $2 }
                $1 ~ /^\.(data|bss)$/ { ram[elf] += $2 }
                END {
                    if (elf != 2 || !flash[1] || !flash[2]) exit 1
                    printf "%-12s %-4s %12d %12d %12d %12d\n",
                        cpu, opt, flash[2], flash[2] - flash[1], ram[2], ram[2] - ram[1]
                }'
    done
done
