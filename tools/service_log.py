"""Reads a service's own log from its current run onward."""

from __future__ import annotations

import hashlib
import os
import re
from dataclasses import dataclass
from pathlib import Path

from tools.database import DbToolError


def ServiceLogPath(log_dir: Path, service_name: str) -> Path:
    token = service_name.removeprefix("bahamut_")
    return log_dir / f"{token}-server.log"


# The run boundary every scanner keys on: a line of 64 "=" then a line
# containing "Begin <service>-server init...", both logged at info level by the
# service's Application constructor (src/common/application.cpp). Logs append
# across runs, so only content after the LAST such pair counts.
BANNER_LINE = "=" * 64


@dataclass
class LaunchLogBoundary:
    identity: tuple[int, int] | None
    size: int
    prefix_sha256: str


def SnapshotLaunchLog(path: Path) -> LaunchLogBoundary:
    try:
        with path.open("rb") as handle:
            stat = os.fstat(handle.fileno())
            prefix = handle.read(stat.st_size)
            return LaunchLogBoundary(
                (stat.st_dev, stat.st_ino),
                len(prefix),
                hashlib.sha256(prefix).hexdigest(),
            )
    except FileNotFoundError:
        return LaunchLogBoundary(None, 0, hashlib.sha256(b"").hexdigest())
    except OSError as error:
        raise DbToolError(f"cannot capture launch log boundary: {path}") from error


def _banner_message(token: str) -> str:
    return f"Begin {token}-server init..."


def _run_boundary_patterns(token: str) -> tuple[re.Pattern[str], re.Pattern[str]]:
    # Anchored to the file's own service token in the second bracket field, so
    # another service's or a probe's "Begin <token>-server init..." message
    # cannot pass as this file's boundary.
    escaped_token = re.escape(token)
    prefix = rf"^\[[^\]]+\]\[{escaped_token}\]\[info\] "
    # The pattern appends a " (Scope::Function:line)" tail to every line, so
    # the separator is followed by a space, or by end of line in a tail-less
    # fixture.
    separator = re.compile(prefix + re.escape(BANNER_LINE) + r"( |$)")
    begin = re.compile(prefix + re.escape(_banner_message(token)))
    return separator, begin


def ReadLogRegion(
    log_path: Path, start_offset: int | LaunchLogBoundary = 0
) -> tuple[list[str], bool]:
    """Lines after the last run boundary within log_path, starting at
    start_offset bytes into the file, plus whether a boundary was found in
    that region. The boundary is a two-line pair - the separator immediately
    followed by the begin line, both carrying the file's own service token -
    written back to back before any other thread logs
    (src/common/application.cpp Application::Application), so requiring
    consecutiveness is safe. A missing file or a region with no boundary
    returns ([], False): a file that never wrote its run boundary is a scan
    failure, never a silent pass. Both scan modes (post-hoc with start_offset
    0, and a live run with a pre-launch byte snapshot) go through this one
    reader. A LaunchLogBoundary additionally requires one appended run in the
    same file and preserves the complete captured prefix.
    """
    boundary = start_offset if isinstance(start_offset, LaunchLogBoundary) else None
    if not log_path.is_file():
        return [], False
    try:
        with open(log_path, "rb") as handle:
            stat = os.fstat(handle.fileno())
            if boundary is not None:
                identity = (stat.st_dev, stat.st_ino)
                if boundary.identity is None:
                    boundary.identity = identity
                if identity != boundary.identity or stat.st_size < boundary.size:
                    raise DbToolError(f"launch log replaced or truncated: {log_path}")
                prefix = handle.read(boundary.size)
                if hashlib.sha256(prefix).hexdigest() != boundary.prefix_sha256:
                    raise DbToolError(f"launch log preimage changed: {log_path}")
            else:
                handle.seek(start_offset)
            data = handle.read()
            if boundary is not None:
                current = log_path.stat()
                if (current.st_dev, current.st_ino) != boundary.identity:
                    raise DbToolError(f"launch log replaced during read: {log_path}")
    except OSError:
        return [], False
    token = log_path.name.removesuffix("-server.log")
    separator_pattern, begin_pattern = _run_boundary_patterns(token)
    lines = data.decode("utf-8", errors="replace").splitlines()
    last_banner_index = None
    banner_count = 0
    for index in range(1, len(lines)):
        if begin_pattern.match(lines[index]) and separator_pattern.match(
            lines[index - 1]
        ):
            last_banner_index = index
            banner_count += 1
    if boundary is not None and banner_count > 1:
        raise DbToolError(f"another invocation wrote the launch log: {log_path}")
    if last_banner_index is None:
        return [], False
    return lines[last_banner_index + 1 :], True
