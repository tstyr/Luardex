# Linux での再検証

[監査結果](README.md) · リポジトリ直下で実行。監査時は Linux x86_64、Git 2.56.1、Python 3.12.14（標準ライブラリのみ）、g++ 14.2、binutils。通常の履歴とタグを取得したクローンを使う。`probe.py` は指定したリビジョンの C++ をビルド・実行するので、自分で信頼できるコミットに限定する。他のスクリプトは EXE を起動しない。監査には Windows SDK、実ユーザーの設定、署名鍵を使わない。

## 配布物

以下は Bash。空の一時ディレクトリを作り、公式の添付だけを保存する。GitHub の自動生成アーカイブとは区別する。公開済みファイルが手元にあれば、そのフォルダーを `assets` に設定して `portable.py` だけを実行できる。

```bash
set -eu
qa=docs/qa/alpha8
assets=$(mktemp -d "$PWD/../luardex-assets.XXXXXXXX")
for n in 7 8; do
  name=Luardex-0.1.0-alpha.$n
  url=https://github.com/tstyr/Luardex/releases/download/v0.1.0-alpha.$n
  for file in "$name-win-x64.zip" "$name-source.zip" "Luardex-alpha$n-SHA256.txt"; do
    curl --fail --silent --show-error --location "$url/$file" --output "$assets/$file"
  done
  python3 "$qa/portable.py" "$assets" "$n"
done
unzip -p "$assets/Luardex-0.1.0-alpha.8-win-x64.zip" Luardex.exe > "$assets/alpha8.exe"
objdump -p "$assets/alpha8.exe" | grep -E 'DLL Name|Security Directory'
```

[portable.py](portable.py) はチェックサム一覧自体の digest を固定する。2 ZIP と展開前にメモリで読んだ EXE のハッシュ、構成、CPU・GUI、版の文字列、同梱案内、タグのコミットとソース全ファイル、日英 README の配布名を検査する。証明書テーブルはサイズ表示のみ。タグとの差は NUL を含まないファイルの LF → CRLF のみ許す。エラー時は非ゼロ終了。正常時の末尾は 7 が `499 files (473 CRLF-only)`、8 が `507 files (481 CRLF-only)`。各添付をコピーして 1 バイト欠損させる試験は以下のとおり。

```bash
for f in "$assets"/*8-win-x64.zip "$assets"/*8-source.zip "$assets"/*8-SHA256.txt; do
  bad=$(mktemp -d "$assets/case.XXXXXXXX")
  cp "$assets"/*8-* "$bad/"
  truncate -s -1 "$bad/$(basename "$f")"
  if python3 "$qa/portable.py" "$bad" 8 > "$bad/result" 2>&1; then exit 1; fi
  grep -F "FAIL: SHA-256 mismatch: $(basename "$f")" "$bad/result"
done
```

今回 3/3 を拒否。次の版が同じ命名・構成なら、ローカルのタグと添付を揃え `python3 "$qa/portable.py" "$assets" 9 --list-sha256 "$digest"` を使う。`digest` は作成時に別途記録した一覧の SHA-256。配布構成が変わったら仕様を確認して検査対象を更新する。

## 設定・復旧・プラグイン

```bash
base=a244705430ca27259963c489d262294a750839d5
python3 docs/qa/alpha8/compare.py "$base"
python3 docs/qa/alpha8/probe.py v0.1.0-alpha.8 "$base"
```

- [compare.py](compare.py) は `serialize` のリテラルキー、`luardexPluginHost` の機能名、サンプルの `requires`、日英 README の件数と相対ファイルを比較する。結果は 63 → 63 → 67 キー、サンプル 9 → 9 → 15、公開版の不足 7 件。差分を報告する目的なので差があっても正常終了する。書き方に依存する静的集計で、型・ネスト内の値や動作互換性、外部 URL、アンカーは判定しない。
- [probe.py](probe.py) が一時フォルダーに Git オブジェクトから取り出し、[probe.cpp](probe.cpp) と一緒にビルドする。`data_profile.cpp`、`semver.cpp`、`package_path.cpp` は全文。`recovery_journal.cpp` は `parseJournal`、`restoreJournal` と補助関数、`config.cpp` は `Config::loadFrom`、`saveTo` の本文をそのまま使用。境界の名前が変われば抽出を見直す。
- 各版で `OK` 3 行と `OBSERVE: both damaged, next save=1, bad .bak retained=0` を確認した。最後は現象の観測値であり、成功条件にはしていない。ファイルの読み取り結果、保存・退避成功、仮のトレイと表示結果を与える。実際の WinRT JSON、排他制御、ディスク障害、Explorer は [W2〜W4](windows.md) で照合する。Linux 上で本体の CTest は実行していない。

## PR の取り込み順

```bash
for n in 294 434 440 444 448 449 450 451 452 453; do
  git fetch origin "refs/pull/$n/head"
done
python3 docs/qa/alpha8/pr_trees.py
python3 docs/qa/alpha8/compare.py b05c3f6d7d6286c19e1c5135db300fc006e47135
```

[pr_trees.py](pr_trees.py) に各 PR の先頭 SHA を固定。履歴書き換え等でそのオブジェクトが得られない場合、同じ結果として扱わない。共通変更ファイルを列挙し、`git merge-tree --write-tree` の結果を一時オブジェクト領域だけで次の比較に使う。ブランチや作業ファイルを変更しない。#294 は別判定。4 件の順列を、追加の 5 件を先に適用する場合としない場合で比較する。各組で競合またはツリーの差があれば非ゼロ終了。[監査時の結果](triage.md) と意味上の依存関係は別々に確認する。

GitHub の集計を更新するときは `repo:tstyr/Luardex is:open is:issue` と `repo:tstyr/Luardex is:open is:pr` を分け、各 PR の base、head、Draft、Actions の実行 SHA を記録する。main の検査は [対象 SHA の実行一覧](https://api.github.com/repos/tstyr/Luardex/actions/runs?head_sha=a244705430ca27259963c489d262294a750839d5) から各ジョブと失敗ログを確認する。後日の再実行や新しい PR はこのスナップショットに含めない。
