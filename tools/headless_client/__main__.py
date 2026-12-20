"""Command line entry point for the headless client.

  python -m tools.headless_client --phase=c --username=example-user

Phases b and c need a credential, which is read from the environment only:
BAHAMUT_HEADLESS_SESSION_ID for a pre-minted token, or BAHAMUT_HEADLESS_PASSWORD
alongside --username.
"""

from __future__ import annotations

import argparse
import os
import sys

from . import settings
from .client import (
    PASSWORD_ENV_NAME,
    SESSION_ID_ENV_NAME,
    HeadlessClient,
)

PHASES = ("a", "b", "c")

# Named rather than left to the generic unrecognized-argument message: these
# two flags are rejected on purpose and the message has to point at the variable.
REJECTED_ARGUMENTS = {
    "--password": PASSWORD_ENV_NAME,
    "--session-id": SESSION_ID_ENV_NAME,
}


def rejected_argument_message(argv: list[str]) -> str | None:
    """Only the flag name is ever echoed: this output is captured to a log
    file, and a misspelled credential flag would otherwise write its value."""
    for token in argv:
        name = token.split("=", 1)[0]
        if name in REJECTED_ARGUMENTS:
            return (
                f"{name} is not accepted; set {REJECTED_ARGUMENTS[name]} "
                "in the environment instead"
            )

    return None


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="python -m tools.headless_client",
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("--phase", choices=PHASES, default="a", help="phase to run")
    parser.add_argument("--username", default="", help="phase b/c: account username")
    parser.add_argument(
        "--character-id",
        type=int,
        help="phase b/c: character to select (defaults to the first listed)",
    )
    return parser


def build_client(args: argparse.Namespace) -> HeadlessClient:
    return HeadlessClient(
        username=args.username,
        password=os.environ.get(PASSWORD_ENV_NAME) or None,
        session_id=os.environ.get(SESSION_ID_ENV_NAME) or None,
        character_id=args.character_id,
        lobby_target=settings.resolve_lobby_dial_target(),
        auth_target=settings.resolve_auth_dial_target(),
    )


def main(argv: list[str]) -> int:
    rejected = rejected_argument_message(argv)
    if rejected is not None:
        print(rejected, file=sys.stderr)
        return 1

    args = build_parser().parse_args(argv)

    if args.phase != "a":
        has_session = bool(os.environ.get(SESSION_ID_ENV_NAME))
        has_password = bool(os.environ.get(PASSWORD_ENV_NAME))
        if not has_session and not (args.username and has_password):
            print(
                f"phase {args.phase} needs {SESSION_ID_ENV_NAME}, or both --username "
                f"and {PASSWORD_ENV_NAME} in the environment",
                file=sys.stderr,
            )
            return 1

    client = build_client(args)
    runners = {
        "a": client.run_lobby_handshake,
        "b": client.run_lobby_leg,
        "c": client.run_world_leg,
    }
    result = runners[args.phase]()

    print(f"{'PASS' if result.ok else 'FAIL'} phase {args.phase}: {result.detail}")
    return 0 if result.ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
