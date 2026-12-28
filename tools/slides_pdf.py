#!/usr/bin/env python3
"""doc: docs/prezentacja.md -> artefacts/TinyForth_prezentacja.pdf.

The layout, CSS and overflow check are SafeEmbeddedLibrary's
tools/slides_pdf.py (see its docstring for the source format). Only the logo,
the footer and the document properties are TinyForth's. SEL_DIR selects SEL.
"""
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SEL = Path(os.environ.get("SEL_DIR") or ROOT.parent / "SafeEmbeddedLibrary").resolve()
sys.path.insert(0, str(SEL / "tools"))
sys.dont_write_bytecode = True  # Leave nothing in the SEL tree.
import slides_pdf as sel  # noqa: E402

sel_render = sel.render


def render(slides, stamp, _logo):
    page = sel_render(slides, stamp, ROOT / "docs" / "img" / "logo.svg")
    for old, new in (
        ("SafeEmbeddedLibrary · przegląd techniczny", "TinyForth · przegląd techniczny"),
        ("SafeEmbeddedLibrary — przegląd techniczny", "TinyForth — przegląd techniczny"),
        ('content="SafeEmbeddedLibrary"', 'content="TinyForth"'),
        ('content="embedded, RTOS, STM32, RP2350, C++23, HAL, crypto, OTA"',
         'content="Forth, interpreter, STM32, C++23, SEL"'),
        ('alt="SafeEmbeddedLibrary logo"', 'alt="TinyForth logo"'),
        # the logo is a square: a narrower box than SEL's wide one
        # SEL's tables reserve the last column for a verdict; ours hold data
        ("</style>", ".cover .logo { width: 3in; }"
                     ".col td:last-child { width: auto; }"
                     ".col td, .col th { padding-left: 0.1in; padding-right: 0.1in; }"
                     ".sources table { table-layout: fixed; }"
                     ".sources th:first-child { width: 4.2in; }</style>"),
    ):
        page = page.replace(old, new)
    return page


sel.render = render
sel.ROOT = ROOT
if __name__ == "__main__":
    args = sys.argv[1:]
    if not args:
        args = [str(ROOT / "docs" / "prezentacja.md"),
                "--output", str(ROOT / "artefacts" / "TinyForth_prezentacja.pdf")]
        (ROOT / "artefacts").mkdir(exist_ok=True)
    sys.argv[1:] = args
    sys.exit(sel.main())
