# 開発ガイド

初回は [ドキュメント索引](docs/README.md#はじめに) と [要求・検証台帳](docs/requirements.md) を参照してください。基準の配布版は `v0.1.0-alpha.9` です。

## 環境と初回ビルド

- Windows 11 x64、Git、Visual Studio 2022 または Build Tools 2022 の「C++ によるデスクトップ開発」。MSVC v143 x64/x86 と Windows 11 SDK `10.0.26100.0` を選びます。
- CMake 4.2 以上と Ninja。Visual Studio Installer の「Windows 用 C++ CMake ツール」に Ninja が含まれます。alpha.4 の実績は CMake 4.4.4、MSVC 14.44.35207 です。 [検証環境](docs/archive/alpha1/environment.md)
- C++20 と Windows SDK を使用します。FFmpeg は動画試験素材を作る場合、Python と Pillow はブランド素材を再生成する場合に使います。

招待を受けて GitHub にサインインしたら、PowerShell で実行します。`cmake --version` で、その PowerShell から 4.2 以上が使えることを確認してください。Visual Studio 付属の CMake が古い場合は、別に用意した CMake 4.2 以上の `bin` を PATH で優先します。`Build.ps1` が MSVC x64 と Windows SDK の環境を読み込みます。

```powershell
git clone https://github.com/tstyr/Luardex.git
Set-Location Luardex
cmake --version
.\Build.ps1
ctest --preset win-x64-release
.\work\ninja\Release\Luardex.exe --keep-taskbar --settings
```

Ninja Multi-Config は Release と Debug をそれぞれ `work/ninja/Release` と `work/ninja/Debug` に生成します。Debug は `.\Build.ps1 -Configuration Debug` でビルドし、`ctest --preset win-x64-debug --parallel 4` でテストします。構成に失敗したキャッシュからやり直すときは `.\Build.ps1 -Fresh` を使います。アプリの動きだけを確かめるときは `.\Build.ps1 -AppOnly` で `Luardex.exe` だけを作れます。テスト、サンプル、プラグインの検証ツール、更新、インストーラーは作らないので、PR の前と `ctest` の前には指定なしでビルドしてください。

日本語の MSVC でヘッダーを編集しても再コンパイルされない場合や、`ninja-header-dependencies` が失敗した場合は、同じ構成を一度 `-Fresh` 付きでビルドしてください。以前の CMake キャッシュに、文字化けしたインクルード行の識別文字列が残ることがあります。`Build.ps1` はコンソールの入力と出力のコードページが違うときだけ、実行中の入力を出力に合わせ、終了時に戻します。

メモリの扱いを変えたときは、`.\Build.ps1 -Sanitize` で AddressSanitizer 付きのビルドを `work/asan` に作り、`ctest --preset win-x64-asan --parallel 4` で CTest を実行します（隣の DLL を読まないことを確かめる 2 件を除く）。解放後の使用や範囲外の読み書きがあれば、そのテストが場所を示して失敗します。プラグインの子プロセスで起きたときは、場所は表示されません。CI も、文書だけの変更を除いて実行します。Visual Studio Installer の「C++ AddressSanitizer」が必要です。このビルドは遅く、メモリを多く使うので、性能の計測と配布には使いません。 [定義](cmake/LuardexSanitize.cmake)

標準ライブラリと Windows のヘッダーは、本体、更新の共通部分、テストで使う 1 つのプリコンパイル済みヘッダーにまとめています。新しいテストを足して、それらのヘッダーを読み込むときは、`cmake/LuardexTests.cmake` の末尾の `luardex_use_precompiled` にも加えます。加えなくても動きますが、1 ファイルごとのコンパイルが遅くなります。 [定義](cmake/LuardexPrecompiled.cmake)

各ソースには、使うヘッダーの `#include` をこれまでどおり書きます。書き漏れは、別のビルド先で `-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON` を指定してビルドすると確認できます。

CI は CTest を並列に実行します。Release、Debug、AddressSanitizer のテストプリセットはどれも、失敗時に出力を表示し、テストが 0 件ならエラーにします。手元でも `ctest --preset win-x64-release --parallel 4` で同じように実行できます。新しいテストのフォルダー、ウィンドウクラス、ミューテックスなどの名前は、ほかのテストと重ならないようにします（プロセス ID を含めるなど）。共有を避けられないテストには `RESOURCE_LOCK`、計測のように単独で動かす必要があるテストには `RUN_SERIAL` を指定します。

開発版を起動する前に稼働中の Luardex を終了してください。同じ Windows セッションでは単一インスタンスを共有します。設定を隔離する場合は下の開発プロファイルを使います。ソース構造と担当範囲は [アーキテクチャ](docs/architecture.md) を参照してください。

## 開発プロファイル

配布版を通常終了し、開発版の起動コマンドの先頭に `--dev-profile` を指定します。初回は標準タスクバーを表示したまま確認します。

```powershell
.\work\ninja\Release\Luardex.exe --dev-profile --keep-taskbar --settings
```

開発プロファイルの設定、バックアップ、診断ログ、永続通知履歴は `%LOCALAPPDATA%\DesktopExtension.Dev` に保存します。通常起動は `%LOCALAPPDATA%\DesktopExtension` を使います。キャッシュは現行のプロセス内（シェル側のキャッシュは Windows 管理）です。先頭以外や重複したフラグは終了コード 2 で停止します。同時起動しようとした場合は単一インスタンスの制御で終了コード 4 になります。

復旧ジャーナルと `--restore-windows` は両プロファイルで共通です。開発版の終了には `--dev-profile --exit`、開発版の画面を開くには `--dev-profile --open settings` を使います。通常版と開発版の間で `--open` と `--exit` を送ると終了コード4になります。 [復旧手順](docs/recovery.md)

実機では別の Windows ユーザーか合成データで、通常起動で旧設定を読み、配布版を終了してから開発プロファイルでテーマを変更し再起動します。両プロファイルの設定、バックアップ、通知履歴を比較します。専用セッションでは同時起動の拒否、開発版の通常終了と明示復旧、強制終了後のガード復旧も確認し、タスクバーと作業領域を記録します。

## Issue からマージまで

作業を始める前に `git var GIT_AUTHOR_IDENT` と `git var GIT_COMMITTER_IDENT` を確認します。自分の GitHub で確認した `noreply` または認証済みメールを `git config --local user.email` に、作者名を `git config --local user.name` に設定します。GitHub CLI のログインは Git の作者設定とは独立しています。Codex Cloud や別のクローンでは、実行環境ごとに両方を確認します。 `GIT_AUTHOR_*` と `GIT_COMMITTER_*` が設定されている場合は環境変数が優先されます。公開 PR での確認は API の `author.login` を使い、認証情報をログに載せないでください。 [GitHub の作者メール設定](https://docs.github.com/en/account-and-profile/how-tos/email-preferences/setting-your-commit-email-address)

1. Issue に目的、対象・対象外、完了条件、確認方法を記載し、担当を決めます。共有ヘッダーや同じファイルを並行変更する場合は、触る関数と取り込み順を Issue・PR で先に確認します。
2. 安定した開発基準の `main` を更新し、原則1 Issue につき1作業ブランチを作ります。恒久的な `develop` は原則設けません。独立した変更は PR を分けます。
3. PR テンプレートに変更理由、影響範囲、実施した確認・未検証項目を書きます。関連 Issue は `関連 #42` などで記載し、Issue の完了条件をすべて満たした場合に `Closes #42` を使います。
4. もう一人の開発者が範囲、設定互換、Windows API の失敗時の動作、復旧、該当する CI と実機結果を確認します。Windows 実機試験が残る場合は Issue で担当・条件を明示し、必要な試験の結果を確認してから取り込みます。
5. main への直接 push と force push は禁止です。PR で Squash Merge を基本とし、依存 PR のないマージ済み作業ブランチを削除します。 [管理者ガイド](docs/github-maintenance.md)
6. PR のベースは原則 `main` にします。依存する PR を積む場合は本文に親 PR を書き、親がマージされたら子 PR のベースを `main` に変更してから取り込みます。子 PR を親ブランチへマージすると、画面では Merged でも `main` には届きません。マージ後は `git merge-base --is-ancestor <マージコミット> origin/main` で反映を確認します。Squash Merge ではマージコミットが一致しないため、内容を `git diff` で確認します。

```powershell
git switch main
git pull --ff-only
git switch -c fix/2-animation-performance
```

ブランチ名は `種類/短い説明`、Issue があるときは `種類/Issue番号-短い説明` とします。種類は `feature`、`fix`、`refactor`、`docs`、`test`、`chore` から主目的に合うものを選びます。性能改善は、不具合の解消なら `fix`、振る舞いを保つ改善なら `refactor` とします。コミットの `type` は下の書式に従うため、機能追加のブランチは `feature/`、コミットは `feat` になります。

例は `feature/media-panel`、`fix/3-mixed-dpi`、`refactor/settings-controller`、`docs/development-guide`、`chore/github-infrastructure`、`test/recovery` です。

## コミットメッセージ

AI が `git log` から変更の種類・対象・理由を読み取れるよう、手書きするコミットと Squash Merge の最終メッセージに同じ書式を使います。件名と本文の間には空行を入れます。

```text
fix(settings): スクロール後に設定画面を再描画する

スクロール後に古い描画内容が残るため、スクロールした領域を無効化する。

Refs: #42
```

- 件名は `type(scope): 要約` の1行です。要約と本文は日本語・英語のどちらでも書けます。`type` は `feat`（機能）、`fix`（修正）、`perf`（性能）、`refactor`（振る舞いを保つ内部変更）、`docs`（文書）、`test`（テスト）、`build`（ビルド・配布）、`ci`（CI）、`chore`（その他の保守）、`revert`（取り消し）から主目的に合うものを1つ選びます。
- `scope` は `settings`、`wallpaper`、`recovery` など既存のモジュールや機能の名前を使い、英小文字・数字・ハイフンで1つ指定します。変更がシステム全体に及ぶときは `repo` を使います。
- 本文には、差分だけでは分からない変更理由を書きます。互換性や復旧手順に影響があれば、その影響と必要な対応を記します。取り消しの場合は対象コミットの SHA を含めます。
- 関連 Issue があれば、本文の後に空行を入れ、末尾に `Refs: #42` の形式で1件ずつ記録します。Git の `git interpret-trailers --parse` で読み取れます。Issue の終了条件は PR 本文の `Closes #42` で管理します。

既存の履歴と Git・GitHub が自動生成する通常のマージコミットには適用しません。

## AI 開発環境での作業

[共通ルール](AGENTS.md) と [共同開発の手順](docs/development/workflow.md) から、対象のモジュールだけ確認します。

Codex Cloud、Codex CLI、Claude Code でこのリポジトリを開き、Issue 番号、作業範囲、完了条件を渡します。 [共通ルール](AGENTS.md)

- Codex Cloud ではドキュメント、ソースや差分のレビュー、Issue の整理、静的検査、Windows 向け変更の準備、CI 結果の確認ができます。Windows 11 実機で必要な操作、環境と担当を PR に記録します。
- Codex CLI ではチェックアウトのルートから開始します。Windows で実行する場合は上の Presets を使用できます。
- Claude Code も同じルートから開始します。 [CLAUDE.md](CLAUDE.md) が共通ルールを読み込みます。各自の権限や個人設定はローカルで管理します。

## 検証と復旧

実機の判定は [実機台帳](docs/testing/実機検証項目.md) で候補 SHA ごとに記録します。文書・台帳はリポジトリ直下で `python3 tests/docs/check.py` を実行して確認します。

| 範囲 | 確認方法 |
| --- | --- |
| 共有 Windows CI | x64 Release と `ctest --preset win-x64-release`。100・125・150・200% 相当の形状と入力リージョン、設定の旧形式・値の制限・読み書き・不正入力、および合成設定データを使ったプロファイル分離を検査します。 |
| 設定・描画・Dock | Windows 11 の対話デスクトップでライト・ダーク、該当 DPI、画面数、リサイズ、フォーカスと入力領域を確認します。PR に OS ビルド、DPI・Hz と変更前後の PNG または短い操作録画を添えます。形状の計算と実際の入力は別に記録します。 |
| UI Automation | Cua Driver や Inspect で名前・状態・操作の結果を確認します。CTest `accessibility` が応答の仕組みを検査します。 [手順と制限](docs/ui-automation.md) |
| タスクバー・動画 | 対話デスクトップで `tests/Smoke.ps1 -Case Taskbar` / `-Case Video` を実行します。動画試験では H.264 素材と前面の検証ウィンドウが必要です。 |
| Windows 機器・サービス | Explorer 再起動、標準タスクバーの非表示・復旧、実通知、実ゲームの全画面、壁紙合成、スリープ、DPI・HDR・複数モニターは実機で確認します。 `DataScenario` は OS の検索・通知・デバイス状態を調べる実機プローブです。 |
| 性能 | `tests/Measure-Alpha3.ps1` で基準 EXE と候補 EXE を同条件で計測します。アイドルと動画再生を分け、CPU・PWS・GPU・入力準備時間、アニメーションのフレーム間隔・最大遅延・処理時間のうち該当する指標を記録します。 |

タスクバー試験は標準タスクバーを一時的に隠し、試験用アプリを強制終了する手順を含みます。作業を保存した専用の対話セッションで実施してください。復旧は `Ctrl+Alt+Shift+F12` または `--restore-windows`。設定を読み込まない起動は `--safe-mode` を使います。 [復旧手順](docs/recovery.md) · [実機試験](docs/archive/alpha4/validation.md) · [測定条件](docs/archive/alpha4/performance.md)

共同開発者が別の Windows 11 PC で候補版を確認するときは、PR のコミットをそろえ、表示条件・試験結果・復旧結果を記録します。 [別PCでの確認手順](docs/second-pc-validation.md)

## 配布・共有

配布の基準は Git タグと GitHub Releases のプレリリースです。ローカル生成物は `work/`、配布物は `outputs/` に置きます。リリース前に変更履歴、要求台帳、テスト結果と既知の問題を確認します。 [リリース手順](docs/github-maintenance.md#リリース)

CI は、ビルドと CTest が通ると同じ ZIP と SHA-256 を成果物 `portable-x64-<コミット>` として 14 日間保存します（未署名の確認用で、リリースではありません。fork からの PR では作りません）。文書（`docs/` と `*.md`）だけを変更した PR では CI を省き、main への push では毎回実行します。

x64 Release をビルドした後、ポータブル ZIP と SHA-256 を生成します。

```powershell
.\packaging\Build-Portable.ps1 -Output .\outputs\Luardex-win-x64.zip
```

`packaging/Build-Msix.ps1` は開発用 MSIX の生成に使えます。実用配布用は、対象環境で信頼される署名証明書の Subject を `-Publisher` に設定し、Windows SDK の SignTool で SHA-256 署名します。署名済み MSIX の `Add-AppxPackage` と削除は実機検証待ちです。alpha.1 の未署名登録は `0x80073D2B` になりました。 [Microsoft の未署名 MSIX ガイド](https://learn.microsoft.com/windows/msix/package/unsigned-package)

ログと画像の共有は必要な箇所に絞り、通知本文、個人パス、設定、地点、認証情報を伏せます。秘密鍵と署名証明書は各自で保管します。公開ライセンスは二人で決定します。 [報告手順](SECURITY.md) · [依存・素材](docs/licenses.md)
