#!/usr/bin/env python3
"""Writes ports/ps1/test/state_compact_table.inc: the state's members without their names, from upstream's table.

A row is offset, count, bytes of an element, kind. What only a 64-bit or a 32-bit build has (raw structures with
pointers in them) is left out. Members with the same place, size and count as an earlier one are left out too."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SOURCE = ROOT / "ports/headless/state/state_table.c"
OUT = ROOT / "ports/ps1/test/state_compact_table.inc"
WANTED = ("object", "player", "join_chooser_block", "ranking_entry_block", "game")
KINDS = {"STATE_VALUE": "COMPACT_VALUE", "STATE_POINTER": "COMPACT_POINTER", "STATE_FUNCTION": "COMPACT_FUNCTION",
         "STATE_STRUCT": "COMPACT_STRUCT"}


def main():
    text = SOURCE.read_text(encoding="ascii")
    out = ["/* written by tools/ps1/test/make_state_table.py from ports/headless/state/state_table.c */"]
    left = 0
    for table in WANTED:
        body = re.search(r"const state_member state_members_%s\[\] =\n\{\n(.*?)\n\};" % table, text, re.S).group(1)
        out.append(f"static const compact_member compact_{table}[] =\n{{")
        for line in body.splitlines():
            row = re.match(r'\t\{ "([^"]+)", (offsetof\(.*?\)), (.*), (COUNT_AS\(.*\)|\d+u), (STATE_\w+), (\w+) \},?$', line)
            if not row:
                if "NULL, 0" in line:
                    continue
                raise SystemExit(f"{table}: {line}")
            name, offset, size, count, kind, members = row.groups()
            if kind not in KINDS:
                left += 1
                continue
            inner = "compact_" + members.removeprefix("state_members_") if kind == "STATE_STRUCT" else "0"
            out.append(f"\t{{ {offset}, {count}, ({size}) / ({count}), {KINDS[kind]}, {inner} }},")
        out.append("\t{ 0, 0, 0, 0, 0 }\n};")
    OUT.write_text("\n".join(out) + "\n", encoding="ascii")
    print(f"{OUT.relative_to(ROOT)}: {len(out)} lines, {left} raw members left out")


if __name__ == "__main__":
    main()
