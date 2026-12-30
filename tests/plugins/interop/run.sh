#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$PWD/rust/target}"
cargo build --manifest-path rust/Cargo.toml --locked
dotnet build csharp -c Release
python3 test_interop.py -v "$@"
