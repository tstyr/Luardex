#!/usr/bin/env python3
"""Check Git-tracked Markdown links and the Windows hardware ledger."""
import re
import subprocess
import sys
import unicodedata
from collections import Counter
from datetime import date
from pathlib import Path
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[2]
LEDGER = Path("docs/testing/実機検証項目.md")
PROCEDURES = {
    Path("docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md"): (
        "関連", "機材・権限", "操作", "合否", "証跡", "再検証",
    ),
    Path("docs/testing/candidate-procedures.md"): (
        "環境・手順", "合格条件", "証跡", "再検証",
    ),
}
HW_ID = r"HW-[A-Z][0-9]{2}"
HEADING = re.compile(r"^ {0,3}#{1,6}\s+(.+?)\s*#*\s*$")
DETAIL = re.compile(rf"^### ({HW_ID}) (.+)$", re.MULTILINE)
STATE = {"pending", "blocked", "partial", "fail", "pass", "stale", "retired"}
RECORDED = {"partial", "fail", "pass", "stale"}
MISSING = "—"
INLINE_LINK = re.compile(r"""]\(\s*(<[^>\n]+>|(?:[^\s()]+|\([^()\n]*\))+)""")
REFERENCE_LINK = re.compile(r"^ {0,3}\[[^\]]+\]:\s*(<[^>\n]+>|\S+)")
CODE_SPAN = re.compile(r"(`+).*?\1")
COMMENT = re.compile(r"<!--.*?-->", re.DOTALL)
FENCE = re.compile(r"^\s*(`{3,}|~{3,})")
EXPLICIT_ANCHOR = re.compile(r'<a\s+(?:id|name)=["\']([^"\']+)["\']', re.IGNORECASE)


def prose(markdown):
    """Preserve line numbers while skipping comments and fenced examples."""
    fence = None
    for number, line in enumerate(COMMENT.sub(lambda m: "\n" * m[0].count("\n"), markdown).splitlines(), 1):
        marker = FENCE.match(line)
        if marker and fence is None:
            fence = marker[1]
        elif marker and marker[1].startswith(fence) and not line[marker.end():].strip():
            fence = None
        elif fence is None:
            yield number, line


def slug(heading):
    heading = re.sub(r"<[^>]*>", "", heading)
    heading = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", heading)
    return "".join(
        char for char in heading.lower()
        if char in "-_ " or unicodedata.category(char)[0] in "LMN"
    ).replace(" ", "-")


def anchors(markdown):
    found = set()
    for _, line in prose(markdown):
        found.update(EXPLICIT_ANCHOR.findall(line))
        heading = HEADING.match(line)
        if heading is None:
            continue
        base = slug(heading[1])
        candidate = base
        counter = 0
        while candidate in found:
            counter += 1
            candidate = f"{base}-{counter}"
        found.add(candidate)
    return found


def check_links(documents):
    ids = {path: anchors(content) for path, content in documents.items()}
    for path, content in documents.items():
        for number, line in prose(content):
            line = CODE_SPAN.sub("", line)
            destinations = INLINE_LINK.findall(line)
            reference = REFERENCE_LINK.match(line)
            if reference:
                destinations.append(reference[1])
            for destination in destinations:
                parsed = urlsplit(destination.strip("<>"))
                if parsed.scheme or parsed.netloc:
                    continue
                target = ((ROOT / path.parent / unquote(parsed.path)).resolve()
                          if parsed.path else ROOT / path)
                if not target.is_relative_to(ROOT) or not target.exists():
                    yield f"{path}:{number}: missing local target {destination}"
                elif parsed.fragment and target.suffix.lower() == ".md":
                    relative = target.relative_to(ROOT)
                    if unquote(parsed.fragment) not in ids.get(relative, set()):
                        yield f"{path}:{number}: missing Markdown anchor {destination}"


def check_ledger(documents):
    procedures = {}
    for path, required_sections in PROCEDURES.items():
        if path not in documents:
            yield f"{path}: missing procedure file"
            continue
        content = documents[path]
        for item in DETAIL.finditer(content):
            item_id, title = item.groups()
            if item_id in procedures:
                yield f"{path}: duplicate procedure {item_id}"
            procedures[item_id] = f"{path.name}#{slug(f'{item_id} {title}')}"
            remaining = content[item.end():]
            next_heading = re.search(r"^#{1,3} ", remaining, re.MULTILINE)
            section = remaining[:next_heading.start()] if next_heading else remaining
            for required in required_sections:
                field = rf"^- \*\*{re.escape(required)}\*\*(?:.*\S|[ \t]*\n[ \t]+\S)"
                if not re.search(field, section, re.MULTILINE):
                    yield f"{path}: {item_id} has no {required}"
    seen = set()
    if LEDGER not in documents:
        yield f"{LEDGER}: missing ledger"
        return
    for number, line in prose(documents[LEDGER]):
        if not re.match(r"^\|\s*HW-", line):
            continue
        where = f"{LEDGER}:{number}"
        fields = [value.strip() for value in line.strip("|").split("|")]
        if len(fields) != 13 or not all(fields):
            yield f"{where}: expected 13 nonempty fields"
            continue
        item, title, category, priority, state, related, dependency, detail, sha, day, environment, result, evidence = fields
        if not re.fullmatch(HW_ID, item):
            yield f"{where}: invalid ID {item}"
        if item in seen:
            yield f"{where}: duplicate ID {item}"
        seen.add(item)
        if priority not in {"P0", "P1", "P2"} or state not in STATE:
            yield f"{where}: invalid priority or state {priority}/{state}"
        if MISSING in (title, category, related, dependency, detail) and state != "retired":
            yield f"{where}: missing required definition field"
        expected = procedures.get(item)
        if state != "retired" and (not expected or INLINE_LINK.findall(detail) != [expected]):
            yield f"{where}: detail must link to its own procedure ({expected})"
        if state == "blocked" and dependency in {MISSING, "詳細の機材・権限・準備を確認。"}:
            yield f"{where}: blocked item needs a specific prerequisite"
        if state in RECORDED:
            if not re.fullmatch(r"[0-9a-f]{40}", sha):
                yield f"{where}: recorded result requires a full commit SHA"
            try:
                if date.fromisoformat(day).isoformat() != day:
                    raise ValueError
            except ValueError:
                yield f"{where}: recorded result requires YYYY-MM-DD"
            if environment not in {"windows-11-physical", "windows-server"}:
                yield f"{where}: hardware judgement requires windows-11-physical or windows-server"
            if result == MISSING or not INLINE_LINK.findall(evidence):
                yield f"{where}: recorded result requires an observation and evidence link"
        elif state in {"pending", "blocked"} and (sha, day, environment, result, evidence) != (MISSING,) * 5:
            yield f"{where}: unverified row must leave result fields unset"
        elif state == "retired" and (dependency == MISSING or result == MISSING):
            yield f"{where}: retired row needs a reason and successor or decision"
    for item in sorted(procedures.keys() - seen):
        yield f"{LEDGER}: missing ledger row for {item}"


def main():
    tracked = subprocess.check_output(
        ["git", "ls-files", "--cached", "--others", "--exclude-standard", "-z", "--", "*.md"],
        cwd=ROOT,
    )
    paths = sorted({Path(entry) for entry in tracked.decode().split("\0") if entry})
    documents = {path: (ROOT / path).read_text(encoding="utf-8-sig")
                 for path in paths if (ROOT / path).is_file()}
    errors = [*check_links(documents), *check_ledger(documents)]
    for error in errors:
        print(error, file=sys.stderr)
    if errors:
        return 1
    counts = Counter(match[1] for match in re.finditer(
        rf"^\| {HW_ID} \| [^|]+\| [^|]+\| [^|]+\| (\w+) \|",
        documents[LEDGER], re.MULTILINE,
    ))
    statuses = ", ".join(f"{state}={counts[state]}" for state in sorted(counts))
    print(f"Checked {len(documents)} Markdown files and {sum(counts.values())} hardware rows ({statuses}).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
