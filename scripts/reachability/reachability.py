#!/usr/bin/env python3
"""Check that no command, menu entry or setting of CodeLite gets lost.

    reachability.py collect <dump.txt> <list.txt>       make the list from the output of CodeLite and the sources
    reachability.py compare <old.txt> <new.txt> [moved.txt]

See README.md in this folder.
"""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE_DIRS = ["LiteEditor", "Plugin", "Plugins"]

CALL = re.compile(r"\b(Append|AppendCheckItem|AppendRadioItem|Prepend|Insert|AddTool|AddCheckTool|AddRadioTool|AddButton"
                  r"|AddProperty\w*|AddMenuButton)\s*\(")
LABEL = re.compile(r'(?:_|wxT|_T|wxGetTranslation)\(\s*"((?:[^"\\]|\\.)*)"\s*\)')


def clean(label):
    label = label.replace("\\t", "\t").replace('\\"', '"').split("\t")[0]
    return label.replace("&&", "\0").replace("&", "").replace("\0", "&").strip()


def statement_end(text, start):
    """The position after the bracket that closes the one at `start`"""
    depth = 0
    in_string = False
    i = start
    while i < len(text):
        c = text[i]
        if in_string:
            if c == "\\":
                i += 1
            elif c == '"':
                in_string = False
        elif c == '"':
            in_string = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return len(text)


def collect_sources():
    lines = set()
    for folder in SOURCE_DIRS:
        for path in sorted((ROOT / folder).rglob("*")):
            if path.suffix not in (".cpp", ".h", ".hpp", ".wxcp") or "ThemeImporters" in path.parts:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            name = str(path.relative_to(ROOT))
            if path.suffix == ".wxcp":
                lines |= collect_dialog(name, text)
                continue
            for call in CALL.finditer(text):
                body = text[call.end() - 1:statement_end(text, call.end() - 1)]
                kind = "code-setting" if call.group(1).startswith("AddProperty") else "code-entry"
                if kind == "code-entry" and LABEL.match(body[1:].lstrip()):
                    # Text that is added to a string or to a list, there is no command id
                    continue
                found = LABEL.search(body)
                if found and clean(found.group(1)):
                    lines.add((kind, clean(found.group(1)), name))
    return lines


def collect_dialog(name, text):
    lines = set()

    def walk(node):
        if isinstance(node, list):
            for child in node:
                walk(child)
            return
        if not isinstance(node, dict):
            return
        props = {p.get("m_label"): p.get("m_value") for p in node.get("m_properties", []) if isinstance(p, dict)}
        control, label = props.get("Name:"), props.get("Label:")
        if control and label and not control.startswith("m_static"):
            lines.add(("dialog", clean(str(label)), f"{name}:{control}"))
        for key, child in node.items():
            if key != "m_properties":
                walk(child)

    walk(json.loads(text))
    return lines


def read_list(path):
    entries = []
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            entries.append(tuple(line.split("\t")))
    return entries


def key_of(entry):
    """What must still exist. Where an entry is, may change"""
    kind, label, where = entry
    if kind in ("menu", "popup"):
        menu = label.split(" > ")[0] if kind == "popup" else ""
        return (kind, menu, where if where != "-" else label.split(" > ")[-1])
    if kind == "command":
        return (kind, "", where)
    if kind == "dialog":
        return (kind, "", where)
    return (kind.replace("code-setting", "setting"), "", label)


def main():
    if len(sys.argv) >= 4 and sys.argv[1] == "collect":
        lines = set(read_list(sys.argv[2])) | collect_sources()
        Path(sys.argv[3]).write_text("".join("\t".join(line) + "\n" for line in sorted(lines)), encoding="utf-8")
        print(f"{len(lines)} entries")
        return 0
    if len(sys.argv) >= 4 and sys.argv[1] == "compare":
        old, new = read_list(sys.argv[2]), read_list(sys.argv[3])
        moved = {(e[0], e[1]): e[2] for e in read_list(sys.argv[4])} if len(sys.argv) > 4 else {}
        present = {key_of(e) for e in new}
        lost, explained = [], []
        for entry in old:
            if key_of(entry) not in present:
                (explained if entry[:2] in moved else lost).append(entry)
        for entry in explained:
            print("moved:", "\t".join(entry), "->", moved[entry[:2]])
        for entry in lost:
            print("LOST: ", "\t".join(entry))
        print(f"{len(old)} old entries, {len(new)} new entries, {len(explained)} moved, {len(lost)} lost")
        return 1 if lost else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
