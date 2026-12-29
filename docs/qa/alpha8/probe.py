"""Run selected production decisions on Linux with synthetic file and tray callbacks."""
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True)


def section(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first)]


def probe(ref):
    sha = git("rev-parse", "--verify", "--end-of-options", ref + "^{commit}").strip()
    print("Probing", sha, flush=True)
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as folder:
        work = Path(folder)
        for name in ("core/data_profile", "update/semver", "update/package_path"):
            for ext in (".cpp", ".h"):
                path = work / (name + ext)
                path.parent.mkdir(exist_ok=True)
                path.write_text(git("show", f"{sha}:src/{name}{ext}"))
        # Keep the algorithms intact. Exclude Win32 includes and disk I/O.
        journal = git("show", sha + ":src/recovery/recovery_journal.cpp")
        types = git("show", sha + ":src/recovery/recovery_journal.h")
        config = git("show", sha + ":src/services/config.cpp")
        (work / "journal.inc").write_text(
            section(types, "struct Tray {", "bool settleJournal(") +
            section(journal, "namespace {", "Journal readJournal(") +
            section(journal, "JournalRestore restoreJournal(", "bool taskbarTucked("))
        (work / "config.inc").write_text(
            section(config, "Config Config::loadFrom(", "Config Config::stored(") +
            section(config, "bool Config::saveTo(", "bool Config::exportTo("))
        exe = work / "probe"
        subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-I", work,
                        HERE / "probe.cpp", *sorted(work.glob("*/*.cpp")), "-o", exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    for revision in sys.argv[1:] or ["v0.1.0-alpha.8", "HEAD"]:
        probe(revision)
