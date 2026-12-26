"""Simulate PR orders using local Git objects. No checkout, ref updates or network."""
from itertools import combinations, permutations
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]
BASE = "a244705430ca27259963c489d262294a750839d5"
HEADS = {
    294: "148d045189cd287f2094fe7157b93d4767908594",
    434: "b05c3f6d7d6286c19e1c5135db300fc006e47135",
    440: "985a59d8accb40be0546a2583f204cde3d164d0c",
    444: "fab1c92231698696c6fcfe383d5b4afce8ad082d",
    448: "bda2e5b5905b7195894afe8c8ed99ca306f4cd5b",
}


def run(folder):
    # Virtual parents live only in a temporary object store.
    objects = subprocess.check_output(["git", "rev-parse", "--git-path", "objects"], cwd=ROOT, text=True)
    env = dict(os.environ, GIT_OBJECT_DIRECTORY=folder,
               GIT_ALTERNATE_OBJECT_DIRECTORIES=str((ROOT / objects.strip()).resolve()),
               GIT_AUTHOR_NAME="QA", GIT_COMMITTER_NAME="QA",
               GIT_AUTHOR_EMAIL="qa@example.invalid", GIT_COMMITTER_EMAIL="qa@example.invalid")

    def git(*args):
        return subprocess.check_output(["git", *args], text=True, cwd=ROOT, env=env).strip()

    changes = {n: set(git("diff", "--name-only", BASE + "..." + sha).splitlines())
               for n, sha in HEADS.items()}
    for a, b in combinations(changes, 2):
        shared = sorted(changes[a] & changes[b])
        if shared:
            print(a, b, *shared)

    def simulate(order):
        base = BASE
        for n in order:
            tip = HEADS[n]
            try:
                tree = git("merge-tree", "--write-tree", "--name-only", base, tip)
            except subprocess.CalledProcessError as error:
                if error.returncode != 1:
                    raise
                print(order, "conflict at", n, error.output.split("\n\n")[0].splitlines()[1:])
                return None
            base = git("commit-tree", tree, "-p", base, "-p", tip, "-m", "Temporary QA tree")
        return tree

    simulate([294])  # Decision on licensing is independent.
    trees = [simulate(order) for order in permutations((434, 440, 444, 448))]
    print(f"{len(trees) - trees.count(None)}/{len(trees)} clean; distinct trees: {set(trees)-{None}}")
    if None in trees or len(set(trees)) != 1:
        raise SystemExit(1)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=Path.cwd()) as temporary:
        run(temporary)
