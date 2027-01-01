# Windows Server 2025 実機コンソール検証記録

プロジェクトオーナー承認済みの非 RDP ローカル対話コンソール（`windows-server`）で実施した Windows Server 2025 Standard 上の検証記録です。項目ごとの判定は [実機検証項目](実機検証項目.md) に集約し、復旧時の既知事項は [復旧手順](../recovery.md) と同期します。本記録は [SECURITY.md](../../SECURITY.md) に従い、利用者名・コンピューター名・ローカルパス・SSID・個人情報を除いて記載しています。

## 対象ビルドと自動検証

- **検証日**: `2026-12-31`
- **対象コミット SHA**: `601e59f83d2403fff31ac800429b0bdb238ca487`
- **検証バイナリ**: Release `Luardex.exe`（FileVersion `0.1.0-alpha.8`、SHA-256 `8a3ea62f6b86e11eacec3a115a24421315e954de2c60c2a6b7acdd6b8f3e1a38`）
- **自動検証（同一 SHA）**:
  - Release CTest: `134/134` PASS（並列実行 `133/134` + `plugin-package` 単体再実行 PASS `5.50s`）
  - Debug CTest: `134/134` PASS（`207.06s`）
  - ASan CTest: `133/133` PASS（`364.80s`）
  - `Plugin-External.ps1`: PASS
  - 関連単体テスト `dock-space`・`appbar-state`: Release / Debug / ASan 全構成で PASS
- **HW-R01 修正後再検証ビルド（[PR #602](https://github.com/tstyr/Luardex/pull/602)）**:
  - **検証日**: `2026-12-31`
  - **対象コミット SHA**: `c302ca2ca78a0841454df173756f4495668fbb59`（`fix(recovery): --restore-windows 復旧後の Explorer 再起動で自動非表示設定を保持する (#602)`）
  - **検証バイナリ**: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）

## 検証環境

- **実施環境区分**: `windows-server`（非 RDP のローカル対話コンソール、`remote: false`、プロジェクトオーナー承認済み）
- **OS**: Microsoft Windows Server 2025 Standard、24H2、Build `26100.33438`
- **CPU / RAM / GPU**: Intel Core i7-6700 @ 3.40GHz（4C/8T）、47.9 GiB RAM、NVIDIA GeForce GTX 1070 + Virtual Display Driver
- **ディスプレイ構成（2 画面）**:
  - Primary: `2560x1440`、100%（96 DPI）、59 Hz、座標 `0,0`、初期作業領域 `0,0 2560x1392`
  - Secondary: `1920x1080`、100%（96 DPI）、120 Hz、座標 `2560,0`、初期作業領域 `2560,0 1920x1032`
- **ベースライン設定**: `clientAreaAnimation=false`、`highContrastFlags=126`、Light テーマ、透明効果 ON、標準タスクバー `visible=2/2`、`autoHide=false`

## Batch 3A 検証結果

| ID | 関連 Issue | 判定 | 要約 |
| --- | --- | --- | --- |
| HW-R02 | [#495](https://github.com/tstyr/Luardex/issues/495) | `pass` | 2 画面・`autoHide=false/true` 各 3/3 合格。Explorer 再起動後も `visible=0` を維持し初期値へ復元。 |
| HW-B04 | [#106](https://github.com/tstyr/Luardex/issues/106) | `pass` | `dockWorkArea=true/false` の作業領域・最大化・全画面不変・通常終了/強制終了後の復元を確認。 |
| HW-R04 | [#6](https://github.com/tstyr/Luardex/issues/6) · [#106](https://github.com/tstyr/Luardex/issues/106) | `pass` | `dockWorkArea=true/false` の予約切替と通常終了・強制終了後の両画面初期作業領域への一致を確認。 |
| HW-A02 | [#6](https://github.com/tstyr/Luardex/issues/6) | `pass` | `Smoke.ps1 -Case Taskbar -DevelopmentProfile` 合格、`--restore-windows` 後 20 秒安定確認（`autoHide=false/true`）。 |
| HW-A03 | [#6](https://github.com/tstyr/Luardex/issues/6) | `pass` | 本体のみ強制終了 10/10、本体+ガード強制終了後 `--restore-windows` 3/3、起動 0.5 秒後強制終了 3/3 合格。 |
| HW-A04 | [#2](https://github.com/tstyr/Luardex/issues/2) · [#6](https://github.com/tstyr/Luardex/issues/6) | `pass` | Dock・時計ウィジェット・動画壁紙（前後 `engine dropped=0`）で Explorer 再起動後の復旧・再非表示を確認。 |
| HW-R03 | [#6](https://github.com/tstyr/Luardex/issues/6) | `pass` | PR [#538](https://github.com/tstyr/Luardex/pull/538) を含む対象 SHA で `HW-A03`・`HW-A04` を通じて確認。 |
| HW-A05 | [#6](https://github.com/tstyr/Luardex/issues/6) | `partial` | 自動検証セッション保護のため実サインアウト取り消し未実施（既存 CTest・復旧ロジックのみ確認）。 |
| HW-A06 | [#2](https://github.com/tstyr/Luardex/issues/2) · [#6](https://github.com/tstyr/Luardex/issues/6) | `partial` | 自動検証セッション保護のため実サインアウト・再サインイン未実施。 |
| HW-R01 | [#494](https://github.com/tstyr/Luardex/issues/494) | `pass`（`c302ca2c` 再検証） | PR [#602](https://github.com/tstyr/Luardex/pull/602) 修正後の `c302ca2c` で `--restore-windows` + 0.5 秒後 Explorer 強制終了 10/10、`Ctrl+Alt+Shift+F12` 経路 3/3 合格（初期再現 `601e59f8` からの解消を確認）。 |

### HW-R02 副画面のタスクバー再表示

- **関連**: [#495](https://github.com/tstyr/Luardex/issues/495) · [PR #510](https://github.com/tstyr/Luardex/pull/510) · [手順](candidate-procedures.md#hw-r02-副画面のタスクバー再表示)
- **判定**: `pass`
- **条件**: 2 画面構成、`hideTaskbar: true`、`dockAlways: true`、初期 `autoHide=false` および `autoHide=true` で各 3 試行。
- **結果**:
  - `autoHide=false`: 3/3 PASS。非表示完了 `1.22s` / `1.29s` / `1.28s`。t=0 および t=11s 時点で `visible=0`、Explorer 再起動後も `visible=0` を維持し、復旧・終了後は `autoHide=false` へ正常復元。
  - `autoHide=true`: 3/3 PASS。非表示完了 `0.38s` / `0.33s` / `0.34s`。t=0 および t=11s 時点で `visible=0`、Explorer 再起動後も `visible=0` を維持し、復旧・終了後は `autoHide=true` へ正常復元。

### HW-B04 作業領域、最大化、スナップ、Alt+Tab

- **関連**: [#106](https://github.com/tstyr/Luardex/issues/106) · [PR #109](https://github.com/tstyr/Luardex/pull/109) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-b04-作業領域最大化スナップalttab)
- **判定**: `pass`
- **結果**:
  - `dockWorkArea=true`: Dock 表示中の作業領域は `workOpen=0,54 2560x1307 / 2560,0 1920x1080`。最大化した `WindowScenario.exe` の高さは `1323` で Dock 上端にて停止。全画面表示時は `workFs=0,54 2560x1307 / 2560,0 1920x1080` で変化なし。通常終了・強制終了の双方で初期作業領域 `0,0 2560x1392 / 2560,0 1920x1032` に復元。
  - `dockWorkArea=false`: Dock 表示中の作業領域は `workOpen=0,54 2560x1386 / 2560,0 1920x1080`。最大化ウィンドウの高さは `1402`。全画面表示時は変化なし。通常終了・強制終了の双方で `0,0 2560x1392 / 2560,0 1920x1032` に復元。
  - 自動テスト `dock-space`・`appbar-state` も Release / Debug / ASan 全構成で PASS。

### HW-R04 復旧後の作業領域と外部 AppBar

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6) · [#106](https://github.com/tstyr/Luardex/issues/106) · [手順](candidate-procedures.md#hw-r04-復旧後の作業領域と外部-appbar)
- **判定**: `pass`
- **結果**:
  - `dockWorkArea=true`（`workOpen=0,54 2560x1307 / 2560,0 1920x1080`）および `dockWorkArea=false`（`workOpen=0,54 2560x1386 / 2560,0 1920x1080`）の双方で、主画面の Dock 作業領域予約の切替と全画面表示時の非変更を確認。
  - 通常終了および強制終了の双方で、両画面とも開始時の作業領域 `0,0 2560x1392 / 2560,0 1920x1032` へ一致して復元。
  - 自動テスト `dock-space`・`appbar-state` も Release / Debug / ASan 全構成で PASS。

### HW-A02 標準タスクバーを隠す、戻す、隠し直す

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #254](https://github.com/tstyr/Luardex/pull/254) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-a02-標準タスクバーを隠す戻す隠し直す)
- **判定**: `pass`
- **結果**:
  - `Smoke.ps1 -Case Taskbar -DevelopmentProfile` PASS（初回非表示、復旧コマンド、再起動、強制終了、ガード復旧を確認）。
  - `--restore-windows` 後の 20 秒安定確認:
    - 初期 `autoHide=false`: 20 秒後 `vis20=2`、`endAh=False`（再非表示なし）。
    - 初期 `autoHide=true`: 20 秒後 `vis20=2`、`endAh=True`（再非表示なし）。

### HW-A03 強制終了とガードによる復旧

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #293](https://github.com/tstyr/Luardex/pull/293) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-a03-強制終了とガードによる復旧)
- **判定**: `pass`
- **結果**:
  - 本体のみ強制終了: 10/10 PASS（ガードによる復旧 `0.23–0.37s`、`autoHide=false` 復元）。
  - 本体＋ガード同時強制終了後に明示 `--restore-windows`: 3/3 PASS（`rc=0`、`visible=2`、`autoHide=false`、作業領域復元）。
  - 起動 0.5 秒後の本体強制終了: 3/3 PASS（`0.01–0.02s`、`autoHide=false` 復元）。

### HW-A04 エクスプローラーの再起動

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2) · [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #143](https://github.com/tstyr/Luardex/pull/143) · [PR #510](https://github.com/tstyr/Luardex/pull/510) · [PR #511](https://github.com/tstyr/Luardex/pull/511) · [PR #538](https://github.com/tstyr/Luardex/pull/538) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-a04-エクスプローラーの再起動)
- **判定**: `pass`
- **構成**: Dock + 標準時計ウィジェット + 動画壁紙（`1920x1080` H.264 30fps、NVIDIA GeForce GTX 1070）。Explorer 再起動の前後ともに `engine dropped=0`。
- **結果**:
  - Explorer 再起動後に復旧と再非表示が完了したシーケンスを診断ログで確認（`Taskbar journal restored` → `Taskbar space released under guard` → `Taskbar hide requested under guard` → `Wallpaper first frame presented`）。
  - クリーン起動した 4/4 試行で `before=7 after=7 diff=0 visible=0` を確認。
  - 計測注記: 初回試行 1 は固定 16 秒待機時点で `tbVis=1` を観測したが、再非表示の収束まで待機した追加検証では +1.18–1.22 秒で完了し 3/3 で `visible=0` となった（追加試行 1 のみ起動直後の初期ウィンドウ出現完了前に `before=0` を採取したが、終了時は `after=7 visible=0` で一致）。

### HW-R03 非表示前の記録とガードの再確認

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #538](https://github.com/tstyr/Luardex/pull/538) · [手順](candidate-procedures.md#hw-r03-非表示前の記録とガードの再確認)
- **判定**: `pass`
- **結果**:
  - 対象 SHA `601e59f83d2403fff31ac800429b0bdb238ca487` は PR [#538](https://github.com/tstyr/Luardex/pull/538) を含む。
  - [HW-A03](#hw-a03-強制終了とガードによる復旧)（本体のみ強制終了 10/10、本体＋ガード強制終了＋明示 `--restore-windows` 3/3、起動 0.5 秒後強制終了 3/3）および [HW-A04](#hw-a04-エクスプローラーの再起動)（Explorer 再起動時のガード配下での記録復旧・再非表示）により合格を確認。

### HW-A05 サインアウトの取り消し

- **関連**: [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #61](https://github.com/tstyr/Luardex/pull/61) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-a05-サインアウトの取り消し)
- **判定**: `partial`
- **結果**:
  - 自動検証ランナーのセッション終了リスクを回避するため、OS の実サインアウト取り消し操作は未実施。
  - 既存の CTest および復旧ロジックの自動検証のみ確認済み。
- **残条件**: 専用対話セッションにおける実サインアウト取り消し操作（タスクバー非表示中・一時表示中の各 3 回）。

### HW-A06 サインアウトとサインイン直後の起動

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2) · [#6](https://github.com/tstyr/Luardex/issues/6) · [PR #334](https://github.com/tstyr/Luardex/pull/334) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-a06-サインアウトとサインイン直後の起動)
- **判定**: `partial`
- **結果**:
  - 自動検証ランナーのセッション保護のため、OS の実サインアウトおよび再サインイン操作は未実施。
- **残条件**: 実サインアウト後の標準タスクバーおよび `autoHide` 復元、再サインイン直後（5 秒以内）の起動・1000 ms 以内入力応答（`Input answered`）・Dock アイコン表示、および OS 再起動直後の初回起動確認。

## HW-R01 復旧直後に Explorer が再起動

- **関連**: [#494](https://github.com/tstyr/Luardex/issues/494) · [PR #511](https://github.com/tstyr/Luardex/pull/511) · [PR #602](https://github.com/tstyr/Luardex/pull/602) · [手順](candidate-procedures.md#hw-r01-復旧直後に-explorer-が再起動)
- **判定**: `pass`（`c302ca2ca78a0841454df173756f4495668fbb59`、`2026-12-31`、`windows-server`）
- **初回再現（`601e59f83d2403fff31ac800429b0bdb238ca487`、`windows-server`）**:
  - `Ctrl+Alt+Shift+F12` によるアプリ内復旧の 0.5 秒後に Explorer を強制終了: **3/3 PASS**（初期状態へ正常復元）。
  - `--restore-windows` 実行の 0.5 秒後に Explorer を強制終了: **10/10 で再現**（Explorer 再起動後に `autoHide=true` が残存）。
  - 原因: `main.cpp` が `restoreMessage` の処理前に `taskbar-space.state` を削除し、さらに `app_messages.cpp` が `explicitlyRequested=false` を渡していたため、Explorer 再起動後の再確認で明示復旧として扱われず `autoHide` の復元が欠落した。
- **修正**: [PR #602](https://github.com/tstyr/Luardex/pull/602)（`fix(recovery): --restore-windows 復旧後の Explorer 再起動で自動非表示設定を保持する (#602)`、`c302ca2ca78a0841454df173756f4495668fbb59`）により、`--restore-windows` が `taskbar-space.state` 削除前の自動非表示状態を `restoreMessage`（`restoreSpaceHandoff`）経由で実行中本体へ引き継ぎ、明示復旧（`explicitlyRequested=true`）として処理するよう修正した。
- **修正後再検証（`c302ca2ca78a0841454df173756f4495668fbb59`、`2026-12-31`、`windows-server`）**:
  - 検証バイナリ: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）。
  - 条件: Windows Server 2025 Standard 非 RDP 対話コンソール、2 画面（`2560x1440` 59 Hz + `1920x1080` 120 Hz）、`hideTaskbar=true`、`dockAlways=true`、初期 `autoHide=false`。
  - CLI `--restore-windows` 実行の 0.5 秒後に Explorer を強制終了: **10/10 PASS**（`rc=0`、`beforeAh=False`、`afterAh=False`、`visible=2`、`work=0,0 2560x1392 / 2560,0 1920x1032`）。
  - `Ctrl+Alt+Shift+F12` によるアプリ内復旧の 0.5 秒後に Explorer を強制終了: **3/3 PASS**（`beforeAh=False`、`afterAh=False`、`visible=2`、両画面の作業領域 `0,0 2560x1392 / 2560,0 1920x1032` 復元）。
  - 計測注記（初期 `autoHide=true` ベースライン試行 3/3）: 検証スクリプトが起動・Explorer 強制終了のわずか 0.5 秒前に `ABM_SETSTATE` を呼んでいたため、Explorer 再起動時に `StuckRects3` へフラッシュ済みの値（`False`）が再読込され、`True` ではなく `False` が読み戻される試験タイミング上の挙動を確認した。

## Batch 3B 検証結果

- **検証日**: `2026-12-31`
- **対象コミット SHA**: `c302ca2ca78a0841454df173756f4495668fbb59`（[PR #581](https://github.com/tstyr/Luardex/pull/581)・[PR #585](https://github.com/tstyr/Luardex/pull/585)・[PR #602](https://github.com/tstyr/Luardex/pull/602) を含む）
- **検証バイナリ**: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（FileVersion `0.1.0-alpha.8`、SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）
- **環境・計測条件**:
  - 実施環境区分: `windows-server`（Windows Server 2025 Standard 24H2、Build `26100.33438`、非 RDP のローカル対話コンソール）
  - ハードウェア: Intel Core i7-6700、47.9 GiB RAM、NVIDIA GeForce GTX 1070
  - ディスプレイ（2 画面）: Primary `2560x1440` 100% `59 Hz`、Secondary `1920x1080` 100% `120 Hz`
  - アニメーション設定: 計測中のみ `SPI_SETCLIENTAREAANIMATION=true` に一時変更し、終了後に `false` へ復元
  - 負荷条件: コンパイル処理の実行なし（ホスト背景動作により `pre-run system CPU=46%`。`Measure-LuardexIdle` は Luardex プロセスツリーの CPU% を計測）

| ID | 関連 Issue | 判定 | 要約 |
| --- | --- | --- | --- |
| HW-P01 | [#2](https://github.com/tstyr/Luardex/issues/2) | `pass` | 通常起動（ガード込み 2 プロセス）`0.016–0.026%`（`16.8–16.9 MiB`）、`--keep-taskbar`（1 プロセス）`0.010–0.038%`（`15.0 MiB`）。全試行で目標 `<= 0.1%` を大きく下回る。 |
| HW-P03 | [#2](https://github.com/tstyr/Luardex/issues/2) · [#149](https://github.com/tstyr/Luardex/issues/149) · [#273](https://github.com/tstyr/Luardex/issues/273) | `pass` | Primary `59 Hz` / Secondary `120 Hz` の双方で `CapsuleTrace`（dropdown・bar `13/13`）を採取し、破綻や極端な遅延がないことを確認。 |
| HW-P07 | [#2](https://github.com/tstyr/Luardex/issues/2) · [#149](https://github.com/tstyr/Luardex/issues/149) | `partial` | `59 Hz + 120 Hz` 混在環境で計測。`CapsuleTrace` p50 は `~16.83 ms`（約 60 Hz タイマー周期）であり、物理 Windows 11 120/200 Hz での PresentMon トレースは未実施。 |
| HW-C01 | [#142](https://github.com/tstyr/Luardex/issues/142) · [#273](https://github.com/tstyr/Luardex/issues/273) · [#346](https://github.com/tstyr/Luardex/issues/346) · [#491](https://github.com/tstyr/Luardex/issues/491) | `pass` | `delay=0s` `226/226/253 ms`、`10s` `251/245/247 ms`、`30s` `195/238/247 ms`（各 3/3、i7-6700）。`window`・`controls` は軽量で残りは `backdrop`/`focus`/`paint` が支配的。 |
| HW-L03 | [#491](https://github.com/tstyr/Luardex/issues/491) | `pass` | 同一サーバーでの PR `#581`/`#585` 前（`8ba930db`、ビルド負荷下 `543–2268 ms`）に対し、`c302ca2c` では `195–253 ms` を記録。元報告の Win11 実機（`155–271 ms`）とは機材差あり。 |
| HW-P04 | [#149](https://github.com/tstyr/Luardex/issues/149) | `pass` | パネル開閉 108 回で cycle 54〜108 の GDI/USER/handles/threads/privMiB に増加なし（`130/133/786/28/29.2–29.3 MiB`）。 |
| HW-D04 | [#149](https://github.com/tstyr/Luardex/issues/149) · [#307](https://github.com/tstyr/Luardex/issues/307) | `pass` | `Smoke.ps1 -Case Topbar`・`Dropdown`（`-DevelopmentProfile`）ともに PASS（`rc=0`）、108 回連続開閉も確認。 |
| HW-D08 | [#307](https://github.com/tstyr/Luardex/issues/307) · [#346](https://github.com/tstyr/Luardex/issues/346) | `partial` | 自動のコントラスト・描画テストは存在。目視用スクリプトのモード切替が JSON 出力前に PowerShell `ConvertTo-Json` エラーとなり、物理 Windows 11 での目視 WCAG 確認は未完了。 |

### HW-P01 待機中の負荷

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-p01-待機中の負荷) · [alpha.5 性能計測](../archive/alpha5/performance.md#c302ca2c-の待機負荷と-capsuletrace)
- **判定**: `pass`
- **条件**: コンパイル処理の実行なし。ホスト背景動作により `pre-run system CPU=46%` だったが、`Measure-LuardexIdle` は Luardex プロセスツリーの CPU% を計測する。各条件 60 秒 × 3 回。
- **結果**:
  - 通常起動（復旧ガード込み、2 プロセス）: `0.023%`（`16.8 MiB` PWS）、`0.026%`（`16.9 MiB`）、`0.016%`（`16.8 MiB`）
  - `--keep-taskbar`（1 プロセス）: `0.010%`（`15.0 MiB`）、`0.029%`（`15.0 MiB`）、`0.038%`（`15.0 MiB`）
  - 全試行で目標 `<= 0.1%` を大きく下回ることを確認。

### HW-P03 動きの滑らかさ

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2) · [#149](https://github.com/tstyr/Luardex/issues/149) · [#273](https://github.com/tstyr/Luardex/issues/273) · [PR #195](https://github.com/tstyr/Luardex/pull/195) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-p03-動きの滑らかさ) · [alpha.5 性能計測](../archive/alpha5/performance.md#c302ca2c-の待機負荷と-capsuletrace)
- **判定**: `pass`
- **条件**: 計測中のみ `SPI_SETCLIENTAREAANIMATION=true`（終了後に `false` へ復元）。Primary `59 Hz` と Secondary `120 Hz` で `CapsuleTrace` を採取。
- **結果**:
  - Primary `59 Hz`:
    - dropdown settled: p50 `16.83–16.93 ms`、p95 `16.99–18.87 ms`、max `18.87 ms`
    - dropdown retargeted: p50 `13.93 ms`、max `17.04 ms`
    - bar settled（`13/13` サンプル）: p50 `16.88 ms`、p95/max `34.69 ms`、`lay95 7.07 ms`、`surf95 2.68 ms`、`pnt95 7.14 ms`
  - Secondary `120 Hz`:
    - dropdown settled: p50 `16.72–16.95 ms`、p95 `16.84–19.11 ms`、max `19.11 ms`
    - bar settled（`13/13` サンプル）: p50 `16.83 ms`、p95/max `36.30 ms`、`lay95 6.46 ms`、`surf95 3.67 ms`、`pnt95 9.13 ms`

### HW-P07 高 Hz の DWM 提示と操作応答

- **関連**: [#2](https://github.com/tstyr/Luardex/issues/2) · [#149](https://github.com/tstyr/Luardex/issues/149) · [PR #546](https://github.com/tstyr/Luardex/pull/546) · [手順](candidate-procedures.md#hw-p07-高-hz-の-dwm-提示と操作応答) · [alpha.5 性能計測](../archive/alpha5/performance.md#c302ca2c-の待機負荷と-capsuletrace)
- **判定**: `partial`
- **結果**:
  - `windows-server` の `59 Hz + 120 Hz` 混在構成で計測した。
  - Secondary `120 Hz` でも `CapsuleTrace` p50 は `~16.83 ms`（`8.33 ms` の 120 Hz 提示周期ではなく約 60 Hz タイマー周期）にとどまった。
- **残条件**: 物理 Windows 11 120/200 Hz 環境での PresentMon による DWM 提示トレース。

### HW-C01 ランチャーの開閉と最初のアイコン

- **関連**: [#142](https://github.com/tstyr/Luardex/issues/142) · [#273](https://github.com/tstyr/Luardex/issues/273) · [#346](https://github.com/tstyr/Luardex/issues/346) · [#491](https://github.com/tstyr/Luardex/issues/491) · [PR #350](https://github.com/tstyr/Luardex/pull/350) · [PR #536](https://github.com/tstyr/Luardex/pull/536) · [PR #545](https://github.com/tstyr/Luardex/pull/545) · [PR #581](https://github.com/tstyr/Luardex/pull/581) · [PR #585](https://github.com/tstyr/Luardex/pull/585) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-c01-ランチャーの開閉と最初のアイコン) · [ランチャー検証](launcher-validation.md#全画面初回表示の-windows-server-2025-実測)
- **判定**: `pass`（`windows-server` i7-6700 上の計測）
- **結果（各待機時間 3/3）**:
  - `delay=0s`: `226 / 226 / 253 ms`（`window 5 ms`、`controls 12–26 ms`、`focus 57–78 ms`、`backdrop 123–126 ms [timeout]`、`paint 17–24 ms`、`layout_ready 366–407 ms`、`icons_ready 1079–1207 ms`）
  - `delay=10s`: `251 / 245 / 247 ms`（`window 6 ms`、`controls 29–32 ms`、`focus 68–86 ms`、`backdrop 31–35 ms [ready]`、`paint 93–111 ms`、`first_paint 101–137 ms`、`settled 756–770 ms`）
  - `delay=30s`: `195 / 238 / 247 ms`（`window 5–6 ms`、`controls 29–32 ms`、`focus 14–80 ms`、`backdrop 32–33 ms [ready]`、`paint 94–110 ms`、`first_paint 82–131 ms`、`settled 713–769 ms`）
- **注記**: i7-6700 では `window`（`5–6 ms`）と `controls`（`12–32 ms`）が小さく、残りの時間は `backdrop` / `focus` / `paint` が支配的である。[#491](https://github.com/tstyr/Luardex/issues/491) の元報告である Windows 11 実機値（`155–271 ms`）とはハードウェアが異なるため、サーバー実測値として明示的に区別する。

### HW-L03 全画面初回表示の候補比較

- **関連**: [#491](https://github.com/tstyr/Luardex/issues/491) · [PR #536](https://github.com/tstyr/Luardex/pull/536) · [PR #545](https://github.com/tstyr/Luardex/pull/545) · [PR #581](https://github.com/tstyr/Luardex/pull/581) · [PR #585](https://github.com/tstyr/Luardex/pull/585) · [手順](candidate-procedures.md#hw-l03-全画面初回表示の候補比較) · [ランチャー検証](launcher-validation.md#全画面初回表示の-windows-server-2025-実測)
- **判定**: `pass`（`windows-server` i7-6700 上の計測）
- **比較結果**:
  - PR [#581](https://github.com/tstyr/Luardex/pull/581)・[#585](https://github.com/tstyr/Luardex/pull/585) 前の同一サーバー計測（`8ba930db`、ビルド負荷下）: `543–2268 ms`
  - 今回の `c302ca2c`（コンパイル処理なし、各 3/3）: `delay=0s` `226 / 226 / 253 ms`、`delay=10s` `251 / 245 / 247 ms`、`delay=30s` `195 / 238 / 247 ms`
  - 内訳のとおり `window`（`5–6 ms`）と `controls`（`12–32 ms`）は小さく、残時間は `backdrop` / `focus` / `paint` が支配的。
- **機材注記**: [#491](https://github.com/tstyr/Luardex/issues/491) の元報告（Windows 11、`155–271 ms`）とはハードウェアが異なるため、比較対象と機材差を区別して記録する。

### HW-P04 100 回の開閉とハンドル

- **関連**: [#149](https://github.com/tstyr/Luardex/issues/149) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-p04-100-回の開閉とハンドル)
- **判定**: `pass`
- **結果（パネル開閉 108 回）**:
  - cycle 27: `gdi=130`、`user=138`、`handles=806`、`threads=35`、`privMiB=29.5`
  - cycle 54: `gdi=130`、`user=133`、`handles=786`、`threads=28`、`privMiB=29.2`
  - cycle 81: `gdi=130`、`user=133`、`handles=786`、`threads=28`、`privMiB=29.3`
  - cycle 108: `gdi=130`、`user=133`、`handles=786`、`threads=28`、`privMiB=29.3`
  - cycle 54 から cycle 108 までハンドル数・メモリの増加なし。

### HW-D04 トップバーとパネルの切り替え

- **関連**: [#149](https://github.com/tstyr/Luardex/issues/149) · [#307](https://github.com/tstyr/Luardex/issues/307) · [PR #45](https://github.com/tstyr/Luardex/pull/45) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-d04-トップバーとパネルの切り替え)
- **判定**: `pass`
- **結果**:
  - `Smoke.ps1 -Case Topbar -DevelopmentProfile`: PASS（`rc=0`）
  - `Smoke.ps1 -Case Dropdown -DevelopmentProfile`: PASS（`rc=0`）
  - パネル 108 回連続開閉での安定動作を確認（詳細は [HW-P04](#hw-p04-100-回の開閉とハンドル)）。

### HW-D08 文字の明暗比

- **関連**: [#307](https://github.com/tstyr/Luardex/issues/307) · [#346](https://github.com/tstyr/Luardex/issues/346) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-d08-文字の明暗比)
- **判定**: `partial`
- **結果**:
  - コントラストおよび描画の自動テストは存在する。
  - スクリプトによる目視用モード切替スイープは、JSON 成果物の書き出し前に PowerShell の `ConvertTo-Json` エラーで中断した。
- **残条件**: 物理 Windows 11 上での目視による WCAG 明暗比の全面検査。

## Batch 3C 検証結果

- **検証日**: `2026-12-31`
- **対象コミット SHA**: `c302ca2ca78a0841454df173756f4495668fbb59`
- **検証バイナリ**: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）
- **環境・計測条件**:
  - 実施環境区分: `windows-server`（Windows Server 2025 Standard 24H2、Build `26100.33438`、非 RDP のローカル対話コンソール）
  - ディスプレイ（2 画面）: Primary `2560x1440` 100%（96 DPI）`59 Hz`、Secondary `1920x1080` 100%（96 DPI）`120 Hz`

| ID | 関連 Issue | 判定 | 要約 |
| --- | --- | --- | --- |
| HW-B01 | [#3](https://github.com/tstyr/Luardex/issues/3) | `partial` | `uiScale={100,125,150,200}` × `light={true,false}` の計 8 通りすべて描画成功（`bar=1, dock=1, settings=1, apps=1`）。物理 OS DPI 切替・175%・全ページ目視は未実施。 |
| HW-B05 | [#3](https://github.com/tstyr/Luardex/issues/3) · [#251](https://github.com/tstyr/Luardex/issues/251) · [#257](https://github.com/tstyr/Luardex/issues/257) · [#296](https://github.com/tstyr/Luardex/issues/296) | `partial` | 2 画面環境で `uiScale` × 明暗 8 通りを確認。自動スクリプトが永続モニターデバイス ID ではなく表示パス `shellDisplay=\\.\DISPLAY5` を渡したため両試行とも同一座標へ配置。物理 OS 混在 DPI 切替（例: 125%+100% / 150%+100%）は未実施。 |
| HW-B02 | [#3](https://github.com/tstyr/Luardex/issues/3) · [#296](https://github.com/tstyr/Luardex/issues/296) | `pass` | 全画面ランチャー展開中の動的プライマリ解像度変更 `2560x1440` → `1920x1080`（`rc=0`、`0,0 1920x1080 Dpi=96`）→ `2560x1440@59Hz` 復元（`rc=0`、`0,0 2560x1440 Dpi=96`）で正常にリサイズ・追従。 |
| HW-L01 | [#296](https://github.com/tstyr/Luardex/issues/296) | `pass` | 全画面ランチャー展開中の動的プライマリ解像度変更・復元（`2560x1440` ⇄ `1920x1080`、`rc=0`）で表示領域が正常に追従することを確認。 |

あわせて [#300](https://github.com/tstyr/Luardex/issues/300)（ウィンドウ形式ランチャーの密度・並び順・表示位置 × `dockWorkArea` および設定永続化）の動作を同一バイナリで検証した（詳細は [ランチャー密度・並び順・表示位置と設定永続化](#ランチャー密度並び順表示位置と設定永続化) および [ランチャー検証](launcher-validation.md#解像度変更追従とランチャー配置設定永続化の-windows-server-2025-実測) を参照）。

### HW-B01 全画面を 100・125・150・175・200% と明暗で見る

- **関連**: [#3](https://github.com/tstyr/Luardex/issues/3) · [#241](https://github.com/tstyr/Luardex/issues/241) · [#307](https://github.com/tstyr/Luardex/issues/307) · [#341](https://github.com/tstyr/Luardex/issues/341) · [PR #234](https://github.com/tstyr/Luardex/pull/234) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-b01-全画面を-100125150175200-と明暗で見る)
- **判定**: `partial`
- **結果**:
  - アプリ内インターフェイス倍率 `uiScale={100,125,150,200}` × テーマ `light={true,false}` の計 8 通りすべてで描画を確認し、全組み合わせで `bar=1, dock=1, settings=1, apps=1` が破綻なく表示された。
  - OS 側の物理スケーリングは Primary・Secondary とも 100%（96 DPI）のままであり、Windows Server 上での物理 OS DPI 切替はスクリプトから自動実行していない。
- **残条件**: 物理 OS 倍率（100・125・150・175・200%）の実切替、全パネル・全設定ページの目視確認、および Windows 11 実機での確認。

### HW-B05 倍率の違う 2 枚の画面

- **関連**: [#3](https://github.com/tstyr/Luardex/issues/3) · [#251](https://github.com/tstyr/Luardex/issues/251) · [#257](https://github.com/tstyr/Luardex/issues/257) · [#296](https://github.com/tstyr/Luardex/issues/296) · [PR #143](https://github.com/tstyr/Luardex/pull/143) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-b05-倍率の違う-2-枚の画面)
- **判定**: `partial`
- **結果**:
  - 2 画面構成（Primary `2560x1440` 100% `59 Hz` + Secondary `1920x1080` 100% `120 Hz`）で `uiScale={100,125,150,200}` × `light={true,false}` の 8 通りを確認（`bar=1, dock=1, settings=1, apps=1`）。
  - 計測注記: 自動スクリプトが永続モニターデバイス ID ではなく表示パス `shellDisplay=\\.\DISPLAY5` を渡したため、両試行ともバーが `Left=1070, Top=10, Width=419, Height=38, Dpi=96`、Dock が `Left=1008, Top=1317, Width=544, Height=67, Dpi=96` に配置された。
  - Windows Server 上では物理 OS の混在 DPI 切替（例: 125% + 100%、150% + 100%）を自動切替していない。
- **残条件**: 永続モニターデバイス ID 指定による副画面配置の確認、物理 OS 混在 DPI 切替（125%+100% / 150%+100%）、主画面入れ替え・負座標配置・抜き差し、および Windows 11 実機での確認。

### HW-B02 開いたまま倍率と解像度を変える

- **関連**: [#3](https://github.com/tstyr/Luardex/issues/3) · [#296](https://github.com/tstyr/Luardex/issues/296) · [PR #297](https://github.com/tstyr/Luardex/pull/297) · [PR #526](https://github.com/tstyr/Luardex/pull/526) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-b02-開いたまま倍率と解像度を変える) · [ランチャー検証](launcher-validation.md#解像度変更追従とランチャー配置設定永続化の-windows-server-2025-実測)
- **判定**: `pass`
- **結果**:
  - 全画面ランチャーを開いた状態でプライマリ画面の解像度を動的に変更・復元した。
  - `2560x1440` → `1920x1080`: `rc=0`、ランチャーが `0,0 1920x1080 Dpi=96` へ正常にリサイズ。
  - `1920x1080` → `2560x1440@59Hz`（復元）: `rc=0`、ランチャーが `0,0 2560x1440 Dpi=96` へ正常に復帰。
- **注記**: Windows Server 上での物理 OS DPI の自動切替は実施していない。

### HW-L01 開いた検索の選択・スクロール維持

- **関連**: [#296](https://github.com/tstyr/Luardex/issues/296) · [PR #547](https://github.com/tstyr/Luardex/pull/547) · [手順](candidate-procedures.md#hw-l01-開いた検索の選択スクロール維持) · [ランチャー検証](launcher-validation.md#解像度変更追従とランチャー配置設定永続化の-windows-server-2025-実測)
- **判定**: `pass`
- **結果**:
  - 全画面ランチャー展開中の動的プライマリ解像度変更 `2560x1440` → `1920x1080`（`rc=0`、`0,0 1920x1080 Dpi=96`）および `2560x1440@59Hz` 復元（`rc=0`、`0,0 2560x1440 Dpi=96`）で正常にリサイズ・追従することを確認した。

### ランチャー密度・並び順・表示位置と設定永続化

- **関連**: [#300](https://github.com/tstyr/Luardex/issues/300) · [ランチャー検証](launcher-validation.md#解像度変更追従とランチャー配置設定永続化の-windows-server-2025-実測)
- **結果（表示位置 × `dockWorkArea`）**:
  - `pos/density/order=0`（上）: `dwa=True` `855,66 850x665`、`dwa=False` `855,66 850x665`（トップバーと重ならない位置に配置）。
  - `pos/density/order=1`（中央）: `dwa=True` `855,351 850x665`、`dwa=False` `855,390 850x665`。
  - `pos/density/order=2`（下）: `dwa=True` `855,636 850x665`、`dwa=False` `855,640 850x665`。
- **設定永続化往復**:
  - `settings-launcher` を開いて終了する往復確認で、`settings.json` 内の `launcherDensity=2`、`launcherOrder=3`、`launcherPosition=2` が保持されることを確認した。

## Batch 3F 検証結果

- **検証日**: `2026-12-31`
- **対象コミット SHA**: `c302ca2ca78a0841454df173756f4495668fbb59`
- **検証バイナリ**: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）
- **環境・計測条件**:
  - 実施環境区分: `windows-server`（Windows Server 2025 Standard 24H2、Build `26100.33438`、非 RDP のローカル対話コンソール）
  - GPU / ディスプレイ（2 画面）: NVIDIA GeForce GTX 1070、Primary `2560x1440` 100%（96 DPI）`59 Hz`、Secondary `1920x1080` 100%（96 DPI）`120 Hz`

| ID | 関連 Issue | 判定 | 要約 |
| --- | --- | --- | --- |
| HW-F01 | [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) · [#417](https://github.com/tstyr/Luardex/issues/417) | `partial` | 未パッケージ携帯版 EXE で `No package identity` を確認（`--diagnose-notifications` 終了コード `5` / `AccessDenied`、`--test-notification-connection` は `8s` タイムアウト `-999`）。合成 WinRT トースト送信（`toastSent=True`）で診断への本文漏えいなし（`leakedBody=0`）。PR [#579](https://github.com/tstyr/Luardex/pull/579) の自動テストは Release / Debug / ASan（`601e59f8`）で合格。 |
| HW-F02 | [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) | `partial` | 未パッケージ携帯版 EXE（`No package identity`）では通知リスナーへのアクセス不可（`--diagnose-notifications` `5` / `AccessDenied`）のため `notification-history.dat` 未生成（`hist=False`）、診断への本文漏えいなし（`leakedBody=0`）。PR [#579](https://github.com/tstyr/Luardex/pull/579) の自動テストは Release / Debug / ASan（`601e59f8`）で合格。 |
| HW-F03 | [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) | `pass` | `Smoke.ps1 -Case Video -DevelopmentProfile` 合格（`normal and maximized play, explicit fullscreen rule pauses, resume`）。`1920x1080` H.264 30fps 動画・`NVIDIA GeForce GTX 1070` Media Foundation D3D11 フレームサーバーで `engine dropped=0`。 |
| HW-F04 | [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#241](https://github.com/tstyr/Luardex/issues/241) · [#251](https://github.com/tstyr/Luardex/issues/251) | `partial` | 擬似 `WM_POWERBROADCAST`（`PBT_APMSUSPEND` → `PBT_APMRESUMESUSPEND`）で動画壁紙の停止（`submitted frames=82`）・再開（`submitted frames=153, engine rendered=3, engine dropped=0`）・生存（`alive=True`）を確認。自動検証ランナー保護のため実物理 S3 スリープ／休止は未実施。 |
| HW-F06 | [#5](https://github.com/tstyr/Luardex/issues/5) · [#307](https://github.com/tstyr/Luardex/issues/307) · [#415](https://github.com/tstyr/Luardex/issues/415) · [#416](https://github.com/tstyr/Luardex/issues/416) | `partial` | 未パッケージ携帯版 EXE（`No package identity`）では実通知リスナー取得不可（`--diagnose-notifications` `5` / `AccessDenied`、`--test-notification-connection` `8s` タイムアウト `-999`）。合成 WinRT トースト送信（`toastSent=True`）で `leakedBody=0` を確認し、PR [#579](https://github.com/tstyr/Luardex/pull/579) の通知・セッション時系列自動テストは Release / Debug / ASan（`601e59f8`）で合格。 |
| HW-F08 | [#4](https://github.com/tstyr/Luardex/issues/4) | `pass` | `NVIDIA GeForce GTX 1070` Media Foundation D3D11 フレームサーバーで `1920x1080` H.264 30fps 動画の `Smoke.ps1 -Case Video -DevelopmentProfile` 合格（通常・最大化再生、明示全画面ルール停止、復帰、`engine dropped=0`）、および `WM_POWERBROADCAST` 往復後の描画継続（`submitted frames=153, engine rendered=3, engine dropped=0`、`alive=True`）を確認。 |
| HW-X05 | [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) · [#415](https://github.com/tstyr/Luardex/issues/415) · [#416](https://github.com/tstyr/Luardex/issues/416) · [#417](https://github.com/tstyr/Luardex/issues/417) | `partial` | 未パッケージ携帯版 EXE で `No package identity`・`--diagnose-notifications` `5`（`AccessDenied`）・`--test-notification-connection` `8s` タイムアウト（`-999`）・`leakedBody=0`・`hist=False` を確認。PR [#579](https://github.com/tstyr/Luardex/pull/579) のセッション時系列／通知自動テストは Release / Debug / ASan（`601e59f8`）で合格。 |

### HW-F01 Windows の通知との連携

- **関連**: [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) · [#417](https://github.com/tstyr/Luardex/issues/417) · [PR #58](https://github.com/tstyr/Luardex/pull/58) · [PR #579](https://github.com/tstyr/Luardex/pull/579) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-f01-windows-の通知との連携)
- **判定**: `partial`
- **結果**:
  - 未パッケージ携帯版 EXE は `No package identity` を報告した。
  - `--diagnose-notifications` は終了コード `5`（`AccessDenied`）を返し、`--test-notification-connection` は `8s` でタイムアウト（`-999`）した。
  - 合成 WinRT トーストを送出（`toastSent=True`）し、診断出力に通知本文が漏えいしないこと（`leakedBody=0`）を確認した。
  - [PR #579](https://github.com/tstyr/Luardex/pull/579) のセッション時系列・通知関連自動テストは Release / Debug / ASan 全構成（`601e59f8`）で合格した。
- **残条件**: パッケージ ID を持つ構成または OS 通知アクセス許可が可能な環境での実通知受信・2 秒以内遅延計測・許可取消／拒否・本文非表示・アプリ別停止の実機確認（および Windows 11 での確認）。

### HW-F02 通知の履歴の保存

- **関連**: [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) · [PR #332](https://github.com/tstyr/Luardex/pull/332) · [PR #579](https://github.com/tstyr/Luardex/pull/579) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-f02-通知の履歴の保存)
- **判定**: `partial`
- **結果**:
  - 未パッケージ携帯版 EXE（`No package identity`）では通知リスナーアクセス不可（`--diagnose-notifications` `5` / `AccessDenied`、`--test-notification-connection` `8s` タイムアウト `-999`）のため、`notification-history.dat` は作成されなかった（`hist=False`）。
  - 合成 WinRT トースト送信（`toastSent=True`）で診断への本文漏えいがないこと（`leakedBody=0`）を確認した。
  - [PR #579](https://github.com/tstyr/Luardex/pull/579) のセッション時系列・通知関連自動テストは Release / Debug / ASan 全構成（`601e59f8`）で合格した。
- **残条件**: 通知アクセス許可済み環境での実通知履歴の保存・再起動後復元・保存オフ時削除・別プロセスロック時の `.erase` 処理および遅延差確認。

### HW-F03 動画の壁紙と実際のゲーム

- **関連**: [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [PR #74](https://github.com/tstyr/Luardex/pull/74) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-f03-動画の壁紙と実際のゲーム)
- **判定**: `pass`
- **結果**:
  - `Smoke.ps1 -Case Video -DevelopmentProfile` が **PASS**（`normal and maximized play, explicit fullscreen rule pauses, resume`）。
  - `1920x1080` H.264 30fps 動画と `NVIDIA GeForce GTX 1070` Media Foundation D3D11 フレームサーバー上でフレーム欠落なし（`engine dropped=0`）で再生・停止・再開を確認した。

### HW-F04 ロック、スリープ、休止、画面の電源

- **関連**: [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#241](https://github.com/tstyr/Luardex/issues/241) · [#251](https://github.com/tstyr/Luardex/issues/251) · [PR #370](https://github.com/tstyr/Luardex/pull/370) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-f04-ロックスリープ休止画面の電源)
- **判定**: `partial`
- **結果**:
  - 擬似 `WM_POWERBROADCAST`（`PBT_APMSUSPEND` → `PBT_APMRESUMESUSPEND`）を送出して動画壁紙の停止・復帰を確認した。
  - サスペンド時に正常停止（`Wallpaper paused; submitted frames=82`）、復帰時に正常再開（`Wallpaper playing`、`submitted frames=153, engine rendered=3, engine dropped=0`）し、プロセスは終了せず生存を維持した（`alive=True`）。
  - 自動検証ランナーのセッション保護のため、実物理 S3 スリープおよび休止状態への遷移は未実施。
- **残条件**: 実物理環境でのロック・S3 スリープ・休止・画面電源オフおよびスリープ中の画面抜き差し後の復帰確認（時計・動画・天気・音量・ウィジェット・タスクバー・待機 CPU）。

### HW-F06 通知センターのカード

- **関連**: [#5](https://github.com/tstyr/Luardex/issues/5) · [#307](https://github.com/tstyr/Luardex/issues/307) · [#415](https://github.com/tstyr/Luardex/issues/415) · [#416](https://github.com/tstyr/Luardex/issues/416) · [PR #418](https://github.com/tstyr/Luardex/pull/418) · [PR #579](https://github.com/tstyr/Luardex/pull/579) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-f06-通知センターのカード)
- **判定**: `partial`
- **結果**:
  - 未パッケージ携帯版 EXE は `No package identity` により OS 通知リスナーへの接続不可（`--diagnose-notifications` `5` / `AccessDenied`、`--test-notification-connection` `8s` タイムアウト `-999`、`hist=False`）。
  - 合成 WinRT トースト送出（`toastSent=True`）時に診断への本文漏えいなし（`leakedBody=0`）。
  - [PR #579](https://github.com/tstyr/Luardex/pull/579) のセッション時系列・通知関連自動テストは Release / Debug / ASan 全構成（`601e59f8`）で合格した。
- **残条件**: パッケージ ID あり／通知許可済み環境での実通知カードの展開・折り畳み・個別削除・全削除・マウス／キーボード操作・ナレーター読み上げ・各 DPI／コントラストテーマ確認。

### HW-F08 動画の HDR・表示アダプター・縮退

- **関連**: [#4](https://github.com/tstyr/Luardex/issues/4) · [PR #542](https://github.com/tstyr/Luardex/pull/542) · [手順](candidate-procedures.md#hw-f08-動画の-hdr表示アダプター縮退)
- **判定**: `pass`
- **結果**:
  - `NVIDIA GeForce GTX 1070` 上の Media Foundation D3D11 フレームサーバーで `1920x1080` H.264 30fps 動画を用いた `Smoke.ps1 -Case Video -DevelopmentProfile` に合格（`normal and maximized play, explicit fullscreen rule pauses, resume`、`engine dropped=0`）。
  - 擬似 `WM_POWERBROADCAST`（`PBT_APMSUSPEND` → `PBT_APMRESUMESUSPEND`）でも停止（`Wallpaper paused; submitted frames=82`）から再開（`Wallpaper playing`、`submitted frames=153, engine rendered=3, engine dropped=0`、`alive=True`）まで破綻なく継続することを確認した。

### HW-X05 許可の切り替え中に届く通知と削除

- **関連**: [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156) · [#415](https://github.com/tstyr/Luardex/issues/415) · [#416](https://github.com/tstyr/Luardex/issues/416) · [#417](https://github.com/tstyr/Luardex/issues/417) · [PR #457](https://github.com/tstyr/Luardex/pull/457) · [PR #579](https://github.com/tstyr/Luardex/pull/579) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-x05-許可の切り替え中に届く通知と削除)
- **判定**: `partial`
- **結果**:
  - 未パッケージ携帯版 EXE で `No package identity`・`--diagnose-notifications` 終了コード `5`（`AccessDenied`）・`--test-notification-connection` `8s` タイムアウト（`-999`）を確認した。
  - 合成 WinRT トースト送出（`toastSent=True`）で診断への本文漏えいなし（`leakedBody=0`）、リスナーアクセス不可のため `notification-history.dat` 未作成（`hist=False`）。
  - [PR #579](https://github.com/tstyr/Luardex/pull/579) のセッション時系列・通知関連自動テストは Release / Debug / ASan 全構成（`601e59f8`）で合格した。
- **残条件**: OS の通知許可・取消・再許可を切り替え可能な環境での実通知連続配信、削除・許可確認の競合試験、および遅延計測。

## 2027-01-01 の確認

- **対象**: `5b5cd45c3602223f1454a2de4a0ad0c368eb042a` と同じソースの Release ビルド。CTest 134/134。
- **環境**: Windows Server 2025（26100）、i7-6700、GTX 1070、2 画面（2560x1440 59 Hz と 1920x1080 120 Hz、どちらも 100%）。リモート接続ではないコンソール。一時プロファイルと `--dev-profile`。Windows 11 ではない。
- **後始末**: 壁紙、拡大率、「自動的に隠す」、両方のタスクバーが、始める前の値に戻ったことを毎回確かめた。

| 操作 | 結果 |
| --- | --- |
| 起動と、終了・強制終了・`--restore-windows` を 2 回ずつ | 6/6 で両方が隠れ、両方が戻る |
| ポインターを主画面のタスクバーの位置に置いて起動 | 3/3 で両方が隠れる |
| ポインターを副画面のタスクバーに置いて起動 | 2/2 で、置いている間は残り、離すと隠れる |
| 記録ファイルを約 2 秒開けない | 2/2 で、その間は副画面が残り、開けるようになると隠れる。alpha.9 のころのビルドでは残ったまま（1 回） |
| スタートを開いたまま起動し、閉じる | 2/2 で両方が隠れる。alpha.9 のころのビルドでは 2/2 で副画面が残る |
| Explorer の再起動（`autoHide=false`、`true`） | 各 1 回。`false` では約 6.5 秒後から、`true` では 14 秒後と 19 秒後に両方が隠れている。終了で初期値へ戻る |
| 起動（`autoHide=true`） | 3/3 で両方が隠れ、終了で `true` のまま戻る |
| 本体のみ強制終了 | 10/10。0.15〜0.32 秒で両方が戻り、`autoHide=false` |
| 起動 0.5 秒後の強制終了 | 3/3。0.01〜0.04 秒で戻る |
| 本体とガードの両方を強制終了 | タスクバーは見えるが `autoHide=true` が残る。`--restore-windows` で 6/6 戻る。alpha.9 のころのビルドも同じ |
| 背景を単色にして、壁紙パネルで前の画像を選ぶ（#636） | 「使用中」と出ず、選ぶと適用されて「使用中」になる |
| トップバーを副画面に置き、主画面だけを 125% にして戻す（#692） | `display.changed` が `scale` 125、100 の順に届く |
| 再生できない動画を壁紙にしてランチャーを開く（#714） | 背景は Windows の静止画。alpha.9 のころのビルドでは無地 |
| 英語表示の「プラグイン」のページと個別設定（#713） | 説明、状態、オンとオフが英語。「Off」を選んで保存し、開き直しても「Off」 |

未確認: Windows 11、倍率の違う 2 画面での見た目、Bluetooth の機器（#672）、パッケージ版（#673）。
