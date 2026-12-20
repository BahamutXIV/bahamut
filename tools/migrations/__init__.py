"""Forward-only migrations for an existing Bahamut database.

Each module here is named ``NNN_description.py`` (a zero-padded three-digit
prefix, then snake_case) and is discovered by filename sort; nothing needs
to be registered in this file. See ``tools/migrations/README.md`` for the
convention and a copy-paste template. The first migration is ``001``.

There is no tracking table in this package. Every migration module probes
live schema/data state for itself, so the runner is safe to invoke against
a database in any state, including one already at end-state.
"""
