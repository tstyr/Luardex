# Windows 11 実機検証の指示書（Codex 向け）

Windows 11 の実機を操作できる担当（Codex など）が、まだ確かめていない項目を上から順に行うための指示書です。人が手早く試すときは [Windows 11 での確認手順](../windows11-check.md) を使います。番号（`1-1` など）はその手順書のもの、`HW-A01` などはこの指示書のものです。

- 対象: `main` の `ab33680`（2026-12-27。`v0.1.0-alpha.8` に、通知センターと新着表示の作り直しと、6 節の取り込み済みの機能を加えたもの）から先。検証するときは、その時点の最新の `main` を使い、コミットを記録します。
- 作成時点（2026-12-25）で、**alpha.5 以降の版を Windows 11 の実機で通して確かめた記録はありません**。この指示書の項目は、結果が書き足されるまですべて未検証です。
- 自動テストと Windows Server 2025 での確認は、Windows 11 の合格の代わりになりません。

目次: [1. 守ること](#1-守ること) · [2. 準備](#2-準備) · [3. 共通の手順](#3-共通の手順) · [4. 進める順](#4-進める順) · [5. 項目](#5-項目) · [6. 今回追加した機能](#6-今回追加した機能) · [7. 過去の合格の扱い](#7-過去の合格の扱い) · [8. Issue との対応](#8-issue-との対応) · [9. 報告](#9-報告)

## 1. 守ること

1. **実行していない項目を合格と書かない。** 途中までなら「一部」、機材や権限がなければ「実行できない」と理由を書きます。Windows Server、仮想マシン、リモート デスクトップで得た結果は、そうと書いて別に残します。`Write-HardwareResult` は、Windows Server とリモート デスクトップからの `pass` を受け付けません。仮想マシンは見分けないので、自分で書きます。
2. **対話デスクトップで動かす。** SSH などのセッション 0 では画面も入力も使えません。画面のロックと切断も避けます。`Initialize-HardwareRun` は、セッション 0、前面のウィンドウがない状態、Windows 11 以外では始まりません。
3. **利用者の環境を守る。** ふだん使いの Luardex が動いていたら、利用者に尋ねてから終了します。本体は必ず `--dev-profile` を付けて起動し、`%LOCALAPPDATA%\DesktopExtension`（ふだんの設定）のファイルは変えません。`Luardex.exe` をそのままダブルクリックすると、ふだんの設定で動きます。例外は `HW-A01` の最後の起動だけです。標準タスクバーの復旧の記録（`taskbar-*.state` など）は両方で共通なので、開発プロファイルで動かしても、このフォルダーに書かれ、終わると消えます。手で触れません。
4. **止める前に確かめる。** エクスプローラーの再起動、サインアウト、スリープ、表示設定の変更は、作業中のファイルを保存してもらい、利用者の了承を得てから行います。始める前の値を控え、終わったら戻します。
5. **保護機能を弱めない。** Windows Defender、SmartScreen、メモリ整合性などが止めたら、無効化や除外の追加をせず、「実行できない（保護機能が止めた）」と記録します。
6. **見えたものだけを書く。** ウィンドウが見つからない、ログの行がない、スクリプトがエラーになった、はどれも合格ではありません。`FindWindow` に PowerShell の `$null` を渡すと空の題名の検索になり、見つからないまま先へ進むので使いません。
7. **個人の情報を残さない。** 通知の本文、SSID、機器名、位置、利用者名、個人のフォルダー名、曲の題名以外の画面の中身を、画像、ログ、Issue に含めません。共有する画像は対象のウィンドウだけに切り取り、写り込んだものを塗りつぶします。
8. **不具合を見つけても、その場でコードを直さない。** 記録して Issue にし、残りの項目を続けます。標準タスクバーが戻らない、設定を失う、終了できない、のどれかが起きたときだけ、そこで止めて報告します。

各項目には、行い方の印があります。

| 印 | 意味 |
| --- | --- |
| 自動 | コマンドだけで合否が出る |
| 操作 | マウス、キー、Windows の設定の操作が要る。結果はコマンドかログで決まる |
| 目視 | 画面を見て決める。画像か録画を証跡に残す |

## 2. 準備

### 機材の表

持っているものに印を付け、ないものに関わる項目は「実行できない」と記録します。

| 機材 | 使う項目 |
| --- | --- |
| Windows 11 25H2 か 26H2 の x64 PC（必須） | すべて |
| 倍率の違う 2 枚の画面 | HW-B04、HW-B05、HW-A04、HW-W01、HW-W06 |
| 120 Hz 以上の画面 | HW-P03、HW-C01 |
| 60 Hz の画面 | HW-P03 |
| DDC/CI に対応した画面、またはノート PC | HW-E06 |
| 電池のある PC | HW-E06、HW-P01、HW-W06 |
| ヘッドホンか 2 つ目の音声出力 | HW-E03 |
| Wi-Fi と Bluetooth のアダプター、Bluetooth 機器 | HW-E04、HW-E05 |
| タッチパッド、タッチ画面 | HW-C02、HW-G03 |
| 実際のゲーム 1 本 | HW-F03 |
| Spotify、Apple Music などの再生アプリ | HW-E01、HW-W07 |
| Visual Studio 2022 Build Tools、Windows SDK 10.0.26100、CMake 4.2 以上、Ninja | HW-U01、HW-U03 |

### 版の入手

ビルド済みの版を使います。GitHub CLI にサインインしていれば、リポジトリのフォルダーで次を実行します。Artifacts は 14 日（配布物は 7 日）で消えるので、消えていたら `main` の新しい実行を使います。

```powershell
git fetch origin; git switch --detach origin/main
$commit = (git rev-parse HEAD).Trim()
$run = gh run list --repo tstyr/Luardex --workflow windows-release.yml --branch main --status success --commit $commit --json databaseId --jq '.[0].databaseId'
if (-not $run) { throw 'このコミットの成功した実行がありません。' }
gh run download $run --repo tstyr/Luardex --name "portable-x64-$commit" --dir "work/hardware/portable-$commit"
Expand-Archive "work/hardware/portable-$commit/Luardex-win-x64.zip" "work/hardware/app-$commit"
```

プラグインの項目では、同じ実行の `plugin-sdk-x64-<コミット>` も取り出し、[公式サンプルの手順](../../samples/plugins/README.md#ビルドと導入)でビルドします。

コマンドは、Windows の「ターミナル」か PowerShell を普通に開いて実行します。デスクトップ版の AI アプリなど、パッケージ化されたアプリの中で動かすと、`%LOCALAPPDATA%` の下の変更がそのアプリ専用の写しに書かれ、消す、名前を変える、戻す手順が実物に届かないことがあります。写しが使われていないかは、次で確かめます。何か出たら、そのアプリの外で行います。

```powershell
Get-ChildItem "$env:LOCALAPPDATA\Packages\*\LocalCache\Local\DesktopExtension*" -Directory -ErrorAction SilentlyContinue | ForEach-Object { Split-Path (Split-Path (Split-Path (Split-Path $_.FullName))) -Leaf }
```

### 補助スクリプト

[`tests/hardware/LuardexHardware.psm1`](../../tests/hardware/LuardexHardware.psm1) は、起動、終了、ウィンドウの一覧、標準タスクバーの状態、ログ、負荷の計測、結果の記録をまとめたものです。入力も画面の取得も行いません。探すものが見つからなければエラーになります。

```powershell
# リポジトリのルートで。まず、スクリプト自身の確認（Luardex は起動しない）
powershell -NoProfile -ExecutionPolicy Bypass -File tests/hardware/Test-LuardexHardware.ps1

Import-Module ./tests/hardware/LuardexHardware.psm1 -Force
Initialize-HardwareRun -App "work/hardware/app-$commit/Luardex.exe" -Commit $commit
```

最後の行が出したフォルダーが証跡の置き場です（以下「証跡フォルダー」）。`environment-<日時>.json` に OS のビルド、CPU、GPU、画面ごとの解像度・倍率・Hz、リモート デスクトップかどうかを書きます。利用者名、PC 名、機器名は書きません。PowerShell を開き直したら、同じ 2 行を `-Evidence <そのフォルダー>` を付けて実行します。Luardex を動かしたまま続けるとき（サインインし直した後など）は、`-Attach` も付けます。

`Show-All`、`Show-Log`、`Show-NormalHash`、`Show-Blocker` は [既存の手順書の準備](../windows11-check.md#準備)のものです。使う項目では、展開したフォルダーで先に貼り付けます。

| 関数 | すること |
| --- | --- |
| `Start-Luardex [-Arguments …] [-NoWait]` | `--dev-profile` を付けて起動し、そのプロセスのトップバーが出るまで待つ（15 秒で失敗）。もう動いていれば失敗。`-NoWait` は待たずに返す |
| `Stop-Luardex` | `--exit` で終え、プロセスが残らないことを確かめる。先に本体が落ちていたら失敗 |
| `Invoke-Luardex <引数>` | `--dev-profile` を付けて命令を 1 つ送り、終了コードを返す |
| `Stop-LuardexHard [-Guard]` | 本体を強制終了する。`-Guard` ではガードも |
| `Open-LuardexRoute <名前>` | 画面を開き、出たウィンドウを返す。何も出なければ失敗 |
| `Get-LuardexWindow [-Class …] [-Visible]` | 検証中の版のウィンドウだけを、位置、大きさ、DPI 付きで返す |
| `Get-TaskbarState`、`Wait-Taskbar -Visible $true` | 標準タスクバーの表示、「自動的に隠す」、作業領域を読む。`Wait-Taskbar` は全画面のタスクバーがそろうまで待ち、秒を返す |
| `Get-LuardexLog <語> [-After <時刻>]` | 最後の `Start-Luardex` から後（または、その時刻から後）の診断ログで、その語の最後の 3 行を返す。なければ失敗 |
| `Save-LuardexLog <名前> [-After <時刻>]` | 同じ範囲のログを `<名前>.log` として証跡フォルダーに残す。利用者名と PC 名は `***` にする |
| `Measure-LuardexIdle [-Seconds 60]` | 本体、ガード、プラグインの合計のメモリと CPU |
| `Get-LuardexObjects` | 本体の GDI、USER、ハンドル、スレッド、プライベート メモリ |
| `Write-HardwareResult`、`Export-HardwareReport` | 結果の記録と、全項目の表の書き出し |

この文書を書き換えたら、`tests/hardware/Test-Instructions.ps1` で、欄の抜け、コマンドの構文、リンク先を確かめます。

## 3. 共通の手順

各項目の「証跡」「復旧」「再現性」「再検証」は、次の記号を基準に、その項目だけのことを書き足しています。

### 証跡の取り方

- **E1 ログ**: 操作の直前の時刻を控え、終わったら、そこからの行だけを保存する。共有する前に、曲名、都市名、フォルダー名が入っていないかを読む。ログは 512 KiB で `diagnostics.previous.log` に切り替わり、次の切り替えで古い行が消えるので、長い項目では途中でも保存する。

  ```powershell
  $from = Get-Date                             # 操作の前
  Save-LuardexLog 'HW-A03' -After $from        # 操作の後。1 行もなければ失敗する
  ```

- **E2 画像**: <kbd>Win</kbd>+<kbd>Shift</kbd>+<kbd>S</kbd> の「ウィンドウ」か、画面操作の道具で対象だけを撮り、`HW-A03-1.png` のように番号を付ける。画面全体の画像は残さない。Luardex のパネルは「ウィンドウ」では後ろが写るので、「四角形」で囲む。
- **E3 録画**: 動きの項目では、Snipping Tool の録画か [`tests/Read-CapsuleTrace.ps1`](../../tests/Read-CapsuleTrace.ps1) の数値を使う。録画は 60 fps までなので、120 Hz 以上の滑らかさは数値で決める。
- **E4 数値**: 関数の出力を `| ConvertTo-Json | Set-Content "<証跡フォルダー>\HW-P01.json" -Encoding UTF8` で残す。
- **E5 状態**: `Get-TaskbarState`、`Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi` の出力。題名には利用者の情報が入り得るので保存しない。

### 復旧

- **R1 標準タスクバーを戻す**: <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>F12</kbd>。効かなければ `Invoke-Luardex --restore-windows`（0 で成功、3 は確認できず）。補助スクリプトを読み込んでいなければ `.\Luardex.exe --dev-profile --restore-windows`。
- **R2 終了する**: `Stop-Luardex`。10 秒で終わらなければ `Stop-LuardexHard`、続けて R1。それでもタスクバーが出なければ、タスク マネージャーで「エクスプローラー」を再起動し、もう一度 R1。
- **R3 「自動的に隠す」が残った**: Windows の「設定」→「個人用設定」→「タスク バー」→「タスク バーの動作」でオフにする。元の値は `HW-A02` の前に控えたものを使う。
- **R4 設定をやり直す**: `Stop-Luardex` の後、`%LOCALAPPDATA%\DesktopExtension.Dev` を**別の名前に変えて**から起動する。消さない。壊れた設定は証跡になる。
- **R5 見えない、操作できない**: `Start-Luardex -Arguments '--safe-mode','--keep-taskbar','--settings'`。セーフモードではプラグインとガードを使わない。

[復旧手順](../recovery.md) に、記録ファイルの扱いまで書いてあります。

### 再現性の記録

- **S1**: 同じ状態から 3 回行い、`成功/試行` を `3/3` のように書く。1 回でも失敗したら合格にせず、`一部` か `不合格` とする。
- **S2**: 時機に左右される項目（強制終了、サインイン直後、素早い操作）は 10 回行う。
- 失敗したら、直前の操作、前に開いていた画面、倍率、画面の数、経過時間を書き、「起動し直した直後」と「しばらく使った後」の両方で起きるかを試す。

### 修正後の再検証

- **V1**: 直したコミットの Artifacts で、失敗した項目を同じ回数と条件で行い、同じ節のほかの項目も 1 回ずつ通す。
- **V2**: 復旧、起動、終了に触る修正では、`HW-A01`〜`HW-A06` をすべてやり直す。
- 結果には、失敗したときのコミットと、直ったコミットの両方を書く。古い失敗の記録は消さない。

## 4. 進める順

| 段 | 項目 | 理由 |
| --- | --- | --- |
| 1 | HW-U02、HW-A01〜A08 | 標準タスクバーが戻らない不具合は、ほかのすべてより重い。ここで不合格なら止める |
| 2 | HW-B01〜B05 | 倍率と画面の構成は、残りの全項目の見た目に関わる |
| 3 | HW-F01〜F06、HW-P01 | [ベータの条件](../backlog.md#ベータの条件)に残る項目 |
| 4 | HW-C、HW-D、HW-E | ふだん使う画面 |
| 5 | HW-G、HW-W | プラグインと、今回追加した機能 |
| 6 | HW-P02〜P06、HW-U01、HW-U03 | 時間のかかる計測、ビルド、配布 |

サインアウトを伴う HW-A06 と、長時間の HW-P06 は、それぞれ区切りの最後に置くと準備のやり直しが減ります。

## 5. 項目

書き方は全項目で同じです。**合否**は、挙げた条件をすべて満たしたときだけ合格で、1 つでも外れたら不合格です。

### HW-A01 起動、終了、ふだんの設定との分離

- **関連**: [#1](https://github.com/tstyr/Luardex/issues/1)、[#8](https://github.com/tstyr/Luardex/issues/8)、PR 332（`6aa1068`）、313（`ac4cccc`）。手順 1-1〜1-7
- **目的**: 開発プロファイルがふだんの設定に触れず、起動と終了がどちらのプロファイルでも決めたとおりに動くことを確かめる。
- **これまで**: Windows 11 では alpha.4（2026-12-17、26300、150%、120 Hz）まで。以後は Windows Server 2025 と CTest（`config-profile-isolation`）。
- **未確認**: alpha.5 以降の版での分離、`settings.json.bak` とログの分離、設定の「一般」のいちばん下にある「終了」。
- **機材・権限**: 標準の利用者権限。ふだんの設定を持つ PC が望ましい。
- **操作**（操作）: 1) `Show-NormalHash` を控える。2) 起動し、設定の「外観」でカラーモードを変える。3) 終了して起動し直し、変更が残ることを見る。4) 設定の「一般」のいちばん下の「終了」で終える。5) `Show-NormalHash` をもう一度取り、比べる。6) 利用者の了承を得て、ふだんの設定のフォルダーを別名で写す（中身は開かない、共有しない）。7) 最後にだけ、展開した `Luardex.exe` をふだんの設定のまま起動し、何も変えずに、`--dev-profile --exit` では終わらないこと、トップバーの右クリックの「終了」で終わることを見る。8) もう一度比べ、差があれば、どのファイルかを記録する。
- **コマンド**:

  ```powershell
  $before = @(Show-NormalHash); if (-not $before.Count) { Write-Warning 'ふだんの設定がない PC です。分離は確かめられないので「一部」と書きます。' }
  Start-Luardex -Arguments '--keep-taskbar','--settings' | Select-Object Id
  Stop-Luardex
  Compare-Object $before @(Show-NormalHash)   # 何も出なければ同じ
  Get-ChildItem "$env:LOCALAPPDATA\DesktopExtension.Dev" | Select-Object Name, Length, LastWriteTime
  # 6) から先。了承を得てから
  Copy-Item "$env:LOCALAPPDATA\DesktopExtension" "$env:LOCALAPPDATA\DesktopExtension.hw-copy" -Recurse
  Start-Process "work/hardware/app-$commit/Luardex.exe"; Start-Sleep 5
  Invoke-Luardex '--exit'                     # 4。相手は動いたまま
  ```

- **期待**: 起動から 15 秒以内にトップバーが出る。ふだんの設定、バックアップ、履歴のハッシュは変わらない。違うプロファイルの `--exit` は終了コード 4 で、相手を終わらせない。
- **合否**: 合格 = 開発プロファイルでの 3 回とも、ふだんの設定のハッシュがあって差がなく、変えた設定が残り、終了後に `Luardex` のプロセスが 0。7) は 1 回でよく、設定の値が変わっていないこと。不合格 = 差がある、設定が戻る、プロセスが残る、違うプロファイルで終わる。
- **証跡**: E4 で比較の結果と終了コード。E1 で起動から終了まで。
- **復旧**: R2。ふだんの設定が変わっていたら、それ以上起動せず、`DesktopExtension.hw-copy` があることを利用者に伝え、戻すかどうかを決めてもらう。写しは、終わったら利用者に消してもらう。
- **再現性**: S1。
- **再検証**: V2。設定の保存に触る修正では、`--safe-mode` で変えた値が保存され**ない**ことも見る。

### HW-A02 標準タスクバーを隠す、戻す、隠し直す

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6)、PR 254（`547ea04`）、328（`30235c2`）、339（`1d368f4`）、363（`5772be7`）。手順 1-2〜1-5
- **目的**: どの操作でも標準タスクバーを確実に戻せて、戻した後に勝手に隠れないことを確かめる。
- **これまで**: 339 は Windows 11 26300・2 画面で一部だけ。254 の <kbd>F11</kbd> は、保留とサインアウトの取り消しを含む前の版で確認。以後は Windows Server 2025。
- **未確認**: いまの版での <kbd>F11</kbd>、暗い配色、キーをほかのアプリが使っているとき、もともと「自動的に隠す」がオンの PC。
- **機材・権限**: 標準の利用者権限。
- **操作**（自動＋操作）: 1) 「自動的に隠す」の元の値を控える。2) 下のコマンドを実行する。3) <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>F12</kbd>、続けて <kbd>F11</kbd> の組を、間隔 0.2 秒、1 秒、3 秒で行う。4) トップバーの右クリックの「標準タスクバーを一時表示」と、設定の「互換性・復旧」の「隠す」。5) Windows の「自動的に隠す」をオンにしてから 2〜4 をくり返す。
- **コマンド**:

  ```powershell
  $own = Get-TaskbarState; $own
  Start-Luardex | Select-Object Id
  Wait-Taskbar -Visible $false
  Invoke-Luardex '--restore-windows'; Wait-Taskbar -Visible $true
  Start-Sleep 20; Get-TaskbarState            # 戻した後、勝手に隠れないこと
  Stop-Luardex; Get-TaskbarState
  ```

- **期待**: 起動後に隠れ、作業領域が画面の下端まで広がる。`--restore-windows` は 0 を返し、20 秒後も見えている。終了後の `autoHide` と `work` は、起動前の `$own` と同じ。
- **合否**: 合格 = 元の値がオフとオンの両方で、上の期待を満たす。不合格 = 戻らない、戻した後に隠れる、`autoHide` か作業領域が元と違う。
- **証跡**: E4 で各時点の `Get-TaskbarState`。E1。
- **復旧**: R1、残ったら R3。
- **再現性**: S1。3) の素早い組は S2。
- **再検証**: V2。リポジトリのビルドがあれば `./tests/Smoke.ps1 -Case Taskbar -DevelopmentProfile` も通す。

### HW-A03 強制終了とガードによる復旧

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6)、PR 293（`8bb70d1`）、328（`30235c2`）。手順 2-1、2-2
- **目的**: 本体やガードが突然なくなっても、標準タスクバーと「自動的に隠す」が元に戻ることを確かめる。
- **これまで**: Windows 11 では alpha.4 まで。以後は CTest（`recovery-guard-restart`、`recovery-journal`）と Windows Server 2025。
- **未確認**: いまの版での復旧の時間、ガードだけが止まったとき、起動の途中での強制終了。
- **機材・権限**: 標準の利用者権限。作業中のファイルを保存しておく。
- **操作**（自動）: 1) 本体だけを止める。2) 本体とガードを止める。3) 起動して 0.5 秒後に本体を止める。それぞれ起動し直してから行う。本体はタスクバーを先に見せ、「自動的に隠す」をその後で戻すので、状態は 3 秒待ってから読む。
- **コマンド**:

  ```powershell
  1..10 | ForEach-Object {
      Start-Luardex | Out-Null; Wait-Taskbar -Visible $false | Out-Null
      Stop-LuardexHard | Out-Null; $seconds = Wait-Taskbar -Visible $true; Start-Sleep 3
      [pscustomobject]@{ step = 1; try = $_; seconds = $seconds; state = Get-TaskbarState }
  }
  1..3 | ForEach-Object {
      Start-Luardex | Out-Null; Wait-Taskbar -Visible $false | Out-Null; Stop-LuardexHard -Guard | Out-Null
      $code = 'なし'; try { $seconds = Wait-Taskbar -Visible $true -Seconds 5 } catch { $code = Invoke-Luardex '--restore-windows'; $seconds = Wait-Taskbar -Visible $true }
      Start-Sleep 3; [pscustomobject]@{ step = 2; try = $_; restore = $code; seconds = $seconds; state = Get-TaskbarState }
  }
  1..3 | ForEach-Object {
      Start-Luardex -NoWait | Out-Null; Start-Sleep -Milliseconds 500; Stop-LuardexHard | Out-Null
      $seconds = Wait-Taskbar -Visible $true; Start-Sleep 3
      [pscustomobject]@{ step = 3; try = $_; seconds = $seconds; state = Get-TaskbarState }
  }
  ```

- **期待**: 本体だけなら、数秒でガードが戻す。両方を止めたときは、戻るか、`--restore-windows` で戻る。
- **合否**: 合格 = 1) が 10/10、2) と 3) が 3/3 で、`autoHide` も元の値。不合格 = 1 回でも戻らない、`--restore-windows` が 3 を返し続ける。
- **証跡**: E4 で秒数の一覧。E1（`Taskbar journal restored` など）。
- **復旧**: R1、R3。
- **再現性**: S2。
- **再検証**: V2。

### HW-A04 エクスプローラーの再起動

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6)、[#2](https://github.com/tstyr/Luardex/issues/2)、PR 143（`7d1c43d`）、328（`30235c2`）。手順 2-3
- **目的**: エクスプローラーが落ちて戻った後も、タスクバー、壁紙、ウィジェット、Dock が元の状態になることを確かめる。
- **これまで**: `main` の版では Windows 11 の記録なし。Windows Server 2025 では模擬だけ。
- **未確認**: 実際の再起動、2 画面、動画の壁紙とプラグインのウィジェットを出したまま、復旧の途中での再起動、画面の抜き差しを再起動と取り違えないこと。
- **機材・権限**: 標準の利用者権限。利用者の了承。2 画面があれば両方の構成で行う。
- **操作**（操作＋目視）: 1) 動画の壁紙、時計のウィジェット、プラグインのウィジェットを 1 つずつ出す。2) エクスプローラーを再起動する。3) 30 秒待ち、下を確かめる。4) <kbd>F12</kbd> の直後（1 秒以内）に再起動して、もう一度。5) 2 画面なら、片方のケーブルを抜き差しし、`Explorer restarted` がログに出ないことを見る。
- **コマンド**:

  ```powershell
  Start-Luardex | Out-Null; Wait-Taskbar -Visible $false
  $before = Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi
  Stop-Process -Name explorer -Force; Start-Sleep 30
  if (-not (Get-Process explorer -ErrorAction SilentlyContinue)) { throw 'エクスプローラーが戻っていません。タスク マネージャーから開始します。' }
  Get-TaskbarState
  Compare-Object $before (Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi) -Property Class, Left, Top, Width, Height
  ```

- **期待**: 標準タスクバーは隠れ直す（4 では、復旧を優先して見えたまま）。動画、ウィジェット、Dock、トップバーが同じ場所に戻る。
- **合否**: 合格 = 2 が 3/3、4 が 10/10 で、位置の差がなく、動画が動く。不合格 = 二重に出る、消えたまま、タスクバーが見えたり隠れたりを繰り返す、抜き差しで `Explorer restarted` が出る。
- **証跡**: E5 の前後の比較、E2 を前後 1 枚ずつ、E1。
- **復旧**: エクスプローラーが戻らなければ、<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Esc</kbd> →「新しいタスクを実行する」→ `explorer.exe`。続けて R1。
- **再現性**: S1。4 は S2。
- **再検証**: V2。

### HW-A05 サインアウトの取り消し

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6)、PR 61（`239be62`）。手順 2-4
- **目的**: サインアウトをほかのアプリが止めたとき、Luardex が使える状態に戻ることを確かめる。
- **これまで**: 終了メッセージを送る模擬だけ。実際のサインアウトは一度も試していない。
- **未確認**: 項目のすべて。
- **機材・権限**: 標準の利用者権限。利用者の了承。
- **操作**（操作）: 1) 別の PowerShell で `Show-Blocker` を実行し、窓を出す。2) スタートからサインアウトを選び、止められた画面で「キャンセル」を押す。3) トップバー、Dock、ランチャー、<kbd>F11</kbd> と <kbd>F12</kbd> を試す。4) `HW-A02` の <kbd>F12</kbd> の後（標準タスクバーを表示中）でも行い、隠れないことを見る。
- **コマンド**: 取り消した後に `Get-TaskbarState`、`Get-LuardexWindow -Class Bar -Visible`、`Get-LuardexObjects`。
- **期待**: 標準タスクバーは、サインアウトを選ぶ前の状態（隠れていれば隠れる、見えていれば見えたまま）に戻る。トップバーと Dock はそのまま使える。
- **合否**: 合格 = 両方の状態で 3/3。不合格 = タスクバーが前と違う、トップバーが消える、プロセスが終わっている。
- **証跡**: E1、E4 で前後の `Get-TaskbarState`。
- **復旧**: R1、R2。
- **再現性**: S1。
- **再検証**: V2。

### HW-A06 サインアウトとサインイン直後の起動

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6)、[#2](https://github.com/tstyr/Luardex/issues/2)、PR 334（`764f779`）、381（`41d0c51`）、333（`f2a37fe`）。手順 2-5、2-6
- **目的**: サインアウトで標準の状態に戻り、混んでいるサインイン直後でも 1 秒以内に入力できることを確かめる。
- **これまで**: 381 は Windows Server 2025 に負荷をかけた計測だけ。334 は、Windows 11 のサインイン直後の Dock の表示を確認事項に挙げたまま。
- **未確認**: 項目のすべて。自動起動、Dock のアイコンが欠けずに出ること、再起動後の初回。
- **機材・権限**: 標準の利用者権限。サインインし直せること。
- **操作**（操作＋目視）: 1) `Luardex.exe` のショートカットを作り、リンク先の最後に ` --dev-profile` を足す。2) 動かしたままサインアウトし、入り直す。3) 何も起動する前に標準タスクバーを見る。4) 入り直してから 5 秒以内にショートカットを開き、すぐに Dock のアイコンとトップバーを押す。5) PC の再起動の直後にも行う。
- **コマンド**: 落ち着いた後に、動いているものへつなぎ直してから読む。`-Attach` は、そのプロセスが始まった時刻から後の行だけを見る。

  ```powershell
  Import-Module ./tests/hardware/LuardexHardware.psm1 -Force
  Initialize-HardwareRun -App "work/hardware/app-$commit/Luardex.exe" -Commit $commit -Evidence <証跡フォルダー> -Attach
  Get-LuardexLog 'Input answered'; Get-LuardexLog 'input ready after'; Get-TaskbarState
  ```

- **期待**: 3) では標準タスクバーが見え、「自動的に隠す」が元の値。4) では `Input answered` が 1000 ms 以内で、Dock のアイコンが白い四角や空白のまま残らない。
- **合否**: 合格 = サインアウト 3/3、起動 3/3 が 1000 ms 以内。不合格 = タスクバーがない、1000 ms を超える、アイコンが 10 秒たっても欠けている。
- **証跡**: E1、E4 で毎回の `Input answered` の 2 つの数値。E2 で Dock。
- **復旧**: R1、R3。サインインできないときは、別の利用者で入り `--restore-windows` は使わず、`DesktopExtension` 配下に触れないで報告する。
- **再現性**: S1。起動の時間は 3 回の最大値で決める。
- **再検証**: V2。

### HW-A07 壊れた設定、開けない記録

- **関連**: PR 53（`630c5c0`）、56（`f6e519f`）、326（`6e15fbc`）、363（`5772be7`）、364（`2212c4d`）、385（`aee5d8d`）
- **目的**: 設定や復旧の記録が壊れても、読めなくても、標準タスクバーと元のファイルを失わないことを確かめる。
- **これまで**: CTest（`config-data`、`recovery-journal` ほか）と合成データだけ。
- **未確認**: Windows 11 での実際のファイルのロック、ウイルス対策ソフトが開いているとき、壊れた記録での実際のタスクバーの復旧。
- **機材・権限**: 標準の利用者権限。開発プロファイルだけで行う。
- **操作**（自動）: 1) 終了した状態で、開発プロファイルの `settings.json` を別名で写す。2) 壊れた内容に置き換えて起動する。3) 別のプロセスがファイルを開いたまま起動する。4) 値の 1 つだけを違う型（`"theme": []` など）にして起動し、ほかの値が残ることを見る。5) 終わったら写しを戻す。復旧の記録（`taskbar-*.state`）はふだんの版と共通なので、手で作らない。
- **コマンド**:

  ```powershell
  $settings = "$env:LOCALAPPDATA\DesktopExtension.Dev\settings.json"
  Copy-Item $settings "$settings.hw-copy"
  $old = @(Get-ChildItem "$settings.invalid-*").Count
  Set-Content $settings '{ "broken": ' -Encoding UTF8
  Start-Luardex -Arguments '--keep-taskbar' | Out-Null; Stop-Luardex
  @(Get-ChildItem "$settings.invalid-*").Count - $old          # 1。前の回のものを数えない
  Copy-Item "$settings.hw-copy" $settings -Force
  $lock = [IO.File]::Open($settings, 'Open', 'Read', 'None')
  try { Start-Luardex -Arguments '--keep-taskbar' | Out-Null; Stop-Luardex } finally { $lock.Dispose() }
  (Get-FileHash $settings).Hash -eq (Get-FileHash "$settings.hw-copy").Hash
  ```

- **期待**: 壊れた設定は `settings.json.invalid-*` に残り、本体は動く。開けない設定は書き換えられず、理由が画面かログに出る。
- **合否**: 合格 = 最後の行が `True` で、壊れた内容が別名で残る。不合格 = 元の設定が消える、既定値で上書きされる、起動も終了もできない。
- **証跡**: E1、E4 でファイルの一覧。E2 で案内の画面。
- **復旧**: R5。写し（`.hw-copy`）から戻す。
- **再現性**: S1。
- **再検証**: V2。CTest `config-data` と `recovery-journal` も通す。

### HW-A08 応答しない相手がいる終了

- **関連**: PR 323（`fa45f66`）、332（`6aa1068`）、333（`f2a37fe`）、379（`1ba95cf`）、388（`889c14b`）
- **目的**: Wi-Fi の問い合わせ、アイコンの読み込み、履歴の保存が終わらなくても、本体が決めた時間で終わることを確かめる。
- **これまで**: 模擬の停滞と合成データだけ。2026-12-23 に所有者が、Wi-Fi と Bluetooth の画面を開いた直後の終了を各 3 回試して問題なし（`66ac8e3`、OS のビルドの記録なし）。
- **未確認**: 応答の遅いネットワーク ドライブやシェル拡張がある PC、標準タスクバーを隠した状態からの終了、いまの版。
- **機材・権限**: Wi-Fi アダプター。つながらないネットワーク ドライブのショートカットがあれば使う。
- **操作**（自動＋操作）: 1) 隠した状態で起動する。2) Wi-Fi、Bluetooth、ランチャー、壁紙の画面をそれぞれ開いた直後（1 秒以内）に終了する。3) オフラインの共有へのショートカットをスタート メニューに置いた状態でも行う。Wi-Fi と Bluetooth の画面は `--open` に名前がないので、コントロールセンターから手で開き、すぐに `Stop-Luardex` を実行する。
- **コマンド**:

  ```powershell
  foreach ($page in 'control','apps','wallpaper','mixer') {
      Start-Luardex | Out-Null; Wait-Taskbar -Visible $false | Out-Null
      Open-LuardexRoute $page -Seconds 0.3 | Out-Null
      $time = Measure-Command { Stop-Luardex }
      [pscustomobject]@{ page = $page; seconds = [math]::Round($time.TotalSeconds, 2); back = Wait-Taskbar -Visible $true }
  }
  ```

- **期待**: どの画面からでも 10 秒以内に終わり、標準タスクバーが戻る。
- **合否**: 合格 = 各 3/3 で 10 秒以内、プロセスが残らない。不合格 = `--exit` が 3 を返す、プロセスが残る、エラーの窓が出る。
- **証跡**: E4 で秒数、E1（`did not end in time` の有無）。
- **復旧**: R2。
- **再現性**: S1。
- **再検証**: V2。

### HW-B01 全画面を 100・125・150・200% と明暗で見る

- **関連**: [#3](https://github.com/tstyr/Luardex/issues/3)、[#241](https://github.com/tstyr/Luardex/issues/241)（175%）、[#307](https://github.com/tstyr/Luardex/issues/307)、[#341](https://github.com/tstyr/Luardex/issues/341)、PR 234（`0519a99`）、320（`250f582`）、342〜345、347、348。手順 3-1
- **目的**: すべての画面で、文字の切れ、重なり、はみ出しがないことを確かめる。
- **これまで**: Windows 11 では 150%（alpha.4）と 125%（2026-12-22）だけ。形の計算は CTest が 96・120・144・192 DPI で確認。
- **未確認**: 作り直した後の画面のほとんど。100・175・200%、ライトとダークの両方。
- **機材・権限**: 200% を選べる解像度の画面。
- **操作**（目視）: 1) 曲を流し、「天気」に市区町村を入れる。2) 100・125・150・175・200% のそれぞれで、ライトとダークに切り替える。3) 下のコマンドで全画面を開き、1 画面ずつ撮る。4) 各画像で、文字、アイコン、角、余白、スクロールの端を見る。
- **コマンド**:

  ```powershell
  $pages = 'control','mixer','media','notifications','wallpaper','weather','calendar','monitor','apps','search','gallery'
  $pages += 'general','appearance','bar','dock','wallpaper','widgets','media','notifications','weather','monitor','shortcuts',
      'performance','recovery','about','plugins','launcher' | ForEach-Object { "settings-$_" }
  # 1 画面ずつ、8 秒のあいだに撮る。キーを待つ作りにしない: 開いた画面が入力を受け取り、Enter でアプリを開くことがある
  foreach ($page in $pages) { "$page"; Open-LuardexRoute $page | Select-Object Class, Width, Height, Dpi; Start-Sleep 8 }
  ```

- **期待**: どの倍率でも同じ配置で、読める大きさ。`Dpi` が選んだ倍率（96×倍率）と一致する。
- **合否**: 合格 = 全画面・全倍率・明暗で切れと重なりがない。不合格 = 1 つでもある。その画面と倍率だけを不合格とし、ほかは続ける。
- **証跡**: E2 を `HW-B01-<倍率>-<明暗>-<画面>.png` で。撮る前に、曲名と都市名を合成のものにする。
- **復旧**: 倍率を元に戻す。画面が操作できないときは <kbd>Esc</kbd>、効かなければ R2。
- **再現性**: 見つけた切れは、起動し直して 2 回見る。
- **再検証**: V1。直した画面は全倍率・明暗で撮り直す。

### HW-B02 開いたまま倍率と解像度を変える

- **関連**: [#296](https://github.com/tstyr/Luardex/issues/296)、PR 297（`7f0070c`）、305（`9df6f0c`）。手順 3-1、3-3
- **目的**: 画面を開いたまま倍率や解像度が変わっても、大きさと位置が合い直すことを確かめる。
- **これまで**: 開発機のメッセージ送信だけ。実際に Windows の設定を変えた記録はない。
- **未確認**: 項目のすべて。縁と影、検索中、フォルダーを開いた状態。
- **機材・権限**: 標準の利用者権限。
- **操作**（目視）: 1) ランチャーを開き、検索欄に文字を入れたまま、別の画面から倍率を 150% → 100% → 200% と変える。2) フォルダーを開いた状態でも行う。3) 設定、コントロールセンター、プラグインのパネルを開いた状態でも行う。4) 解像度を変え、15 秒の自動で戻る間に開いたまま待つ。
- **コマンド**: 変えるたびに `Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi`。
- **期待**: 起動し直さなくても、文字、アイコン、縁、影が新しい倍率になる。全画面のランチャーは画面全体を覆う。
- **合否**: 合格 = 5 つの状態で 3/3。不合格 = 前の大きさが残る、ぼやけたまま、画面の外へ出る、入力が失われて操作できない。
- **証跡**: E5 の前後、E2 を変える前と後。
- **復旧**: <kbd>Esc</kbd>。解像度は 15 秒待てば戻る。
- **再現性**: S1。
- **再検証**: V1。HW-B01 の該当する倍率も通す。

### HW-B03 端のぎりぎりを押す

- **関連**: [#106](https://github.com/tstyr/Luardex/issues/106)、PR 52（`272a9e1`）、146（`def1590`）。手順 3-2
- **目的**: 見える端まで押せて、見えない端は後ろへ通ることを確かめる。
- **これまで**: Windows 11 では alpha.3 のカプセルの四隅（150%）。`WindowScenario check-bar-controls` は Windows Server 2025 で合格。
- **未確認**: いまの版と、ほかの倍率。Dock の端、角丸の外側。
- **機材・権限**: 標準の利用者権限。
- **操作**（操作）: 1) トップバーの後ろに、色の付いた大きなウィンドウを置く。2) 左右の端の部品、カプセルの角の内側と外側を、1 ピクセルずつずらして押す。3) Dock の両端のアイコンと、角の外側でも行う。4) 100・150・200% で行う。
- **コマンド**: リポジトリのビルドがあれば `./tests/Smoke.ps1 -Case Topbar -DevelopmentProfile`。なければ手の操作だけ。
- **期待**: 描かれた部分は Luardex が、描かれていない部分は後ろのウィンドウが受け取る。
- **合否**: 合格 = 3 つの倍率で、内側はすべて反応し、外側はすべて後ろへ通る。不合格 = 逆の点が 1 つでもある。
- **証跡**: E4 で Smoke の出力。E2 で、反応の違った点に印を付ける。
- **復旧**: R2。
- **再現性**: 同じ点を 3 回押す。
- **再検証**: V1。

### HW-B04 作業領域、最大化、スナップ、Alt+Tab

- **関連**: [#106](https://github.com/tstyr/Luardex/issues/106)、PR 109（`ad0e960`）、179（`d8d746b`）。手順 3-4、3-5
- **目的**: 標準のウィンドウ管理を妨げず、「Dock の表示中は作業領域を確保」が決めたとおりに動くことを確かめる。
- **これまで**: 作業領域の確保は CTest `dock-space` と Windows Server 2025。Windows 11 の記録なし。
- **未確認**: 端のホバーで一時表示している間、全画面のアプリの表示中、動きの途中、複数画面、左右以外のスナップ、サインアウト後の領域。
- **機材・権限**: 標準の利用者権限。2 画面があれば両方で。
- **操作**（操作）: 1) 確保をオフとオンのそれぞれで、ウィンドウを最大化し、Dock を出し入れする。2) 隠れた Dock を下端のホバーで出す。3) <kbd>F11</kbd> で全画面にしたブラウザーを前に出す。4) <kbd>Win</kbd>+矢印、<kbd>Win</kbd>+<kbd>Z</kbd> の全レイアウト、画面の上端へのドラッグ、<kbd>Alt</kbd>+<kbd>Tab</kbd>、<kbd>Win</kbd>+<kbd>Tab</kbd>、<kbd>Win</kbd>+<kbd>D</kbd>、仮想デスクトップの切り替え。
- **コマンド**: 各操作の後に `Get-TaskbarState | Select-Object at, visible, work`。
- **期待**: オンでは Dock の表示中だけ `work` の下端が上がる。一時表示、全画面、動きの途中では変わらない。4) はすべてふだんどおり。
- **合否**: 合格 = すべて 3/3。不合格 = 最大化したウィンドウが Dock の下に入る、一時表示で大きさが変わる、`work` が終了後に戻らない、スナップの候補が出ない。
- **証跡**: E4 で `work` の一覧、E2 で最大化した状態。
- **復旧**: R2 の後も `work` が戻らなければ、R1、エクスプローラーの再起動。
- **再現性**: S1。
- **再検証**: V1 と HW-A02。

### HW-B05 倍率の違う 2 枚の画面

- **関連**: [#3](https://github.com/tstyr/Luardex/issues/3)、[#251](https://github.com/tstyr/Luardex/issues/251)、[#257](https://github.com/tstyr/Luardex/issues/257)、[#296](https://github.com/tstyr/Luardex/issues/296)、PR 143（`7d1c43d`）。手順 3-6
- **目的**: 主画面の入れ替え、画面の抜き差し、倍率の違いで、位置と大きさが正しいことを確かめる。
- **これまで**: 339 の一部だけが 2 画面の Windows 11。混在 DPI の記録はない。
- **未確認**: 項目のほぼすべて。左や上（座標が負になる側）に置いた画面、縦向きの画面。
- **機材・権限**: 倍率を変えられる 2 枚の画面。
- **操作**（操作＋目視）: 1) 主 150%・副 100% にする。2) トップバー、Dock、ランチャー、設定、各パネル、ウィジェットを出す。3) 主画面を入れ替える。4) 副画面を主画面の左、上に置き直す。5) 片方を外し、30 秒後に付け直す。6) 設定とウィンドウ形式のランチャーを、副画面へドラッグする。
- **コマンド**:

  ```powershell
  (Get-HardwareEnvironment).displays
  Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi | Format-Table
  ```

- **期待**: トップバー、Dock、ランチャーは主画面に、その画面の倍率で出る。外した画面にあったものは見える画面へ移り、付け直すとウィジェットは元の画面へ戻る。
- **合否**: 合格 = 3〜6 が 3/3。不合格 = どの画面にも出ない、2 倍や半分の大きさ、ウィジェットの保存した位置が失われる。
- **証跡**: E4 で画面とウィンドウの一覧（操作ごと）、E2。
- **復旧**: R5。画面の配置は Windows の設定で戻す。
- **再現性**: S1。
- **再検証**: V1。HW-W01 の複数画面も通す。

### HW-C01 ランチャーの開閉と最初のアイコン

- **関連**: [#142](https://github.com/tstyr/Luardex/issues/142)、[#273](https://github.com/tstyr/Luardex/issues/273)、[#346](https://github.com/tstyr/Luardex/issues/346)、PR 350（`4d0e77c`）、355（`5d79d1c`）、360（`e7e2d66`）、362（`dfc2a7c`）。手順 4-1、4-2
- **目的**: 起動してから何秒後でも、アイコンが欠けずに、すぐ滑らかに開くことを確かめる。
- **これまで**: Windows Server 2025（RDP、動きオフ）と計測用プログラムだけ。
- **未確認**: 60 Hz 以上での動き、起動直後・10 秒後・30 秒後の最初の 1 回、4K・200%、電池での動作。
- **機材・権限**: 60 Hz 以上の画面。4K か 200% があれば追加で行う。
- **操作**（操作＋目視）: 1) 起動の直後、10 秒後、30 秒後に、それぞれ初めて開く（毎回起動し直す）。2) 素早く 10 回開閉する。3) 開く途中で閉じ、閉じる途中で開く。4) 開いたままアプリを起動する。ライトとダークで行う。
- **コマンド**:

  ```powershell
  foreach ($wait in 0,10,30) {
      Start-Luardex -Arguments '--keep-taskbar' | Out-Null; Start-Sleep $wait
      Open-LuardexRoute 'apps' | Select-Object Class, Width, Height
      Get-LuardexLog 'Launcher opened in' -Last 1; Stop-Luardex
  }
  ```

- **期待**: 下からせり上がり、途中からでも自然に折り返す。アイコンが後から現れたり、黒い四角や無地の背景が先に見えたりしない。
- **合否**: 合格 = 3 つの待ち時間が 3/3 で欠けがなく、10 回の開閉で開かない回が 0。`Launcher opened in` の最大が 120 ms 以下。不合格 = 欠け、ちらつき、開かない、120 ms を超える（数値を添えて報告する）。
- **証跡**: E3 の録画、E4 で ms の一覧。
- **復旧**: <kbd>Esc</kbd>、R2。
- **再現性**: S1、素早い開閉は S2。
- **再検証**: V1 と HW-P03。

### HW-C02 ページ、フォルダー、タッチパッド

- **関連**: [#273](https://github.com/tstyr/Luardex/issues/273)、[#340](https://github.com/tstyr/Luardex/issues/340)、PR 245（`87b3141`）、266（`86aa20b`）、274（`561a469`）。手順 4-3、4-4
- **目的**: どの入力でも 1 回で 1 ページ進み、フォルダーの出入りが自然なことを確かめる。
- **これまで**: 合成した入力（Windows Server 2025）と CTest `launcher-pages`。
- **未確認**: 実際のホイール、慣性のあるタッチパッド、タッチ、キーの押しっぱなし、狭い画面。
- **機材・権限**: ホイールのあるマウスとタッチパッド。タッチ画面があれば追加。
- **操作**（操作＋目視）: 1) ホイール、タッチパッドの 2 本指、ドラッグ、矢印、<kbd>PageDown</kbd>、下の点でページを送る。2) 端のページでさらに送る。3) フォルダーを開き、<kbd>Esc</kbd> を 2 回押す。4) 解像度を 1366×768 にして、同じことを行う。
- **コマンド**: `Get-LuardexWindow -Visible | Select-Object Class, Width, Height`（狭い画面のはみ出しの確認）。
- **期待**: 1 回の操作で 1 ページ。慣性で 2 ページ以上飛ばない。端では少し引っ張られて戻る。
- **合否**: 合格 = 各入力を 10 回行い、飛びと取りこぼしが 0。狭い画面で切れと重なりがない。不合格 = それ以外。
- **証跡**: E3、E2（狭い画面）。
- **復旧**: <kbd>Esc</kbd>。解像度を戻す。
- **再現性**: S2。
- **再検証**: V1。

### HW-C03 お気に入り、並べ替え、絞り込み、見出し

- **関連**: [#191](https://github.com/tstyr/Luardex/issues/191)、[#265](https://github.com/tstyr/Luardex/issues/265)、[#340](https://github.com/tstyr/Luardex/issues/340)、PR 266（`86aa20b`）、305（`9df6f0c`）。手順 4-5
- **目的**: アプリの一覧の内容と順序、利用者が付けた印が、再起動の後も変わらないことを確かめる。
- **これまで**: 合成データの CTest と、Windows Server 2025。
- **未確認**: 数百件のアプリがある PC、見出しの折りたたみの保存、右クリックの各項目。
- **機材・権限**: 標準の利用者権限。アプリが多い PC が望ましい。
- **操作**（操作）: 1) Windows のスタートの「すべて」と、ランチャーの一覧を比べる。2) 並び順の 4 種、絞り込みの各区分を選ぶ。3) お気に入りに 3 つ加え、1 つを外す。4) 見出しを 2 つ折りたたむ。5) 起動し直して、3) と 4) が残ることを見る。6) 右クリックの各項目（開く、管理者として実行の確認画面まで、ファイルの場所を開く）を試す。
- **コマンド**: `(Get-StartApps).Count` と、ランチャーに出る件数を比べる。
- **期待**: 抜けと重複がない。折りたたみとお気に入りが残る。
- **合否**: 合格 = 件数の差を説明でき（対象外にした項目だけ）、再起動後も同じ。不合格 = アプリの抜け、二重、印の消失、2 回起動する。
- **証跡**: E4 で件数。アプリの名前の一覧は個人の情報になり得るので、共有しない。
- **復旧**: R4。
- **再現性**: S1。
- **再検証**: V1。

### HW-C04 検索と日本語入力

- **関連**: [#142](https://github.com/tstyr/Luardex/issues/142)、[#285](https://github.com/tstyr/Luardex/issues/285)、PR 268（`e2bb5ac`）、284（`e92cbb6`）、353（`ed78012`）、354（`bbacc5d`）。手順 4-6、4-7
- **目的**: 変換中も乱れず、アプリ・設定・ファイルを探して開けることを確かめる。
- **これまで**: 索引からの結果は alpha.2 の Windows 11。いまの検索は Windows Server 2025 で、Windows Search は停止中。入力は Mozc だけ。
- **未確認**: Microsoft IME、索引のあるファイル検索、数百件の一致、遅れて届く結果、右クリックの操作。
- **機材・権限**: Windows Search が動いていること。Microsoft IME。索引のある場所に、名前の分かる試験用ファイル（`luardex-hw-001.txt`〜`300`）を作る。
- **操作**（操作＋目視）: 1) <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>Space</kbd> で開き、「めも」と打って変換し、候補を 3 回送ってから確定する。2) 変換の途中で <kbd>Esc</kbd>。3) `luardex-hw` で 300 件を一致させ、矢印で送る。4) アプリ、ファイル、Windows の設定を、キーだけで開く。5) 右クリックの「ファイルの場所を開く」。6) 全画面のランチャーとウィンドウ形式の両方で行う。
- **コマンド**:

  ```powershell
  Get-Service WSearch | Select-Object Status
  $folder = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'luardex-hw'
  New-Item -ItemType Directory $folder | Out-Null; 1..300 | ForEach-Object { Set-Content (Join-Path $folder ('luardex-hw-{0:d3}.txt' -f $_)) 'x' }
  # 終わったら: このフォルダーだけを消す
  ```

- **期待**: 変換中の <kbd>Esc</kbd> は変換だけを取り消す。遅れて結果が増えても、選んだ行が動かない。入力に引っかかりがない。
- **合否**: 合格 = 6 つの操作が 3/3。不合格 = 文字の重複・消失、選択が飛ぶ、違うものが開く、`WSearch` が動いているのにファイルが出ない。
- **証跡**: E3（試験用のファイルだけが写る検索で）、E1。
- **復旧**: <kbd>Esc</kbd> を 2 回、R2。
- **再現性**: S1。
- **再検証**: V1。

### HW-C05 ウィンドウ形式のランチャー

- **関連**: [#257](https://github.com/tstyr/Luardex/issues/257)、[#300](https://github.com/tstyr/Luardex/issues/300)、PR 258（`c47e025`）、305（`9df6f0c`）。手順 4-8、4-9
- **目的**: 表示形式、間隔、並び順、位置の全組み合わせで、トップバーと Dock に重ならず、書き出しと読み込みで元に戻ることを確かめる。
- **これまで**: CTest `launcher-layout` と Windows Server 2025（1 画面、150%）。
- **未確認**: 上端のドラッグでの移動、外側のクリックで閉じること、作業領域の確保のオン・オフ両方、混在 DPI、メモリ。
- **機材・権限**: 標準の利用者権限。2 画面があれば追加。
- **操作**（操作）: 1) 「表示形式」を「ウィンドウ」にする。2) 位置 3 種 × 確保のオン・オフで開き、位置を記録する。3) 上端をドラッグして動かし、外側を押して閉じ、開き直す。4) 間隔 3 種と並び順 4 種を変える。5) エクスポートし、変えて、インポートする。6) 「全画面」に戻す。
- **コマンド**: 開くたびに `Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height`。前後に `Get-LuardexObjects`。
- **期待**: ランチャーの枠が、トップバーと Dock の枠と交わらない。インポートで 4) の前に戻る。
- **合否**: 合格 = 6 つの組で重なりが 0、設定が戻る。不合格 = それ以外。
- **証跡**: E4 で枠の一覧と `Get-LuardexObjects`、E2。
- **復旧**: R4。
- **再現性**: S1。
- **再検証**: V1。

### HW-D01 Windows のテーマ、コントラスト、透明効果、動き

- **関連**: [#251](https://github.com/tstyr/Luardex/issues/251)、[#346](https://github.com/tstyr/Luardex/issues/346)、PR 235、342〜345、348（`ee75cd8`）。手順 5-1、5-8
- **目的**: Windows の表示の設定を変えたとき、開いたままの画面も読める状態で付いてくることを確かめる。
- **これまで**: ハイコントラストは CTest の色の計算だけ。本物のコントラスト テーマは一度も試していない。
- **未確認**: 4 つのコントラスト テーマ、透明効果オフ、アニメーション効果オフ、アクセント色の変更（プラグインの画面を含む）。
- **機材・権限**: 標準の利用者権限。
- **操作**（目視）: 1) 設定、コントロールセンター、ランチャー、ウィジェットを開いたまま、ライトとダークを切り替える。2) アクセント色を変える。3) コントラスト テーマの 4 種を順に使う。4) 透明効果をオフ。5) アニメーション効果をオフ。それぞれで HW-B01 の全画面を開く。
- **コマンド**: HW-B01 のくり返し。コントラスト テーマは <kbd>左 Alt</kbd>+<kbd>左 Shift</kbd>+<kbd>PrintScreen</kbd> でも切り替えられる。
- **期待**: 文字、ボタンの境目、選択、フォーカスが見分けられる。アニメーション オフでは、すぐに最後の姿になる。
- **合否**: 合格 = 全画面で読めて、操作の境目が分かる。不合格 = 読めない文字、消えた境目、前の配色の残り。
- **証跡**: E2 を設定ごとに 1 組。
- **復旧**: 変えた設定を戻す。
- **再現性**: 見つけた問題は、起動し直して 2 回見る。
- **再検証**: V1。

### HW-D02 設定の全ページ

- **関連**: [#341](https://github.com/tstyr/Luardex/issues/341)、[#346](https://github.com/tstyr/Luardex/issues/346)、PR 147（`e38d1e0`）、239（`e6d1278`）、338（`ceca8aa`）、344（`c048c5c`）。手順 5-2
- **目的**: 最小の幅でも全項目に届き、変えた値がすぐ効いて、保存されることを確かめる。
- **これまで**: Windows 11 では alpha.4 の 14 ページ。作り直した 17 ページは Windows Server 2025 だけ。
- **未確認**: 最小の幅、キーボードだけの操作、リサイズ中の表示、設定の検索での日本語入力、上書きのエクスポート。
- **機材・権限**: 標準の利用者権限。
- **操作**（操作＋目視）: 1) 設定をいちばん小さくする。2) 全ページをホイールで最後まで送る。3) <kbd>Tab</kbd>、矢印、<kbd>Space</kbd>、<kbd>Enter</kbd> だけで、各ページの全部品に届くことを見る。4) 各ページで 1 つずつ値を変え、起動し直して残ることを見る。5) 検索欄で「たすくばー」を変換して探す。6) 同じ名前へ 2 回エクスポートする。
- **コマンド**: 4) の前後で `Get-FileHash "$env:LOCALAPPDATA\DesktopExtension.Dev\settings.json"`。
- **期待**: 切れ、重なり、届かない部品がない。変えた値だけが変わる。
- **合否**: 合格 = 17 ページ（ふだんの 16 と、HW-P03 の方法で出した「デバッグ」）すべて。不合格 = ページごとに記録する。
- **証跡**: E2 を最小の幅で全ページ。
- **復旧**: R4。
- **再現性**: S1。
- **再検証**: V1。

### HW-D03 書体の一覧

- **関連**: [#187](https://github.com/tstyr/Luardex/issues/187)、PR 189（`854c0a0`）、190（`dd6acca`）。手順 5-3
- **目的**: 数百件の書体から選べて、選んだ書体がなくなっても読める表示に戻ることを確かめる。
- **これまで**: 開発機の 327 件を見ただけ。実際の操作の記録はない。
- **未確認**: 項目のほぼすべて。書体の削除の後、日本語を持たない書体、`Esc`。
- **機材・権限**: 試験用に入れて消せる書体を 1 つ（利用者が用意したもの）。
- **操作**（操作＋目視）: 1) 「表示フォント」で「読み込む…」を選ぶ。2) 一覧を最後まで送り、別の書体にする。3) 日本語を持たない書体にする。4) 試験用の書体を選んで終了し、書体を削除してから起動する。5) 一覧を開いて <kbd>Esc</kbd>。
- **コマンド**: `@((Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Fonts').PSObject.Properties).Count`（件数の目安）。
- **期待**: 送りが引っかからない。日本語は別の書体で補われる。消した書体では既定の書体で表示する。
- **合否**: 合格 = 5 つとも 3/3。不合格 = 固まる、四角の文字だけになる、起動しない。
- **証跡**: E2、E1。
- **復旧**: 「表示フォント」を既定に戻す。画面が読めなければ R5。
- **再現性**: S1。
- **再検証**: V1。

### HW-D04 トップバーとパネルの切り替え

- **関連**: [#149](https://github.com/tstyr/Luardex/issues/149)、[#307](https://github.com/tstyr/Luardex/issues/307)、PR 45（`bf0b6eb`）、154（`b410cb2`）、160（`ee70c22`）、246（`fe5bd22`）。手順 5-4
- **目的**: 途中で切り替えても前の内容や影が残らず、トップバーの各部品が実際の状態を示すことを確かめる。
- **これまで**: 154 は Windows 11 でカレンダーと操作パネルの切り替えだけ。CTest `panel-motion`。
- **未確認**: Hz を変えたとき、部品の並べ替えと再起動後の保存、通知の件数、追加の時計、日本語以外の配列。
- **機材・権限**: 標準の利用者権限。Hz を選べる画面。
- **操作**（操作＋目視）: 1) コントロールセンター、メディア、カレンダー、天気、通知を、動いている途中で次々に押す。2) パネルの外を左・右クリックする。3) 部品を並べ替え、いくつか隠し、起動し直す。4) 英語など別の配列に切り替える。5) Hz を変えて 1) をくり返す。
- **コマンド**: `Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height`（閉じた後に `Dropdown` が残らないこと）。
- **期待**: 前の内容、影、二重の枠が残らない。並びが保存される。
- **合否**: 合格 = 1) が 10/10、ほかが 3/3。不合格 = それ以外。
- **証跡**: E3、E5。
- **復旧**: <kbd>Esc</kbd>、R2。
- **再現性**: S2（1）、S1（ほか）。
- **再検証**: V1 と HW-P04。

### HW-D05 コントロールセンターの最初の画面

- **関連**: [#314](https://github.com/tstyr/Luardex/issues/314)、[#220](https://github.com/tstyr/Luardex/issues/220)、PR 317、318、320（`250f582`）、337。手順 6-1〜6-5 の一部
- **目的**: タイル、カード、スライダー、プラグインのクイックアクションが、実際の状態に付いてきて、どの入力でも動くことを確かめる。
- **これまで**: 2026-12-23 に所有者が、カードと電池の表示、開いた直後の終了を確認（`66ac8e3`、OS のビルドと画面の記録なし）。ほかは Windows Server 2025。
- **未確認**: タイルの全部、ホイールとキー、ドラッグ中に状態が変わったとき、クイックアクション（表示、押すまでプラグインが起動しないこと、押したことが届くこと）。
- **機材・権限**: Wi-Fi、Bluetooth、音声出力。クイックアクションを持つプラグイン 1 つ。
- **操作**（操作＋目視）: 1) 各カードとタイルを、マウス、<kbd>Tab</kbd>+<kbd>Enter</kbd> で開いて戻る。2) 音量のスライダーを、ドラッグ、ホイール、矢印で動かす。3) ドラッグの途中で、別のアプリから音量を変え、Wi-Fi を切る。4) クイックアクションを出し、タスク マネージャーで、押す前にそのプラグインが動いていないことを見てから押す。
- **コマンド**: `Get-Process | Where-Object Path -like "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins\*" | Select-Object Id, ProcessName`。
- **期待**: ドラッグが途切れない。表示が 2 秒以内に付いてくる。クイックアクションは押した後にだけ動く。
- **合否**: 合格 = すべて 3/3。不合格 = ドラッグが切れる、古い状態のまま、押す前に起動している。
- **証跡**: E2（SSID と機器名を塗る）、E3。
- **復旧**: R2。変えた接続を戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-D06 常駐アプリと標準の通知領域

- **関連**: [#107](https://github.com/tstyr/Luardex/issues/107)、PR 110（`9335329`）、462（`3dbe582`）、[常駐アプリの説明](../tray-apps.md)。手順 5-6
- **目的**: 標準タスクバーを隠していても常駐アプリを使えて、使っている間は隠れないことを確かめる。
- **これまで**: 26300 で通知領域の取得範囲を確認した記録がある。一時表示の戻り方は Windows Server 2025 だけ。
- **未確認**: アイコンの追加と削除、右クリックのメニュー、クイック設定や通知を開いた状態、全画面とロック中、複数画面。
- **機材・権限**: 常駐アプリを 3 つ以上。ビルドがあれば `TrayAppScenario.exe` で合成のアイコンを使う。
- **操作**（操作）: 1) 「•••」を開き、一覧と標準の一覧を比べる。2) 「Windows の通知領域を表示」から、隠れたアイコンを右クリックしてメニューを使う。3) メニュー、クイック設定、通知を開いたまま 15 秒待つ。4) 閉じて、隠れるまでの秒を測る。5) 常駐アプリを 1 つ終了し、起動する。 6) 名前の前半が同じ別々のアプリと、名前の後ろに状態を付けるアプリがあれば、並べて一覧を見る（別のアプリは両方、状態だけの違いは 1 つに出る）。
- **コマンド**:

  ```powershell
  Wait-Taskbar -Visible $true     # 「Windows の通知領域を表示」の直後
  Wait-Taskbar -Visible $false    # 使い終わった後。秒が出る
  .\TrayAppScenario.exe --interactive 5
  ```

- **期待**: 使っている間は見えたまま。使い終わって約 3 秒、使わなければ約 10 秒で隠れ直す。追加と削除が 15 秒以内に出る。
- **合否**: 合格 = 1)〜5) が 3/3（6) は、該当するアプリがなければ未実施と書く）。不合格 = 使っている途中で隠れる、隠れ直さない、消えたアプリが残る。
- **証跡**: E4 で秒数、E2（合成のアイコンだけで）。
- **復旧**: R1。
- **再現性**: S1。
- **再検証**: V1 と HW-A02。

### HW-D07 読み上げとキーボード

- **関連**: [#341](https://github.com/tstyr/Luardex/issues/341)、[#340](https://github.com/tstyr/Luardex/issues/340)、PR 321、338（`ceca8aa`）、345（`2b29054`）、[UI Automation の記録](../ui-automation.md)。手順 5-7
- **目的**: ナレーターで、名前、種類、状態が読まれ、キーだけで使えることを確かめる。
- **これまで**: UI Automation の名前を Windows Server 2025 で調べた（ランチャーは 40 件中 39 件）。音声では一度も確かめていない。
- **未確認**: 音声での読み上げ、スライダーの値、パネルを開いたときのフォーカス、プラグインの部品。
- **機材・権限**: 音声出力。ナレーター。
- **操作**（操作）: 1) <kbd>Win</kbd>+<kbd>Ctrl</kbd>+<kbd>Enter</kbd> でナレーターを始める。2) トップバー、コントロールセンター、ランチャー、設定、プラグインのパネルを <kbd>Tab</kbd> で一周する。3) トグル、スライダー、選択の行を変える。4) <kbd>Esc</kbd> で閉じ、フォーカスが戻る先を見る。
- **コマンド**: Windows SDK の Accessibility Insights か Inspect があれば、名前のない要素の数を数える。
- **期待**: 項目の名前と状態を読む。変えた値を読む。フォーカスが消えない。
- **合否**: 合格 = 名前のない操作部品が 0、読まれない状態が 0。不合格 = 部品ごとに記録する。
- **証跡**: ナレーターの「音声の要約」か、読まれた言葉の書き起こし。要約を開くキーは版で違うので、ナレーターの設定のコマンドの一覧で確かめる。
- **復旧**: ナレーターを同じキーで止める。
- **再現性**: S1。
- **再検証**: V1。

### HW-D08 文字の明暗比

- **関連**: [#346](https://github.com/tstyr/Luardex/issues/346)、[#307](https://github.com/tstyr/Luardex/issues/307)
- **目的**: どの壁紙の上でも、文字と背景の明暗比が 4.5:1 以上あることを確かめる。
- **これまで**: 計算と、Windows Server 2025 の画像だけ。
- **未確認**: 項目のすべて。角丸と見た目の好みは、所有者の判断が要る（合否を付けない）。
- **機材・権限**: 白一色、黒一色、細かい模様の壁紙。色を読む道具（PowerToys の Color Picker など。入っていなければ、撮った画像の画素を読む）。
- **操作**（目視）: 1) 壁紙 3 種 × 明暗 2 種で、トップバー、ランチャー、パネル、ウィジェットを撮る。2) いちばん薄い文字と、その周りの背景の色を読む。3) 明暗比を計算する。
- **コマンド**:

  ```powershell
  function Get-Contrast([int[]]$A, [int[]]$B) {
      $light = foreach ($c in $A, $B) { $v = $c | ForEach-Object { $x = $_ / 255; if ($x -le 0.04045) { $x / 12.92 } else { [math]::Pow(($x + 0.055) / 1.055, 2.4) } }
          0.2126 * $v[0] + 0.7152 * $v[1] + 0.0722 * $v[2] }
      $s = $light | Sort-Object -Descending; [math]::Round(($s[0] + 0.05) / ($s[1] + 0.05), 2)
  }
  Get-Contrast 255,255,255 118,118,118     # 4.54
  ```

- **期待**: 本文 4.5 以上、大きな文字と図形 3 以上。
- **合否**: 合格 = 全部の組が期待を満たす。不合格 = 下回った場所の色と比を書く。
- **証跡**: E2、E4 で色と比の表。
- **復旧**: 壁紙を戻す。
- **再現性**: 文字の芯の色を 3 か所読み、中央の値を使う。
- **再検証**: V1。

### HW-E01 メディアの表示と操作、波形

- **関連**: [#269](https://github.com/tstyr/Luardex/issues/269)、PR 238、272、316、322、369。手順 5-5
- **目的**: 実際の再生アプリで、曲、画像、位置、操作、波形が合い、パネルを閉じると処理が止まることを確かめる。
- **これまで**: Spotify の曲と画像は alpha.2。いまの波形（1 本、低音から高音）は Windows Server 2025 だけ。
- **未確認**: Apple Music、ブラウザー、複数のアプリの同時再生、無音と減衰、保護された音、トップバーの値が変わらないこと、曲名のクリックで別のページを開かないこと。
- **機材・権限**: 再生アプリを 2 つ以上。利用者のアカウントは操作しない。
- **操作**（操作＋目視）: 1) アプリごとに、再生、一時停止、次へ、前へ、シーク。2) 2 つを同時に再生し、表示する方を切り替える。3) 一時停止し、波形が静まるまでを見る。4) 曲名を押す。5) パネルを閉じ、`Measure-LuardexIdle`。
- **コマンド**: `Measure-LuardexIdle -Seconds 60 | ConvertTo-Json`（パネルを開いた状態と閉じた状態）。
- **期待**: 1 秒以内に曲と画像が変わる。止めると波形が下がる。押した曲のアプリが前に出る。閉じると CPU が開く前に戻る。
- **合否**: 合格 = 使った全アプリで 3/3。アプリ側が画像や位置を出さないときは「表示なし」と書く。不合格 = 別の曲を操作する、画像が前の曲のまま、閉じても CPU が下がらない。
- **証跡**: E3、E4。曲名は共有前に塗る。
- **復旧**: R2。
- **再現性**: S1。
- **再検証**: V1。

### HW-E02 アプリごとの音量

- **関連**: [#278](https://github.com/tstyr/Luardex/issues/278)、PR 279。手順 6-1
- **目的**: 1 つのアプリの音量だけが変わり、Windows 側の変更が表示に出ることを確かめる。
- **これまで**: 模擬の CTest `audio-mixer`。Windows 11 は alpha.2 の古い画面だけ。
- **未確認**: 出力が 2 つあるときの独立、表示名とアイコン、アプリの終了。
- **機材・権限**: 音の出るアプリ 2 つ。2 つ目の出力があれば追加。
- **操作**（操作）: 1) 片方を 30% にし、消音する。2) Windows の音量ミキサーで両方を変える。3) 片方の出力先を変える。4) 片方のアプリを終える。
- **コマンド**: Windows の音量ミキサー（`Start-Process ms-settings:apps-volume`）の値と見比べる。
- **期待**: もう片方と全体の音量は変わらない。2 秒以内に付いてくる。終えたアプリの行が消える。
- **合否**: 合格 = 4 つとも 3/3。不合格 = 違うアプリが変わる、値がずれる。
- **証跡**: E2 で両方の画面。
- **復旧**: 音量を元に戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-E03 オーディオ出力の一覧

- **関連**: [#311](https://github.com/tstyr/Luardex/issues/311)、PR 317、337。手順 6-2
- **目的**: 出力の抜き差し、既定の変更、消音が、開いたままの一覧に正しく出ることを確かめる。
- **これまで**: 模擬の CTest `audio-output` だけ。
- **未確認**: 項目のすべて。出力ごとの消音、長い名前、取得の失敗。
- **機材・権限**: 出力を 2 つ以上（内蔵、USB か Bluetooth）。
- **操作**（操作＋目視）: 1) 一覧を開いたままヘッドホンを抜き差しする。2) Windows の設定で既定を変える。3) 既定でない出力だけを消音する。4) Windows の設定で機器の名前を 60 文字にする。5) すべての出力を無効にし、戻す。
- **コマンド**: `Start-Process ms-settings:sound`。
- **期待**: 2 秒以内に一覧と「既定の出力」の印が変わる。長い名前は省略される。出力がないときは、その旨を示す。
- **合否**: 合格 = 5 つとも 3/3。不合格 = 消えた機器が残る、違う機器が消音される、固まる。
- **証跡**: E2（機器名を塗る）。失敗したときは E1（`Audio outputs unavailable`、`Audio output changes are not reported`）。
- **復旧**: 出力を有効に戻し、既定と名前を戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-E04 Wi-Fi の一覧、接続、切断

- **関連**: [#281](https://github.com/tstyr/Luardex/issues/281)、PR 283、323（`fa45f66`）。手順 6-3
- **目的**: 実際のアダプターで、一覧、接続、切断、失敗の理由、位置情報の拒否の案内が正しいことを確かめる。
- **これまで**: 2026-12-23 に所有者が、位置情報の許可と拒否の両方の表示を確認（`66ac8e3`）。接続と切断の記録はない。
- **未確認**: 切断と再接続、間違ったパスワードを保存したネットワーク、範囲外、「拒否」と「ネットワークがない」の区別、キーだけの操作。
- **機材・権限**: Wi-Fi アダプターと、保存済みのネットワーク 2 つ。パスワードの入力は利用者が Windows の画面で行う。
- **操作**（操作）: 1) 「再検索」。2) 「切断」、保存済みへの「接続」。3) 範囲外の保存済みへつなぐ。4) Windows 側で Wi-Fi をオフ、オン。5) 位置情報をオフにして開く。6) ここまでをキーだけで行う。
- **コマンド**: `netsh wlan show interfaces | Select-String '状態|State'`（SSID を含む行は残さない）。
- **期待**: 状態がその都度変わり、つながらないときは理由が出る。位置情報がオフのときは、設定への案内が出る。
- **合否**: 合格 = 6 つとも 3/3。不合格 = 古い状態のまま、違うネットワークへつながる、案内と理由の取り違え。
- **証跡**: E2（SSID を塗る）、E1（`Wi-Fi connect failed` など）。
- **復旧**: Windows の設定で元のネットワークにつなぐ。
- **再現性**: S1。
- **再検証**: V1 と HW-A08。

### HW-E05 Bluetooth の一覧とペアリング

- **関連**: [#295](https://github.com/tstyr/Luardex/issues/295)、PR 318、337。手順 6-4
- **目的**: 実際の機器で、追加、番号の確認、中止、切断の表示が正しいことを確かめる。
- **これまで**: 模擬の CTest `bluetooth` だけ。所有者が画面を開いた直後の終了を確認。
- **未確認**: 項目のほぼすべて。番号の確認、中止、Bluetooth がない PC、閉じたときに探すのを止めること。
- **機材・権限**: Bluetooth アダプター、ヘッドホンと、番号の確認が出る機器（スマートフォンなど）。
- **操作**（操作）: 1) 「機器を追加」から追加する。2) 番号の確認で「はい」、別の回で「いいえ」。3) 探している途中で閉じる。4) 機器の電源を切り、入れる。5) アダプターを無効にして開く。
- **コマンド**: 閉じた 30 秒後に `Measure-LuardexIdle -Seconds 30`。
- **期待**: 一覧に加わり、切ると「未接続」になる。「いいえ」では加わらない。閉じると探すのを止め、CPU が開く前に戻る。
- **合否**: 合格 = 5 つとも 3/3。不合格 = 「いいえ」でも加わる、閉じても探し続ける、固まる。
- **証跡**: E2（機器名を塗る）、E1、E4。
- **復旧**: 試験で加えた機器を Windows の設定から外す。アダプターを有効に戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-E06 明るさと電池

- **関連**: [#314](https://github.com/tstyr/Luardex/issues/314)、PR 320（`250f582`）、338（`ceca8aa`）。手順 6-5
- **目的**: 実際の画面の明るさが変わり、電池の表示と、電池のときの動きの設定が正しいことを確かめる。
- **これまで**: 2026-12-23 に所有者が、残量と、充電器の抜き差しでの印の変化を確認（`66ac8e3`）。明るさの記録はない。
- **未確認**: DDC/CI の外部画面、ノート PC の内蔵画面、複数の画面、非対応の画面、読み上げ。
- **機材・権限**: ノート PC と、DDC/CI に対応した画面。
- **操作**（操作＋目視）: 1) スライダーを 0、50、100% に動かす（ドラッグ、ホイール、矢印）。2) 明るさキーで変える。3) 外部の画面を抜き差しする。4) 充電器を抜き、ランチャーを開く。5) 非対応の画面だけにする。
- **コマンド**: `Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness -ErrorAction SilentlyContinue | Select-Object CurrentBrightness`（内蔵画面だけ）。
- **期待**: 実際の明るさが変わる。非対応のときはスライダーを出さないか、使えない理由を示す。
- **合否**: 合格 = 使えた画面で 3/3。不合格 = 表示と実際が逆、違う画面が変わる、動かすと固まる。
- **証跡**: 明るさは数値と、画面を外から撮った写真（周りの物が写らないように）。
- **復旧**: 明るさを元に戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-F01 Windows の通知との連携

- **関連**: [#4](https://github.com/tstyr/Luardex/issues/4)、[#5](https://github.com/tstyr/Luardex/issues/5)、[#156](https://github.com/tstyr/Luardex/issues/156)、[#417](https://github.com/tstyr/Luardex/issues/417)、PR 58、144、157、422（`6f97457`）、[7b10eca](https://github.com/tstyr/Luardex/commit/7b10eca)。手順 7-1、7-2
- **目的**: 新着の表示が 2 秒以内に出て、アクセスの取り消しと拒否でも正しく案内することを確かめる。
- **これまで**: 通知の取得は alpha.2（45 件）。**実際の通知で新着が出る演出は、Windows 11 で確かめていない。** ポータブル版の 15 秒以上の遅れは直した後の計測がない。
- **未確認**: 遅れの実測、最初からの「拒否」（取り消しとは別）、続けて届いたとき（同じアプリは 1 枚にまとめて「ほか N 件」）、標準のバナーとの重なり、応答不可（集中モード）。まとめ方、「本文を隠す」、「表示に戻す」は、Windows 11（26300、125%、200 Hz）で**合成した新着**だけを PR 422 の作者が確認した。
- **機材・権限**: Windows の設定で、通知へのアクセスを許可できること。許可は利用者の了承を得る。
- **操作**（操作＋目視）: 1) 「Windows の通知と連携」をオンにし、許可する。2) <kbd>Win</kbd>+<kbd>Shift</kbd>+<kbd>S</kbd> の切り取りで、10 秒おきに 10 回、続けて 1 秒おきに 5 回出す。3) パネルを開いている間、全画面のアプリの上でも出す。4) アクセスを取り消し、許可し直す。5) 新しいプロファイル（R4）で、最初に「拒否」を選ぶ。6) 応答不可をオンにする。7) 設定の「通知」の「本文を隠す」をオンにして通知を出す。8) 通知センターのカードを右クリックして「このアプリの新着を表示しない」を選び、同じアプリと別のアプリの通知を出す。設定の「表示に戻す」で戻し、もう一度出す。起動し直しても同じかを見る。
- **コマンド**:

  ```powershell
  $from = Get-Date                                       # 切り取りを始める前
  Get-LuardexLog 'Notice latency ms' -Last 1 -After $from  # 終わった後
  Get-LuardexLog 'Notification' -Last 5 -After $from
  ```

- **期待**: 新着がトップバーに出る。`median` 2000 ms 以下、`max` を記録する。取り消しと拒否では、それぞれに合う案内が出る。標準のバナーと重ならない。1 秒おきの 5 回は 1 枚にまとまり、件数が合う。「本文を隠す」では題名だけが出る。止めたアプリは新着に出ず、一覧と未読の数には残る。
- **合否**: 合格 = 10 回すべてが出て、中央値 2 秒以内、4〜8 が 3/3。不合格 = 出ない回がある、中央値 2 秒超、案内が出ない、隠したはずの本文が一瞬でも見える、件数が合わない。
- **証跡**: E1 の `Notice latency` の行だけ。E3 は切り取りの通知だけを写す。**通知の本文を残さない。**
- **復旧**: 連携をオフにする。Windows のアクセスを元に戻す。
- **再現性**: S2。
- **再検証**: V1。CTest `notice-timing` も通す。

### HW-F02 通知の履歴の保存

- **関連**: [#156](https://github.com/tstyr/Luardex/issues/156)、PR 332（`6aa1068`）、380（`23dbd50`）。手順 7-3
- **目的**: 保存を選んだときだけ残り、やめると確実に消えることを確かめる。
- **これまで**: 合成の 500 件と CTest `config-data`。
- **未確認**: 実際の通知、保存が新着の表示を遅らせないこと、サインアウト直前の保存。
- **機材・権限**: HW-F01 の許可。
- **操作**（操作）: 1) 保存をオンにし、通知を 5 回出して、起動し直す。2) 保存をオンとオフにして、HW-F01 の 2) の中央値を比べる。3) ファイルを別のプロセスで開いたまま、保存をオフにする。4) 閉じて、起動し直す。
- **コマンド**: `Get-ChildItem "$env:LOCALAPPDATA\DesktopExtension.Dev\notification-history*" | Select-Object Name, Length`
- **期待**: 起動し直しても残る。オフにすると `.dat` が消える。開かれていたときは印（`.erase`）が残り、次の起動で消える。中央値の差は 200 ms 以内。
- **合否**: 合格 = 4 つとも 3/3。不合格 = オフにしても残る、起動し直すと消える、選んでいないのにファイルができる。
- **証跡**: E4 でファイルの一覧。中身は開かない、共有しない。
- **復旧**: 保存をオフにする。
- **再現性**: S1。
- **再検証**: V1。

### HW-F03 動画の壁紙と実際のゲーム

- **関連**: [#5](https://github.com/tstyr/Luardex/issues/5)、PR 74、115、287、370（`1984ddc`）。手順 7-4、7-5
- **目的**: ゲームの間は動画が止まり、トップバーと Dock が邪魔をせず、終わると戻ることを確かめる。
- **これまで**: 試験用 EXE の全画面（alpha.4、Windows 11）。実際のゲームは一度も試していない。
- **未確認**: 排他的な全画面とボーダーレス、ゲーム中の通知とランチャーのキー、古い GPU と GPU なし、GPU の復帰（ドライバーの更新）。
- **機材・権限**: 実際のゲーム 1 本。不正行為の対策を持つゲームでは、画面の取得や入力の道具を使わず、手で行う。
- **操作**（操作＋目視）: 1) 動画の壁紙を流し、ウィンドウを最大化する。2) ゲームを全画面で 5 分、ボーダーレスで 5 分動かす。3) ゲーム中に <kbd>Alt</kbd>+<kbd>Tab</kbd> で出て、戻る。4) 終える。5) 止まらなければ「全画面で停止する実行ファイル名」に加えて試す。6) <kbd>Win</kbd>+<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>B</kbd> で GPU を戻し、動画を見る。
- **コマンド**:

  ```powershell
  $from = Get-Date                                       # ゲームを始める前
  Get-LuardexLog 'Wallpaper paused' -Last 2 -After $from; Get-LuardexLog 'Wallpaper playing' -Last 2 -After $from
  Get-LuardexLog 'Wallpaper D3D11 adapter' -Last 1
  ```

- **期待**: 最大化では流れ続ける。ゲームでは止まり、終えると再開する。トップバーと Dock は出ない。GPU の復帰の後も動く。
- **合否**: 合格 = 全画面とボーダーレスの両方が 3/3。不合格 = ゲームの上に何か出る、止まらない、再開しない、ゲームの入力を奪う。
- **証跡**: E1。ゲームの fps は、同じ場面で Luardex あり・なしを 3 回ずつ。
- **復旧**: ゲームを終えて R2。
- **再現性**: S1。
- **再検証**: V1。

### HW-F04 ロック、スリープ、休止、画面の電源

- **関連**: [#5](https://github.com/tstyr/Luardex/issues/5)、[#241](https://github.com/tstyr/Luardex/issues/241)、[#251](https://github.com/tstyr/Luardex/issues/251)、PR 370（`1984ddc`）。手順 7-6
- **目的**: 復帰した後、すべてが元の場所と状態に戻り、止まっていた処理が再開することを確かめる。
- **これまで**: 停止の経路のコードと CTest だけ。スリープは一度も試していない。
- **未確認**: 項目のすべて。モダン スタンバイ、復帰のときに画面の数が違う場合。
- **機材・権限**: スリープできる PC。利用者の了承。
- **操作**（操作＋目視）: 1) 動画、時計とプラグインのウィジェット、音楽を出す。2) <kbd>Win</kbd>+<kbd>L</kbd> で 1 分、スリープで 5 分、休止で 5 分。3) 画面の電源だけが切れる状態で 5 分。4) スリープの間に外部の画面を抜く。
- **コマンド**: `powercfg /a`（使える状態）、復帰後に `Get-TaskbarState`、`Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height, Dpi`、`Measure-LuardexIdle`。
- **期待**: 復帰から 10 秒以内に、時計、動画、天気、音量、ウィジェットが正しい。標準タスクバーは復帰の前と同じ状態。
- **合否**: 合格 = 使える状態それぞれで 3/3。不合格 = 時計が止まる、真っ黒、二重、プラグインが止まったまま、待機の CPU が前より高いまま。
- **証跡**: E5 の前後、E1、E4。
- **復旧**: R1、R2。
- **再現性**: S1。
- **再検証**: V1 と HW-P01。

### HW-F05 天気とネットワークの切断

- **関連**: [#471](https://github.com/tstyr/Luardex/issues/471)、PR 44、134、181、347、365（`52cc036`）、472（`ab33680`）。手順 3-7
- **目的**: 入力した都市の天気が出て、切断と遅い相手でも画面が固まらず、復帰すると戻ることを確かめる。
- **これまで**: 実際のデータは alpha.5 まで。30 秒の上限は、合成の遅い相手だけ。都市の選び方は CTest `weather-values` と、PC-W の画面（2026-12-27、100%、`b63c215`）で確かめた。
- **未確認**: Windows 11 でのいまの版の表示、オフラインからの復帰、30 秒の上限、時差のある都市。どの環境でも、125% 以上の案内の文、予報がある状態から見つからない状態に変えた後のウィジェットとトップバー、20 分後の自動の問い合わせ、「鹿角」などの小さい市と「福岡県 太宰府」の実際の応答。
- **機材・権限**: ネットワークを切れること。
- **操作**（操作＋目視）: 1) 大きな都市の名前を入れて取得する。2) 切断して起動し直す。3) つなぎ直す。4) 開いている間に切る。5) 取得の途中で終了する。6) 設定で「横浜」「東京」「仙台市」「中野市 長野県」「神奈川県 横浜市」「大田」を 1 つずつ保存し、パネルの地名と都道府県を見る。7)「中野市」「品川」「富山市 富山県」を保存し、案内を明暗と 100・150・200% で見る。その後すぐ「横浜」に変える。8) 都市の欄で日本語を変換している間に、前の結果が届くのを待つ。
- **コマンド**: 操作ごとに `$from = Get-Date` を取り直し、`Get-LuardexLog 'Weather' -Last 3 -After $from`。
- **期待**: 切断中は、前の値か、取得できないことを示す。つなぐと自動か「更新」で戻る。30 秒を超えて待たない。終了は遅れない。6) は名前のとおりの場所になる（「大田」は島根県の大田市）。7) は「見つかりません」と、都道府県を添えるか近くの大きな市を入れる案内が、パネルの 1 行で切れずに読める。都市を変えると 20 分を待たずに取得する。8) は打った文字と変換が残る。「品川区」「日の出町」「富山」などが別の県になること（[#478](https://github.com/tstyr/Luardex/issues/478)）と、欄に入力している間は「取得中」のままに見えること（[#482](https://github.com/tstyr/Luardex/issues/482)）は既知。
- **合否**: 合格 = 8 つとも 3/3（6) と 7) は、問い合わせを増やさないよう各 1 回でよい）。不合格 = 画面が固まる、古い値を今の値として示す、終わらない、6) で別の県になる、案内が切れる。
- **証跡**: E1（都市名を伏せる）、E2。
- **復旧**: ネットワークを戻す。
- **再現性**: S1。
- **再検証**: V1。

### HW-F06 通知センターのカード

- **関連**: [#415](https://github.com/tstyr/Luardex/issues/415)、[#416](https://github.com/tstyr/Luardex/issues/416)、[#307](https://github.com/tstyr/Luardex/issues/307)、PR 418（`e7f38a1`）、419（`c554c68`）
- **目的**: 作り直した通知センターが、実際の通知とマウスで使え、閉じた通知がすぐ消えて、消した通知が戻らないことを確かめる。
- **これまで**: Windows 11（26300、125%、200 Hz）で、**合成した通知**を使い、明暗、コントラストの配色、UI の倍率 150%、0・7・500 件、キーでの移動・展開・1 件の削除・アプリの起動を PR 419 の作者が確認した。並びと行き違いは CTest `notice-view`。
- **未確認**: 実際の通知、実際のマウスでの操作とホバー、読み上げ、100・150・200% の DPI、60 Hz、2 画面、Windows のコントラスト テーマ、待機時の負荷とメモリ。
- **機材・権限**: HW-F01 の許可。通知を出せるアプリ 2 つ（Snipping Tool と、「クロック」のタイマーなど）。コントラスト テーマの切り替えは利用者の了承を得る。
- **操作**（操作＋目視）: 1) 1 つ目のアプリで 3 件、2 つ目で 1 件の通知を出し、通知センターを開く。2) 重なったカードを押して広げ、「表示を減らす」で戻す。3) カードを指して「×」を押し、消えるまでを見る。続けて素早く 2 回押す。4) 残りを「N 件をすべて閉じる」で消し、10 秒待って開き直す。Windows の通知センター（<kbd>Win</kbd>+<kbd>N</kbd>）も見る。5) 新しい通知を出して開き、「新着」と「以前」の分かれ方を見る。6) カードを押してアプリを開く。右クリックのメニューの 3 つを試す。7) キー（<kbd>↓</kbd>、<kbd>↑</kbd>、<kbd>Home</kbd>、<kbd>End</kbd>、<kbd>→</kbd>、<kbd>Enter</kbd>、<kbd>Delete</kbd>）だけで 2〜6 を行う。8) ナレーターで、カード、「×」、「表示を減らす」を読ませる。9) 100・150・200% と、コントラスト テーマで見る。
- **コマンド**:

  ```powershell
  $from = Get-Date
  Open-LuardexRoute notifications
  Get-LuardexObjects                                     # 開いた後と、20 回開閉した後
  # メニューの「アプリを開く」が失敗したときだけ行がある。なければエラーになり、それが期待どおり
  Get-LuardexLog 'App of a notice could not be opened' -After $from
  ```

- **期待**: 新しい順に並び、同じアプリは 1 つに重なる。閉じたカードは押した直後に消え、読み直しの後も戻らず、Windows の側からも消える。素早い 2 回押しで隣のカードを閉じない。カードを押すとアプリが開き、通知は残る。文字が切れない。
- **合否**: 合格 = 1〜8 が 3/3 で、9 のすべてで読めて押せる。不合格 = 閉じた通知が戻る、別の通知が閉じる、「×」を押しても 1 秒以上残る、キーで届かないカードがある。
- **証跡**: E2 は切り取りやタイマーの通知だけのときに撮る。E4 で `Get-LuardexObjects` の前後。**通知の本文を残さない。**
- **復旧**: コントラスト テーマと拡大率を元に戻す。連携をオフにする。
- **再現性**: S1。3 は S2。
- **再検証**: V1。CTest `notice-view` も通す。

### HW-G01 プラグインの導入、承認、更新

- **関連**: [#271](https://github.com/tstyr/Luardex/issues/271)、PR 230、232、280、303（`2b8b101`）、358（`e226a4c`）、379（`1ba95cf`）。手順 8-1
- **目的**: 導入の前に中身と権限を示し、承認したものだけが動き、変わったら承認をやり直すことを確かめる。
- **これまで**: CTest（`plugin-package`、`plugin-host` ほか）と Windows Server 2025。
- **未確認**: Windows 11 での `.dxplugin` のダブルクリックと取り込み、実行ファイルを差し替えたとき、古い SDK で作ったものとの同時利用、入れ替えの途中での強制終了、保護機能が止めたとき。
- **機材・権限**: 公式サンプルのビルド。`v0.1.0-alpha.7` の SDK で作ったサンプルを 1 つ。
- **操作**（操作）: 1) 4 つのサンプルを加え、確認画面の権限、表示先、発行元の表示を見る。2) 承認しないで閉じる。3) 承認する。4) 実行ファイルを 1 バイト変えて起動し直す。5) 新しい版へ更新し、途中で本体を強制終了して起動し直す。6) 古い SDK の 1 つと並べて使う。7) 削除する。
- **コマンド**:

  ```powershell
  <SDK のフォルダー>\bin\LuardexPluginTool.exe validate --plugin-dir <サンプルのフォルダー>\dist\clock
  Get-Content "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins.log" -Encoding UTF8 -Tail 20
  ```

- **期待**: 承認の前にプロセスが起動しない。差し替えると、もう一度承認を求める。5) では、前の版か新しい版のどちらかが完全な形で残る。
- **合否**: 合格 = 7 つとも 3/3。不合格 = 承認なしで動く、入れ替えの途中で両方が失われる、削除しても動く。
- **証跡**: E2 で確認画面、E1（`plugins.log` も）。
- **復旧**: R5 で開き、「プラグイン」から無効にする。
- **再現性**: S1。5) は S2。
- **再検証**: V1。

### HW-G02 プラグインのパネル

- **関連**: [#241](https://github.com/tstyr/Luardex/issues/241)、PR 233、236、237、243。手順 8-2
- **目的**: パネルの全部品が、どの倍率、配色、入力でも崩れず動くことを確かめる。
- **これまで**: CTest `plugin-view` と Windows Server 2025（150%）。
- **未確認**: 175%、全画面のアプリが出たときに閉じること、開いたままのテーマと倍率の変更、ガラスの上のスクロールバー、日本語入力、クリップボード。
- **機材・権限**: 公式サンプルのビルド。
- **操作**（操作＋目視）: 1) パネルの全部品を、マウス、ホイール、<kbd>Tab</kbd>、<kbd>Enter</kbd>、<kbd>Esc</kbd> で動かす。2) 開いたまま、明暗、アクセント色、倍率を変える。3) 開いたまま全画面のアプリを前に出す。4) 100・175・200% で撮る。
- **コマンド**: 設定の「デバッグ」の「ビュー」で、全部品の見本を出す（<kbd>↑↑↓↓←→←→BA</kbd> で「デバッグ」が出る）。
- **期待**: 選んでいた部品とスクロールの位置が、描き直しの後も残る。全画面のアプリの上には出ない。
- **合否**: 合格 = すべて 3/3。不合格 = それ以外。
- **証跡**: E2、E3。
- **復旧**: <kbd>Esc</kbd>、プラグインを無効にする。
- **再現性**: S1。
- **再検証**: V1 と CTest `plugin-view`。

### HW-G03 ウィジェットとデスクトップ

- **関連**: [#251](https://github.com/tstyr/Luardex/issues/251)、PR 244、247、252、262。手順 8-3
- **目的**: ウィジェットがデスクトップに落ち着き、アイコン、壁紙、ほかのアプリの操作を妨げないことを確かめる。
- **これまで**: alpha.3 の時計だけが Windows 11。プラグインのウィジェットは Windows Server 2025。
- **未確認**: アイコンの名前の変更中、<kbd>Win</kbd>+<kbd>D</kbd> の後、タッチ、複数画面への移動、スライダー、コントラスト テーマ、アイコンの自動整列との重なり。
- **機材・権限**: 公式サンプル。タッチ画面があれば追加。
- **操作**（操作＋目視）: 1) 8 個を置く。2) デスクトップのアイコンを動かし、名前を変え、右クリックする。3) 上にウィンドウを重ね、<kbd>Win</kbd>+<kbd>D</kbd> を 2 回。4) スライダーとボタンを、マウスとタッチで動かす。5) 起動し直す。
- **コマンド**: 1) の後と、2)〜5) のそれぞれの後に実行する。

  ```powershell
  function Get-WidgetPlace { $all = @(Get-LuardexWindow -Class PluginWidget) + @(Get-LuardexWindow -Class Widget)   # プラグイン、標準
      if ($all.Count -ne 8) { throw "8 個のはずが $($all.Count) 個です。" }; $all | Select-Object Class, Left, Top, Width, Height, Visible }
  $before = Get-WidgetPlace; Get-LuardexObjects
  Compare-Object $before (Get-WidgetPlace) -Property Class, Left, Top, Width, Height, Visible     # 操作の後。何も出なければ同じ
  ```

- **期待**: ほかのウィンドウの後ろにあり、デスクトップを表示すると見える。アイコンの操作は変わらない。起動し直しても同じ場所。
- **合否**: 合格 = 5 つとも 3/3。不合格 = ウィンドウの前に出る、アイコンを押せない、名前の変更が途切れる、位置がずれる。
- **証跡**: E2 の前後（デスクトップのアイコンの名前を塗る）。
- **復旧**: 設定の「ウィジェット」で外す。見えなければ R5。
- **再現性**: S1。
- **再検証**: V1 と HW-W01。

### HW-G04 プラグインの異常と終了

- **関連**: [#271](https://github.com/tstyr/Luardex/issues/271)、PR 276、390（`33a0669`）、423（`6a03829`）。手順 8-4、8-6
- **目的**: 1 つのプラグインの異常が、ほかと本体に及ばず、終了とセーフモードで何も残らないことを確かめる。
- **これまで**: CTest `plugin-host` と Windows Server 2025。
- **未確認**: Windows 11 での子プロセスの後始末、保護機能が実行を止めたときの表示。
- **機材・権限**: 公式サンプル 4 つ。
- **操作**（自動＋目視）: 1) 1 つをタスク マネージャーで止める。2) 画面の理由の表示と「再起動」を見る。3) 本体を強制終了する。4) 終了する。5) `--safe-mode` で起動する。
- **コマンド**:

  ```powershell
  $folder = "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins\*"
  function Get-Plugin { @(Get-Process | Where-Object Path -like $folder) }
  Start-Luardex -Arguments '--keep-taskbar' | Out-Null; Start-Sleep 5; if (-not (Get-Plugin)) { throw 'プラグインが動いていません。' }
  Stop-LuardexHard; Start-Sleep 3; (Get-Plugin).Count      # 0
  Start-Luardex -Arguments '--safe-mode','--keep-taskbar' | Out-Null; Start-Sleep 5; (Get-Plugin).Count   # 0
  Stop-Luardex
  ```

- **期待**: 止めたものだけが「まもなく再開します」（ウィジェットは「まもなく再開」。理由は大きさに応じて全文か短い理由）と理由を日本語で示し、約 2 秒後に戻る。ほかは動き続ける。強制終了、終了、セーフモードのどれでも 0。続けて止めたときの動きは HW-W04 で見る。
- **合否**: 合格 = 5 つとも 3/3。不合格 = 1 つでも残る、本体が固まる。
- **証跡**: E1（`plugins.log` の `stopped:`）、E4。
- **復旧**: 残ったプロセスは、パスを確かめてから止める。
- **再現性**: S1。
- **再検証**: V1。

### HW-G05 表示中の環境の変化

- **関連**: [#241](https://github.com/tstyr/Luardex/issues/241)、[#251](https://github.com/tstyr/Luardex/issues/251)。手順 8-5
- **目的**: ウィジェットとパネルを出したまま、エクスプローラーの再起動、倍率、画面、スリープが変わっても戻ることを確かめる。
- **これまで**: Windows 11 の記録なし。
- **未確認**: 項目のすべて。
- **機材・権限**: HW-A04、HW-B02、HW-B05、HW-F04 と同じ。
- **操作**（操作＋目視）: それらの項目を、4 つのウィジェットと 1 つのパネルを出した状態で行う。同じ回にまとめてよい。
- **コマンド**: それぞれの項目のもの。前後で HW-G04 の `Get-Plugin` の数と PID を比べる。
- **期待**: プラグインのプロセスは同じ PID のまま。描画と操作が戻る。
- **合否**: 合格 = 4 つの変化がそれぞれ 3/3。不合格 = それ以外。
- **証跡**: E5、E4 で PID。
- **復旧**: 各項目のもの。
- **再現性**: S1。
- **再検証**: V1。

### HW-G06 プラグインのデータの保存先

- **関連**: [#432](https://github.com/tstyr/Luardex/issues/432)、[#408](https://github.com/tstyr/Luardex/issues/408)、PR 464（`469f762`）
- **目的**: 本体の渡すフォルダーにプラグインの内容が保存され、以前の版で保存した内容が失われないことを確かめる。
- **これまで**: CTest `plugin-data` と Windows Server 2025。
- **未確認**: 項目のすべて。
- **機材・権限**: #432 の前と後の `notes` のビルド。開発プロファイル。前の版の内容には、合成の文字だけを使う。
- **操作**（操作）: 1) 前の版の `notes` を `plugins` フォルダーへ写して有効にし、合成の文字を書いて終了する。2) 後の版に入れ替えて起動し、同じ文字が出ることを見る。3) 削除して入れ直し、残ることを見る。4) 無効にし、フォルダーを削除する。次に `plugin-data\io.github.luardex.notes` を削除する。5) 前の版のビルドの出力へ、`mklink /J` でリンクを作って有効にし、文字を書いて終了する。6) リンク先の実行ファイルと `plugin.json` を後の版にして起動し、承認し直す。
- **コマンド**:

  ```powershell
  Get-ChildItem "$env:LOCALAPPDATA\DesktopExtension.Dev\plugin-data" -Recurse -File | Select-Object Name, Length, LastWriteTime
  Get-Content "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins.log" -Encoding UTF8 -Tail 20
  ```

- **期待**: 2、3、6 で書いた文字が出る。6 の後も、リンク先の `data` のファイルは変わらない。`plugins.log` に保存先のパスが出ない。
- **合否**: 合格 = 2、3、6 が 3/3。不合格 = 文字が失われる、リンク先の `data` が変わる、パスがログに出る。
- **証跡**: E1（`plugins.log` も）、E2。
- **復旧**: R5 で開き、「プラグイン」から無効にする。`data` のファイルは消さない。
- **再現性**: S1。
- **再検証**: V1、CTest `plugin-data`。

### HW-P01 待機中の負荷

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2)、[alpha.8 の計測](../alpha8-performance.md)。手順 9-1、9-2
- **目的**: 実機で、関連プロセスの合計がメモリ 30 MB 以下、CPU 平均 0.1% 以下、GPU ほぼゼロに収まることを確かめる。
- **これまで**: Windows 11 では alpha.4 まで。alpha.8 は Windows Server 2025 の値。
- **未確認**: いまの版の Windows 11 の値、ウィジェットとプラグインを出したとき、電池のとき。
- **機材・権限**: ほかのアプリを閉じた状態。電源につなぐ（電池の計測は別に行う）。
- **操作**（自動）: 1) 起動して 60 秒待つ。2) 60 秒の計測を 3 回。3) 標準のウィジェット、公式サンプル 4 つを出して、同じ計測。4) 動画の壁紙を流して、同じ計測。5) タスク マネージャーの GPU の列を見る。
- **コマンド**:

  ```powershell
  Start-Luardex | Out-Null; Start-Sleep 60
  1..3 | ForEach-Object { Measure-LuardexIdle -Seconds 60 } | Tee-Object -Variable idle | Format-Table
  $idle | ConvertTo-Json | Set-Content "<証跡フォルダー>\HW-P01.json" -Encoding UTF8
  ```

- **期待**: 1 と 2（既定の構成）で `processes` 2、`privateWorkingSetMiB` 30 以下、`cpuPercent` 0.1 以下。3 と 4 は値を記録し、alpha.8 の Windows Server の値と並べる。
- **合否**: 合格 = 既定の構成の 3 回すべてが目標以内。不合格 = 1 回でも超える（ほかの処理が動いていなかったことを確かめて、もう 3 回測ってから決める）。
- **証跡**: E4。計測中の PC 全体の CPU も書く。
- **復旧**: R2。
- **再現性**: 3 回の最小、中央、最大を書く。
- **再検証**: V1。HW-P02 の比べ方で、前の版と交互に測る。

### HW-P02 前の版との比較

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2)、[#340](https://github.com/tstyr/Luardex/issues/340)、PR 360（`e7e2d66`）
- **目的**: 同じ PC、同じ条件で、公開中の版より重くなっていないことを確かめる。
- **これまで**: Windows Server 2025 だけ。
- **未確認**: Windows 11 での比較。
- **機材・権限**: リポジトリ。1 時間ほど触らずに置けること。
- **操作**（自動）: `v0.1.0-alpha.8` の公開 ZIP と、検証する版を、交互に測る。
- **コマンド**:

  ```powershell
  ./tests/Compare-Idle.ps1 -Baseline <alpha.8>\Luardex.exe -Candidate <検証する版>\Luardex.exe -Pairs 8 -Destination "<証跡フォルダー>\HW-P02"
  ```

- **期待**: 組ごとの差の中央値が、メモリ +1 MiB 以内、CPU +0.02 ポイント以内。
- **合否**: 合格 = 期待どおり。不合格 = 8 組のうち 6 組以上で候補が重く、中央値も超える。そのほかは「一部」とし、組を増やす。
- **証跡**: 出力のフォルダー。
- **復旧**: R2。
- **再現性**: 8 組。別の時刻にもう 8 組。
- **再検証**: 直した版で同じ組数。

### HW-P03 動きの滑らかさ

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2)、[#149](https://github.com/tstyr/Luardex/issues/149)、[#273](https://github.com/tstyr/Luardex/issues/273)、PR 195、209、215、227、249。手順 9-3
- **目的**: 60 Hz から高リフレッシュ レートまで、画面の間隔どおりに描くことを確かめる。
- **これまで**: 120 Hz（alpha.4 のカプセル）と 200 Hz（Dock の一部）。全画面のランチャーとパネルの記録はない。
- **未確認**: 60・120・144 Hz 以上での全画面のランチャー、パネル、Dock。
- **機材・権限**: Hz を選べる画面。リモート デスクトップでは行わない。
- **操作**（操作）: 1) 設定を開いて <kbd>↑↑↓↓←→←→BA</kbd> と打ち、「デバッグ」の「アニメーション確認」を開く。2) Hz ごとに「パネルの開閉」「ランチャーの開閉」「Dock」を 3 回ずつ再生し、「平均間隔」と「最大間隔」を写す。3) カプセルは `--exercise-capsule --trace-capsule` で測る。
- **コマンド**:

  ```powershell
  Start-Luardex -Arguments '--keep-taskbar','--exercise-capsule','--trace-capsule' | Out-Null; Start-Sleep 60; Stop-Luardex
  Save-LuardexLog 'HW-P03-120Hz'               # この起動の分だけ。前の Hz の記録を混ぜない
  ./tests/Read-CapsuleTrace.ps1 -Path "<証跡フォルダー>\HW-P03-120Hz.log"
  ```

- **期待**: 平均間隔が 1000/Hz ms とほぼ同じ（差 10% 以内）。最大間隔は 2 フレーム以内。
- **合否**: 合格 = 使った Hz すべて。不合格 = 平均が 10% を超えて長い、または最大が 3 フレーム以上の回が半分以上。
- **証跡**: E4 で Hz ごとの表。
- **復旧**: R2。Hz を戻す。
- **再現性**: 3 回ずつ。
- **再検証**: V1。

### HW-P04 100 回の開閉とハンドル

- **関連**: [#149](https://github.com/tstyr/Luardex/issues/149)、[alpha.8 の計測](../alpha8-performance.md)
- **目的**: 開閉をくり返しても、GDI、USER、ハンドルが増え続けないことを確かめる。
- **これまで**: Windows Server 2025 で GDI は 146〜149 のまま（alpha.8）。
- **未確認**: Windows 11。動きがオンの状態。
- **機材・権限**: なし。
- **操作**（自動）: 下のコマンドを実行する。
- **コマンド**:

  ```powershell
  Start-Luardex -Arguments '--keep-taskbar' | Out-Null; Start-Sleep 30
  'control','apps','settings' | ForEach-Object { Open-LuardexRoute $_ | Out-Null }   # 1 周目は準備
  $rows = foreach ($round in 0..10) {
      if ($round) { 1..10 | ForEach-Object { Open-LuardexRoute 'control' -Seconds 0.6 | Out-Null; Open-LuardexRoute 'apps' -Seconds 0.6 | Out-Null } }
      Get-LuardexObjects | Select-Object @{ n = 'opened'; e = { $round * 10 } }, gdi, user, handles, threads, privateMiB
  }
  $rows | Format-Table; $rows | ConvertTo-Json | Set-Content "<証跡フォルダー>\HW-P04.json" -Encoding UTF8
  ```

- **期待**: 10 回目から 100 回目で、`gdi` と `user` の差が 5 以内、`handles` の差が 20 以内。
- **合否**: 合格 = 期待どおり。不合格 = 増え続ける（10 回ごとに、ほぼ同じ数だけ増える）。
- **証跡**: E4。
- **復旧**: R2。
- **再現性**: 起動し直して 3 回。
- **再検証**: V1。

### HW-P05 画面を開くたびに増えるメモリ

- **関連**: [#394](https://github.com/tstyr/Luardex/issues/394)
- **目的**: Windows Server 2025 で見つかった増加（29 画面 × 20 周で約 6 MB）が Windows 11 でも起きるか、UI Automation を使うプログラムがない PC と、実際のスクリーン リーダーを使う PC ではどうかを確かめる。
- **これまで**: alpha.8 で 38.0 → 43.9 MB（リモート デスクトップ、動画の壁紙なし）。原因は、ほかのプログラムが UI Automation で読んでいる最中に画面が閉じると、部品 1 個につき約 2 KB が残ること（PR 413、[理由と測定](../ui-automation.md#画面が閉じたあとに残るメモリ)）。直しは入れていない。
- **未確認**: Windows 11 の値、ナレーターや画面操作の道具を止めた状態、ナレーターを使っている状態。
- **機材・権限**: 約 20 分触らずに置けること。
- **操作**（自動）: 1) ナレーター、画面操作の道具、パスワード管理ソフトなどを止める。2) 下のコマンドを実行する。3) 道具を動かした状態でも測り、差を見る。
- **コマンド**:

  ```powershell
  # $pages は HW-B01 のもの（27 画面）。Issue は 29 画面なので、1 画面あたりの増え方で比べる
  $rows = foreach ($round in 0..20) { if ($round) { $pages | ForEach-Object { Open-LuardexRoute $_ -Seconds 0.8 | Out-Null } }
      Get-LuardexObjects | Select-Object @{ n = 'round'; e = { $round } }, privateMiB, gdi, handles }
  $rows | ConvertTo-Json | Set-Content "<証跡フォルダー>\HW-P05.json" -Encoding UTF8
  tasklist /m UIAutomationCore.dll
  ```

- **期待**: 値の記録が目的。2 周目から 20 周目の増加が 1 MB 以内なら、Windows 11 では起きないと書く。
- **合否**: 合格 = 1 MB 以内。不合格 = 超える。1 画面あたりの KB と、道具の有無での差を書く。
- **証跡**: E4。`tasklist` の結果はプログラムの種類だけにする。
- **復旧**: R2。
- **再現性**: 2 回。
- **再検証**: #394 の扱いが変わったときに、同じ周の数で。

### HW-P06 長時間の常駐

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2)
- **目的**: ふだんの使い方で 8 時間動かしても、負荷とメモリが増えず、異常がないことを確かめる。
- **これまで**: 記録なし。
- **未確認**: 項目のすべて。
- **機材・権限**: 8 時間使える PC。スリープとロックを含めてよい。
- **操作**（自動＋操作）: 1) ウィジェットとプラグイン 2 つを出して始める。2) 30 分ごとに自動で記録し、その間はふだんどおり使う。3) 終わりに HW-A02 を 1 回行う。
- **コマンド**:

  ```powershell
  1..16 | ForEach-Object { Start-Sleep 1800; Get-LuardexObjects | Select-Object @{ n = 'at'; e = { Get-Date -Format s } }, * |
      ConvertTo-Json -Compress | Add-Content "<証跡フォルダー>\HW-P06.jsonl" -Encoding UTF8 }
  Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000, 1002; StartTime = (Get-Date).AddHours(-9) } -ErrorAction SilentlyContinue |
      Where-Object Message -Match 'Luardex' | Measure-Object
  ```

- **期待**: 1 時間後と 8 時間後の差が、メモリ 5 MB 以内、ハンドル 50 以内。アプリケーション エラー（1000、1002）が 0。
- **合否**: 合格 = 期待どおり。不合格 = 増え続ける、エラーがある、固まる。
- **証跡**: E4、E1（2 時間ごとに保存する）。
- **復旧**: R2。
- **再現性**: 別の日にもう 1 回。
- **再検証**: V1。

### HW-U01 2 台目でのビルドと CTest

- **関連**: [#1](https://github.com/tstyr/Luardex/issues/1)、[別の PC での確認](../second-pc-validation.md)
- **目的**: きれいな Windows 11 で、説明どおりにビルドでき、CTest が対話デスクトップで全部通ることを確かめる。
- **これまで**: Windows 11 26H2 の別の PC で、`175744e` の Release のビルドは成功、CTest は 59/61。残る 2 件（`control-input`、`accessibility`）は SSH（セッション 0）で動かしたため失敗。**合格ではなく、対話デスクトップでのやり直しが必要。** この PC の記録はリポジトリの外のもので、いまの `main` ではない。
- **未確認**: いまの `main` の Release と Debug の全 CTest。
- **機材・権限**: Visual Studio 2022 Build Tools（MSVC v143）、Windows SDK 10.0.26100、CMake 4.2 以上、Ninja（Visual Studio の「Windows 用 C++ CMake ツール」に入っている）。
- **操作**（自動）: サインインした画面の PowerShell で実行する。CTest の間は PC に触らない。
- **コマンド**:

  ```powershell
  ./Build.ps1; ctest --preset win-x64-release --no-tests=error --output-on-failure
  ./Build.ps1 -Configuration Debug; ctest --test-dir work/ninja -C Debug --no-tests=error --output-on-failure
  ```

- **期待**: 両方とも全件合格。件数は、そのコミットの CI と同じ。
- **合否**: 合格 = 失敗 0、飛ばした件数 0。不合格 = 1 件でも失敗。負荷で揺れるもの（`plugin-host` など）は、単独で 3 回やり直した結果も書く。
- **証跡**: `ctest` の `Testing/Temporary/LastTest.log`（パスに利用者名が入るので、共有の前に置き換える）。
- **復旧**: 不要。`work/` だけが作られる。
- **再現性**: 失敗したテストを 3 回。
- **再検証**: 直したコミットで全件。

### HW-U02 携帯版の展開と最初の起動

- **関連**: [#1](https://github.com/tstyr/Luardex/issues/1)、PR 367（`11e163a`）。手順の準備
- **目的**: ビルドの道具がない PC で、展開しただけで動くことを確かめる。
- **これまで**: CI の Windows Server と、開発機だけ。
- **未確認**: Visual C++ ランタイムのない PC、日本語と空白を含むフォルダー、公開ページから取った ZIP での Windows の警告。
- **機材・権限**: Visual Studio のない Windows 11 が望ましい。
- **操作**（操作）: 1) 公開中の版の ZIP をブラウザーで取り、ハッシュを公開の値と比べる。2) `試験 用` という名前のフォルダーに展開する。3) `Luardex.exe` をそのまま開くと、ふだんの設定で動いてしまう。下のコマンドで `--dev-profile` を付けたショートカットを作り、エクスプローラーからそれを開く。Windows の警告が出たら文面を記録し、進むかどうかを利用者に決めてもらう。出なければ「出ない」と書く。4) `--exit` で終え、同じ場所に、名前だけ同じ空の `version.dll` を置いて起動し、読まれないことを見る。
- **コマンド**:

  ```powershell
  Get-FileHash Luardex-win-x64.zip -Algorithm SHA256
  Set-Location '<展開したフォルダー>'                       # 「試験 用」
  $link = (New-Object -ComObject WScript.Shell).CreateShortcut("$PWD\start-dev.lnk")
  $link.TargetPath = "$PWD\Luardex.exe"; $link.Arguments = '--dev-profile'; $link.Save()
  # start-dev.lnk をエクスプローラーから開いた後
  $own = @(Get-Process Luardex | Where-Object Path -eq "$PWD\Luardex.exe"); if (-not $own.Count) { throw '動いていません。' }
  $own.Modules | Where-Object FileName -notlike "$env:SystemRoot*" | Select-Object ModuleName, FileName -Unique
  .\Luardex.exe --dev-profile --exit
  ```

- **期待**: 起動する。Windows の外から読むのは `Luardex.exe` だけ（入力方式やオーバーレイの DLL は除く）。
- **合否**: 合格 = 起動し、ハッシュが一致し、隣の DLL を読まない。不合格 = 足りない DLL の案内が出る、隣の DLL を読む。
- **証跡**: E2 で警告の画面、E4 で DLL の名前。
- **復旧**: 展開したフォルダーを消す。
- **再現性**: S1。
- **再検証**: V1。

### HW-U03 インストーラー、更新、修復、戻す

- **関連**: [#253](https://github.com/tstyr/Luardex/issues/253)、PR 255、275（`dce0082`）、289、293（`8bb70d1`）、324、325（`77bdea0`）、326（`6e15fbc`）、335（`867410c`）、438（`58228e4`、取り消し）、[配布と更新](../distribution.md)
- **目的**: 導入、修復、更新、自動で戻る動作、削除が、Windows 11 で利用者の設定を失わずに動くことを確かめる。
- **これまで**: CTest（`setup-install`、`update-engine` ほか）、CI の導入・起動・削除、Windows Server 2025 での画面からのロールバック。275 は、Windows 11 で未確認のまま取り込むことを所有者が決めた。
- **未確認**: Windows 11 のすべて。**本番の署名鍵がまだないため、公開の更新元からの実際の更新は確かめられない。** 鍵を作る、公開のビルドに試験の鍵を入れる、署名の検査を外す、のどれも行わない。
- **機材・権限**: 開発プロファイルだけ。HW-U01 の Release ビルド。`Test-Distribution.ps1` は、配布物の中身を手元のビルドと照合するので、CI の `distribution-x64-<コミット>` には使えない。CI のものは 1)〜4) の手の操作に使ってよい。
- **操作**（操作）: 0) 4) の「設定を消す」は、開発プロファイルのフォルダーを丸ごと消す。始める前に、証跡を保存し、フォルダーを別名へ移す。全部終わったら戻す。1) `--dev-profile` で導入し、スタート メニュー、自動起動、「インストールされているアプリ」を見る。2) 起動し、もう一度実行して「修復」。3) 版のフォルダーの `Luardex.exe` を別名にしてから、起動用の `Luardex.exe` を開き、修復の案内を見る。4) 削除する（設定を残す、消すの両方）。5) 更新と戻す動作は CTest を対話デスクトップで通す。画面からの更新は、鍵が用意されるまで「実行できない」。用意できたら、低速に制限した回線でダウンロードを始めて「取り消し」を押し、1 秒ほどで「新しい版があります」に戻るかも見る（何も届かない間は 20 秒ほどかかることがある）。
- **コマンド**:

  ```powershell
  $data = "$env:LOCALAPPDATA\DesktopExtension.Dev"; $kept = "$data.hw-kept"
  if (Test-Path $kept) { throw '前の回の控えが残っています。先に戻します。' }
  if (Test-Path $data) { Rename-Item $data $kept }
  ./packaging/Build-Distribution.ps1 -Output work/hardware/distribution
  ./packaging/Test-Distribution.ps1 -Distribution work/hardware/distribution -Installer
  & (Get-Item work/hardware/distribution/Luardex-*-setup-x64.exe).FullName --dev-profile      # 1)〜4) はここから
  ctest --test-dir work/ninja -C Release -R 'update|setup' --no-tests=error --output-on-failure
  # 全部終わった後。試験で作られたフォルダーは消さずに別名で残す
  if (Test-Path $data) { Rename-Item $data "$data.hw-U03" }; if (Test-Path $kept) { Rename-Item $kept $data }
  ```

- **期待**: 管理者権限を求めない。削除の後、置いたものだけが消え、設定は選んだとおりになる。標準タスクバーが戻っている。
- **合否**: 合格 = 1〜4 が 3/3、CTest が全件。5 の画面からの更新は別に「実行できない」と書く。不合格 = 設定が消える、ふだんの版を巻き込む、削除の後に自動起動が残る。
- **証跡**: E2、E1、CTest のログ。
- **復旧**: 導入に使った `Luardex-<版>-setup-x64.exe` に `--dev-profile --uninstall` を付けて実行する。設定は `.hw-kept` から戻す。
- **再現性**: S1。
- **再検証**: V1 と V2。

## 6. 今回追加した機能

`main` に入ったものから、この節に `HW-W..` の項目を足します。**表で「取り込み済み」になるまでは、`main` のビルドで検証できません。** 先に見たいときは、PR のブランチとコミットを記録して行い、結果は `main` の合格として数えません。

| 項目 | 内容 | Issue | `main` |
| --- | --- | --- | --- |
| HW-W01 | ウィジェットの配置の編集（元に戻す、やり直す、スナップ、画面ごとの倍率） | [#398](https://github.com/tstyr/Luardex/issues/398) | 取り込み済み（`6c6360d`） |
| HW-W02 | プラグインの画面の部品（画像、入力欄、表、グラフ、ウィジェットの大きさ） | [#399](https://github.com/tstyr/Luardex/issues/399) | 取り込み済み（`2067835`） |
| HW-W03 | 静的なプラグインの一覧とパッケージ | [#400](https://github.com/tstyr/Luardex/issues/400) | 取り込み済み（`3f63437`） |
| HW-W04 | 落ちたプラグインの自動再開と起動時の保護 | [#402](https://github.com/tstyr/Luardex/issues/402) | 取り込み済み（`6a03829`） |
| HW-W05 | ファイル検索のウィジェット（Everything と Windows Search） | [#406](https://github.com/tstyr/Luardex/issues/406) | 取り込み済み（`f3ed750`） |
| HW-W06 | 隠れたウィジェットの停止、節約、天気の共有 | [#403](https://github.com/tstyr/Luardex/issues/403) | 取り込み済み（`b40f2cb`） |
| HW-W07 | 音楽のウィジェット（ジャケット、位置、シーク、歌詞） | [#405](https://github.com/tstyr/Luardex/issues/405) | 取り込み済み（`bcde607`） |
| HW-W08 | メモ、やること、GitHub のウィジェット | [#408](https://github.com/tstyr/Luardex/issues/408) | 取り込み済み（`8c03edc`） |
| HW-W09 | 時計、CPU とメモリ、GPU、天気、カレンダー | [#407](https://github.com/tstyr/Luardex/issues/407) | 取り込み済み（`57539f7`、大きさの直しは `14b36ec`） |
| HW-W10 | プラグインに渡す情報の許可と、有効にする前の見本 | [#404](https://github.com/tstyr/Luardex/issues/404) | 取り込み済み（`8e65d1f`） |
| HW-W11 | 導入済みのプラグインの行、なくなったプラグイン、ギャラリー | [#404](https://github.com/tstyr/Luardex/issues/404)、[#473](https://github.com/tstyr/Luardex/issues/473) | 取り込み済み（`ee33997`。ギャラリーは公開先と鍵ができるまで表示しない） |
| HW-W12 | プラグインの作者向けの道具と雛形 | [#446](https://github.com/tstyr/Luardex/issues/446) | 取り込み済み（`750e53e`） |

### HW-W01 ウィジェットの配置の編集

- **関連**: [#398](https://github.com/tstyr/Luardex/issues/398)、[#251](https://github.com/tstyr/Luardex/issues/251)、PR 410（`6c6360d`）、424（`3dcd96a`）、450（`e54c3b3`）
- **目的**: 元に戻す、やり直す、スナップ、画面ごとの倍率が、実際のマウス、キー、複数の画面で正しく働き、配置を失わないことを確かめる。
- **これまで**: 計算と履歴は CTest `widget-arrange`。PC-W（2026-12-25、RDP、2560×1600・150%、1 画面、ダーク、本体は `3189bfa` の Release）で、キー、履歴、確定、取り消し、起動し直し、ドラッグと線、編集の出入り 30 周（GDI 141 のまま）、編集中の終了を確かめた。キーは編集バーへの投函で、実際のキーボードではない。その後の直し（押していない向き、続けた <kbd>Enter</kbd>、画面の変化の後の編集バー）は CTest だけ。
- **未確認**: Windows 11 のすべて。倍率の違う 2 画面、画面の抜き差し、明暗とコントラスト テーマでの線の見え方。
- **機材・権限**: 公式サンプルのウィジェット 3 個以上。4)〜6) は倍率の違う 2 枚の画面。
- **操作**（操作＋目視）: 設定の「ウィジェット」の「配置を編集」から始める。
  1) ドラッグ、右下の角、矢印、<kbd>Shift</kbd>+矢印、「既定に戻す」を行い、そのたびにボタンと <kbd>Ctrl</kbd>+<kbd>Z</kbd>、<kbd>Ctrl</kbd>+<kbd>Y</kbd>、<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Z</kbd> で戻し、進める。クリックだけでは動かないことも見る。 50 回を超えて動かした後、矢印キーで動かして元の位置に戻し、履歴が 50 段残ることも見る。
  2) ほかのウィジェットの端と中心、16 DIP 隣、画面の端と中心へ寄せる。<kbd>Alt</kbd> を押しながらでも行う。
  3) <kbd>Esc</kbd>、「キャンセル」、「確定」で終え、起動し直す。「元に戻す」にフォーカスを置いて <kbd>Enter</kbd> を押し続ける。
  4) 100% と 150%（または 200%）の画面の境目をまたいでドラッグし、移した先でボタン、スライダー、一覧の行を押す。
  5) 副画面に置いたまま、編集中と、そうでないときに、副画面を外して戻す。
  6) 副画面だけ、続けて主画面だけの倍率を変える。編集中に解像度も変える（5 回）。
  7) 1280×720・150% などの狭い画面で編集する。
  8) 編集を終えた状態で、設定の「外観」の UI の倍率（100 → 120 → 80 → 100%）と書体、「画面上端の作業領域を確保」、Dock の作業領域の確保を変え、そのたびに起動し直した後の画像と比べる。Dock も出し入れする。
- **コマンド**: 操作の前後で比べる。

  ```powershell
  function Get-WidgetPlace { $all = @(Get-LuardexWindow -Class PluginWidget); if (-not $all.Count) { throw 'ウィジェットがありません。' }
      $all | Select-Object Left, Top, Width, Height, Dpi, Visible | Sort-Object Left, Top }
  $before = Get-WidgetPlace
  Compare-Object $before (Get-WidgetPlace) -Property Left, Top, Width, Height, Visible   # キャンセルの後と、戻した後。何も出なければ同じ
  'WidgetToolbar', 'WidgetGuide' | ForEach-Object { Get-LuardexWindow -Class $_ }   # 編集を終えた後は、何も出ない
  (Get-Content "$env:LOCALAPPDATA\DesktopExtension.Dev\settings.json" -Raw -Encoding UTF8 | ConvertFrom-Json).pluginWidgets | Select-Object monitor, x, y, width, height
  ```

- **期待**: 1 操作（続けた同じ矢印はまとめて 1 回）ずつ戻り、進む。できないときはボタンが無効になり、キーは効き続ける。そろった位置に線が出て、離すと消え、クリックを妨げない。<kbd>Alt</kbd> の間はそろわず 1 DIP ずつ動く。押していない向きには動かない。境目をまたぐと、移った先の倍率の大きさになり、つかんだ位置がずれない。副画面を外すと主画面に出て、戻すと元の場所へ戻る。8) では、変えた直後の並びが起動し直した後と同じで、バーの高さや上端の確保が変わると約 0.5 秒後に付いて動き、Dock の出入りでは動かない。
- **合否**: 合格 = 1)〜3) が 3/3、4)〜6) と 8) が 3/3、7) でボタン 5 つと説明が読める。不合格 = 倍率や書体を変えた後に部品が欠ける・ずれる、 「確定」していないのに保存される、保存した場所が失われる、編集バーかウィジェットが画面の外に残る、押した場所と反応する場所がずれる、押し続けた <kbd>Enter</kbd> で確定する。
- **証跡**: E3 でドラッグと線、E2 で編集バー（明・暗・コントラスト）、E4 で位置の一覧、E5。
- **復旧**: <kbd>Esc</kbd>、R2。見えない場所に残ったら、「配置を編集」の「既定に戻す」。
- **再現性**: S1。5) と 6) は時機で変わるので S2。
- **再検証**: V1 と HW-B05、HW-G03。

### HW-W02 プラグインの画面の部品

- **関連**: [#399](https://github.com/tstyr/Luardex/issues/399)、[#241](https://github.com/tstyr/Luardex/issues/241)、[#251](https://github.com/tstyr/Luardex/issues/251)、[#439](https://github.com/tstyr/Luardex/issues/439)、[#445](https://github.com/tstyr/Luardex/issues/445)、PR 412（`2067835`）、440（`1fe34fe`）、466（`7b9a2a5`）
- **目的**: 画像、入力欄、格子、折れ線が、実際の画面、日本語入力、画面読み上げで正しく働き、入力した文字が思わぬ所へ渡らないことを確かめる。
- **これまで**: 解析、上限、配置、値の受け渡しは CTest（`plugin-view`、`plugin-host` ほか）。Windows Server 2025（RDP、2560×1600、150%、1 画面、`bb6da8b`）で、2)〜4) の届き方、全画面・配置の編集・無効化・終了で入力用の窓が閉じること、全画面から戻った後の更新、明暗の見え方を、投函した文字と実際のポインターで確かめた。PC-W の画面（2026-12-27、100%、2 画面、`2b1e954`）で、10) の閉じ方のうち <kbd>Esc</kbd>、外、<kbd>Alt</kbd>+<kbd>Tab</kbd>、別のパネル、日本語の確定の直後に合格した。
- **未確認**: Windows 11 のすべて。どの環境でも、画面を全部覆う窓で閉じたとき、変換の一部だけを確定した状態で閉じたとき、ナレーター、曲の画像、ロック、コントラスト テーマ、倍率の違う 2 画面。Microsoft 以外の日本語入力では、候補の窓を押すとパネルが閉じる可能性がある（コードからの推測）。
- **機材・権限**: 新しい部品を使うプラグイン（雛形の `cpp-panel` をビルドしたもの、または公式サンプル）。画像の確認には、曲の画像を出す再生アプリ。
- **操作**（操作＋目視）:
  1) 設定を開いて <kbd>↑↑↓↓←→←→BA</kbd> と打ち、「デバッグ」の「プラグインの画面部品」を、明・暗・コントラスト テーマ、100・150・200% で見る。
  2) ウィジェットの入力欄を押してすぐに打ち、<kbd>Enter</kbd> を押す。パネルの欄では、<kbd>Enter</kbd> の直後に続けて次の言葉を打つ。
  3) 打ちかけで、欄の外、別のウィジェット、別のアプリを押し、もう一度欄を押す。別の回で <kbd>Esc</kbd>。`live` の欄と、そうでない欄の両方で行う。
  4) `live` の欄に打った直後（0.25 秒以内）に、同じ画面のボタンを押す。欄を開いたまま、ボタン、スライダー、別の欄、部品のない所を 1 回ずつ押す。
  5) 日本語の変換中に <kbd>Enter</kbd> と <kbd>Esc</kbd>（パネルとウィジェットの両方）。`live` の欄では、変換を取り消した後に届いた文字も見る。パネルで、変換候補、<kbd>Win</kbd>+<kbd>.</kbd> の絵文字、タッチ キーボードを押す。次にパネルの外を押す。
  6) 入力中に、全画面のアプリ、<kbd>Win</kbd>+<kbd>L</kbd>、配置の編集、ウィジェットの削除、エクスプローラーの再起動。全画面とロックの後は、ウィジェットを押さずに待ち、表示が新しくなるかも見る。
  7) 画像を 4 個（大きさを変えて）出したまま曲を変える。画像のない曲にする。
  8) 配置の編集でウィジェットの大きさを変え、確定する。倍率の違う 2 枚目の画面へ移して、欄に打つ。
  9) パネルの部品を <kbd>Tab</kbd> とナレーターでたどる。
  10) パネルの欄に打って 0.25 秒以内に、<kbd>Esc</kbd>、パネルの外、<kbd>Alt</kbd>+<kbd>Tab</kbd>、全画面の窓、別のパネルでそれぞれ閉じ、開き直して欄を見る。日本語を確定した直後と、一部だけ確定した状態でも行う。
- **コマンド**:

  ```powershell
  $from = Get-Date                                     # 操作の前
  Get-LuardexWindow -Visible | Select-Object Class, Left, Top, Width, Height    # 入力中と、終えた後
  try { Get-LuardexLog 'Widget field did not get the keyboard' -After $from } catch { '欄は毎回、入力を受け取った' }
  Read-LuardexLog -After $from | Select-String '試験の言葉' -SimpleMatch       # 打った言葉。何も出ないこと
  Measure-LuardexIdle -Seconds 60                      # 入力をやめて 60 秒後
  ```

- **期待**: 部品が切れず、重ならず読める。確定は 1 回だけ届き、元のウィンドウへフォーカスが戻る。ウィジェットの外を押すと、`live` でない欄は何も届かずに書きかけが残り、`live` の欄は最後の文字が未確定（`committed` が偽）で届く。<kbd>Esc</kbd> は開いたときの文字に戻す。4) は文字、ボタンの順に届き、欄を開いた後の 1 回目の操作から効く。部品のない所を押すと欄が閉じる。変換を取り消した後は、欄に見える文字とプラグインが持つ文字が同じになる。6) の後も、ウィジェットの表示は更新され続ける。変換中のキーは変換だけに効き、候補、絵文字、タッチ キーボードではパネルが閉じず、外を押すとパネルが閉じる。10) は、確定した文字がすべて残り、変換中の文字は残らない（一部だけ確定した状態で、確定した分が残らないことがあるのは既知。記録する）。欄の文字の大きさは、その画面の倍率に合う。入力用の窓は、トップバー、Dock、<kbd>Alt</kbd>+<kbd>Tab</kbd> に出ず、6) のどれでも閉じる。画像は曲に合わせて替わり、なければ音符になる。打った文字はログに出ない。
- **合否**: 合格 = 1) が全部の組、2)〜10) が 3/3。不合格 = パネルを閉じると確定した文字が消える、二重に届く、`live` でない欄の途中の文字が届く、順序が逆になる、1 回目の操作が捨てられる、全画面やロックの後に表示が古いまま残る、ウィジェットの書きかけが消える、候補を選ぶとパネルが閉じる、窓が残る、デスクトップが前に出る、名前のない部品がある、ログに文字が残る。
- **証跡**: E2 で 1) の全部の組、E3 で 2)〜5)、E1、E4。
- **復旧**: <kbd>Esc</kbd>、プラグインを無効にする、R2。
- **再現性**: S1。2)、4)、6) は S2。5) は、日本語入力の名前と版を書く。
- **再検証**: V1 と HW-G02、CTest `plugin-view`。

### HW-W03 プラグインの静的な一覧

- **関連**: [#400](https://github.com/tstyr/Luardex/issues/400)、PR 409（`3f63437`）
- **目的**: 一覧の読み取り、作成のスクリプト、閲覧のページが、Windows 11 の実際の環境でも同じ結果になることを確かめる。
- **これまで**: CTest `plugin-registry`、`registry-build`（CI は PowerShell 7 の `registry-build-pwsh` も）。ページは、PC-W の内蔵ブラウザーで、合成した項目を使って明暗、幅 375 px、検索、分類を見た。
- **未確認**: Windows 11 のすべて。Edge での表示、200%、キーボードだけの操作。**本物の公開先、本番の鍵、公開のジョブは、まだ存在しないため確かめられない。**
- **機材・権限**: ビルドの環境（P2）。一覧を出すギャラリーは、公開先と鍵ができるまで本体に表示されない（HW-W11）。
- **操作**（コマンド＋目視）:
  1) 下のコマンドで、CTest と、PowerShell 5.1・7 のそれぞれからの検査を通す。
  2) `registry/site` のファイルと、`index.json` という名前にした `tests/registry/expected-index.json` を、リポジトリの外の空のフォルダーに置く。そのフォルダーを 127.0.0.1 だけで配信し、Edge で開く（`file://` では読めない）。
  3) 明・暗、100・200%、幅 375 px と全画面で見る。検索、分類、<kbd>Tab</kbd> と <kbd>Enter</kbd> だけの操作、開発者ツールのコンソール。
- **コマンド**:

  ```powershell
  ctest --test-dir work/ninja -C Release -R 'plugin-registry|registry-build' --no-tests=error --output-on-failure
  ctest --test-dir work/ninja -C Debug -R 'plugin-registry|registry-build' --no-tests=error --output-on-failure
  powershell -NoProfile -ExecutionPolicy Bypass -File registry\Build-Registry.ps1 -CheckOnly; "5.1: $LASTEXITCODE"
  pwsh -NoProfile -File registry\Build-Registry.ps1 -CheckOnly; "7: $LASTEXITCODE"
  ```

- **期待**: テストがすべて成功し、終了コードは 0。ページには 2 件が出て、検索と分類が効き、明暗が Windows の設定に従う。横のスクロールは出ない。入手のリンクは `github.com` の Releases だけを指す。
- **合否**: 合格 = 1) が 5.1 と 7 の両方で成功し、3) の全部の組で読めて操作できる。不合格 = 文字の欠け、読めない配色、キーボードで届かない部品、コンソールのエラー、別の場所へのリンク。
- **証跡**: E4、E2 で 3) の全部の組。
- **復旧**: 作ったフォルダーを消し、配信のプログラムを止める。本体の設定は変わらない。
- **再現性**: S1。
- **再検証**: V1。公開先と鍵ができたら、取得から導入までを新しい項目にする。

### HW-W04 落ちたプラグインの自動再開と起動時の保護

- **関連**: [#402](https://github.com/tstyr/Luardex/issues/402)、[#271](https://github.com/tstyr/Luardex/issues/271)、[#445](https://github.com/tstyr/Luardex/issues/445)、[#473](https://github.com/tstyr/Luardex/issues/473)、PR 423（`6a03829`）、466（`7b9a2a5`）、477（`ee33997`）。手順 8-4、8-6
- **目的**: 落ちたプラグインだけが決めた間隔で戻り、落ち続けるものは止まり、起動時の保護を付けても公式サンプルが動くことを確かめる。
- **これまで**: 再開の規則、取り消し、上限、保護と制限の値は CTest `plugin-recovery`。PC-W（2026-12-25、RDP、2560×1600・150%、本体は `e18b5c0` の Release）で 1)〜8) を行い、約 2.0・10.1・60.0 秒で戻り、4 回目で止まり、停止・無効化・終了の後は起動しなかった。公式サンプル 7 つの値と操作（メディアを除く）、明暗の文言、セーフモードも確かめた。
- **未確認**: Windows 11 のすべて。どの環境でも、100% と 200% の文言、サインアウト中の動き、自分の窓や子のプログラムを持つプラグイン、再生中のメディアの操作、ファイル サーバーに置いたプラグイン。
- **機材・権限**: 公式サンプルのビルド。ウィジェットを出すもの（`clock` など）と、パネルを出すもの。
- **操作**（操作＋目視）: 1) `clock` のウィジェットを置き、下のコマンドでプロセスを終える。2) 戻るたびに終え、10 分の間に 4 回終える。3) 設定の「再起動」を押し、もう一度終える。4) 60 秒の待ちの間に「停止」を押す。別の回に無効にする。5) 60 秒の待ちの間に Luardex を終える。6) 公式サンプルをすべて有効にし、値と操作を見る。7) 待ちの間の設定、パネル、ウィジェットの文言を、明暗と 100・150・200% で見る。8) `Start-Luardex -Arguments '--safe-mode','--keep-taskbar','--settings'` で起動する。9) できれば、プラグインのフォルダーをファイル サーバー（または割り当てたドライブ）へのリンクにして起動する。
- **コマンド**:

  ```powershell
  $from = Get-Date
  $folder = "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins\*"
  Get-Process LuardexClockPlugin | Where-Object Path -like $folder | Stop-Process -Force
  Get-LuardexLog 'starting it again in' -Last 5 -After $from
  Get-LuardexLog 'is being started again' -Last 5 -After $from
  Get-LuardexLog 'not started again on its own' -After $from      # 4 回目の後だけ
  ```

- **期待**: 「まもなく再開します」（ウィジェットは「まもなく再開」）と出て、約 2 秒、10 秒、60 秒後に戻る。4 回目は止まったままで、設定に回数と理由が出る。ウィジェットは「再開の上限」と、大きさに応じて「設定で再起動できます」を示し、文の途中で切れない（120×48 では「再開の上限」だけ）。ほかのプラグインと本体は動き続ける。「再起動」の後は 2 秒から数え直す。待ちの間の「停止」、無効化、終了の後は起動しない。待ちの間と止まった後は、トップバーの項目が消える（いまの仕様）。再開したサンプルの中の値は、保存しないものは最初に戻る。6) は保護を付ける前と同じに動く。8) ではプラグインのプロセスが 1 つもない。
- **合否**: 合格 = 1)〜5) が 3/3、6)〜8) に欠けがない。不合格 = 戻らない、5 回目以降も起動し続ける、取り消した後に起動する、終了に 2 秒以上余計にかかる、動かなくなったサンプルがある。
- **証跡**: E1、E2 で 7) の全部の組、E4 でプロセスの一覧の前後。
- **復旧**: 設定でプラグインを無効にする。R5。
- **再現性**: S1。2) は 1 回でよい。
- **再検証**: V1、HW-G01、CTest `plugin-recovery`。`plugins.log` に `Windows did not accept` があれば、その行も残す。

### HW-W05 ファイル検索のウィジェット

- **関連**: [#406](https://github.com/tstyr/Luardex/issues/406)、PR 425（`f3ed750`）
- **目的**: Everything と Windows Search の両方で正しく探せて、選んだものだけが安全に開き、待っている間は負荷がないことを確かめる。
- **これまで**: 問い合わせの組み立て、応答の読み取り、切り替え、古い結果の破棄は CTest `file-search-logic` と、代役を使う `file-search-backends`。Explorer に開かせる経路は、Windows Server 2025 で試験用の exe だけを確かめ、プラグインの Job の外で動いた。PC-W（2026-12-25、RDP、2560×1600・150%、`4f2771d`）で、偽の Everything を使い、検索、遅延と無応答の表示、「フォルダーで表示」、「開く」（同じ名前の exe が隣にあるフォルダーと拡張子のないファイルを含む）、大きさ、終了、ログを確かめた。明るいテーマのパネルは画像で判断できなかった。
- **未確認**: **本物の Everything と、動いている Windows Search では一度も確かめていない。** 検索から表示までの時間、文書の開き方、「フォルダーで表示」、開いた窓が前面に出るか（PC-W では 7 回中 4 回）。明るいテーマのパネル、50 件以上の結果、アプリの選択を出したままのデスクトップの操作。
- **機材・権限**: Windows Search が動いていること。Everything は、利用者がすでに入れている場合だけ使う。この検証のために入れない。入っていなければ、その部分を「実行できない」と書く。
- **操作**（操作＋目視）: 1) 試験用のフォルダーを索引のある場所に作り、名前に `'`、`%`、`_`、`[`、全角文字を含む空のファイルを置く。2) Everything を動かして探す。ドライブの直下のファイルも探す。3) Everything を終了し、同じ言葉で探す。4) Windows Search も止まった PC、または止めてよいと利用者が言った場合だけ、両方がない状態で探す。5) 結果を選び、「フォルダーで表示」と「開く」を押す。ショートカットと `.cmd` では「フォルダーで表示」だけを押す。6) 「開く」で開いたまま、プラグインをオフにする。別の回で Luardex を終える。7) 続けて素早く打ち替える。検索中にプラグインをオフにする。8) 何も打たずに 60 秒置く。
- **コマンド**:

  ```powershell
  $from = Get-Date
  Get-Service WSearch | Select-Object Status, StartType
  Get-Process Everything -ErrorAction SilentlyContinue | Select-Object Id, ProcessName
  Read-LuardexLog -After $from | Select-String '試験の言葉' -SimpleMatch       # 打った言葉。何も出ないこと
  Measure-LuardexIdle -Seconds 60
  ```

- **期待**: どちらで探したかが画面に出て、名前、フォルダー、日時、大きさが実物と一致する。記号は文字として扱われる。どちらも使えなければ、理由とできることが出る。「フォルダーで表示」は選ぶだけで実行しない。開いたアプリは、プラグインをオフにしても、Luardex を終えても残る。古い結果が後から出ない。9) ではフォルダーが開くか、アプリの選択が出るだけで、隣の exe は動かない。10) では何も開かない。
- **合否**: 合格 = 行えた項目がすべて 3/3 で、打ち終えてから 1 秒以内に結果が出る（件数と時間を記録）。不合格 = 実物と違う、固まる、選んでいないものが開く、開いたアプリが一緒に終わる、ログに言葉が残る、置いている間に CPU を使う。
- **証跡**: E2 は試験用のファイルだけが出ているとき。E1、E4。**利用者のファイル名とフォルダー名を残さない。**
- **復旧**: 試験用のフォルダーを消す。止めたサービスとアプリを元に戻す。
- **再現性**: S1。7) は S2。
- **再検証**: V1、CTest `file-search-logic`、`file-search-backends`。

### HW-W06 隠れたウィジェットの停止と節約

- **関連**: [#403](https://github.com/tstyr/Luardex/issues/403)、PR 428（`b40f2cb`）
- **目的**: 見えないウィジェットだけが止まり、見えているものは止まらず、戻るとすぐ今の表示になることと、待機時の負荷が減ることを確かめる。
- **これまで**: 覆いの判定、端の丸め、節約の間隔、入力の順序は CTest（`window-events`、`plugin-host` ほか）。PC-W（2026-12-25、RDP、2560×1600・150%、1 画面、`14ae60c` と `999375d`）で 1)・2)・4)〜6) を行い、覆うと 0 サイクル、外すと 0.2〜0.3 秒で更新が戻った。見えている間の負荷は、前の版と差が見えなかった。最初の測定では 4 組のうち 2 組だけ大きい値が出て、原因は分からず、測り直しでは出なかった。
- **未確認**: Windows 11 のすべて。どの環境でも、バッテリー節約機能と省エネ機能の実際の通知、Win+D、仮想デスクトップ、2 画面、150% 以外の倍率、ロックとスリープ。
- **機材・権限**: `clock`、`system-monitor`、`gpu-monitor`。節約の確認は電池のある PC。2 画面は、あれば。
- **操作**（操作＋目視）: 1) ウィジェットを中央、下端、右端、右下の角に置き、最大化した窓で覆い、5 秒後に外す。5 回。100・125・150・175・200% で行う。2) 一部だけ覆う。透ける窓（不透明度を下げたターミナルなど）と、角の丸い窓を最大化して覆う。3) 全画面、Win+D、別の仮想デスクトップへ移って戻る、2 画面の片方だけ最大化、ロックして戻る。4) 外した直後にウィジェットのボタンを押す。5) 覆ったまま配置の編集を始める。入力欄に打っている間に覆う。6) 設定の「隠れたウィジェットは更新を止める」をオフ、オンにして 1) を行い、起動し直す。7) バッテリー節約機能と省エネ機能を別々にオンにし、設定の節約の切り替えも変える。8) 本体の天気をオン、オフにし、`events:weather` を宣言した確認用のプラグインで見る。9) 覆った状態と見える状態で 60 秒ずつ測る。
- **コマンド**:

  ```powershell
  $from = Get-Date
  Get-LuardexLog 'Widget updates paused behind' -Last 10 -After $from   # プログラム名だけ。題名とパスはない
  Get-LuardexLog 'saver changes are not watched' -Last 2 -After $from   # 出れば記録する
  Measure-LuardexIdle -Seconds 60
  ```

- **期待**: 全体が隠れたときだけ止まる。外すと仮の表示にならず、時計は約 1 秒、CPU は約 2 秒、GPU は約 3 秒以内に今の値になる。4) の押下は届く。5) では止まらない。節約の間は約 5 秒ごとになり、戻った直後と操作の直後は待たない。
- **合否**: 合格 = 見えているウィジェットが止まった例が 0 件で、1) がどの位置と倍率でも 5/5。不合格 = 見えているのに止まる、戻っても古いまま、押下が消える、ログに題名かパスがある。透ける窓で止まったときは、その窓のプログラム名を残し、不合格とする。
- **証跡**: E1、E3 で 1) と 2)、E4。測定は「見える」「覆う」を交互に 3 組。
- **復旧**: 6) の設定をオンに、節約機能を元に戻す。止まったままなら R5。
- **再現性**: S1。ロックとスリープの後は S2。
- **再検証**: V1、HW-W01、CTest `window-events`、`plugin-host`。

### HW-W07 音楽のウィジェット

- **関連**: [#405](https://github.com/tstyr/Luardex/issues/405)、[#437](https://github.com/tstyr/Luardex/issues/437)、PR 426（`bcde607`）、444（`fe277da`）
- **目的**: 実際の音楽アプリで、曲、ジャケット、位置、操作、手元の歌詞が合い、止まっている間は負荷がないことを確かめる。
- **これまで**: 歌詞の解析、時刻、配置は CTest `music-sample`。偽の再生元（PC-W）で、曲の切り替え、シーク、応答しない歌詞のフォルダー、終了を確かめた。PC-W の画面（2026-12-26、偽の再生元、150%）で、操作、シーク、全画面からの復帰、歌詞の進み、明暗、7 種類の大きさに合格した。曲が替わってから曲名が出るまでの遅れは、`fe277da` で最大 833 ms から 82 ms になった（PC-W の画面、2026-12-27、100%）。代わりに、直後の位置の表示が最大 1.67 秒止まり、9 回中 6 回で秒が 1 つ飛んだ。
- **未確認**: Windows 11 のすべて。**実際の音楽アプリとブラウザーでは一度も確かめていない。** 生放送、同じ長さの曲が続くときのシーク。
- **機材・権限**: 利用者がすでに使っている音楽アプリとブラウザー。この検証のために入れない。歌詞は自分で書いた短い `.lrc` を使う。
- **操作**（操作＋目視）: 1) アプリごとに、再生、一時停止、前後、シークをする。2) 大・中・小と明暗で見る。3) 窓の最大化と復元を 10 回。途中で曲も替え、戻った直後にボタンを押す。4) 歌詞のフォルダーを選び、同じ名前の `.lrc` で行の進みを見る。次に、存在しないホストの共有を指定して曲を替える。5) アプリを 2 つ再生し、片方を終える。6) 再生中にプラグインを無効にする。7) 再生中、一時停止中、隠れた状態で 60 秒ずつ測る。
- **コマンド**:

  ```powershell
  $from = Get-Date
  Read-LuardexLog -After $from | Select-String '試験の曲名' -SimpleMatch     # 何も出ないこと
  Measure-LuardexIdle -Seconds 60
  ```

- **期待**: 曲名、演者、ジャケットが一致し、位置の差は 2 秒以内。操作は選ばれているアプリに届く。戻ると新しい曲名になる。曲が替わると、画像と曲名がほぼ同時に替わる（0.5 秒を超えたら長さを記録する。節約中は最大 5 秒）。直後に位置が約 1.7 秒まで止まり、秒が 1 つ飛ぶのは既知（気になるかを記録する）。応答しない共有でも、曲名と操作は 1 秒以内に反映される。
- **合否**: 合格 = アプリごとに 1) が 3/3 で、一時停止中と隠れた状態の平均が 0.1% 以下。不合格 = 別のアプリが動く、古い曲名や歌詞が 2 秒を超えて残る、固まる、ログに曲名が残る。
- **証跡**: E1、E4。E2 と E3 は、著作物の画像を避け、合成の曲か、ジャケットを伏せたものだけ。
- **復旧**: 歌詞のフォルダーの設定を消し、プラグインを無効にする。R5。
- **再現性**: S1。
- **再検証**: V1、HW-W06、CTest `music-sample`。

### HW-W08 メモ、やること、GitHub

- **関連**: [#408](https://github.com/tstyr/Luardex/issues/408)、PR 429（`8c03edc`）
- **目的**: 打った内容が失われず、公開リポジトリの状態が、通信できないときも分かる形で出ることを確かめる。
- **これまで**: CTest `desk-sample-*`、`plugin-sample-{notes,todo}-script`。PC-W の画面（2026-12-26、150%）で、日本語入力（MS-IME）と保存、保存に失敗した後の終了とオフ、起動し直し、並べ替え、明暗、大きさ、リポジトリの値に合格した。
- **未確認**: Windows 11 のすべて。変換中の見た目、GitHub の通信エラーと回数制限の表示、読めないファイルの案内。
- **機材・権限**: 開発プロファイル。GitHub は公開のリポジトリ名だけを入れ、サインインもトークンの入力もしない。通信を切る操作は、リモート接続中は行わない。
- **操作**（操作＋目視）: 0) `plugin-data` に `io.github.luardex.notes`、`.todo`、`.github` があれば、中身に触れず、試験をしない。1) メモに日本語で 2 行打ち、変換中に 5 秒止め、確定して 1 秒待つ。2) ウィジェットで打って 1 秒以内に、全画面のアプリ、<kbd>Win</kbd>+<kbd>L</kbd>、`--exit` をそれぞれ行う。3) やることを 8 件加え、完了、上へ、下へ、消す。4) 下のコマンドでファイルを開いたままにして打ち、失敗の表示を見る。放してから終了する。5) GitHub に、正しい名前、ない名前を入れる。機内モードにして 15 分待ち、戻す。6) 大・中・小と明暗で見る。
- **コマンド**:

  ```powershell
  $folder = "$env:LOCALAPPDATA\DesktopExtension.Dev\plugin-data\io.github.luardex.notes"
  $held = [IO.File]::Open("$folder\note.json.tmp", 'OpenOrCreate', 'ReadWrite', 'None')   # 4) 保存できなくする
  $held.Dispose()                                                                       # 放す
  Get-Content "$folder\note.json" -Encoding UTF8                                        # 自分が打った文だけか
  ```

- **期待**: 確定した文字が残る。変換中の文字は失われてもよい。4) は「保存できませんでした」と出て、放して終了すると内容が残る。ない名前は「見つかりません」、通信できないときは理由と、前の値の時刻が出る。
- **合否**: 合格 = 1)〜4) が 3/3。不合格 = 確定から 1 秒を過ぎた文字が消える、プラグインが異常終了する、古い値を今の値のように示す、ログに打った文字かリポジトリ名が残る。
- **証跡**: E1、E2、E4。画像には自分が打った試験の文だけを写す。
- **復旧**: プラグインを無効にする。0) で空だったことを確かめた場合だけ、試験で作られた 3 つのフォルダーを消す。
- **再現性**: S1。2) は S2。
- **再検証**: V1、HW-W02、CTest `desk-sample`。

### HW-W09 時計、CPU とメモリ、GPU、天気、カレンダー

- **関連**: [#407](https://github.com/tstyr/Luardex/issues/407)、[#445](https://github.com/tstyr/Luardex/issues/445)、PR 433（`57539f7`）、448（`14b36ec`）、466（`7b9a2a5`）
- **目的**: 大きさに合わせて内容が変わる 5 つのウィジェットが、実機の倍率と書体で読め、日付と時刻の変わり目で正しい値になることを確かめる。
- **これまで**: 配置と時刻の計算は CTest `widget-sample`（141 の時間帯の計算はレビューで確認）。PC-W の画面（2026-12-26、150%）で、大きさと明暗、書体 3 種、都市の時差、月の移動、天気の取得、オフとオン、前の版からの入れ替えに合格した。`14b36ec` の大きさの直しは、CTest で大きさの全部の組を、PC-W の画面（2026-12-27、100%）で主な大きさと CPU 100% を確かめた。
- **未確認**: Windows 11 のすべて。`14b36ec` の後の 125・150・175・200%、6 週の月のカレンダー、GPU の高い使用率、Roboto + Noto Sans JP、0 時またぎ、スリープからの復帰、夏時間の自動調整を切った PC、GPU のない PC、通信なしの天気。
- **機材・権限**: 時刻と時間帯の変更は、所有者の同意があるときだけ行い、終わったら「時刻を自動的に設定する」を戻す。同意がなければ、0 時を実際に待つ。
- **操作**（操作＋目視）: 1) 5 つと、水分補給、ポモドーロを小（120×48）、既定、大（480×480）にし、倍率、明暗、書体を変えて見る。CPU は幅 152〜216 で、負荷が 9% 以下から 100% まで変わる間も見る。高さ 48 のボタンの下端を押す。2) 時計に都市を 2 つ入れ、時差を確かめる。3) カレンダーで前月と翌月へ移り、今月へ戻る。4) 時計、カレンダー、天気を出したまま 23:59 から 0:01 まで見る。5) 出したままスリープし、翌日か、天気の取得から 1 時間を過ぎてから復帰する。6) 天気を、都市が未設定、保存した直後、通信を切って 1 時間後と 3 時間後で見る。PC と時差のある都市でも見る。7) 表示中と、最大化した窓で隠れた状態で 60 秒ずつ測る。
- **コマンド**:

  ```powershell
  Get-Date; Get-TimeZone | Select-Object Id, SupportsDaylightSavingTime
  Measure-LuardexIdle -Seconds 60
  ```

- **期待**: 切れと重なりがない。4) は 1 分以内に新しい日になる。5) は復帰から数秒で今の値になる。古い天気には取得した時刻か日付が付き、日ごとの先頭は都市の今日になる。小さい大きさで一部の項目が省かれるのは正しい（260×230 のカレンダーの年月、都市が 2 つの時計の日付など）。CPU の数字の大きさと並びは、値で変わらない。高さ 48 でもボタンが残り、下端を押しても効く（125% と 175% で下端が 1 px 欠けるのは既知）。
- **合否**: 合格 = 1) が全部の組、2)〜6) が 3/3（4) と 5) は各 1 回でよい）。不合格 = 前の日のまま残る、時差が違う、前日の値を今日の値として示す、文字が途中で切れる、隠れた状態で CPU を使い続ける。
- **証跡**: E2 で 1)、E3 で 4)、E1、E4。都市は、利用者の住む場所と関係のないものを使う。
- **復旧**: 時刻、時間帯、倍率、書体、都市を戻す。R2。
- **再現性**: S1。
- **再検証**: V1、HW-W06、CTest `widget-sample`。

### HW-W10 プラグインに渡す情報の許可と見本

- **関連**: [#404](https://github.com/tstyr/Luardex/issues/404)、PR 434（`8e65d1f`）
- **目的**: 止めた情報がプラグインに一切届かず、起動し直しても止まったままで、有効にする前の見本が正しく見えることを確かめる。
- **これまで**: CTest `plugin-host`、`plugin-view`、`config-data`。PC-W の画面（2026-12-27、100%、2 画面、`b05c3f6`）で、止める、戻す、起動し直し、書き出しと読み込み、初期化、見本の全体と切れ方、明暗に合格した。見本の上のクリック、ドラッグ、ホイールも確かめた。
- **未確認**: Windows 11 のすべて。100% と 150% 以外、コントラスト テーマ、ナレーター、設定ファイルが壊れていた場合の画面。
- **機材・権限**: `events` の権限と `preview` を持つ確認用のプラグイン。公開 SDK の雛形から作り、受け取った種類ごとの回数だけを表示し、内容をログやファイルに書かない。開発プロファイル。
- **操作**（操作＋目視）: 1) 有効にする前に「詳しく」を開き、許可の一覧と見本を、明暗、コントラスト テーマ、100・150・200% で見る。2) 権限を 1 つ止めて有効にし、確認の画面の文を見る。3) その情報を起こす（アプリの切り替え、曲の切り替え、テーマの変更、検索欄への入力）。4) プラグインの再起動、本体の起動し直し、設定の書き出しと読み込み、初期化のそれぞれの後に 3) を繰り返す。5) オンに戻す。同じ値のままでも行う。6) 4000 DIP を超える見本を最後まで送る。見本を押し、ドラッグし、ホイールを回す。7) ナレーターで見本を読む。8) 本体を終了し、開発プロファイルの設定の写しを取ってから、HW-A07 の手順で設定を壊して起動する。
- **コマンド**:

  ```powershell
  $from = Get-Date
  Read-LuardexLog -After $from | Select-String '試験の言葉' -SimpleMatch     # 検索欄に打った言葉。何も出ないこと
  Measure-LuardexIdle -Seconds 60
  ```

- **期待**: 止めた情報の回数は 0 のまま。ほかの情報は届く。オンに戻すと今の値だけが 1 回届き、止めていた間の値は届かない。前面のアプリは、Luardex 以外が前に出るまで届かない（既知）。見本は全体が出て、長すぎるときは「続きは表示していません」と出る（切れ目の文字が半分になるのは既知）。見本を押しても何も起きない。設定を読めないときは、プラグインが 1 つも動かない。
- **合否**: 合格 = 1) が全部の組、2)〜8) が 3/3（8) は 1 回でよい）。不合格 = 止めた情報が 1 回でも届く、止めた状態が失われる、止めていた間の値が届く、見本が押せる、描き残しが出る。
- **証跡**: E1、E2 で 1) と 6)、E4。画像とログに、利用者のアプリ名、曲名、検索の言葉を残さない。
- **復旧**: 権限をオンに戻し、確認用のプラグインを無効にする。8) は HW-A07 の復旧。
- **再現性**: S1。3) と 4) は S2。
- **再検証**: V1、HW-G01、CTest `plugin-host`。

### HW-W11 導入済みのプラグインの行とギャラリー

- **関連**: [#404](https://github.com/tstyr/Luardex/issues/404)、[#442](https://github.com/tstyr/Luardex/issues/442)、[#473](https://github.com/tstyr/Luardex/issues/473)、PR 467（`29e3b0c`）、470（`565ba5f`）、477（`ee33997`）。手順 8-12
- **目的**: 設定の「プラグイン」の行から、いまの状態、渡している情報、次の操作が分かり、入力の途中で状態が変わっても文字が消えないことを確かめる。
- **これまで**: CTest `plugin-gallery`、`plugin-view`、`plugin-package`、`plugin-registry`。PC-W の画面（2026-12-27、100%、2 画面）で、ギャラリーは代役の一覧（`b4ee6dc`〜`f879a48`）、行の表示は `21ad91b` と `12c62f2` で合格した。
- **未確認**: Windows 11 のすべて。どの環境でも、125% 以上、コントラスト テーマ、ナレーター、変換候補の一覧が出ている間。個別設定の欄で変換中にプラグインが止まったとき、3 回中 1 回だけ変換が途中で確定した（文字は残った。後の 4 回では再現せず、原因は不明）。**公開先と本番の鍵がないので、`main` のビルドではギャラリーは表示されず、一覧の取得、検索、導入、更新は確かめられない。**
- **機材・権限**: 公式サンプルのビルド（受け取る情報を 2 つ以上宣言するものと、個別設定に文字の欄を持つ「音楽」を含む）。日本語入力。開発プロファイル。
- **操作**（操作＋目視）:
  1) 「導入済み」の行と「詳しく」を、明暗、コントラスト テーマ、100・150・200%、最小の幅で見る。「ギャラリー」の入口が出ないことも見る。
  2) 受け取る情報を 1 つ、次に全部オフにし、オンに戻す。
  3) ウィジェットの個別設定を既定から変えて保存し、Luardex を終了する。プラグインのフォルダーを `plugins` の外へ移して起動し、ウィジェットの場所と設定の行を見る。戻して「再起動」を押す。
  4) 3) をもう一度行い、フォルダーがない間にオフにする。戻してオンにする。
  5) 実行中に `plugin.json` の名前を変え、「再読み込み」を押す。名前を戻し、個別設定を変えて保存する。
  6) 絞り込み欄で日本語を変換している間に、下のコマンドでプラグインを終える。別の回に、確定して絞り込まずに待つ。変換を確定、<kbd>Esc</kbd>、別の欄へ移る、のそれぞれの後に欄を空にする。
  7) 「音楽」の「歌詞（.lrc）のフォルダー（フルパス）」で変換している間に、再開の上限まで 4 回終える。前面のウィンドウも記録する。
- **コマンド**:

  ```powershell
  $folder = "$env:LOCALAPPDATA\DesktopExtension.Dev\plugins\*"
  Get-Process | Where-Object Path -like $folder | Select-Object Id, ProcessName      # 終える相手の PID を確かめる
  Start-Sleep 8; Stop-Process -Id <PID> -Force                                       # 待つ間に設定へ戻り、変換を始める
  ```

- **期待**: オフにした情報は「オフで渡していない」と分かれて出る。3) は起動時に何も実行せず、ウィジェットの場所と行に「見つかりません」と出る。戻すと、保存した設定と名前で、同じ場所に描く。4) はオフで行とウィジェットが消え、オンにすると確認の後に同じ場所へ戻る。5) は動いたまま、保存した設定の表示が変わらない。6) と 7) は、打った文字、変換、フォーカスが残り、同じ行に「実行中」と「実行していません」が並ばない。空の絞り込み欄には「名前か ID の一部」が戻る。
- **合否**: 合格 = 1) が全部の組、2)〜7) が 3/3。不合格 = 文字か変換が消える、既定の設定で描く、配置が失われる、見つからないプラグインが動く、行が切れる。同じ ID のフォルダーが 2 つあるときにウィジェットが「見つかりません」と出すこと、ページを作り直すまで「停止」「再起動」の並びと「異常 N 回」の行が古いことは既知。
- **証跡**: E2 で 1) の全部の組、E3 で 6) と 7)、E1（`plugins.log` も）。
- **復旧**: フォルダーと `plugin.json` の名前を戻し、確認用のプラグインを無効にする。R5。
- **再現性**: S1。7) は S2。日本語入力の名前と版を書く。
- **再検証**: V1、HW-G01、HW-W04、CTest `plugin-gallery`。公開先と鍵ができたら、ギャラリーの検索、導入、更新、取得の失敗を新しい項目にする。

### HW-W12 プラグインの作者向けの道具

- **関連**: [#446](https://github.com/tstyr/Luardex/issues/446)、PR 468（`9c02a08`）、469（`750e53e`）
- **目的**: 初めての人が、文書だけで雛形からプラグインを作り、誤りの直し方がエラーから分かることを確かめる。
- **これまで**: CTest `plugin-authoring` と CI の SDK の外部ビルド。PC-W で 4 つの雛形の作成、導入、パッケージ作り。
- **未確認**: Windows 11 のすべて。本体の設定に出る、エラー文の見え方。
- **機材・権限**: ビルドの環境（P2）。開発プロファイル。
- **操作**（コマンド＋目視）: 1) [プラグイン開発](../plugin-development.md)の手順だけで、4 つの雛形を作り、ビルドし、検査し、導入する。2) `plugin.json` の値の型、範囲、項目の名前を 1 つずつ誤らせ、`LuardexPluginTool validate` と設定の行を見る。3) プラグインの標準出力に余分な 1 行を書かせ、`test` を行う。4) ウィジェットの雛形のカウンターを進め、本体を起動し直す。
- **コマンド**: 文書に書かれたもの。
- **期待**: 文書にない操作が要らない。エラーは項目の名前と許される値を示す。3) は余分な出力だと分かる。カウンターの値が残る。
- **合否**: 合格 = 4 つの雛形が動き、2)〜4) が 3/3。不合格 = 手順どおりで止まる、理由が分からない、設定の行で文が切れて直し方が読めない。
- **証跡**: E4 で道具の出力、E2 で設定の行。ローカルのパスを伏せる。
- **復旧**: 作ったプラグインを無効にし、フォルダーを消す。
- **再現性**: S1。
- **再検証**: V1、CTest `plugin-authoring`。

## 7. 過去の合格の扱い

[要求・検証台帳](../requirements.md)の F01〜F20 のうち、F08 を除く 19 件には Windows 11 の記録があります。ただし、大半は alpha.2〜alpha.4（2026-12-16〜17、26300、150%、120 Hz、1 画面）と 2026-12-22 のもので、その後に作り直されています。**いまの版の合格としては使えません。**

| 要求 | 前の記録 | いま確かめる項目 |
| --- | --- | --- |
| F01 Explorer との共存 | alpha.2〜4 | HW-A02、A04、B04 |
| F02 可変カプセル | alpha.2〜4 | HW-B03、D04、P03 |
| F03 部品の編集 | alpha.4 の一覧の画像だけ | HW-D04 |
| F04 Dock | alpha.2、2026-12-22 の一部（125%） | HW-A06、B01、B03 |
| F05 Dock の表示 | alpha.2〜3、200 Hz の出入り | HW-B04、P03 |
| F06 メディア | alpha.2〜5 | HW-E01 |
| F07 通知センター | alpha.2〜3、5（作り直す前）。作り直した後は合成した通知だけ | HW-F01、F02、F06 |
| F08 新着通知の演出 | **なし** | HW-F01 |
| F09 壁紙の管理 | alpha.2〜4 | HW-B01、F03 |
| F10 動画の壁紙 | alpha.2〜4（試験用の全画面） | HW-F03、F04 |
| F11 コントロール | alpha.2、2026-12-23 の一部 | HW-D05、E02〜E06 |
| F12 天気 | alpha.2〜5 | HW-F05 |
| F13 監視 | alpha.2〜3 | HW-B01、F04 |
| F14 ランチャーと検索 | alpha.2〜3（作り直す前） | HW-C01〜C05 |
| F15 ウィジェット | alpha.3 の時計だけ | HW-G03、W01 |
| F16 ガラス | alpha.2〜4 | HW-D01、D08 |
| F17 テーマ | alpha.2〜4、2026-12-22 | HW-B01、D01、D03 |
| F18 設定 | alpha.2〜4（作り直す前） | HW-D02 |
| F19 タスクバーの復旧 | alpha.2〜4、2026-12-23 の一部 | HW-A02〜A07 |
| F20 互換性 | alpha.2〜4 | HW-B02、B05、F03、F04 |

2026-12-23 に所有者が確かめた 3 点（位置情報の許可と拒否、電池、画面を開いた直後の終了）は、`66ac8e3` のビルドで、OS のビルド、倍率、Hz の記録がありません。HW-E04、E06、A08 で条件を付けて取り直します。[コントロールセンターの検証](../control-center-validation.md#windows-11-での確認結果)

## 8. Issue との対応

2026-12-25 に開いている、この作業より前からの 37 件と、その後に `main` に入った変更のうち、実機の確認が残る Issue です。1 件を閉じるには、その Issue の完了条件も読み、この表の項目だけで足りるかを確かめます。

| Issue | 項目 | Issue | 項目 |
| --- | --- | --- | --- |
| [#1](https://github.com/tstyr/Luardex/issues/1) 2 台目の PC | A01、U01、U02 | [#265](https://github.com/tstyr/Luardex/issues/265) ランチャーの区分 | C03 |
| [#2](https://github.com/tstyr/Luardex/issues/2) 性能 | A06、P01〜P03、P06 | [#269](https://github.com/tstyr/Luardex/issues/269) 波形 | E01 |
| [#3](https://github.com/tstyr/Luardex/issues/3) DPI と複数画面 | B01、B05 | [#271](https://github.com/tstyr/Luardex/issues/271) プラグイン | G01、G04 |
| [#4](https://github.com/tstyr/Luardex/issues/4) 通知 | F01、F06 | [#273](https://github.com/tstyr/Luardex/issues/273) ランチャーの動き | C01、C02、P03 |
| [#5](https://github.com/tstyr/Luardex/issues/5) ゲームと電源 | F01、F03、F04 | [#278](https://github.com/tstyr/Luardex/issues/278) アプリ音量 | E02 |
| [#6](https://github.com/tstyr/Luardex/issues/6) 復旧 | A02〜A06 | [#281](https://github.com/tstyr/Luardex/issues/281) Wi-Fi | E04 |
| [#8](https://github.com/tstyr/Luardex/issues/8) プロファイル | A01 | [#285](https://github.com/tstyr/Luardex/issues/285) 検索 | C04 |
| [#106](https://github.com/tstyr/Luardex/issues/106) 作業領域 | B03、B04 | [#295](https://github.com/tstyr/Luardex/issues/295) Bluetooth | E05 |
| [#107](https://github.com/tstyr/Luardex/issues/107) 常駐アプリ | D06 | [#296](https://github.com/tstyr/Luardex/issues/296) 倍率の変更 | B02、B05 |
| [#142](https://github.com/tstyr/Luardex/issues/142) 検索と入力 | C01、C04 | [#300](https://github.com/tstyr/Luardex/issues/300) ランチャーの配置 | C05 |
| [#149](https://github.com/tstyr/Luardex/issues/149) パネルの動き | D04、P03、P04 | [#307](https://github.com/tstyr/Luardex/issues/307) 見た目 | B01、D04、D08（好みは所有者） |
| [#156](https://github.com/tstyr/Luardex/issues/156) 通知の遅れ | F01、F02 | [#311](https://github.com/tstyr/Luardex/issues/311) 音声出力 | E03 |
| [#187](https://github.com/tstyr/Luardex/issues/187) 書体 | D03 | [#314](https://github.com/tstyr/Luardex/issues/314) コントロールセンター | D05、E06 |
| [#191](https://github.com/tstyr/Luardex/issues/191) アプリの一覧 | C03 | [#340](https://github.com/tstyr/Luardex/issues/340) 全画面のランチャー | C02、C03、D07、P02 |
| [#220](https://github.com/tstyr/Luardex/issues/220) クイックアクション | D05 | [#341](https://github.com/tstyr/Luardex/issues/341) 設定 | B01、D02、D07 |
| [#241](https://github.com/tstyr/Luardex/issues/241) プラグインのパネル | B01、F04、G02、G05 | [#346](https://github.com/tstyr/Luardex/issues/346) 検索欄と設定の見た目 | C01、D01、D02、D08 |
| [#251](https://github.com/tstyr/Luardex/issues/251) ウィジェット | B05、D01、F04、G03、G05 | [#393](https://github.com/tstyr/Luardex/issues/393) 揺れるテスト | CI だけ。実機の対象外 |
| [#253](https://github.com/tstyr/Luardex/issues/253) 配布と更新 | U03 | [#394](https://github.com/tstyr/Luardex/issues/394) 増えるメモリ | P05 |
| [#257](https://github.com/tstyr/Luardex/issues/257) ランチャーの窓 | B05、C05 | [#398](https://github.com/tstyr/Luardex/issues/398) 配置の編集 | W01 |
| [#399](https://github.com/tstyr/Luardex/issues/399) プラグインの画面の部品 | W02 | [#402](https://github.com/tstyr/Luardex/issues/402) 自動再開と保護 | W04 |
| [#403](https://github.com/tstyr/Luardex/issues/403) 隠れたウィジェット | W06 | [#406](https://github.com/tstyr/Luardex/issues/406) ファイル検索 | W05 |
| [#405](https://github.com/tstyr/Luardex/issues/405) 音楽 | W07 | [#436](https://github.com/tstyr/Luardex/issues/436) 更新の取り消し | U03（配布元からの更新ができるまで実行できない） |
| [#407](https://github.com/tstyr/Luardex/issues/407) 標準ウィジェット | W09 | [#408](https://github.com/tstyr/Luardex/issues/408) メモ、やること、GitHub | W08 |
| [#404](https://github.com/tstyr/Luardex/issues/404) 許可と見本、ギャラリー | W10、W11 | [#445](https://github.com/tstyr/Luardex/issues/445) ウィジェットの大きさ | W02、W04、W09 |
| [#437](https://github.com/tstyr/Luardex/issues/437) 曲名の遅れ | W07 | [#439](https://github.com/tstyr/Luardex/issues/439) パネルの最後の文字 | W02 |
| [#415](https://github.com/tstyr/Luardex/issues/415)、[#416](https://github.com/tstyr/Luardex/issues/416) 通知センター | F06 | [#417](https://github.com/tstyr/Luardex/issues/417) 新着のまとめ | F01 |
| [#432](https://github.com/tstyr/Luardex/issues/432) プラグインのデータの保存先 | G06 | [#442](https://github.com/tstyr/Luardex/issues/442) 名前と説明の記号 | W11 |
| [#446](https://github.com/tstyr/Luardex/issues/446) 作者向けの道具 | W12 | [#471](https://github.com/tstyr/Luardex/issues/471) 天気の都市 | F05 |
| [#473](https://github.com/tstyr/Luardex/issues/473) 状態の表示 | W04、W11 | | |

Issue のない、マージ済みで実機が未確認の変更は、各項目の「関連」に PR とコミットで書いています。見た目の好みと公開ライセンス（[PR 294](https://github.com/tstyr/Luardex/pull/294)）は所有者の判断で、この検証では決めません。

## 9. 報告

1. 1 項目が終わるたびに記録します。`-Evidence` は証跡フォルダーの中の名前です。`pass` は、Windows 11 で、全部の試行が成功し、証跡があるときだけ書けます。

   ```powershell
   Write-HardwareResult -Id HW-A03 -Result pass -Attempts 10/10 -Seen '強制終了から 0.6〜1.4 秒で戻る' -Evidence HW-A03.json,HW-A03.log -Conditions '150%、120 Hz、1 画面'
   Write-HardwareResult -Id HW-B05 -Result blocked -Attempts 0/1 -Seen '2 枚目の画面がない'
   ```

2. 区切りのよいところで表を書き出します。記録のない項目は「未実施」になります。

   ```powershell
   Export-HardwareReport docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md
   ```

3. `report.md` と `environment-<日時>.json` を読み直し、個人の情報がないことを確かめてから、新しい Issue に貼ります。画像と録画は、共有してよいものだけを添えます。
4. 不合格は 1 件ずつ Issue にします。題名は `[実機] HW-B04 最大化したウィンドウが Dock の下に入る` のようにし、コミット、環境、操作、期待、結果、`成功/試行`、証跡、試した復旧を書きます。同じ内容の Issue があれば、そこへ足します。
5. 合格した項目は、[要求・検証台帳](../requirements.md)の該当行に、版、OS のビルド、倍率、Hz、日付を添えて反映します。1 つの PR に、同じ日の結果をまとめてかまいません。
6. 途中で終えるときは、最後の項目、残りの項目、戻していない Windows の設定、起動したままのものを書きます。[引き継ぎ手順](../melo-handoff.md)
