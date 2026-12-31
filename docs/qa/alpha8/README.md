# Luardex alpha.8 監査と alpha.9 の出荷判定

> alpha.8 と当時の alpha.9 候補の監査記録です。現在の候補を判定するときは [リリース判定](../../release/readiness.md) を参照してください。

2026-12-26 UTC。対象は [公開版 8cd7adc](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.8) と [main a244705](https://github.com/tstyr/Luardex/tree/a244705430ca27259963c489d262294a750839d5)。比較用に alpha.7（037a7a0）を使用。main は公開版の 32 コミット先、差分 225 ファイル。以下の優先度は独立監査の提案である。

**alpha.8 は対象を限定したポータブル試用版として継続可。現 main からの alpha.9 公開は保留を推奨。** 配布物の取り違えは検出しなかった。main には未解決の Debug 失敗があり、旧版で設定を保存すると新しい項目が失われ得る。まず同一候補で CI と Windows 11 の復旧・設定往復を通す。セットアップの公開、署名鍵の運用、ライセンス変更は別に判断する。

- [55 Issue と 10 PR の整理、取り込み順](triage.md)
- [Windows 11 の受け入れとリリースチェックリスト](windows.md)
- [Linux で再現する手順と限界](reproduce.md)

## 何を確かめたか

| 証拠 | alpha.8 | main |
| --- | --- | --- |
| GitHub Actions の既存実行 | [51703417568](https://github.com/tstyr/Luardex/actions/runs/51703417568) の Release、Debug、sanitize 成功。[公開記録](../../release/alpha8.md)では CTest 77 件と Server 2025 での Smoke | [51912606627](https://github.com/tstyr/Luardex/actions/runs/51912606627) は Release、sanitize 成功、Debug 108/109 |
| 今回の Linux 実行 | ZIP 2 本、EXE、案内文、タグの全ファイルを照合。下記の C++ 分岐試験 | 同じ分岐試験、設定・サンプルの比較、PR の統合差分の試算 |
| Windows 11 | 今回未実施。Server 2025・RDP の中央値 15.2 MiB、CPU 0.068%、0.43 秒は[既存の測定](../../archive/alpha8/performance.md) | 実機、全体ビルド、CTest 再実行、署名付き実更新は未実施 |

取得した [リリース情報](https://api.github.com/repos/tstyr/Luardex/releases/tags/v0.1.0-alpha.8) は prerelease で、添付は以下の 3 点。本文・ハッシュ一覧・実ファイルを照合し、添付 3 点は API の digest とも一致した。

| ファイル | SHA-256 |
| --- | --- |
| `Luardex-0.1.0-alpha.8-win-x64.zip` | `7961e27d2a70394c482d8d12aad4509269236774dcaa4ce3c8d9eade2fb795e8` |
| `Luardex-0.1.0-alpha.8-source.zip` | `06078d34ea634ce011d482e30affaf1a6c0cf7ec8ac1f99e961b57e027cfd168` |
| `Luardex-alpha8-SHA256.txt` | `d39710a8e6e650374ab5ddd4dcfe66a5927e73b5e380218787814db4262f36d9` |
| ZIP 内の `Luardex.exe` | `6152504c377c6a7faedb5df0d33fba1f8c76af4b5a85385ba8f1a8f430c4d1d5` |

ZIP 直下は EXE（3,202,048 バイト、AMD64 GUI、PE 証明書テーブル 0 バイト）と `START-HERE.txt` だけ。案内はタグの `packaging/Portable-Start.txt` と改行を除き一致。ソースはタグの `git archive` と 507/507 ファイル一致（481 件が CRLF 差のみ）。alpha.7 も 499/499（473 件）。同じ配布元のハッシュは破損や取り違えの検査に使える。発行元の認証や、同じソースから同一バイナリを生成できたことまでは示さない。

## 出荷前に判断する問題

### P0　候補の CI が失敗している

[Debug のログ](https://github.com/tstyr/Luardex/actions/runs/51912606627/job/160501137596) に `plugin-host`、15.24 秒、`plugins: kept for its return`。[該当の検査](https://github.com/tstyr/Luardex/blob/a244705430ca27259963c489d262294a750839d5/tests/PluginScenario.cpp#L1002-L1023) は #431 で追加。非表示後の一覧が空になる条件と、直前のビューが生きている条件を一緒に判定している。ログだけではどちらの失敗か特定できない。#393 の既報とは文言も検査も違う。製品障害とは断定しない。監査中に [#451](https://github.com/tstyr/Luardex/pull/451) が両条件を分け、再表示前に非表示の反映を待つ変更を提案した。#434 と一部が重複する。単独・並列での再現と候補 SHA 全体の成功記録を確認する。

### P1　旧版へ戻すときの設定保全

[Config の読み書き](../../../src/services/config.cpp) の最上位出力キーは schemaVersion を含め alpha.7 と alpha.8 が同じ 63 個、main が 67 個。いずれも schemaVersion は 1。新しい 4 個は `hideNoticeText`、`quietNotices`、`widgetPause`、`widgetSaver`。#434 の先頭にはさらに `stoppedPluginPermissions` がある。以下はコードからの予測で、実ファイル往復は [W3](windows.md) で判定する。

- alpha.8 は新しいキーを保持する汎用の格納先を持たず、保存時に既知項目で JSON を作り直す。旧版で変更し保存すると、再び候補版にしても非表示・停止の選択が残らない可能性がある。旧版の利用中も新版の表示設定を期待しない。リリースノートに退避と復元方法を載せる。#434 は旧版往復後の許可の扱いを決めてから採否を判断する。
- ポータブル版の手動入れ替えでは設定の自動スナップショットはない。[インストール版の手動 rollback](../../../src/update/apply.cpp) も `oldSchema && current > oldSchema` の場合だけ更新前の設定を戻す。同じ schema では現在値を使う。`before-rollback` に戻す直前の控えがあっても、通常の再保存で未知項目を保持する仕組みにはならない。
- `settingFiles` は settings.json、本体の .bak、update-settings.json、`settingFolders` は plugin-settings と plugin-approvals の .json。`copySettings` は記録した項目をコピーする。追加ファイルの全消去や `plugin-data`、通知履歴、ランチャー履歴の巻き戻しは行わない。#432 の移行では [notes の保存先](../../../samples/plugins/notes/store.h) と CLI 直接実行時の隣接 data も確認する。

### P1　破損した控えの保存条件が分かりにくい

[復旧手順](../../recovery.md) には「控えも読めなかったときは退避」と「本体がなく控えも読めない場合は上書き」の記述がある。両方が存在し、両方とも JSON として壊れている場合が落ちている。

1. `Config::loadFrom` は本体を退避し、タスクバー非表示と上部予約をオフにして書き直す。控えの読み取り結果は `Loaded::unusable`。一時的なロックを示す `held` や、一部項目を救えた場合とは異なり、`unread.backup` は立たない。
2. 次の保存では `Config::saveTo` が控えを退避せず [atomicWrite](../../../src/core/storage.cpp) の `ReplaceFileW` に同じ控え名を渡す。成功すると前の控えが置き換わる。両版で模擬結果は `next save=1, bad .bak retained=0`。[既存試験](../../../tests/ConfigScenario.cpp) は本体欠落時の壊れた控えを起動直後に検査している。
3. 復旧に入る前に両ファイルを別の場所へコピーする。W4 で保存後も確認し、退避対象を広げるか、上書き条件を明記する。予約・非表示の安全側の値や有効な控えまで失われる場合は公開停止。

### P1　取り込みと初期化の境界

`hasSettingsKey` は既知のキー名と型で判定し、`{"schemaVersion":1}` だけでも通す。`tests/ConfigScenario.cpp::checkStoredValues` がこの受付を明示する。空の `{}` は手動取り込みでは拒否、起動時は受理。[設定コマンド](../../../src/app/tool/settings_commands.cpp) は `Config next` を新規作成する。欠けた一般項目は既定値になり、`hideTaskbar` と `reserveTop` はともに既定 true。取り込みは差分の追記として扱えない。プラグインの選択と配置は [keepPluginChoice](../../../src/services/config_effects.cpp) で保持する。初期化と違い、取り込みには全般の置換確認がない。実設定を含まない場合の拒否、または置換前の確認を提案する。セーフモードの明示取り込み・初期化も即時保存するので、事前コピーが必要。

## 初回導入・文書・配布の改善案

| 優先 | 観察と根拠 | 次版での修正案 |
| --- | --- | --- |
| P1 | 公開ノートの試用 → 普段使いの間に終了操作がない。[main.cpp](../../../src/app/main.cpp) は重複起動を 4 で拒否。README と同梱案内には終了がある | 下の手順を日英 README、同梱案内、公開ノートで統一。ハッシュ確認を実行前へ移す。展開先で ZIP のハッシュを取らせない |
| P1 | README の削除説明は通常版データのみ。`--dev-profile` は `DesktopExtension.Dev` に残る。ガードと復旧記録は共有される | 削除前の単独復旧、両方の保存先、設定を残す場合と消す場合を記す。上部の作業領域は `--keep-taskbar` でも [reserve](../../../src/app/app_display.cpp) が確保し得る |
| P1 | 日英 README の相対ファイル参照は全て存在。サンプル数はタグの案内・実数とも 9、main の案内 13 に対して実数 15。両者の [host 版](../../../src/plugins/plugin_manifest.h) は同じ `0.1.0.8` で機能数は 14 → 20 | 公開版からは同じタグの SDK・サンプルへ誘導。main の `calendar`、`file-search`、`github`、`media-control`、`notes`、`todo`、`weather` は alpha.8 にない `requires` を含む。[判定処理](../../../src/plugins/plugin_manifest.cpp) を参照。他 8 個の動作保証はしていない |
| P2 | main の[既知の制約](../../known-issues.md) は冒頭が alpha.8、本文には #423 の自動再開など後発の機能もある。同梱案内も main へのリンク。README の読み上げ説明にはウィジェット内の例外がない | 既知の制約を版別に分け、同梱 URL をタグ固定。ウィジェット内のキー操作・読み上げの制限を API 紹介に併記 |
| P2 | EXE の通常インポートに MSVCP/VCRUNTIME は見当たらず、MFPlat.DLL がある | Visual Studio なしの標準 Windows 11 x64 で検証。N エディションは Media Feature Pack の有無を別記し、追加ランタイム不要の適用範囲を決める |

### 利用者向けの手順案（alpha.8）

ZIP をダウンロードしたフォルダーで `Get-FileHash .\Luardex-0.1.0-alpha.8-win-x64.zip -Algorithm SHA256` を実行し、リリース本文と一致したら空のフォルダーへ展開する。署名はない。古い版が動いていれば先に終了する。展開先の PowerShell から次を順に行う。

```powershell
.\Luardex.exe --dev-profile --keep-taskbar --settings
# 試用を終えるとき
$p = Start-Process .\Luardex.exe -ArgumentList '--dev-profile','--exit' -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "試用版の終了を確認できません ($($p.ExitCode))" }
```

普段使いは終了を確認してから `.\Luardex.exe` を開く。試用の設定は引き継がない。F12 の復旧キーは Ctrl+Alt+Shift と同時に押す。削除・更新前は右クリックで終了し、旧展開先から `Start-Process .\Luardex.exe -ArgumentList '--restore-windows' -PassThru -Wait` を実行する。終了コード 0、タスクバー、自動非表示、最大化時の作業領域を確認する。失敗時は旧 EXE を残して[復旧手順](../../recovery.md)へ進む。

更新時は停止後に両プロファイルを別の場所へ控え、旧フォルダーも残し、新版を別の空フォルダーに展開する。戻す場合は新版を終了・復旧し、新しいデータも別途保全してから、更新前の対応するプロファイルと旧 EXE を組にして戻す。復旧記録を過去のものに戻さない。ポータブル版の削除は展開先だけで済む。設定・履歴・プラグインは `%LOCALAPPDATA%\DesktopExtension` と `%LOCALAPPDATA%\DesktopExtension.Dev` に残る。同一プロファイルを使う別の版がある間は保持する。

## 公開プロジェクトとしての判断

- [ライセンス資料](../../licenses.md) と README は未決定で一致。ルートに LICENSE はなく、現時点で改変再配布可の OSS として案内しない。#294 の同意範囲には alpha.7・8、SDK・サンプル、ロゴ、今後の投稿条件も含める。採択後はポータブル、SDK、更新 ZIP、セットアップ、対応するソースの各同梱物を点検する。
- [SECURITY.md](../../../SECURITY.md) の非公開窓口が使えない場合、日本語は招待時の経路、英語は詳細を載せず窓口だけ尋ねる手順。初参加者が利用できる連絡先を日英で統一する。公開ログには合成データだけを使う。
- [バックログ](../../backlog.md) はインストーラーをベータ前の項目、README はその後の候補としている。#253 で「基盤の完成」「一般公開」を分ける。[本番鍵](../../../src/update/trusted_keys.h) は空で、[更新判定](../../../src/update/engine.cpp) は適用を案内せず、[Draft Release](../../../.github/workflows/draft-release.yml) は鍵確認で停止する。alpha.9 も現条件ならポータブルに限定する。更新情報の署名と EXE の発行元署名は別々に記録する。
