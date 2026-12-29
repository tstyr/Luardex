"""Reject edits to a package already present in a published index."""

import argparse
import json
import re
import subprocess
from pathlib import Path


INDEX = "registry/published/index.json"
ROOT = Path(__file__).resolve().parents[1]


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, encoding="utf-8")


def package_versions(plugins):
    for plugin in plugins:
        for release in plugin["versions"]:
            version = tuple(map(int, release["version"].split(".")))
            yield (plugin["id"], version), (release["packageUrl"], release["sha256"].lower())


def changed_packages(previous, current):
    return sorted(key for key, value in package_versions(previous)
                  if key in current and value != current[key])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", help="trusted base commit SHA to inspect")
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9a-f]{40}", args.base):
        parser.error("base must be a full SHA")
    if git("rev-parse", "--is-shallow-repository").strip() != "false":
        parser.error("a complete checkout is required to check published versions")

    source = ROOT / "registry" / "plugins"
    current = dict(package_versions(json.loads(file.read_text(encoding="utf-8-sig"))
                                    for file in sorted(source.glob("*.json"))))
    proposed_file = ROOT / INDEX
    proposed = json.loads(proposed_file.read_text(encoding="utf-8-sig")) if proposed_file.is_file() else None
    changed = set()
    latest = None
    for sha in git("log", "--diff-filter=AM", "--format=%H", args.base, "--", INDEX).splitlines():
        old = json.loads(git("show", f"{sha}:{INDEX}"))
        changed.update(changed_packages(old["plugins"], current))
        if latest is None or old["sequence"] > latest["sequence"]:
            latest = old
    for plugin, version in sorted(changed):
        version_label = ".".join(map(str, version))
        print(f"{plugin} {version_label}: published URL or SHA-256 changed; publish a new version")
    backwards = proposed is not None and latest is not None and proposed != latest and proposed["sequence"] <= latest["sequence"]
    if backwards:
        print("the new index must have a sequence greater than every published index")
    return int(bool(changed) or backwards)


if __name__ == "__main__":
    raise SystemExit(main())
