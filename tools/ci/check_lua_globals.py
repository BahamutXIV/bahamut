#!/usr/bin/env python3
"""Flag cross-player Lua global-state leaks in the event script tree.

All player event scripts run as coroutines on one shared lua_State. Any
assignment without `local` writes to the shared _G, so per-player state held
in a bare global is visible to and clobberable by every other player's
coroutine across a callClientFunction/wait/kickEvent yield. This checker
finds those writes so the gate can fail the build on any new one.

It is AST-aware, not regex-based: a real Lua tokenizer (comments, short and
long strings, long brackets) feeds a recursive-descent walker that tracks
lexical scopes (local declarations, `local function`, function parameters,
numeric/generic for variables) and function-nesting depth. It flags a
STATEMENT-position assignment whose left-hand side is a bare identifier
(not a.b, not a[k], not a call result) when that identifier is neither
local-in-scope nor whitelisted, and the write sits inside a function body
(where a coroutine yield can interleave another player). Table-constructor
fields (`{ Name = value }`), string and comment content, and field/index
assignments are all correctly excluded.

Exit code 0 when clean, 1 when any offender is found (or on a parse error).
"""

import argparse
import os
import sys

# Names that are legitimately written as bare globals. `bahamut` is the shared
# module table, initialized once via `bahamut = bahamut or {}` and thereafter
# only ever mutated by field (bahamut.x = ...), which this checker does not flag.
# `bit` is the LuaJIT host-provided bit library: scripts/globals/actions.lua
# installs a constant function table only when the host did not provide one
# (bare spec sandboxes), never overwrites the host library, and the table holds
# no per-player state, so the write cannot leak across coroutines.
WHITELIST = {
    "bahamut",
    "bit",
}

KEYWORDS = {
    "and",
    "break",
    "do",
    "else",
    "elseif",
    "end",
    "false",
    "for",
    "function",
    "goto",
    "if",
    "in",
    "local",
    "nil",
    "not",
    "or",
    "repeat",
    "return",
    "then",
    "true",
    "until",
    "while",
}

# Binary operators that continue an expression (so parse_exp keeps consuming).
BINOPS = {
    "+",
    "-",
    "*",
    "/",
    "//",
    "%",
    "^",
    "..",
    "==",
    "~=",
    "!=",
    "<",
    ">",
    "<=",
    ">=",
    "&",
    "|",
    "~",
    "<<",
    ">>",
    "and",
    "or",
}
UNOPS = {"-", "not", "#", "~"}


class LuaSyntaxError(Exception):
    pass


class Token:
    __slots__ = ("kind", "value", "line")

    def __init__(self, kind, value, line):
        self.kind = kind  # name, keyword, string, number, op, eof
        self.value = value
        self.line = line

    def __repr__(self):
        return f"Token({self.kind!r}, {self.value!r}, L{self.line})"


def _long_bracket_level(src, i):
    """If src[i] opens a long bracket [[ / [=[ / [==[ ..., return (level, body_start).

    Otherwise return None. i must point at '['.
    """
    j = i + 1
    eqs = 0
    while j < len(src) and src[j] == "=":
        eqs += 1
        j += 1
    if j < len(src) and src[j] == "[":
        return eqs, j + 1
    return None


def _read_long_bracket(src, body_start, level, line):
    """Read a long-bracket string/comment body. Return (end_index, newlines)."""
    close = "]" + ("=" * level) + "]"
    end = src.find(close, body_start)
    if end == -1:
        raise LuaSyntaxError(f"unterminated long bracket opened near line {line}")
    newlines = src.count("\n", body_start, end)
    return end + len(close), newlines


def tokenize(src, path):
    """Tokenize Lua source; string tokens carry no literal body."""
    tokens = []
    i = 0
    n = len(src)
    line = 1
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
            continue
        if c in " \t\r\f\v":
            i += 1
            continue
        if c == "-" and i + 1 < n and src[i + 1] == "-":
            if i + 2 < n and src[i + 2] == "[":
                lb = _long_bracket_level(src, i + 2)
                if lb is not None:
                    level, body_start = lb
                    i, newlines = _read_long_bracket(src, body_start, level, line)
                    line += newlines
                    continue
            j = src.find("\n", i)
            if j == -1:
                break
            i = j
            continue
        if c == "[":
            lb = _long_bracket_level(src, i)
            if lb is not None:
                level, body_start = lb
                start_line = line
                i, newlines = _read_long_bracket(src, body_start, level, line)
                line += newlines
                tokens.append(Token("string", None, start_line))
                continue
        if c in "\"'":
            quote = c
            start_line = line
            j = i + 1
            while j < n:
                ch = src[j]
                if ch == "\\":
                    if j + 1 < n and src[j + 1] == "\n":
                        line += 1
                    j += 2
                    continue
                if ch == "\n":
                    raise LuaSyntaxError(
                        f"{path}: unterminated string at line {start_line}"
                    )
                if ch == quote:
                    j += 1
                    break
                j += 1
            else:
                raise LuaSyntaxError(
                    f"{path}: unterminated string at line {start_line}"
                )
            tokens.append(Token("string", None, start_line))
            i = j
            continue
        if c.isdigit() or (c == "." and i + 1 < n and src[i + 1].isdigit()):
            j = i
            if c == "0" and i + 1 < n and src[i + 1] in "xX":
                j = i + 2
                while j < n and (
                    src[j] in "0123456789abcdefABCDEF.pP"
                    or (src[j] in "+-" and src[j - 1] in "pP")
                ):
                    j += 1
            else:
                while j < n and (
                    src[j].isdigit()
                    or src[j] in ".eE"
                    or (src[j] in "+-" and src[j - 1] in "eE")
                ):
                    j += 1
            tokens.append(Token("number", src[i:j], line))
            i = j
            continue
        if c.isalpha() or c == "_":
            j = i
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            word = src[i:j]
            tokens.append(Token("keyword" if word in KEYWORDS else "name", word, line))
            i = j
            continue
        # Operators / punctuation (longest match first)
        three = src[i : i + 3]
        if three == "...":
            tokens.append(Token("op", "...", line))
            i += 3
            continue
        two = src[i : i + 2]
        if two in ("==", "~=", "!=", "<=", ">=", "..", "::", "//", "<<", ">>"):
            tokens.append(Token("op", two, line))
            i += 2
            continue
        if c in "+-*/%^#&~|<>=(){}[];:,.":
            tokens.append(Token("op", c, line))
            i += 1
            continue
        raise LuaSyntaxError(f"{path}: unexpected character {c!r} at line {line}")
    tokens.append(Token("eof", None, line))
    return tokens


class Finding:
    def __init__(self, path, line, name, kind):
        self.path = path
        self.line = line
        self.name = name
        self.kind = kind  # "assign" or "funcdef"


class Parser:
    def __init__(self, tokens, path):
        self.toks = tokens
        self.pos = 0
        self.path = path
        self.scopes = [set()]  # stack of lexical scopes (sets of local names)
        self.func_depth = 0
        self.findings = []

    def peek(self, ahead=0):
        return self.toks[min(self.pos + ahead, len(self.toks) - 1)]

    def next(self):
        t = self.toks[self.pos]
        if self.pos < len(self.toks) - 1:
            self.pos += 1
        return t

    def at_eof(self):
        return self.peek().kind == "eof"

    def is_op(self, value, ahead=0):
        t = self.peek(ahead)
        return t.kind == "op" and t.value == value

    def is_kw(self, value, ahead=0):
        t = self.peek(ahead)
        return t.kind == "keyword" and t.value == value

    def expect_op(self, value):
        if not self.is_op(value):
            raise LuaSyntaxError(
                f"{self.path}: expected {value!r}, got {self.peek()!r}"
            )
        return self.next()

    def expect_kw(self, value):
        if not self.is_kw(value):
            raise LuaSyntaxError(
                f"{self.path}: expected keyword {value!r}, got {self.peek()!r}"
            )
        return self.next()

    def expect_name(self):
        t = self.peek()
        if t.kind != "name":
            raise LuaSyntaxError(f"{self.path}: expected name, got {t!r}")
        return self.next()

    def declare(self, name):
        self.scopes[-1].add(name)

    def is_local(self, name):
        for scope in self.scopes:
            if name in scope:
                return True
        return False

    def push_scope(self):
        self.scopes.append(set())

    def pop_scope(self):
        self.scopes.pop()

    def parse_chunk(self):
        self.parse_block()
        if not self.at_eof():
            raise LuaSyntaxError(f"{self.path}: trailing tokens at {self.peek()!r}")

    def parse_block(self):
        while True:
            t = self.peek()
            if t.kind == "eof":
                return
            if t.kind == "keyword" and t.value in ("end", "else", "elseif", "until"):
                return
            if self.is_op(";"):
                self.next()
                continue
            if t.kind == "keyword" and t.value == "return":
                self.next()
                if not self._at_block_end() and not self.is_op(";"):
                    self.parse_explist()
                if self.is_op(";"):
                    self.next()
                return
            self.parse_statement()

    def _at_block_end(self):
        t = self.peek()
        if t.kind == "eof":
            return True
        return t.kind == "keyword" and t.value in ("end", "else", "elseif", "until")

    def parse_statement(self):
        t = self.peek()
        if t.kind == "keyword":
            kw = t.value
            if kw == "local":
                self.parse_local()
                return
            if kw == "function":
                self.parse_global_function()
                return
            if kw == "if":
                self.parse_if()
                return
            if kw == "while":
                self.parse_while()
                return
            if kw == "for":
                self.parse_for()
                return
            if kw == "do":
                self.next()
                self.push_scope()
                self.parse_block()
                self.pop_scope()
                self.expect_kw("end")
                return
            if kw == "repeat":
                self.parse_repeat()
                return
            if kw == "break":
                self.next()
                return
            if kw == "goto":
                self.next()
                self.expect_name()
                return
            raise LuaSyntaxError(
                f"{self.path}: unexpected keyword {kw!r} at line {t.line}"
            )
        if self.is_op("::"):
            self.next()
            self.expect_name()
            self.expect_op("::")
            return
        self.parse_exprstat()

    def parse_local(self):
        self.expect_kw("local")
        if self.is_kw("function"):
            self.next()
            name = self.expect_name()
            # `local function f` binds f in the current scope before the body,
            # so the function can refer to itself.
            self.declare(name.value)
            self.parse_funcbody(is_method=False)
            return
        names = [self.expect_name().value]
        self._skip_attrib()
        while self.is_op(","):
            self.next()
            names.append(self.expect_name().value)
            self._skip_attrib()
        if self.is_op("="):
            self.next()
            self.parse_explist()
        # Locals come into scope after their initializer is evaluated.
        for name in names:
            self.declare(name)

    def _skip_attrib(self):
        # Lua 5.4 <const> / <close> attribute.
        if self.is_op("<"):
            self.next()
            self.expect_name()
            self.expect_op(">")

    def parse_global_function(self):
        self.expect_kw("function")
        first = self.expect_name()
        dotted = False
        is_method = False
        while self.is_op("."):
            self.next()
            self.expect_name()
            dotted = True
        if self.is_op(":"):
            self.next()
            self.expect_name()
            dotted = True
            is_method = True
        if (
            not dotted
            and not self.is_local(first.value)
            and first.value not in WHITELIST
        ):
            # `function Name()` at any depth defines a bare global Name.
            self.flag(first.line, first.value, "funcdef")
        self.parse_funcbody(is_method=is_method)

    def flag(self, line, name, kind):
        # Only writes inside a function body can interleave across a coroutine
        # yield. File-scope (depth 0) writes run once at load.
        if self.func_depth >= 1:
            self.findings.append(Finding(self.path, line, name, kind))

    def parse_funcbody(self, is_method):
        self.expect_op("(")
        params = []
        if is_method:
            params.append("self")
        if not self.is_op(")"):
            while True:
                if self.is_op("..."):
                    self.next()
                    break
                params.append(self.expect_name().value)
                if self.is_op(","):
                    self.next()
                    continue
                break
        self.expect_op(")")
        self.func_depth += 1
        self.push_scope()
        for p in params:
            self.declare(p)
        self.parse_block()
        self.pop_scope()
        self.func_depth -= 1
        self.expect_kw("end")

    def parse_if(self):
        self.expect_kw("if")
        self.parse_exp()
        self.expect_kw("then")
        self.push_scope()
        self.parse_block()
        self.pop_scope()
        while self.is_kw("elseif"):
            self.next()
            self.parse_exp()
            self.expect_kw("then")
            self.push_scope()
            self.parse_block()
            self.pop_scope()
        if self.is_kw("else"):
            self.next()
            self.push_scope()
            self.parse_block()
            self.pop_scope()
        self.expect_kw("end")

    def parse_while(self):
        self.expect_kw("while")
        self.parse_exp()
        self.expect_kw("do")
        self.push_scope()
        self.parse_block()
        self.pop_scope()
        self.expect_kw("end")

    def parse_for(self):
        self.expect_kw("for")
        first = self.expect_name()
        self.push_scope()
        if self.is_op("="):
            self.next()
            self.declare(first.value)
            self.parse_exp()
            self.expect_op(",")
            self.parse_exp()
            if self.is_op(","):
                self.next()
                self.parse_exp()
        else:
            names = [first.value]
            while self.is_op(","):
                self.next()
                names.append(self.expect_name().value)
            self.expect_kw("in")
            self.parse_explist()
            for name in names:
                self.declare(name)
        self.expect_kw("do")
        self.parse_block()
        self.pop_scope()
        self.expect_kw("end")

    def parse_repeat(self):
        self.expect_kw("repeat")
        self.push_scope()
        self.parse_block()
        self.expect_kw("until")
        # The until-condition can see the loop body's locals.
        self.parse_exp()
        self.pop_scope()

    def parse_exprstat(self):
        targets = [self.parse_suffixedexp()]
        while self.is_op(","):
            self.next()
            targets.append(self.parse_suffixedexp())
        if self.is_op("="):
            self.next()
            for bare, name, line in targets:
                if bare and not self.is_local(name) and name not in WHITELIST:
                    self.flag(line, name, "assign")
            self.parse_explist()
        # else: it was a call statement (targets[0] must have ended in a call);
        # nothing to flag. A non-call single "target" with no '=' is technically
        # a syntax error in Lua, but we do not police that here.

    def parse_suffixedexp(self):
        """Parse a prefixexp (Name or (exp)) with .x / [x] / :m() / () suffixes.

        Return (is_bare_name, name, line): is_bare_name True only when the whole
        expression is a single unsuffixed identifier (a global-write candidate).
        """
        t = self.peek()
        if self.is_op("("):
            self.next()
            self.parse_exp()
            self.expect_op(")")
            bare = False
            name = None
            line = t.line
        elif t.kind == "name":
            self.next()
            bare = True
            name = t.value
            line = t.line
        else:
            raise LuaSyntaxError(
                f"{self.path}: unexpected {t!r} at line {t.line} (expected prefixexp)"
            )
        while True:
            if self.is_op("."):
                self.next()
                self.expect_name()
                bare = False
            elif self.is_op("["):
                self.next()
                self.parse_exp()
                self.expect_op("]")
                bare = False
            elif self.is_op(":"):
                self.next()
                self.expect_name()
                self.parse_callargs()
                bare = False
            elif self.is_op("(") or self.is_op("{") or self.peek().kind == "string":
                self.parse_callargs()
                bare = False
            else:
                break
        return (bare, name, line)

    def parse_callargs(self):
        t = self.peek()
        if t.kind == "string":
            self.next()
            return
        if self.is_op("{"):
            self.parse_table()
            return
        self.expect_op("(")
        if not self.is_op(")"):
            self.parse_explist()
        self.expect_op(")")

    def parse_explist(self):
        self.parse_exp()
        while self.is_op(","):
            self.next()
            self.parse_exp()

    def parse_exp(self):
        self.parse_operand()
        while True:
            t = self.peek()
            if t.kind == "op" and t.value in BINOPS:
                self.next()
                self.parse_operand()
                continue
            if t.kind == "keyword" and t.value in ("and", "or"):
                self.next()
                self.parse_operand()
                continue
            break

    def parse_operand(self):
        while True:
            t = self.peek()
            if t.kind == "op" and t.value in UNOPS:
                self.next()
                continue
            if t.kind == "keyword" and t.value == "not":
                self.next()
                continue
            break
        t = self.peek()
        if t.kind == "keyword" and t.value in ("nil", "true", "false"):
            self.next()
            return
        if t.kind in ("number", "string"):
            self.next()
            return
        if self.is_op("..."):
            self.next()
            return
        if t.kind == "keyword" and t.value == "function":
            self.next()
            self.parse_funcbody(is_method=False)
            return
        if self.is_op("{"):
            self.parse_table()
            return
        if self.is_op("(") or t.kind == "name":
            self.parse_suffixedexp()
            return
        raise LuaSyntaxError(
            f"{self.path}: unexpected {t!r} at line {t.line} (expected expression)"
        )

    def parse_table(self):
        self.expect_op("{")
        while not self.is_op("}"):
            if self.is_op("["):
                self.next()
                self.parse_exp()
                self.expect_op("]")
                self.expect_op("=")
                self.parse_exp()
            elif self.peek().kind == "name" and self.is_op("=", 1):
                # Name = exp field. The '=' here is a field separator, NOT an
                # assignment: consuming it here is what makes the checker
                # table-constructor aware.
                self.next()
                self.next()
                self.parse_exp()
            else:
                self.parse_exp()
            if self.is_op(",") or self.is_op(";"):
                self.next()
            else:
                break
        self.expect_op("}")


def check_file(path):
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        src = fh.read()
    tokens = tokenize(src, path)
    parser = Parser(tokens, path)
    parser.parse_chunk()
    return parser


def iter_lua_files(roots, excludes):
    for root in roots:
        if os.path.isfile(root):
            yield root
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            rel = os.path.relpath(dirpath, ".").replace("\\", "/")
            if any(rel == ex or rel.startswith(ex + "/") for ex in excludes):
                dirnames[:] = []
                continue
            for name in sorted(filenames):
                if name.endswith(".lua"):
                    yield os.path.join(dirpath, name)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument(
        "roots",
        nargs="*",
        default=["scripts"],
        help="files or directories to scan (default: scripts)",
    )
    ap.add_argument(
        "--exclude",
        action="append",
        default=[],
        help="repo-relative dir prefix to skip (repeatable)",
    )
    args = ap.parse_args(argv)

    excludes = [e.rstrip("/").replace("\\", "/") for e in args.exclude]

    leaks = []
    parse_errors = []
    for path in iter_lua_files(args.roots, excludes):
        try:
            parser = check_file(path)
        except LuaSyntaxError as exc:
            parse_errors.append(str(exc))
            continue
        leaks.extend(parser.findings)

    leaks.sort(key=lambda f: (f.path.replace("\\", "/"), f.line, f.name))

    for f in leaks:
        rel = os.path.relpath(f.path, ".").replace("\\", "/")
        tag = "funcdef" if f.kind == "funcdef" else "write"
        print(f"{rel}:{f.line}: bare global {tag} '{f.name}'")

    for err in parse_errors:
        print(f"PARSE ERROR: {err}", file=sys.stderr)

    if parse_errors:
        return 2
    return 1 if leaks else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
