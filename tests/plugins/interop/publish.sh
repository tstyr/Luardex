#!/usr/bin/env bash
# Compare three Windows distributions without running any PE files.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../../../work
dest=$(mktemp -d ../../../work/power-win.XXXXXX)
for mode in framework self-contained compressed; do
    case "$mode" in
        framework) options=(--no-self-contained) ;;
        self-contained) options=(--self-contained) ;;
        compressed) options=(--self-contained -p:EnableCompressionInSingleFile=true) ;;
    esac
    dotnet publish csharp -c Release -r win-x64 -p:DebugType=None -p:PublishSingleFile=true \
        -p:IncludeNativeLibrariesForSelfExtract=true "${options[@]}" -o "$dest/$mode"
    cp csharp/plugin.json "$dest/$mode/"
done
# Only a size estimate for these two ASCII filenames. No Luardex package is produced.
python3 - "$dest" <<'PY'
from pathlib import Path
import sys
import tempfile
import zipfile

for folder in sorted(Path(sys.argv[1]).iterdir()):
    entry = folder / "PowerProbe.exe"
    with tempfile.TemporaryFile(dir=folder.parent) as stream:
        with zipfile.ZipFile(stream, "w", compression=zipfile.ZIP_STORED) as archive:
            for path in sorted(folder.iterdir()):
                archive.write(path, path.name)
        print(folder.name, "exe", entry.stat().st_size, "ZIP", stream.tell(),
              "over 64 MiB" if stream.tell() > 64 * 1024**2 else "within 64 MiB")
PY
