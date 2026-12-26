"""Static comparison of tagged releases and a local revision. No checkout or execution."""
import argparse
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[3]


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True)


def snapshot(ref):
    sha = git("rev-parse", "--verify", "--end-of-options", ref + "^{commit}").strip()

    def read(path):
        return git("show", sha + ":" + path)

    config = read("src/services/config.cpp")
    # Only top-level literal keys. Include schemaVersion; do not count widget-internal keys.
    writer = config.split("std::string serialize(", 1)[1].split("bool hasSettingsKey(", 1)[0]
    keys = set(re.findall(r'(?:flag|text|SetNamedValue)\(L"(\w+)"', writer))
    if not {"schemaVersion", "hideTaskbar", "reserveTop", "pluginWidgets", "enabledPlugins"} <= keys:
        raise ValueError("check the Config writer format")
    schema = re.search(r'L"schemaVersion",\s*JsonValue::CreateNumberValue\((\d+)\)', writer)[1]

    header = read("src/plugins/plugin_manifest.h")
    host = header.split("luardexPluginHost() {", 1)[1].split(";", 1)[0]
    version, *features = re.findall(r'L"([^"]+)"', host)
    files = set(git("ls-tree", "-r", "--name-only", sha).splitlines())
    samples = {f.split("/")[2]: set(json.loads(read(f)).get("requires", []))
               for f in sorted(files) if re.fullmatch(r"samples/plugins/[^/]+/plugin.json", f)}
    if not samples or not features:
        raise ValueError("check the manifest format")
    print(f"{sha[:10]} schema={schema} written keys={len(keys)} host={version} "
          f"features={len(features)} sample manifests={len(samples)}")
    for path in ("README.md", "README.en.md"):
        doc = read(path)
        count = re.search(r'(\d+) (?:個あります|working \[official samples\])', doc)
        links = re.findall(r'(?:\]\(|(?:src|href)=")([^"\s)]+)', doc)
        local = {s.split("#")[0] for s in links if ":" not in s and not s.startswith("#")}
        print(f"  {path} sample count={count[1] if count else '?'} missing relative files={sorted(local-files)}")
    return keys, set(features), samples


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("candidate", nargs="?", default="HEAD")
    args = parser.parse_args()
    old, _, _ = snapshot("v0.1.0-alpha.7")
    published, features, _ = snapshot("v0.1.0-alpha.8")
    candidate, now, manifests = snapshot(args.candidate)
    for start, end, label in [(old, published, "7 -> 8"), (published, candidate, "8 -> candidate")]:
        print(f"{label}: added={sorted(end-start)} removed={sorted(start-end)}")
    for name, wanted in manifests.items():
        for host, have in [("alpha.8", features), ("candidate", now)]:
            if wanted - have:
                print(f"  {name}: {host} lacks {sorted(wanted-have)}")
