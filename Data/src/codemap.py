"""Find your way in the sources without reading whole files.

  python Data/src/codemap.py find <words>     files whose path or description has every word
  python Data/src/codemap.py outline <file>   functions, classes and line ranges of one file
  python Data/src/codemap.py where <name>     where a function, method or class is defined

Covers the engine (Data/src) and OpenNeoUA Studio (OpenNeoUAStudio). The
description of a file is its first line, so keep that line up to date.
"""

import argparse
import ast
from pathlib import Path
import re
import sys

SRC = Path(__file__).resolve().parent
REPO = SRC.parents[1]
ROOTS = (SRC, REPO / "OpenNeoUAStudio")
SKIP = {"third_party", "build", "dist", "work", "docs", "__pycache__", ".venv", "caches"}
CPP = {".cpp", ".h"}
NOT_FUNCTIONS = {"if", "for", "while", "switch", "return", "catch", "sizeof", "else", "do"}


def sources():
    for root in ROOTS:
        if not root.is_dir():
            continue
        for path in sorted(root.rglob("*")):
            if path.suffix in CPP | {".py"} and not SKIP.intersection(path.relative_to(root).parts):
                yield path


def read(path):
    return path.read_text(encoding="utf-8-sig", errors="replace")


def shown(path):
    try:
        return path.relative_to(REPO).as_posix()
    except ValueError:
        return path.as_posix()


def description(text):
    first = text.lstrip().split("\n", 1)[0].strip()
    if first.startswith(("//", "#", '"""', 'r"""', "/*")) and not first.startswith(("#include", "#if", "#pragma")):
        return first.lstrip('/#*r" ').rstrip('" */')
    return ""


def python_symbols(text):
    found = []

    def visit(node, prefix):
        for item in getattr(node, "body", []):
            if isinstance(item, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
                kind = "class " if isinstance(item, ast.ClassDef) else "def "
                name = prefix + item.name
                found.append((item.lineno, item.end_lineno, name, kind + name))
                if isinstance(item, ast.ClassDef):
                    visit(item, name + ".")

    visit(ast.parse(text), "")
    return found


def blanked(text):
    """The same text with comments, strings and preprocessor lines blanked out: offsets and lines are kept."""
    pattern = (r'//[^\n]*|/\*.*?\*/|R"(\w*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|'
               r"(?<![0-9A-Za-z_])'(?:\\.|[^'\\\n])*'|^[ \t]*#(?:\\\r?\n|[^\n])*")
    return re.sub(pattern, lambda m: re.sub(r"[^\n]", " ", m.group()), text, flags=re.S | re.M)


def cpp_symbols(text):
    """Function bodies and types, read from the brace structure (no compiler needed)."""
    code = blanked(text)
    found, stack, start, line = [], [], 0, 1
    line_at = 1  # line of `start`
    for match in re.finditer(r"[{};\n]", code):
        char = match.group()
        if char == "\n":
            line += 1
            continue
        if char == "{":
            raw = code[start:match.start()]
            head = " ".join(raw.split())
            first = line_at + raw[:len(raw) - len(raw.lstrip())].count("\n")
            head = re.sub(r"^(?:(?:public|private|protected)\s*:\s*)+", "", head)
            scope = "code"
            name = ""
            if not stack or stack[-1][0] != "code":
                kind = re.match(r"(?:template\s*<.*?>\s*)?(?:typedef\s+)?(namespace|class|struct|union|enum(?:\s+class)?)\b\s*([\w:]*)", head)
                if (kind and "(" not in head.split("{")[0]) or head.startswith("extern"):
                    word = kind.group(1) if kind else "extern"
                    scope = "scope" if word in ("namespace", "extern") else "type"
                    if word.startswith("enum"):
                        scope = "code"
                    name = kind.group(2) if kind and scope == "type" else ""
                elif "(" in head:
                    call = re.search(r"([\w:~]+(?:\s*operator\s*[^\s(]+)?|operator\s*[^\s(]+)\s*\(", head)
                    if call and call.group(1) not in NOT_FUNCTIONS and "=" not in head[:call.start()]:
                        name = call.group(1)
            stack.append((scope, first, name, head))
        elif char == "}" and stack:
            _, first, name, head = stack.pop()
            if name:
                outer = "::".join(item[2] for item in stack if item[2])
                found.append((first, line, (outer + "::" if outer else "") + name, head))
        start, line_at = match.end(), line
    return sorted(found)


def symbols(path):
    text = read(path)
    return python_symbols(text) if path.suffix == ".py" else cpp_symbols(text)


def resolve(name):
    for base in (Path.cwd(), REPO, SRC, REPO / "OpenNeoUAStudio"):
        if (base / name).is_file():
            return base / name
    matches = [path for path in sources() if path.as_posix().endswith("/" + name.replace("\\", "/"))]
    if len(matches) == 1:
        return matches[0]
    sys.exit("Several files match:\n" + "\n".join(map(shown, matches)) if matches else f"No such file: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("find").add_argument("words", nargs="+")
    commands.add_parser("outline").add_argument("file")
    commands.add_parser("where").add_argument("name")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    if args.command == "outline":
        path = resolve(args.file)
        for first, last, _, head in symbols(path):
            print(f"{first}-{last} {head[:150]}")
        return 0
    hits = 0
    for path in sources():
        text = read(path)
        if args.command == "find":
            line = f"{shown(path)} ({text.count(chr(10)) + 1}) {description(text)}"
            if all(word.lower() in line.lower() for word in args.words):
                print(line)
                hits += 1
        elif re.split(r"::|\.", args.name)[-1] in text:
            for first, last, name, head in symbols(path):
                if re.search(r"(?:^|::|\.)" + re.escape(args.name) + "$", name):
                    print(f"{shown(path)}:{first}-{last} {head[:150]}")
                    hits += 1
    if not hits:
        print("Nothing found.")
    return 0 if hits else 1


if __name__ == "__main__":
    raise SystemExit(main())
