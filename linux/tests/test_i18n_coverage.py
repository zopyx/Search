#!/usr/bin/env python3
"""Guard test for the German UI (issue #4): every user-visible English string
in the Linux UI sources has an entry in the built-in German catalogue in
src/i18n.c, and main.c applies the catalogue to GTK widget text.

The extraction mirrors how the widgets get their text:
- literal labels/buttons/titles/tooltips/placeholders/filter names in
  src/main.c (sent through i18n_tr() by src/i18n_gtk.h),
- literals passed to helper functions whose parameter ends up in such a widget
  call or in i18n_tr() (e.g. settings_label_row, panel_row_button, ai_status),
- the menu table and section titles in src/menu.c,
- the Settings page titles/descriptions in src/settings_index.c.
Adjacent C string literals are concatenated first, exactly like the compiler
does, so multi-line paragraphs are compared as one msgid.

A new literal without a catalogue entry fails here, so the UI cannot quietly
drift back to English.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

TEXT_FUNCS = [
    "gtk_label_new", "gtk_label_set_text", "gtk_button_new_with_label",
    "gtk_button_new_with_mnemonic", "gtk_check_button_new_with_label",
    "gtk_button_set_label", "gtk_window_set_title", "gtk_widget_set_tooltip_text",
    "gtk_entry_set_placeholder_text", "gtk_search_entry_set_placeholder_text",
    "gtk_file_dialog_set_title", "gtk_file_filter_set_name",
]


def decode_c(text):
    out = bytearray()
    i = 0
    while i < len(text):
        ch = text[i]
        if ch != "\\":
            out.extend(ch.encode("utf-8"))
            i += 1
            continue
        nxt = text[i + 1]
        if nxt == "n":
            out += b"\n"; i += 2
        elif nxt == "t":
            out += b"\t"; i += 2
        elif nxt == "r":
            out += b"\r"; i += 2
        elif nxt == "u":
            out += chr(int(text[i + 2:i + 6], 16)).encode("utf-8"); i += 6
        elif nxt == "U":
            out += chr(int(text[i + 2:i + 10], 16)).encode("utf-8"); i += 10
        elif nxt == "x":
            m = re.match(r'[0-9a-fA-F]{1,2}', text[i + 2:])
            if m:
                out.append(int(m.group(0), 16))
                i += 2 + len(m.group(0))
            else:
                out += b"x"; i += 2
        else:
            out += nxt.encode("utf-8"); i += 2
    return out.decode("utf-8", errors="replace")


def flatten_literals(src, tag):
    """Replace every run of adjacent string literals with a unique token."""
    lits = {}
    out = []
    i = 0
    n = len(src)
    counter = 0
    while i < n:
        c = src[i]
        if c == "/" and i + 1 < n and src[i + 1] == "/":
            j = src.find("\n", i)
            j = n if j < 0 else j
            out.append(src[i:j]); i = j; continue
        if c == "/" and i + 1 < n and src[i + 1] == "*":
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(src[i:j]); i = j; continue
        if c == "'":
            j = i + 1
            while j < n:
                if src[j] == "\\":
                    j += 2; continue
                if src[j] == "'":
                    j += 1; break
                j += 1
            out.append(src[i:j]); i = j; continue
        if c != '"':
            out.append(c); i += 1; continue
        parts = []
        while i < n and src[i] == '"':
            j = i + 1
            buf = []
            while j < n:
                d = src[j]
                if d == "\\":
                    buf.append(src[j:j + 2]); j += 2; continue
                if d == '"':
                    break
                buf.append(d); j += 1
            parts.append("".join(buf))
            i = j + 1
            k = i
            while True:
                while k < n and src[k] in " \t\r\n":
                    k += 1
                if k + 1 < n and src[k] == "/" and src[k + 1] == "*":
                    e = src.find("*/", k + 2)
                    k = n if e < 0 else e + 2
                    continue
                if k + 1 < n and src[k] == "/" and src[k + 1] == "/":
                    e = src.find("\n", k)
                    k = n if e < 0 else e + 1
                    continue
                break
            if k < n and src[k] == '"':
                i = k
                continue
            break
        token = f"@@{tag}{counter}@@"
        counter += 1
        lits[token] = decode_c("".join(parts))
        out.append('"' + token + '"')
    return "".join(out), lits


def find_matching(text, start, open_c, close_c):
    depth = 0
    i = start
    in_str = False
    while i < len(text):
        c = text[i]
        if in_str:
            if c == "\\":
                i += 2; continue
            if c == '"':
                in_str = False
            i += 1; continue
        if c == '"':
            in_str = True; i += 1; continue
        if c == open_c:
            depth += 1
        elif c == close_c:
            depth -= 1
            if depth == 0:
                return i
        i += 1
    return -1


def split_args(call_text):
    args = []
    depth = 0
    cur_start = 1
    i = 1
    in_str = False
    while i < len(call_text):
        c = call_text[i]
        if in_str:
            if c == "\\":
                i += 2; continue
            if c == '"':
                in_str = False
            i += 1; continue
        if c == '"':
            in_str = True; i += 1; continue
        if c in "([{":
            depth += 1; i += 1; continue
        if c in ")]}":
            if c == ")" and depth == 0:
                args.append(call_text[cur_start:i].strip())
                return args
            depth -= 1; i += 1; continue
        if c == "," and depth == 0:
            args.append(call_text[cur_start:i].strip())
            cur_start = i + 1
        i += 1
    return args


def split_params(params):
    out, depth, cur, in_str = [], 0, [], False
    for c in params:
        if in_str:
            cur.append(c)
            if c == '"':
                in_str = False
            continue
        if c == '"':
            in_str = True; cur.append(c); continue
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        if c == "," and depth == 0:
            out.append("".join(cur)); cur = []; continue
        cur.append(c)
    if "".join(cur).strip():
        out.append("".join(cur))
    return out


def translatable(s):
    if any(ord(c) < 32 for c in s):
        return True
    if not re.search(r"[A-Za-zÄÖÜäöüß]{2,}", s):
        return False
    if s.startswith(("http://", "https://", "win.", "settings.", "general.", "appearance.", "keyboard.")):
        return False
    if re.fullmatch(r"[a-z0-9_.\-]+", s):
        return False
    return True


def catalogue_keys():
    text = (SRC / "i18n.c").read_text(encoding="utf-8")
    block = text[text.index("static const I18nEntry catalogue[] = {"):]
    block = block[:block.index("\n};")]
    keys = {}
    for m in re.finditer(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*"((?:[^"\\]|\\.)*)"\s*\}', block, re.S):
        keys[decode_c(m.group(1))] = decode_c(m.group(2))
    return keys


def needed_strings():
    needed = {}
    for rel in ("src/main.c", "src/menu.c", "src/settings_index.c"):
        raw = (SRC / Path(rel).name).read_text(encoding="utf-8")
        flat, lits = flatten_literals(raw, Path(rel).name.replace(".", "_") + "_")

        def add(token, where):
            val = lits.get(token)
            if val is not None and val.strip() and translatable(val):
                needed.setdefault(val, where)

        # helpers: params shown through a text function or i18n_tr()
        helpers = {}
        func_re = re.compile(r'^(?:static\s+)?[A-Za-z_][\w \*]*?\b(\w+)\s*\(([^;{]*)\)\s*\{', re.M)
        for m in func_re.finditer(flat):
            name, params = m.group(1), m.group(2)
            start = m.end() - 1
            end = find_matching(flat, start, "{", "}")
            body = flat[start:end]
            for idx, p in enumerate(split_params(params)):
                pm = re.search(r"const\s+char\s*\*\s*(\w+)$", p.strip())
                if not pm:
                    continue
                pname = pm.group(1)
                shown = re.search(
                    r"\b(" + "|".join(TEXT_FUNCS) + r")\s*\([^;{)]*\b" + re.escape(pname) + r"\b",
                    body)
                if not shown:
                    shown = re.search(r"\bi18n_tr\s*\(\s*" + re.escape(pname) + r"\s*\)", body)
                if shown:
                    helpers.setdefault(name, {})[idx] = pname

        call_re = re.compile(r"\b(" + "|".join(TEXT_FUNCS + list(helpers)) + r")\s*\(")
        for m in call_re.finditer(flat):
            fname = m.group(1)
            open_idx = m.end() - 1
            close_idx = find_matching(flat, open_idx, "(", ")")
            if close_idx < 0:
                continue
            args = split_args(flat[open_idx:close_idx + 1])
            line = flat[:m.start()].count("\n") + 1
            if fname in TEXT_FUNCS:
                for a in args:
                    tm = re.fullmatch(r'"(@@[^"]+@@)"', a)
                    if tm:
                        add(tm.group(1), f"{rel}:{line} ({fname})")
            else:
                for idx, pname in helpers[fname].items():
                    if idx < len(args):
                        tm = re.fullmatch(r'"(@@[^"]+@@)"', args[idx])
                        if tm:
                            add(tm.group(1), f"{rel}:{line} ({fname}: {pname})")

        if rel == "src/main.c":
            # Option labels of every GtkDropDown: static array passed by name.
            for m in re.finditer(r'gtk_drop_down_new_from_strings\s*\(\s*(\w+)\s*\)', raw):
                ident = m.group(1)
                dm = re.search(r'\b' + re.escape(ident) + r'\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;', raw, re.S)
                if dm:
                    for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', dm.group(1)):
                        val = decode_c(lit)
                        if translatable(val):
                            needed.setdefault(val, f"src/main.c: dropdown options {ident}")
            # Space gradient preset names ({"Sunrise", 2, {"#...", ...}}).
            for m in re.finditer(r'\{"([^"]+)", \d, \{', raw):
                val = decode_c(m.group(1))
                if translatable(val):
                    needed.setdefault(val, "src/main.c: space gradient preset")
            # Language names offered by the page translation picker.
            tr_src = (SRC / "translate.c").read_text(encoding="utf-8")
            for m in re.finditer(r'\{"[a-zA-Z-]+", "((?:[^"\\]|\\.)*)"\}', tr_src):
                val = decode_c(m.group(1))
                if translatable(val):
                    needed.setdefault(val, "src/translate.c: language name")

        if rel == "src/menu.c":
            for m in re.finditer(r'\{\s*MENU_\w+\s*,\s*(?:NULL|"[^"]*")\s*,\s*"((?:[^"\\]|\\.)*)"', raw):
                line = raw[:m.start()].count("\n") + 1
                val = decode_c(m.group(1))
                if translatable(val):
                    needed.setdefault(val, f"{rel}:{line} (menu label)")
            for m in re.finditer(r'case MENU_\w+: return i18n_tr\("((?:[^"\\]|\\.)*)"\)', raw):
                line = raw[:m.start()].count("\n") + 1
                val = decode_c(m.group(1))
                if translatable(val):
                    needed.setdefault(val, f"{rel}:{line} (menu title)")

        if rel == "src/settings_index.c":
            def struct_rows(marker):
                i = raw.find(marker)
                if i < 0:
                    return []
                j = raw.find("};", i)
                return [m.group(1) for m in re.finditer(r'\{((?:[^{}]|\{[^{}]*\})*)\}', raw[i:j], re.S)]

            for row in struct_rows("static const SettingsPageInfo pages[] = {"):
                strs = [decode_c(s) for s in re.findall(r'"((?:[^"\\]|\\.)*)"', row)]
                for s in strs[1:3]:
                    if translatable(s):
                        needed.setdefault(s, f"{rel}: page title/description")
            for row in struct_rows("static const SettingsEntry entries[] = {"):
                strs = [decode_c(s) for s in re.findall(r'"((?:[^"\\]|\\.)*)"', row)]
                if len(strs) >= 5:
                    for s in (strs[2], strs[3]):
                        if translatable(s):
                            needed.setdefault(s, f"{rel}: entry title/description")
    return needed


def check_include_order():
    main_src = (SRC / "main.c").read_text(encoding="utf-8")
    gtk = main_src.find("#include <gtk/gtk.h>")
    i18n_gtk = main_src.find('#include "i18n_gtk.h"')
    if gtk < 0:
        return "src/main.c does not include <gtk/gtk.h>"
    if i18n_gtk < 0:
        return 'src/main.c does not include "i18n_gtk.h" (widget text would stay English)'
    if i18n_gtk < gtk:
        return '"i18n_gtk.h" must be included after <gtk/gtk.h>, otherwise the macros rewrite the GTK declarations'
    return None


def main():
    keys = catalogue_keys()
    needed = needed_strings()
    missing = [(s, w) for s, w in sorted(needed.items()) if s not in keys]
    empty = [s for s, v in keys.items() if not v.strip()]
    problems = []
    if missing:
        problems.append(f"{len(missing)} UI string(s) have no German catalogue entry in src/i18n.c:")
        problems += [f"  {s!r}  <- {w}" for s, w in missing]
    if empty:
        problems.append(f"{len(empty)} catalogue entries have an empty translation: {empty[:5]}")
    order = check_include_order()
    if order:
        problems.append(order)
    if problems:
        print("FAIL i18n coverage", file=sys.stderr)
        print("\n".join(problems), file=sys.stderr)
        return 1
    print(f"i18n coverage: {len(needed)} UI strings, {len(keys)} catalogue entries, all covered")
    return 0


if __name__ == "__main__":
    sys.exit(main())
