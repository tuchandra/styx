"""Reader/writer for Supergiant's SJSON (the `Key = value`, comma-less JSON variant in Content/Game)."""

from dataclasses import dataclass
from pathlib import Path


@dataclass
class Bare:
    """Unquoted token (number, bool, identifier) kept verbatim so round-trips don't change it."""

    text: str


class SjsonError(ValueError):
    pass


class _Parser:
    def __init__(self, text: str, source: str):
        self.text = text
        self.pos = 0
        self.source = source

    def fail(self, message: str) -> SjsonError:
        line = self.text.count("\n", 0, self.pos) + 1
        return SjsonError(f"{self.source}:{line}: {message}")

    def skip(self) -> None:
        text = self.text
        while self.pos < len(text):
            ch = text[self.pos]
            if ch in " \t\r\n,":
                self.pos += 1
            elif text.startswith("//", self.pos):
                end = text.find("\n", self.pos)
                self.pos = len(text) if end == -1 else end
            elif text.startswith("/*", self.pos):
                end = text.find("*/", self.pos)
                if end == -1:
                    raise self.fail("unterminated comment")
                self.pos = end + 2
            else:
                break

    def value(self):
        self.skip()
        if self.pos >= len(self.text):
            raise self.fail("unexpected end of file")
        ch = self.text[self.pos]
        if ch == "{":
            return self.obj()
        if ch == "[":
            return self.arr()
        if self.text.startswith('"""', self.pos):
            end = self.text.find('"""', self.pos + 3)
            if end == -1:
                raise self.fail("unterminated triple-quoted string")
            s = self.text[self.pos + 3 : end]
            self.pos = end + 3
            return s
        if ch == '"':
            return self.string()
        return Bare(self.token())

    def string(self) -> str:
        # Backslashes are literal (paths like "Tilesets\Tartarus\X"); only \" escapes a quote.
        self.pos += 1
        out = []
        text = self.text
        while True:
            if self.pos >= len(text):
                raise self.fail("unterminated string")
            ch = text[self.pos]
            if ch == "\\" and self.pos + 1 < len(text) and text[self.pos + 1] == '"':
                out.append('"')
                self.pos += 2
            elif ch == '"':
                self.pos += 1
                return "".join(out)
            else:
                out.append(ch)
                self.pos += 1

    def token(self) -> str:
        start = self.pos
        text = self.text
        while self.pos < len(text) and text[self.pos] not in " \t\r\n,{}[]=\"":
            self.pos += 1
        if self.pos == start:
            raise self.fail(f"unexpected character {text[self.pos]!r}")
        return text[start : self.pos]

    def obj(self) -> dict:
        self.pos += 1
        result: dict = {}
        while True:
            self.skip()
            if self.pos >= len(self.text):
                raise self.fail("unterminated object")
            if self.text[self.pos] == "}":
                self.pos += 1
                return result
            key = self.string() if self.text[self.pos] == '"' else self.token()
            self.skip()
            if self.text[self.pos] != "=":
                raise self.fail(f"expected '=' after key {key!r}")
            self.pos += 1
            result[key] = self.value()

    def arr(self) -> list:
        self.pos += 1
        result = []
        while True:
            self.skip()
            if self.pos >= len(self.text):
                raise self.fail("unterminated array")
            if self.text[self.pos] == "]":
                self.pos += 1
                return result
            result.append(self.value())


def loads(text: str, source: str = "<string>"):
    parser = _Parser(text.lstrip("﻿"), source)
    parser.skip()
    if parser.text.startswith("{", parser.pos):
        return parser.value()
    # Some files omit the outer braces.
    parser.text = "{" + parser.text[parser.pos :] + "\n}"
    parser.pos = 0
    return parser.value()


def load(path: Path):
    return loads(path.read_text(encoding="utf-8-sig"), str(path))


def _dump(value, indent: int, out: list[str]) -> None:
    pad = "  " * indent
    match value:
        case dict():
            out.append("{\n")
            for key, item in value.items():
                out.append(f"{pad}  {key} = ")
                _dump(item, indent + 1, out)
                out.append("\n")
            out.append(f"{pad}}}")
        case list():
            out.append("[\n")
            for item in value:
                out.append(f"{pad}  ")
                _dump(item, indent + 1, out)
                out.append("\n")
            out.append(f"{pad}]")
        case Bare(text=text):
            out.append(text)
        case str():
            out.append('"' + value.replace('"', '\\"') + '"')
        case bool():
            out.append("true" if value else "false")
        case int() | float():
            out.append(repr(value))
        case _:
            raise TypeError(f"cannot encode {type(value).__name__}")


def dumps(value) -> str:
    out: list[str] = []
    _dump(value, 0, out)
    return "".join(out) + "\n"
