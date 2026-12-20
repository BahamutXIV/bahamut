"""Read literal Lua settings text without executing Lua.

Consumers keep their own assignment patterns and match them against the text
this module returns.
"""

from __future__ import annotations


def StripLuaLineComments(text: str) -> str:
    """Drop `--` line comments that sit outside quoted strings.

    A backslash escapes the next character inside a string. Quote state resets
    at each line end because a Lua short string cannot span lines. The line
    count is preserved.
    """
    stripped: list[str] = []
    quote = ""
    index = 0
    length = len(text)
    while index < length:
        char = text[index]
        if char == "\n":
            quote = ""
            stripped.append(char)
            index += 1
        elif quote:
            stripped.append(char)
            if char == "\\" and index + 1 < length and text[index + 1] != "\n":
                stripped.append(text[index + 1])
                index += 1
            elif char == quote:
                quote = ""
            index += 1
        elif char in ("'", '"'):
            quote = char
            stripped.append(char)
            index += 1
        elif char == "-" and text[index + 1 : index + 2] == "-":
            while index < length and text[index] != "\n":
                index += 1
        else:
            stripped.append(char)
            index += 1

    return "".join(stripped)
