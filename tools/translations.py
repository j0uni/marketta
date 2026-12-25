#!/usr/bin/env python3
"""Keeps the lists of texts in src/translations in step with the sources.

  translations.py update         write en.txt from the sources
  translations.py add de         make de.txt, or bring it up to date with en.txt
  translations.py check [de ...] report mistakes, in all languages by default
  translations.py unmarked       literals in the sources that may need tr()

src/translations/README.md describes the format.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCES = ROOT / "src"
FOLDER = SOURCES / "translations"
FORMS = {
    **dict.fromkeys(["ja", "ko", "zh", "tr"], ["other"]),
    **dict.fromkeys(["pl", "ru"], ["one", "few", "many"]),
}
# The functions that mark a text, and which of their arguments has it.
MARKS = {
    "tr": 0,
    "QT_TR_NOOP": 0,
    "translate": 1,
    "QT_TRANSLATE_NOOP": 1,
    "QT_TRANSLATE_NOOP3": 1,
}
# What the call around a text says about its place.
PLACES = {
    "action": "Menu command",
    "editing": "Menu command",
    "option": "Menu command",
    "command": "Menu command",
    "mark": "Menu command",
    "media": "Menu command",
    "starter": "Menu command",
    "fence": "Menu command",
    "into": "Menu command",
    "copy": "Menu command",
    "edit": "Menu command",
    "offer": "Context menu",
    "addAction": "Context menu",
    "addMenu": "Menu",
    "submenu": "Menu",
    "QPushButton": "Button",
    "addButton": "Button",
    "button": "Button",
    "QCheckBox": "Check box",
    "tool": "Tooltip of a button",
    "setToolTip": "Tooltip",
    "setAccessibleName": "Read aloud by screen readers",
    "setPlaceholderText": "Hint in an empty field",
    "setWindowTitle": "Title of a window",
    "addRow": "Label of a field",
    "addTab": "Tab in a dialog",
    "addItem": "Choice in a list",
    "error": "Error message",
    "problem": "Error message",
    "finish": "Error message",
    "fail": "Error message",
    "Failure": "Error message",
    "question": "Question in a dialog",
    "warning": "Warning in a dialog",
    "information": "Text in a dialog",
    "about": "Text in a dialog",
    "getText": "Dialog",
    "getInt": "Dialog",
    "getOpenFileName": "Title of a file dialog",
    "getExistingDirectory": "Title of a file dialog",
    "QFileDialog": "Title of a file dialog",
    "destination": "Title of a file dialog",
    "QProgressDialog": "Progress",
    "Picker": "Hint in an empty field",
}
# Calls that mean this only in preferencewindow.cpp.
SETTINGS = {
    "page": "Page of the preferences",
    "section": "Group in the preferences",
    "Choices": "Choice in the preferences",
    **dict.fromkeys(
        ["toggle", "choice", "number", "font", "text", "names", "add"], "Preferences"
    ),
}
# For a text whose call says nothing, what the file is about.
AREAS = {
    "commands.cpp": "List of shortcuts",
    "diagrams.cpp": "Message in place of a diagram",
    "diagramsource.cpp": "Message in place of a diagram",
    "documents.cpp": "File menu, statistics or progress",
    "exportdialog.cpp": "Export options",
    "exporting.cpp": "Export options",
    "fileactions.cpp": "Error message",
    "mediatools.cpp": "Tool or menu at an image or diagram",
    "mermaid.cpp": "Message in place of a diagram",
    "mermaid_mac.mm": "Message in place of a diagram",
    "model.cpp": "Kind of alert, a colored quote",
    "network.cpp": "Error message",
    "popups.cpp": "Tooltip in the format bar",
    "preferencewindow.cpp": "Preferences",
    "searchpane.cpp": "Search in files",
    "session.cpp": "Message about changes that are not saved",
    "spelling.cpp": "Context menu of a misspelled word",
    "tabs.cpp": "Context menu of a tab",
    "tools.cpp": "Choice after typing / or a hint over the text",
    "translation.cpp": "Name of a key on the keyboard",
    "window.cpp": "Sidebar, search or word count",
}
TOKEN = re.compile(
    r"""
    (?P<note>//:[^\n]*) | //[^\n]* | /\*.*?\*/
  | (?P<raw>(?:u8|[uUL])?R"(?P<tag>[^()\s\\"]*)\(.*?\)(?P=tag)")
  | (?P<text>(?:u8|[uUL@])?"(?:[^"\\\n]|\\.)*")
  | '(?:[^'\\\n]|\\.)+'
  | (?P<rule>^[ \t]*\#(?:[^\n\\]|\\.|\\\n)*)
  | (?P<word>[A-Za-z_]\w*) | (?P<other>\d[\w']* | \S)
    """,
    re.VERBOSE | re.DOTALL | re.MULTILINE,
)
ESCAPES = {"n": "\n", "t": "\t", '"': '"', "'": "'", "\\": "\\"}


class Mistake(Exception):
    pass


def spoken(literal, where):
    """The contents of a C++ literal."""
    if literal.lstrip("uUL8").startswith("R"):
        return re.fullmatch(r'\w*R"([^(]*)\((.*)\)\1"', literal, re.DOTALL)[2]

    def swap(match):
        if match[1] not in ESCAPES:
            raise Mistake(f"{where}: unknown escape \\{match[1]}")
        return ESCAPES[match[1]]

    body = literal[literal.index('"') + 1 : -1]
    return re.sub(r"\\(.)", swap, body, flags=re.DOTALL)


def tokens(path):
    source = path.read_text(encoding="utf-8")
    line, last = 1, 0
    for match in TOKEN.finditer(source):
        line += source.count("\n", last, match.start())
        last = match.start()
        kind = match.lastgroup if match.lastgroup != "tag" else "raw"
        if kind:
            yield kind, match[0], line


def arguments(items, start):
    """The arguments of a call whose bracket is at start, as lists of tokens."""
    depth, result = 0, [[]]
    for item in items[start:]:
        value = item[1] if item[0] == "other" else ""
        if value and value in "([{":
            depth += 1
            if depth == 1:
                continue
        elif value and value in ")]}":
            depth -= 1
            if depth == 0:
                return result
        elif value == "," and depth == 1:
            result.append([])
            continue
        result[-1].append(item)
    return result


def literal(argument, where):
    parts = [item for item in argument if item[0] != "note"]
    if not parts or any(kind not in ("text", "raw") for kind, _, _ in parts):
        return None
    return "".join(spoken(value, where) for _, value, _ in parts)


def files():
    return sorted(
        path
        for path in SOURCES.iterdir()
        if path.suffix in (".cpp", ".h", ".mm")
    )


def marked():
    """All texts in the order of the sources: (text, context) -> entry."""
    found = {}
    for path in files():
        items = list(tokens(path))
        around, note = [], None
        for i, (kind, value, line) in enumerate(items):
            if kind == "note":
                more = value[3:].strip()
                note = f"{note} {more}" if note else more
                continue
            if kind == "other" and value in "([{":
                before = items[i - 1] if i else ("", "", 0)
                around.append(before[1] if before[0] == "word" else None)
            elif kind == "other" and value in ")]}" and around:
                around.pop()
            # A comment is about the texts up to the end of an argument.
            if kind == "other" and value in ",;}":
                note = None
            if kind != "word" or value not in MARKS or i + 1 == len(items):
                continue
            if items[i + 1][1] != "(":
                continue
            where = f"{path.name}:{line}"
            parts = arguments(items, i + 1)
            index = MARKS[value]
            if index >= len(parts):
                continue
            text = literal(parts[index], where)
            # A variable, whose text is marked where it is written.
            if text is None:
                continue
            if text != text.strip() or not text:
                raise Mistake(f"{where}: no text, or spaces around it: {text!r}")
            rest = parts[index + 1 :]
            about = literal(rest[0], where) if rest else None
            calls = {**PLACES, **SETTINGS} if path.stem == "preferencewindow" else PLACES
            place = next(
                (calls[name] for name in reversed(around) if name in calls),
                AREAS.get(path.name, "Text"),
            )
            hint = note or place
            entry = found.setdefault(
                (text, about or ""), {"hints": {}, "counted": False}
            )
            entry["counted"] |= len(rest) > 1
            places = entry["hints"].setdefault(hint, [])
            if path.name not in places:
                places.append(path.name)
    for (text, about), entry in found.items():
        if ("%n" in text) != entry["counted"]:
            raise Mistake(f"%n and a number belong together: {text!r}")
        entry["hints"] = [
            f"{hint} ({', '.join(places)})" for hint, places in entry["hints"].items()
        ]
    return found


def escaped(text):
    return text.replace("\\", "\\\\").replace("\n", "\\n")


def read(path):
    """The entries of a file: (text, context) -> forms. Reports bad lines."""
    entries, block, problems = {}, {}, []
    lines = path.read_text(encoding="utf-8").split("\n") + [""]
    for number, line in enumerate(lines, 1):
        line = line.strip()
        where = f"{path.name}:{number}"
        if not line:
            if block:
                key = (block.pop("en", None), block.pop("context", ""))
                if key[0] is None:
                    problems.append(f"{where}: an entry without en:")
                elif key in entries:
                    problems.append(f"{where}: twice: {key[0]!r}")
                else:
                    entries[key] = block
            block = {}
            continue
        if line.startswith("#"):
            continue
        key, colon, value = line.partition(":")
        if not colon or key not in ("en", "context", "to", "one", "few", "many", "other"):
            problems.append(f"{where}: not a line of an entry: {line!r}")
            continue
        if key in block:
            problems.append(f"{where}: {key}: twice in one entry")
        if re.search(r"(?<!\\)(?:\\\\)*\\(?![\\n])", value):
            problems.append(f"{where}: write a backslash as \\\\")
        block[key] = re.sub(
            r"\\(.)", lambda m: "\n" if m[1] == "n" else m[1], value.strip()
        )
    return entries, problems


def written(entries, hints, code):
    """The text of a file with these entries, in their order."""
    result = []
    for key, forms in entries.items():
        lines = [f"# {'; '.join(hints[key])}", f"en: {escaped(key[0])}"]
        if key[1]:
            lines.append(f"context: {key[1]}")
        lines += [f"{form}: {escaped(text)}".strip() for form, text in forms.items()]
        result.append("\n".join(lines))
    head = (
        "# The texts of Marketta. tools/translations.py update writes this file.\n"
        "# Only the lines one: and other: are written by hand."
        if code == "en"
        else f"# Marketta: {code}. See README.md in this folder."
    )
    return head + "\n\n" + "\n\n".join(result) + "\n"


def needed(key, code):
    if "%n" not in key[0]:
        return [] if code == "en" else ["to"]
    return FORMS.get(code.split("-")[0], ["one", "other"])


def english():
    """The list as it should be, with the English forms of the file there is."""
    path = FOLDER / "en.txt"
    old, problems = read(path) if path.exists() else ({}, [])
    found = marked()
    entries = {
        key: {form: old.get(key, {}).get(form, "") for form in needed(key, "en")}
        for key in found
    }
    return entries, {key: entry["hints"] for key, entry in found.items()}, problems


def marks(text):
    """Placeholders, which a translation can move but not change."""
    return sorted(re.findall(r"%L?(?:n|\d+)|\$\{\w+\}|\{\w+\}", text))


def mnemonics(text):
    return len(re.findall(r"&(?!&)\S", text.replace("&&", "")))


def check_entry(key, forms, code):
    text = key[0]
    wanted = needed(key, code)
    for form, value in forms.items():
        if form not in wanted:
            yield f"needs {', '.join(wanted) or 'no translation'}, not {form}"
        if not value:
            continue
        # "one note" can do without the number, unless the form is for 0 or 21 too.
        if marks(value) != marks(text) and not (
            form == "one"
            and code.split("-")[0] not in ("fr", "pt", "ru")
            and marks(value) == [mark for mark in marks(text) if mark != "%n"]
        ):
            yield f"other placeholders in {form}: {value!r}"
        if mnemonics(value) > mnemonics(text):
            yield f"& marks a letter, which English does not: {value!r}"
        if value.count("\n") != text.count("\n"):
            yield f"another number of line breaks in {form}: {value!r}"
        if text.endswith("…") != value.endswith("…"):
            yield f"… at the end of only one of them: {value!r}"


def check(codes):
    entries, hints, problems = english()
    path = FOLDER / "en.txt"
    now = path.read_text(encoding="utf-8") if path.exists() else ""
    if now != written(entries, hints, "en"):
        known = read(path)[0] if path.exists() else {}
        problems += [f"en.txt: missing: {key[0]!r}" for key in entries if key not in known]
        problems += [f"en.txt: not in the sources: {key[0]!r}" for key in known if key not in entries]
        problems.append("en.txt: out of date. Run tools/translations.py update")
    for key, forms in entries.items():
        problems += [
            f"en.txt: {key[0]!r} needs {form}:" for form, text in forms.items() if not text
        ]
        problems += [f"en.txt: {key[0]!r}: {issue}" for issue in check_entry(key, forms, "en")]
    for code in codes:
        translated, issues = read(FOLDER / f"{code}.txt")
        problems += issues
        done = 0
        for key, forms in translated.items():
            about = f" (context: {key[1]})" if key[1] else ""
            if key not in entries:
                problems.append(f"{code}.txt: not in en.txt: {key[0]!r}{about}")
                continue
            problems += [
                f"{code}.txt: {key[0]!r}{about}: {issue}"
                for issue in check_entry(key, forms, code)
            ]
            done += all(forms.get(form) for form in needed(key, code))
        print(f"{code}: {done} of {len(entries)} texts")
    for problem in problems:
        print(problem, file=sys.stderr)
    return 1 if problems else 0


def save(path, text):
    # Windows would change the ends of the lines.
    path.write_bytes(text.encode("utf-8"))


def add(code):
    entries, hints, _ = english()
    path = FOLDER / f"{code}.txt"
    old, problems = read(path) if path.exists() else ({}, [])
    if problems:
        # Writing the file anew would lose these lines.
        print("\n".join(problems), file=sys.stderr)
        return 1
    result = {
        key: {form: old.get(key, {}).get(form, "") for form in needed(key, code)}
        for key in entries
    }
    save(path, written(result, hints, code))
    for key, forms in old.items():
        if key not in entries:
            print(f"removed: {key[0]!r}: {' / '.join(forms.values())!r}")
    print(f"{path}: {sum(all(f.values()) for f in result.values())} of {len(result)} texts")
    return 0


def unmarked():
    known = {key[0] for key in marked()}
    for path in files():
        items = list(tokens(path))
        for i, (kind, value, line) in enumerate(items):
            if kind != "text" or items[i - 1][0] == "text":
                continue
            before = [item[1] for item in items[max(0, i - 8) : i]]
            if set(before) & {*MARKS, "qWarning", "qCDebug", "qCritical", "include"}:
                continue
            text = value[value.index('"') + 1 : -1]
            if text in known or re.search(r"[A-Za-z]{2,} [a-z]{2,}|^[A-Z][a-z]+|…", text):
                print(f"{path.name}:{line}: {text[:90]}")
    return 0


def main(command="", *codes):
    if command == "update" and not codes:
        entries, hints, _ = english()
        FOLDER.mkdir(exist_ok=True)
        save(FOLDER / "en.txt", written(entries, hints, "en"))
        print(f"{len(entries)} texts")
        return check([])
    if command == "add" and len(codes) == 1 and codes[0] != "en":
        return add(codes[0])
    if command == "check":
        return check(
            codes or sorted(p.stem for p in FOLDER.glob("*.txt") if p.stem != "en")
        )
    if command == "unmarked" and not codes:
        return unmarked()
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    try:
        sys.exit(main(*sys.argv[1:]))
    except Mistake as mistake:
        sys.exit(str(mistake))
