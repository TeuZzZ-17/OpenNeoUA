"""Compact decimal text for numeric script parameters and the engine's boolean words."""


import re
from decimal import Decimal, ROUND_HALF_UP, localcontext


def parse_bounded_int(text: str, minimum: int, maximum: int) -> int | None:
    """Strict base-0 integer (decimal, C octal or hex), matching engine IDs."""
    word = text.strip()
    if not re.fullmatch(r"[+-]?(?:0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*)", word):
        return None
    unsigned = word.lstrip("+-")
    base = 16 if unsigned.lower().startswith("0x") else 8 if unsigned.startswith("0") else 10
    try:
        value = int(word, base)
    except ValueError:
        return None
    return value if minimum <= value <= maximum else None


def parse_bool(text: str) -> bool | None:
    """Read a yes/no value the way the engine does (StrParseBool): yes/true/on, no/false/off
    or a whole number (non-zero = true). None when the text is none of these."""
    word = text.strip().casefold()
    if word in ("yes", "true", "on"):
        return True
    if word in ("no", "false", "off"):
        return False
    try:
        # strtol base 0 also reads a leading-zero number as octal ("01" = on).
        octal = len(word.lstrip("+-")) > 1 and word.lstrip("+-")[0] == "0" and word.lstrip("+-").isdigit()
        return int(word, 8 if octal else 0) != 0
    except ValueError:
        return None


def format_number(value: float, decimals: int = 2) -> str:
    # Match QDoubleSpinBox at exact midpoints, including negative coordinates.
    with localcontext() as context:
        context.rounding = ROUND_HALF_UP
        text = format(Decimal.from_float(float(value)), f".{decimals}f")
    if decimals:
        text = text.rstrip("0").rstrip(".")
    return "0" if text == "-0" else text
