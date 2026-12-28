#!/usr/bin/env python3
"""Generates the AFL++ dictionaries in tests/fuzz/dictionaries (TST-004).

A dictionary lists tokens that AFL++ inserts into inputs as a whole: right ones, taken from the code
(unit symbols, kinds, functions, JSON keys, CLI commands, names from examples/), and wrong ones derived
from them (typos such as "kw" for "kW", wrong case, misplaced spaces, misspelled keys). So the fuzzer
tries the mistakes a user makes instead of random bytes.

Usage: tools/make_fuzz_dictionaries.py          (rewrites the files; commit the result)
       tools/make_fuzz_dictionaries.py --check  (fails if the files are out of date, e.g. in CI)
The unit test DictionariesCoverTheRegistry checks that every built-in unit and kind is listed.
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "fuzz" / "dictionaries"
MAX_TOKEN = 128  # AFL++ ignores longer tokens


def read(path: str) -> str:
    """Reads a file below the repository root.

    :param path: the path relative to the repository root.
    :returns: the file's text.
    """
    return (ROOT / path).read_text(encoding="utf-8")


def catalogue() -> tuple[list[str], list[str]]:
    """Reads the built-in units and kinds from src/units/catalogue.cppm.

    :returns: the unit symbols and the kind names.
    """
    text = read("src/units/catalogue.cppm")
    kinds_block = text[text.index("inline constexpr std::array KINDS") : text.index("inline constexpr std::array UNITS")]
    units_block = text[text.index("inline constexpr std::array UNITS") :]
    kinds = re.findall(r'\.name = "([^"]+)"', kinds_block)
    units = re.findall(r'\.symbol = "([^"]+)"', units_block)
    return units, kinds


def functions() -> list[str]:
    """Collects the function names of the formula language from src/expr/evaluate.cppm.

    :returns: the function names, sorted; the known functions are always included.
    """
    text = read("src/expr/evaluate.cppm")
    return sorted(set(re.findall(r'name == "([a-z_]+)"', text)) | set(re.findall(r'\{ *"([a-z_]+)" *,', text)) | {
        "abs", "avg", "if", "max", "min", "positions", "sqrt", "sum"})


def document_keys() -> list[str]:
    """Collects the JSON member names read by the library and flow decoders (src/model).

    :returns: the member names, sorted.
    """
    keys: set[str] = set()
    for name in ("reader", "rules", "library_reference", "library_io", "flow_io"):
        text = read(f"src/model/{name}.cppm")
        keys |= set(re.findall(r'(?:string|array|object|optional|number|value|required|at)\("(\$?[a-z_]+)"', text))
        # Arrays decoded element by element: forEachElement(reader, "key", ...) and readLibraryReferences(root, "key", ...).
        keys |= set(re.findall(r'(?:forEachElement|readLibraryReferences)\(\w+, "([a-z_]+)"', text))
    return sorted(keys)


def example_strings() -> list[str]:
    """Collects every member name and string value of the example files (ids, types, pins, formulas).

    :returns: the strings, sorted; strings longer than an AFL++ token are left out.
    """
    found: set[str] = set()

    def walk(node: object) -> None:
        """Adds the member names and strings of a JSON value and its children to `found`.

        :param node: the JSON value.
        """
        if isinstance(node, dict):
            for key, value in node.items():
                found.add(key)
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)
        elif isinstance(node, str):
            found.add(node)

    for path in sorted((ROOT / "examples").rglob("*.json")):
        walk(json.loads(path.read_text(encoding="utf-8")))
    return sorted(s for s in found if len(s.encode()) <= MAX_TOKEN)


def cli_words() -> list[str]:
    """Reads the commands, options and output formats of gfc-cli from its usage text in src/cli/cli.cppm.

    :returns: the commands, options and output formats, sorted.
    """
    text = read("src/cli/cli.cppm")
    usage = text[text.index("USAGE{") : text.index("};", text.index("USAGE{"))]
    options = set(re.findall(r"(?<![\w-])(--?[a-z]+)", usage))  # not "-cli" from "gfc-cli"
    formats = {name for names in re.findall(r"--format ([a-z|]+)", usage) for name in names.split("|")}
    return sorted(options | formats | set(re.findall(r"^\s*\"\s+([a-z]+) PATH", usage, re.M)))


def case_variants(word: str) -> set[str]:
    """Builds wrong-case variants of a word.

    :param word: the correct word, e.g. "kW".
    :returns: the word all lower, all upper, with swapped case and with the first letter flipped.
    """
    variants = {word.lower(), word.upper(), word.swapcase(), word[:1].swapcase() + word[1:]}
    return variants


def typo_variants(word: str) -> set[str]:
    """Builds typical typos of a word.

    :param word: the correct word, e.g. "kW".
    :returns: wrong case, a space after the first letter, a letter dropped, doubled or swapped, a trailing
        "s" - without the word itself.
    """
    variants = case_variants(word)
    if len(word) > 1:
        variants |= {word[:1] + " " + word[1:], word[:-1], word[1:], word + word[-1], word + "s"}
        variants |= {word[:i] + word[i + 1] + word[i] + word[i + 2 :] for i in range(len(word) - 1)}
        variants |= {word[:i] + word[i + 1 :] for i in range(len(word))}
    return variants - {word, ""}


UNICODE_LOOKALIKES = {"ohm": ["Ω", "Ohm", "OHM", "Ω"], "u": ["µ", "μ"], "2": ["²"], "3": ["³"], "deg": ["°"]}

NUMBERS = [
    "0", "1", "2", "2.5", "0.95", "-1", "+1", ".5", "5.", "2,5", "1e3", "1E3", "1e-3", "1e400", "-1e400", "1e-400",
    "NaN", "nan", "inf", "-inf", "Infinity", "0x10", "1_000", "1 000", "1'000", "00", "-0", "１", "٢", "2 ", " 2",
    "2  ", "\t", " ", "9007199254740993", "1.7976931348623157e308",
]

FORMULA_OPERATORS = [
    "+", "-", "*", "/", "^", "(", ")", "[", "]", "[*]", ",", ".", "<", "<=", "==", "!=", ">=", ">", "and", "or",
    "not", "true", "false",
]
FORMULA_MISTAKES = ["=", "=>", "=<", "<>", "**", "&&", "||", "!", "%", "//", "((", "))", "[]", "[-1]", "[99]", "..", ",,"]

JSON_TOKENS = [
    "{", "}", "[", "]", ":", ",", '""', "null", "true", "false", "0", "-0", "1e999", '"\\u0000"', '"\\ud800"',
    '"\\uDFFF"', '"\\"', '"\\x41"', "﻿", "[[[[[[[[", "]]]]]]]]", "{{", '{"":', "/*", "//", "'", "NaN", "undefined",
]

FORMAT_TAGS = ["gfc.library/1", "gfc.flow/1", "gfc.library/2", "gfc.flow/0", "gfc.Library/1", "gfc.flow", ""]
ENUMS = ["input", "output", "error", "warning", "info"]
PIN_REFERENCES = ["main.supply", "gen.outlets[0]", "gen.outlets[99]", "gen.outlets[-1]", "gen.outlets", "gen.", ".supply",
                  "gen.outlets[0", "gen.outlets[]", "gen.outlets[x]", "a.b.c", "outlets[*]"]
MESSAGE_PARTS = ["{", "}", "{}", "{P}", "{max(I)}", "{1 / 0}", "{{", "}}", "{unknown}"]


def quote(token: str) -> str:
    """Formats a token as an AFL++ dictionary value.

    :param token: the token.
    :returns: the token in double quotes; backslashes and double quotes get a backslash in front,
        non-printable bytes are written as backslash-x and two hex digits.
    """
    out = []
    for byte in token.encode("utf-8"):
        char = chr(byte)
        if char in '"\\':
            out.append("\\" + char)
        elif 0x20 <= byte < 0x7F:
            out.append(char)
        else:
            out.append(f"\\x{byte:02x}")
    return '"' + "".join(out) + '"'


def write(name: str, sections: dict[str, list[str]]) -> str:
    """Builds the text of one dictionary file.

    :param name: the dictionary name, written into the header.
    :param sections: the tokens by section title; empty, repeated and too long tokens are left out.
    :returns: a header, then each section as a comment followed by its tokens.
    """
    lines = [f"# AFL++ dictionary '{name}' - generated by tools/make_fuzz_dictionaries.py, do not edit (TST-004)."]
    seen: set[str] = set()
    for title, tokens in sections.items():
        lines.append(f"\n# {title}")
        for token in tokens:
            if token and token not in seen and len(token.encode()) <= MAX_TOKEN:
                seen.add(token)
                lines.append(quote(token))
    return "\n".join(lines) + "\n"


def settings_words() -> tuple[list[str], list[str], list[str]]:
    """Collects the words of the GUI settings file: its member names (src/gui/settings/settings.cppm), the
    key names of shortcuts (src/gui/ui/command.cppm) and the command ids (src/gui/editor, src/gui/app).

    :returns: the member names, the key and modifier names, and the command ids.
    """
    settings = read("src/gui/settings/settings.cppm")
    members = sorted(set(re.findall(r'\{ "([a-z_]+)", &detail::read', settings))
                     | set(re.findall(r'\.key = "([a-z_]+)"', settings)))
    command = read("src/gui/ui/command.cppm")
    names_block = command[command.index("KEY_NAMES") :]
    names_block = names_block[: names_block.index("};")]
    keys = re.findall(r'"([^"]+)"', names_block) + ["Ctrl", "Shift", "Alt", "Ctrl+", "Shift+", "Alt+", "+", "++"]
    sources = [p for p in (ROOT / "src" / "gui").rglob("*.cppm") if p.parent.name in ("editor", "app")]
    ids = sorted({i for p in sources for i in re.findall(r'"((?:file|edit|view|help)\.[a-z_.]+)"', p.read_text(encoding="utf-8"))})
    return members, keys, ids


def settings_dictionary() -> str:
    """Builds the dictionary of the GUI settings file.

    :returns: the content of settings.dict.
    """
    members, keys, ids = settings_words()
    return write("settings", {
        "member names (right)": [f'"{m}"' for m in members] + [f'"{m}":' for m in members],
        "member names (typos)": sorted({f'"{t}"' for m in members for t in typo_variants(m)}),
        "themes (right and wrong)": sorted({t for theme in ("dark", "light") for t in case_variants(theme)} | {"purple"}),
        "keys and modifiers (right)": keys,
        "keys and modifiers (wrong)": sorted({t for k in ("Ctrl", "Shift", "Alt", "Delete", "PageUp") for t in typo_variants(k)}
                                             | {"Meta", "Cmd", "Super", "Ctrl+Ctrl"}),
        "command ids": ids,
    })


def recovery_dictionary() -> str:
    """Builds the dictionary of the file with unsaved changes (src/gui/editor/recovery.cppm).

    :returns: the content of recovery.dict.
    """
    source = read("src/gui/editor/recovery.cppm")
    members = sorted(set(re.findall(r'\.key = "([a-z_]+)"', source)))
    tag = re.findall(r'RECOVERY_FORMAT = "([^"]+)"', source)
    return write("recovery", {
        "member names (right)": [f'"{m}"' for m in members] + [f'"{m}":' for m in members],
        "member names (typos)": sorted({f'"{t}"' for m in members for t in typo_variants(m)}),
        "format tags": [f'"{t}"' for t in tag] + ['"gfc.recovery/2"', '"gfc.recovery"'],
    })


def dictionaries() -> dict[str, str]:
    """Builds every dictionary file.

    :returns: the content of each file, by file name.
    """
    units, kinds = catalogue()
    unit_typos = sorted({typo for unit in units for typo in typo_variants(unit)} - set(units))
    lookalikes = sorted({v for values in UNICODE_LOOKALIKES.values() for v in values})
    quantities = sorted({f"{number} {unit}" for number in ("2", "2.5") for unit in units}
                        | {f"2{unit}" for unit in units} | {f"2 {typo}" for typo in unit_typos[:200]})
    keys = document_keys()
    names = example_strings()
    funcs = functions()
    return {
        "quantity.dict": write("quantity", {
            "unit symbols (right)": units,
            "unit symbols (typos: case, spaces, missing or extra letters)": unit_typos,
            "look-alike characters": lookalikes,
            "numbers (right and wrong)": NUMBERS,
            "whole quantities": quantities,
        }),
        "formula.dict": write("formula", {
            "functions (right)": [f + "(" for f in funcs] + funcs,
            "functions (typos)": sorted({t + "(" for f in funcs for t in typo_variants(f)}),
            "operators and keywords (right)": FORMULA_OPERATORS,
            "operators (wrong)": FORMULA_MISTAKES,
            "names from the examples": [n for n in names if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_.\[\]*]*", n)],
        }),
        "documents.dict": write("documents", {
            "member names (right)": [f'"{k}"' for k in keys] + [f'"{k}":' for k in keys],
            "member names (typos)": sorted({f'"{t}"' for k in keys for t in typo_variants(k)}),
            "kinds (right)": kinds,
            "kinds (typos)": sorted({t for k in kinds for t in case_variants(k) | {k.replace("_", " "), k.replace("_", "")}} - set(kinds)),
            "enumerations (right and wrong case)": sorted(set(ENUMS) | {t for e in ENUMS for t in case_variants(e)}),
            "format tags": FORMAT_TAGS,
            "pin references (right and wrong)": PIN_REFERENCES,
            "message placeholders": MESSAGE_PARTS,
            "names and values from the examples": names,
        }),
        "json.dict": write("json", {"JSON tokens (right and wrong)": JSON_TOKENS}),
        "settings.dict": settings_dictionary(),
        "recovery.dict": recovery_dictionary(),
        "cli.dict": write("cli", {
            "commands and options (right)": cli_words(),
            "commands and options (typos)": sorted({t for w in cli_words() for t in typo_variants(w)}),
            "paths": [".", "..", "/", "examples", "examples/libraries", "examples/flows/festival.json", "-", "--", "", " "],
        }),
    }


def main() -> int:
    """Writes the dictionaries, or with --check reports whether they are up to date.

    :returns: the process exit code, 1 if --check found an outdated file.
    """
    check = "--check" in sys.argv[1:]
    stale = []
    for name, content in dictionaries().items():
        path = OUT / name
        if path.exists() and path.read_text(encoding="utf-8") == content:
            continue
        if check:
            stale.append(name)
        else:
            OUT.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
            print(f"wrote {path.relative_to(ROOT)} ({content.count(chr(10) + chr(34))} tokens)")
    if stale:
        print(f"out of date: {', '.join(stale)} - run tools/make_fuzz_dictionaries.py", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
