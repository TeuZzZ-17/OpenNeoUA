"""Script value parsing shared by the FX model: engine tokenizer, C-style number reads, ranges, lists, tints and number formatting."""

from __future__ import annotations

import math
import re
from studio.formats.script_numbers import format_number as _script_number, parse_bool


# Runtime limits shared with the engine parser.
MAX_COUNT = 32


def engine_tokens(line: str) -> tuple[str, str] | None:
    """Split one script line exactly like ParseChainFXBlock does.

    ``;#!`` re-activates the rest of a commented line, everything after the
    first ``;`` is a comment, and ``=``, spaces and tabs all separate tokens.
    Only the first token after the key is the value.
    """

    marker = line.find(";#!")
    if marker >= 0:
        line = line[marker + 3:]
    line = re.split(r"[;\r\n]", line, maxsplit=1)[0]
    parts = [part for part in re.split(r"[= \t]+", line) if part]
    if not parts:
        return None
    return parts[0], (parts[1] if len(parts) > 1 else "")


def _key(line: str) -> str:
    tokens = engine_tokens(line)
    return tokens[0].casefold() if tokens else ""


def _strtod_prefix(text: str) -> tuple[float, int]:
    """Return a C ``stof``-style prefix parse: (value, consumed characters)."""

    match = re.match(
        r"\s*[+-]?(?:\d+\.?\d*(?:[eE][+-]?\d+)?|\.\d+(?:[eE][+-]?\d+)?"
        r"|inf(?:inity)?|nan)", text, re.IGNORECASE)
    if match is None:
        return 0.0, 0
    try:
        return float(match.group(0)), match.end()
    except ValueError:
        return 0.0, 0


def _stof(text: str) -> float:
    return _strtod_prefix(text)[0]


def _stol(text: str) -> tuple[int, int]:
    """C ``stol`` with base 0 (accepts 0x.. hex); returns (value, consumed)."""

    match = re.match(r"\s*([+-]?)(0[xX][0-9a-fA-F]+|0[0-7]*|[1-9]\d*)", text)
    if match is None:
        return 0, 0
    sign = -1 if match.group(1) == "-" else 1
    digits = match.group(2)
    if digits.lower().startswith("0x"):
        value = int(digits, 16)
    elif len(digits) > 1 and digits.startswith("0"):
        value = int(digits, 8)
    else:
        value = int(digits)
    return sign * value, match.end()


def script_int(text: str | None, default: int = 0) -> int:
    """Integer value of a script field the way the engine's stol reads it."""

    if not text:
        return default
    value, used = _stol(text)
    return value if used else default


def debuff_link(text: str | None, default: int) -> tuple[int, str]:
    """(ID, name) of a debuff_id value: the engine takes either one."""

    value = (text or "").strip()
    if value and not value[0].isdigit() and value[0] not in "+-":
        return default, value
    return script_int(value, default), ""


def _full_float(text: str) -> float | None:
    value, used = _strtod_prefix(text)
    if used != len(text) or not text:
        return None
    return value if math.isfinite(value) else None


def _disable_genesis_value(text: str) -> str:
    """disable_genesis as the preview uses it: "1" (any true boolean form), "at_death", "at_birth" or ""."""
    word = text.strip().casefold()
    if word in ("at_death", "at_birth"):
        return word
    return "1" if parse_bool(word) is True else ""


def _full_int(text: str) -> int | None:
    if not text:
        return None
    try:
        return int(text, 0)
    except ValueError:
        return None


def split_tuple(text: str | None, count: int) -> list[str] | None:
    """``SplitTupleValue``: exactly *count* non-empty ``a|b|c`` parts, else None."""

    if text is None:
        return None
    parts = text.split("|")
    if len(parts) != count or not all(parts):
        return None
    return parts


def parse_float_range(text: str) -> tuple[float, float] | None:
    """``ParseFloatRangeValue``: fixed ``v`` or ``min~max`` (order normalized)."""

    parts = text.split("~")
    if len(parts) == 1:
        value = _full_float(text)
        return None if value is None else (value, value)
    if len(parts) != 2:
        return None
    low, high = _full_float(parts[0]), _full_float(parts[1])
    if low is None or high is None:
        return None
    return (min(low, high), max(low, high))


def parse_int_range(text: str) -> tuple[int, int] | None:
    parts = text.split("~")
    if len(parts) == 1:
        value = _full_int(text)
        return None if value is None else (value, value)
    if len(parts) != 2:
        return None
    low, high = _full_int(parts[0]), _full_int(parts[1])
    if low is None or high is None:
        return None
    return (min(low, high), max(low, high))


def parse_int_list(text: str, *, allow_zero: bool,
                   max_items: int = MAX_COUNT) -> list[int] | None:
    """``ParseInt16ListValue``: ``|`` list of positive (or >=0) int16."""

    parts = text.split("|")
    if not text or len(parts) > max_items:
        return None
    values = []
    for part in parts:
        value = _full_int(part)
        if value is None or value > 32767 or value < (0 if allow_zero else 1):
            return None
        values.append(value)
    return values


def parse_tint(text: str) -> tuple[int, int, int, int] | None:
    """R|G|B[|A], each 0..255 (clamped); None when malformed."""

    parts = text.split("|")
    if len(parts) not in (3, 4):
        return None
    values = []
    for part in parts:
        value = _full_int(part)
        if value is None:
            return None
        values.append(max(0, min(255, value)))
    if len(values) == 3:
        values.append(255)
    return tuple(values)


def format_number(value: float) -> str:
    if not math.isfinite(value):
        return "0"
    return _script_number(value)


def format_range(low: float, high: float) -> str:
    if abs(low - high) < 1e-9:
        return format_number(low)
    return f"{format_number(low)}~{format_number(high)}"


def _positive_scale(values: dict[str, str], prefix: str) -> tuple[float, float, float]:
    """ParseVPScaleParam: finite and > 0, otherwise 1.0."""

    parts = split_tuple(values.get(f"{prefix}scale_xyz"), 3)
    if parts is None:
        return (1.0, 1.0, 1.0)
    result = []
    for text in parts:
        value = _stof(text)
        result.append(value if math.isfinite(value) and value > 0 else 1.0)
    return tuple(result)


def _non_negative_int(text: str | None, default: int = 0) -> int:
    value = script_int(text, default)
    return value if value > 0 else 0
