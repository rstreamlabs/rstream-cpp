"""Verify the worker stack request in cross-built Linux WebTTY executables."""

import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path


def check_stack(executable: Path) -> None:
    headers = subprocess.check_output(
        ["readelf", "--wide", "--program-headers", executable],
        env={**os.environ, "LC_ALL": "C"},
        text=True,
    )
    for line in headers.splitlines():
        fields = line.split()
        if fields and fields[0] == "GNU_STACK":
            size = int(fields[5], 16)
            if size < 1024 * 1024:
                raise ValueError(f"{executable.name} requests only {size} bytes of worker stack")
            return
    raise ValueError(f"{executable.name} has no GNU_STACK header")


def main(archive: Path) -> None:
    with tempfile.TemporaryDirectory() as directory, tarfile.open(archive, "r:gz") as package:
        for role in ("client", "server"):
            executable = Path(directory) / f"rstream-webtty-{role}"
            member = package.getmember(f"./bin/{executable.name}")
            if not member.isfile():
                raise ValueError(f"Expected a regular file for {executable.name}")
            with package.extractfile(member) as source, executable.open("wb") as target:
                shutil.copyfileobj(source, target)
            check_stack(executable)


if __name__ == "__main__":
    main(Path(sys.argv[1]))
