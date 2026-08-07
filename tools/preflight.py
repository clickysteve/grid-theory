#!/usr/bin/env python3
# Lightweight static checks that catch the C++ mistakes I keep round-tripping
# to Steve. Runs against Source/**.cpp and **.h. Fails fast (non-zero exit)
# on any issue so clean-build.sh can short-circuit before xcodebuild.
#
# Each check below has a comment with the real-world build break it would
# have prevented — when adding new checks, please follow the same pattern
# so it's clear why the rule exists.

import os, re, sys

ROOT = os.path.dirname (os.path.dirname (os.path.abspath (__file__)))
SRC  = os.path.join (ROOT, "Source")

errors = []

def err (path, lineno, msg, line=None):
    rel = os.path.relpath (path, ROOT)
    if line is not None:
        errors.append (f"{rel}:{lineno}: {msg}\n        {line.rstrip()}")
    else:
        errors.append (f"{rel}:{lineno}: {msg}")

# ---------------------------------------------------------------------------
# Walk every C++ source file and apply rules.
# ---------------------------------------------------------------------------
for dp, _, fs in os.walk (SRC):
    for fn in fs:
        if not fn.endswith ((".cpp", ".h", ".mm", ".hpp")): continue
        p = os.path.join (dp, fn)
        try:
            text = open (p, encoding="utf-8").read()
        except UnicodeDecodeError:
            text = open (p, "rb").read().decode ("utf-8", errors="replace")

        # 1. Brace balance — unbalanced braces are the #1 cause of cryptic
        #    multi-line compile errors. Strip strings + comments before
        #    counting so braces inside literals don't confuse us.
        s = re.sub (r'//[^\n]*', '', text)
        s = re.sub (r'/\*.*?\*/', '', s, flags=re.S)
        s = re.sub (r'"(?:[^"\\]|\\.)*"', '""', s)
        if s.count ('{') != s.count ('}'):
            err (p, 1, f"Brace imbalance: {{={s.count('{')} }}={s.count('}')}")

        # 2. Ambiguous \x escapes — `\xb11` is parsed by clang as a single
        #    3-hex-digit escape and fails with "hex escape sequence out of
        #    range". The fix is to break the literal: "\xb1" "1" so the
        #    next digit isn't consumed by the escape. (Bit me on the
        #    "Random walk (\xc2\xb11)" arp menu label.)
        for lineno, line in enumerate (text.splitlines(), 1):
            line_nc = re.sub (r'//.*$', '', line)
            for m in re.finditer (r'\\x([0-9A-Fa-f]{3,})', line_nc):
                # 2 hex digits is a valid byte escape; 3+ is ambiguous.
                err (p, lineno,
                     f"Ambiguous \\x{m.group(1)} — clang will read 3+ hex "
                     "digits as one escape and overflow. Split with \") (\".",
                     line)

        # 3. setTooltip on TooltipClient-only types — ActsPanelComponent
        #    and BlockComponent override TooltipClient::getTooltip() but do
        #    NOT inherit SettableTooltipClient, so .setTooltip(...) fails to
        #    compile. (Bit me when surfacing copy/paste hints.)
        for lineno, line in enumerate (text.splitlines(), 1):
            for bad in ("actsPanel.setTooltip", "blockView.setTooltip"):
                if bad in line:
                    err (p, lineno,
                         f"{bad} is not a method — ActsPanel/BlockComponent "
                         "inherit TooltipClient (read-only). Override "
                         "getTooltip() in the component class instead.",
                         line)

        # 4. Non-ASCII bytes outside fromUTF8 / comments — surfaces locale
        #    mojibake bugs (the original viiÂ° class). Mirrors the bash
        #    UTF-8 guard but runs on the same pass for one source of truth.
        if not all (b < 0x80 for b in text.encode ("utf-8", errors="replace")):
            in_block_comment = False
            for lineno, line in enumerate (text.splitlines(), 1):
                if "/*" in line and "*/" not in line: in_block_comment = True
                if in_block_comment:
                    if "*/" in line: in_block_comment = False
                    continue
                line_nc = re.sub (r'//.*$', '', line)
                line_nc = re.sub (r'fromUTF8\s*\(\s*"[^"]*"\s*\)',     'fromUTF8("")',     line_nc)
                line_nc = re.sub (r'CharPointer_UTF8\s*\(\s*"[^"]*"\s*\)', 'CharPointer_UTF8("")', line_nc)
                if any (ord (c) > 0x7F for c in line_nc):
                    err (p, lineno,
                         "Non-ASCII byte outside comment / fromUTF8(). Wrap "
                         "the literal in juce::String::fromUTF8(\"\\xNN...\").",
                         line)

if errors:
    print ("PREFLIGHT FAILED:\n")
    for e in errors: print ("  " + e)
    print (f"\n{len (errors)} issue(s).")
    sys.exit (1)

print ("preflight ok")
sys.exit (0)
