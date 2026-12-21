"""Run from any directory after building tinyforth."""
from pathlib import Path
from subprocess import run

root = Path(__file__).resolve().parents[1]
cmd = [str(root / "tinyforth"), "TinyForth-core.fth", "experiments/limits.fth",
       "experiments/rot-no-ram.fth", "-"]
cases = []


def signed(x):
    return (x + 2**31) % 2**32 - 2**31


def check(code, expected):
    # A sentinel also checks that the word left the lower stack intact.
    cases.append(("891 " + code + " ." * (len(expected) + 1) + " CR",
                  [signed(x) for x in reversed([891] + expected)]))


edges = [0, 1, 2**31 - 1, 2**31, 2**31 + 1, 2**32 - 1]
for a in edges:
    for b in edges:
        x, y = signed(a), signed(b)
        for word, result in [("<", -(x < y)), (">", -(x > y)), ("U<", -(a < b)),
                             ("MIN", min(x, y)), ("MAX", max(x, y))]:
            check(f"{a} {b} {word}", [result])

for c in edges + list(range(64)) + [0x12345678, 0xDEADBEEF]:
    check(f"1 2 {c} ROT-NORAM", [2, c, 1])
check("1 2 3 ROT", [2, 3, 1])
check("1 2 3 -ROT", [3, 1, 2])
for n in range(60):
    data = list(range(n + 1))
    prefix = " ".join(map(str, data)) + f" {n} "
    check(prefix + "PICK", data + [0])
    check(prefix + "ROLL", data[1:] + [0])

check("5 2 DO I LOOP", [2, 3, 4])
check("2 4294967294 DO I LOOP", [-2, -1, 0, 1])
check(": PAIR J 10 * I + ; 2 0 DO 3 0 DO PAIR LOOP LOOP", [0, 1, 2, 10, 11, 12])
check("0 1000 0 DO I + LOOP LP", [499500, 65536])
check(": VALUE 42 ; : X 0 @ ; : Y 4 @ ; 0 NEW-VAR 4 NEW-VAR VALUE X ! 7 Y ! X @ Y @ HERE",
      [42, 7, 1032])

p = run(cmd, cwd=root, input="\n".join(code for code, _ in cases),
        text=True, capture_output=True, timeout=5)
lines = p.stdout.splitlines()
for i, (code, expected) in enumerate(cases):
    actual = list(map(int, lines[i].split())) if i < len(lines) else None
    if actual != expected:
        raise SystemExit(f"{code}: {actual} != {expected} {p.stderr}")
p.check_returncode()
if len(lines) != len(cases):
    raise SystemExit("Unexpected output")
print(f"{len(cases)} cases passed")

for code in [": DEF : X 1 ; ;", ": CONSTANT : ; 42 CONSTANT X", "MARK"]:
    p = run(cmd, cwd=root, input=code, text=True, capture_output=True, timeout=5)
    if p.returncode != 1 or "Forth error in -" not in p.stderr:
        raise SystemExit(f"Expected interpreter error for {code}")
print("3 expected errors confirmed")
