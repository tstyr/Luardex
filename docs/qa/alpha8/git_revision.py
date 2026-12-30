"""Resolve a local Git revision without passing the revision as an option."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[3]


def resolve_commit(ref):
    if any(char in ref for char in "\0\r\n"):
        raise ValueError("expected a single Git revision")
    # Batch-check reads object names from stdin, one per line.
    result = subprocess.check_output(
        ["git", "cat-file", "--batch-check=%(objectname) %(objecttype)"],
        cwd=ROOT, input=f"{ref}^{{commit}}\n".encode("utf-8"),
    )
    match = re.fullmatch(rb"([0-9a-f]{40}(?:[0-9a-f]{24})?) commit\n", result)
    if not match:
        raise ValueError(f"expected a Git commit for {ref!r}")
    return match[1].decode("ascii")
