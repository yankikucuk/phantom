#!/usr/bin/env python3
"""Writes the reference of Phantom's interfaces from the code.

The C reference, docs/reference/c.md, lists every declaration of the
public headers in include/phantom with the block comment above it. The Lua
reference, docs/reference/lua.md, gathers the listings that the sources of
the Lua interfaces keep at their top: missions, computer opponents,
behaviours, the manifest of mods and campaigns, with the version of the
interfaces. Run from the repository root:

    python3 tools/docs/makeReference.py           # writes both files
    python3 tools/docs/makeReference.py --check   # fails when they are stale

The check runs as the test referenceCheck, so the reference never falls
behind the code. It uses the standard library alone.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADERS = ROOT / "include" / "phantom"
OUTPUT = ROOT / "docs" / "reference"

# The Lua listings: a title, the source and the comment block that holds it.
LUA_SECTIONS = [
    ("Missions", "src/strategy/mission/missionApi.c", "The Lua interface of mission scripts"),
    ("Computer opponents", "src/strategy/opponent/opponentApi.c",
     "The Lua interface of computer opponents"),
    ("Behaviours", "src/strategy/behaviour/behaviours.h", "The Lua behaviours of mods"),
    ("The manifest of a mod", "src/strategy/data/mods.h", "The mods of a run"),
    ("Campaigns", "src/strategy/data/campaign.h", "Campaigns: missions played"),
]


def commentText(lines):
    """Returns the text of a block comment's lines without its stars, keeping their indentation."""
    text = []
    for line in lines:
        stripped = line.strip()
        if stripped in ("/*", "*/"):
            continue
        stripped = re.sub(r"^/\*\s?", "", stripped)
        stripped = re.sub(r"\s*\*/$", "", stripped)
        stripped = re.sub(r"^\* ?", "", stripped) if stripped.startswith("*") else stripped
        text.append(stripped.rstrip())
    while text and not text[0]:
        text.pop(0)
    while text and not text[-1]:
        text.pop()
    return text


def isCodeBlock(text):
    """Tells whether a line of a comment is indented, as listings and examples are."""
    return text.startswith("  ")


def markdownOf(text):
    """Turns the lines of a comment into Markdown: prose as it is, indented lines fenced as code."""
    output = []
    inCode = False
    for line in text:
        if isCodeBlock(line) and not inCode:
            output.append("```")
            inCode = True
        elif not isCodeBlock(line) and inCode and line:
            while output and not output[-1]:
                output.pop()
            output.append("```")
            output.append("")
            inCode = False
        output.append(line)
    if inCode:
        while output and not output[-1]:
            output.pop()
        output.append("```")
    return "\n".join(output)


def declarationName(code):
    """Returns the name that a declaration defines, which titles its entry."""
    function = re.search(r"(\w+)\s*\(", code)
    typedef = re.search(r"}\s*(\w+)\s*;", code) or re.search(r"typedef\s+.*?(\w+)\s*;", code)
    define = re.match(r"#define\s+(\w+)", code)
    if define:
        return define.group(1)
    if code.startswith("typedef") and typedef:
        return typedef.group(1)
    if code.startswith("enum"):
        return "Constants"
    return function.group(1) if function else code.split()[0]


def headerEntries(path):
    """Yields the header's opening comment, then every declaration with the comment above it."""
    lines = path.read_text().splitlines()
    index = 0
    comment = None
    opening = None
    while index < len(lines):
        line = lines[index]
        stripped = line.strip()
        if stripped.startswith("/*"):
            block = [line]
            while not lines[index].rstrip().endswith("*/"):
                index += 1
                block.append(lines[index])
            comment = commentText(block)
            if opening is None:
                opening = comment
                comment = None
            index += 1
            continue
        starts = (stripped.startswith("typedef") or stripped.startswith("PHANTOM_API") or
                  stripped.startswith("enum") or stripped.startswith("#define PHANTOM_"))
        if not starts:
            if stripped:
                comment = None
            index += 1
            continue
        code = [line]
        if not stripped.startswith("#define"):
            depth = line.count("{") - line.count("}")
            while not (depth == 0 and code[-1].rstrip().endswith(";")):
                index += 1
                code.append(lines[index])
                depth += lines[index].count("{") - lines[index].count("}")
        joined = "\n".join(code)
        yield declarationName(joined.replace("PHANTOM_API ", "")), comment or [], joined
        comment = None
        index += 1
    yield None, opening or [], None


def cReference():
    """Returns the Markdown of the C reference."""
    parts = ["# The C interface of Phantom", "",
             "Generated by `tools/docs/makeReference.py` from the public headers in "
             "`include/phantom`; do not edit by hand. A game includes `phantom/phantom.h` or "
             "the headers of the areas it uses, and links the library `phantom`.", ""]
    for path in sorted(HEADERS.glob("*.h*")):
        entries = list(headerEntries(path))
        opening = entries[-1][1]
        parts += [f"## `phantom/{path.name.removesuffix('.in')}`", ""]
        if opening:
            parts += [markdownOf(opening), ""]
        for name, comment, code in entries[:-1]:
            parts += [f"### `{name}`", ""]
            if comment:
                parts += [markdownOf(comment), ""]
            parts += ["```c", code.strip(), "```", ""]
    return "\n".join(parts).rstrip() + "\n"


def leadingComment(path, start):
    """Returns the lines of the first block comment of the file that begins with the text."""
    lines = path.read_text().splitlines()
    for index, line in enumerate(lines):
        if line.strip().startswith("/*") and start in " ".join(lines[index:index + 2]):
            block = [line]
            while not lines[index].rstrip().endswith("*/"):
                index += 1
                block.append(lines[index])
            return commentText(block)
    raise SystemExit(f"makeReference: no comment beginning with '{start}' in {path}")


def luaVersion():
    """Returns the version of the Lua interfaces that luaInterface.h states."""
    text = (ROOT / "src/strategy/data/luaInterface.h").read_text()
    return re.search(r"LUA_INTERFACE_VERSION\s*=\s*(\d+)", text).group(1)


def luaReference():
    """Returns the Markdown of the Lua reference."""
    parts = ["# The Lua interfaces of Phantom", "",
             "Generated by `tools/docs/makeReference.py` from the sources of the interfaces; do "
             "not edit by hand. Lua serves mods, where a game allows them; scripts run in a "
             "sandboxed, deterministic state, as `docs/decisions/luaScripting.md` describes.", "",
             f"The version of the interfaces is **{luaVersion()}**. A mod states the version it "
             "needs with `interface = <version>` in `mod.lua`.", ""]
    for title, source, start in LUA_SECTIONS:
        parts += [f"## {title}", "", f"From `{source}`.", "",
                  markdownOf(leadingComment(ROOT / source, start)), ""]
    return "\n".join(parts).rstrip() + "\n"


def main():
    """Writes the reference, or with --check fails when the written one differs."""
    files = {OUTPUT / "c.md": cReference(), OUTPUT / "lua.md": luaReference()}
    if "--check" in sys.argv[1:]:
        stale = [path.name for path, text in files.items()
                 if not path.exists() or path.read_text() != text]
        if stale:
            print("makeReference: the reference is stale, run tools/docs/makeReference.py:",
                  ", ".join(stale))
            return 1
        print("makeReference: the reference matches the code")
        return 0
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for path, text in files.items():
        path.write_text(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
