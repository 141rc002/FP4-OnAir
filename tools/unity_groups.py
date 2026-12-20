#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors
"""Unity (jumbo) groups that cannot change what any file means:  python3 tools/unity_groups.py <size> <target> <sources.txt> <out.cmake>

Called by CMake (ONAIR_UNITY). It reads the sources of one target and writes UNITY_GROUP properties: up to <size> files compiled as one.
Two files share a group only when neither file uses a name the other one defines for itself (anything in an anonymous namespace, static,
const and constexpr variables, types and aliases at namespace scope, macros left defined), so no name can clash or pick another overload.
A file with a "using namespace" outside a function comes last in its group, so it changes nothing after it. Files that set macros before
an #include, use #pragma pack/diagnostics or __COUNTER__, or are KAAL/KAVA code, are compiled alone, as before."""
import os
import re
import sys

KEYWORDS = set("""alignas alignof asm auto bool break case catch char char8_t char16_t char32_t class const consteval constexpr constinit
const_cast continue co_await co_return co_yield decltype default delete do double dynamic_cast else enum explicit export extern false float
for friend goto if inline int long mutable namespace new noexcept nullptr operator private protected public register reinterpret_cast
requires return short signed sizeof static static_assert static_cast struct switch template this thread_local throw true try typedef typeid
typename union unsigned using virtual void volatile wchar_t while final override uint8_t uint16_t uint32_t uint64_t int8_t int16_t int32_t
int64_t size_t std""".split())
TOKEN = re.compile(r'[A-Za-z_]\w*|::|->|[{}()\[\];=,<>.]')
STRIP = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    return re.sub(r'R"(\w*)\((.*?)\)\1"', '""', text, flags=re.S)


# Files a CI build showed to clash in a group although the scan saw no shared name (a name that comes from a header both see, a constant
# also visible through a namespace of a header): compiled alone, as before (run 50634127998)
ALONE = {"esubghz_gen.cpp", "gnss_kalman.cpp", "gsmr_si_ext.cpp", "vdl2_proto_rs.cpp", "voice_inversion.cpp", "x40_darc.cpp",
         "atv_video.cpp", "atv_video_colour.cpp", "atv_video_picture.cpp", "atv_video_sync.cpp"}


def analyse(path):
    """(names this file defines for itself, every identifier it uses, leaks a using-directive, must stay alone)"""
    text = read(path)
    if re.search(r'^\s*#\s*pragma\s+(pack|GCC|clang|warning)|__COUNTER__', text, re.M):
        return None
    lines = STRIP.sub(lambda m: "" if m.group(0)[0] in "\"'" else " ", text).replace("\\\n", " ").split("\n")
    macros, code, last_include, first_define = set(), [], -1, None
    for i, line in enumerate(lines):
        m = re.match(r'\s*#\s*(\w+)\s*(\w*)', line)
        if m:
            if m.group(1) == "include":
                last_include = i
            elif m.group(1) == "define":
                macros.add(m.group(2))
                first_define = i if first_define is None else first_define
            elif m.group(1) == "undef":
                macros.discard(m.group(2))
            continue
        code.append(line)
    if first_define is not None and first_define < last_include:
        return None   # a macro that configures a header: in a group the header may already be in without it
    toks = TOKEN.findall("\n".join(code))
    uses = {t for t in toks if t[0].isalpha() or t[0] == "_"}
    own = set(macros)
    leaky = False
    # a scope stack: "ns" (named namespace), "anon" (anonymous namespace), "other" (class, function, initialiser)
    stack, stmt, paren = [], [], 0
    for i, t in enumerate(toks):
        at_ns = all(s != "other" for s in stack)
        in_anon = "anon" in stack
        if t == "(" or t == "[":
            if at_ns and paren == 0 and stmt:
                note(stmt, own, in_anon)
            paren += 1
            stmt.append(t)
        elif t == ")" or t == "]":
            paren = max(0, paren - 1)
            stmt.append(t)
        elif t == "{":
            if paren == 0:
                if at_ns and len(stmt) >= 1 and stmt[0] == "namespace" and all(re.match(r'\w|::', s) for s in stmt[1:]):
                    stack.append("anon" if len(stmt) == 1 else "ns")
                elif at_ns and stmt[:1] == ["extern"] and len(stmt) == 1:
                    stack.append("ns")   # extern "C" { (the string was removed)
                else:
                    if at_ns and stmt:
                        note(stmt, own, in_anon, brace=True)
                    stack.append("other")
                stmt = []
            else:
                stmt.append(t)
        elif t == "}":
            if paren == 0:
                if stack:
                    stack.pop()
                stmt = []
            else:
                stmt.append(t)
        elif t == ";" and paren == 0:
            if at_ns and stmt:
                if stmt[0] == "using" and "=" not in stmt:
                    leaky = True   # using namespace / using-declaration: changes lookup in the files after it
                note(stmt, own, in_anon)
            stmt = []
        elif t == "=" and paren == 0 and at_ns and stmt:
            note(stmt, own, in_anon)
            stmt.append(t)
        else:
            stmt.append(t)
    own -= KEYWORDS
    return own, uses, leaky


def note(stmt, own, in_anon, brace=False):
    """record the name a namespace-scope statement declares when it is local to the file"""
    if "=" in stmt:
        stmt = stmt[:stmt.index("=")]
    if stmt[:2] == ["template", "<"]:   # skip the template parameters: "template <class S> T f(" declares f, not a class S
        depth = 0
        for k, s in enumerate(stmt[1:], 1):
            depth += (s == "<") - (s == ">")
            if depth == 0:
                stmt = stmt[k + 1:]
                break
        else:
            return
    words = [s for s in stmt if re.match(r'[A-Za-z_]', s)]
    if not words:
        return
    if words[0] in ("struct", "class", "enum", "union"):
        for a, b in zip(stmt, stmt[1:]):
            if a in ("struct", "class", "union", "enum") and re.match(r'[A-Za-z_]', b) and b not in ("class", "struct"):
                own.add(b)
        if not brace or in_anon:
            return
    if stmt[0] in ("using", "typedef", "namespace") and len(words) > 1:
        own.add(words[1] if stmt[0] != "typedef" else words[-1])
        return
    local = in_anon or "static" in words or (("const" in words or "constexpr" in words) and "extern" not in words) or brace
    last = stmt[-1]
    if local and re.match(r'[A-Za-z_]', last) and (len(stmt) < 2 or stmt[-2] not in ("::", ".", "->")):
        own.add(last)
    elif local and len(stmt) >= 2 and stmt[-1] in ("(", "[") and re.match(r'[A-Za-z_]', stmt[-2]) and (len(stmt) < 3 or stmt[-3] != "::"):
        own.add(stmt[-2])


def main():
    size, target, src_list, out = int(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
    with open(src_list, encoding="utf-8") as f:
        sources = list(dict.fromkeys(s.strip() for s in f.read().split(";") if s.strip()))   # CMake lists some files twice
    sources = [s for s in sources if os.path.isfile(s)]   # a file made during the build cannot be read now: compiled alone
    groups = []   # [files, own names, used names, closed, language]
    alone = 0
    for path in sources:
        lang = "c" if path.endswith(".c") else "cpp" if path.endswith((".cpp", ".cc", ".cxx")) else None
        if lang is None or re.search(r'kaal|kava', path, re.I) or os.path.basename(path) in ALONE:
            continue
        info = analyse(path)
        if info is None:
            alone += 1
            continue
        own, uses, leaky = info
        for g in groups:
            if g[3] or g[4] != lang or len(g[0]) >= size or own & g[2] or g[1] & uses:
                continue
            g[0].append(path)
            g[1] |= own
            g[2] |= uses
            g[3] = leaky
            break
        else:
            groups.append([[path], set(own), set(uses), leaky, lang])
    with open(out, "w", encoding="utf-8") as f:
        f.write(f"# generated by tools/unity_groups.py for {target}: {len(sources)} sources, {alone} kept alone by rule\n")
        n = 0
        for g in groups:
            if len(g[0]) < 2:
                continue
            n += 1
            files = " ".join(f'"{p}"' for p in g[0])
            f.write(f"set_source_files_properties({files} TARGET_DIRECTORY {target} PROPERTIES UNITY_GROUP {target}_{n})\n")
    print(f"unity {target}: {sum(len(g[0]) for g in groups if len(g[0]) > 1)} of {len(sources)} sources in {n} groups")


if __name__ == "__main__":
    main()
