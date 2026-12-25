#!/usr/bin/env python3
"""trim_intl.py - reduce Links' embedded UI translations to English only.

Upstream language.inc embeds 33 languages x 35 codepages of translated UI
strings, inflating the static i386 ELF past CatOS' ~2 MiB kernel file cap.
For the CatOS probe we only need English UI text.  This script keeps the
single `translation_english` block and rewrites the `translations[]`
descriptor table to one entry, then drops N_LANGUAGES to 1 in language.h.

Idempotent: re-running on an already-trimmed tree is a no-op.
"""
import os, re, sys

def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    inc = os.path.join(root, "language.inc")
    hdr = os.path.join(root, "language.h")
    txt = open(inc, encoding="utf-8", errors="replace").read()

    if "translation_estonian" not in txt:
        print("trim_intl: language.inc already trimmed")
    else:
        m = re.search(
            r"(static_const struct translation translation_english \[\] = \{.*?\n\};)",
            txt, re.S)
        if not m:
            sys.exit("trim_intl: english block not found")
        english = m.group(1)
        new_inc = (
            "/* Trimmed by tools/links/trim_intl.py - English only. "
            "Upstream has 33 languages; kept translation_english. */\n\n"
            + english + "\n\n"
            "static_const struct translation_desc translations [] = {\n"
            "  { translation_english },\n"
            "};\n")
        open(inc, "w", encoding="utf-8").write(new_inc)
        print("trim_intl: language.inc -> English only")

    if os.path.exists(hdr):
        h = open(hdr, encoding="utf-8").read()
        h2 = re.sub(r"#define N_LANGUAGES\s+\d+", "#define N_LANGUAGES 1", h)
        if h2 != h:
            open(hdr, "w", encoding="utf-8").write(h2)
            print("trim_intl: language.h N_LANGUAGES -> 1")

if __name__ == "__main__":
    main()
