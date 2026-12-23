<p align="center">
  <img src="docs/assets/luardex-logo.webp" alt="Luardex" width="600">
</p>

<p align="center">Windows 11 の標準デスクトップに、トップバー、Dock、壁紙、ウィジェットを加えるネイティブアプリ</p>

<p align="center">
  <a href="#対応環境"><img src="https://img.shields.io/badge/Windows%2011-x64-0078D4" alt="Windows 11 x64"></a>
  <a href="#開発"><img src="https://img.shields.io/badge/C%2B%2B-20-00599C" alt="C++20"></a>
  <a href="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml"><img src="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="https://github.com/tstyr/Luardex/releases"><img src="https://img.shields.io/github/v/release/tstyr/Luardex?include_prereleases&label=release" alt="最新のリリース"></a>
</p>

<p align="center">
  <a href="#主な機能">主な機能</a> · <a href="#軽量性">軽量性</a> · <a href="#導入">導入</a> · <a href="#復旧">復旧</a> · <a href="#開発">開発</a>
</p>

Luardex は Explorer を置き換えません。Snap、Alt+Tab、DWM など Windows 標準のウィンドウ管理はそのまま使い、その上にバーと Dock を重ねます。C++20 と Win32 で書いていて、Electron や WebView2 は使っていません。

> [!IMPORTANT]
> 公開中の版は [v0.1.0-alpha.6](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.6)（プレリリース、署名なし）です。
>
> 以前の名称は DesktopExtension です。alpha.5 までの実行ファイルは `DesktopExtension.exe`、配布ファイルは `DesktopExtension-*.zip` でした。alpha.6 から `Luardex.exe` と `Luardex-*.zip` に改めています。設定の保存先（`%LOCALAPPDATA%\DesktopExtension`）は互換性のため変えていません。

## 主な機能

| 機能&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp; | できること |
| --- | --- |
| トップバー | 内容に合わせて幅が変わるカプセル。再生中の曲名とアートを表示し、再生の操作とシークができます。時計から月間カレンダー、CPU/RAM の表示からタスク マネージャーを開けます。 |
| Dock | アプリの切り替え。ウィンドウとの重なりに応じて隠れます。 |
| 操作パネル | システム音量とアプリ別の音量、対応する画面では明るさを調整します。出力デバイスの一覧と、Wi-Fi・Bluetooth・サウンドの Windows 設定への入口があります。 |
| ランチャーと検索 | 壁紙をぼかした画面全体に、アプリを大きなアイコンで並べます。ホイール、矢印キー、ドラッグでページを送り、フォルダーはその場で開きます。Ctrl+Alt+Space で検索を開きます。ファイル検索は Windows Search の索引を使います。 |
| 壁紙とウィジェット | 静止画と動画の壁紙ギャラリー、時計・システム監視・天気のウィジェット。ゲームと判断した全画面アプリがある間は動画を止めます。 |
| 天気と通知 | 指定した地点の時間別予報と 7 日間の予報。通知は Windows がアクセスを許可した場合に表示します。 |
| 外観と設定 | ライト・ダーク・システム連動と、壁紙に合わせたアクセント色。設定は、4 つのまとまりに分けたサイドバーから選ぶ 16 ページの日本語の画面です。 |
| プラグイン | 別のプロセスで動く拡張を追加できます。トップバーの項目、ボタンから開くパネル、デスクトップウィジェット、ランチャー検索の候補に対応します。[概要](docs/plugins.md)と[開発手順](docs/plugin-development.md)。 |

![ランチャーのダークとライト、フォルダー、設定の「ランチャー」のページ](docs/design/hig-refresh/overview.jpg)

画像は開発中の版で、合成したアプリの一覧を使っています。動きは[ランチャー](docs/design/hig-refresh/launcher.mp4)と[設定](docs/design/hig-refresh/settings.mp4)の録画、余白と大きさの決め方は[設計](docs/design/hig-refresh.md)にあります。

詳しい動作は [トップバー](docs/topbar-dropdown.md) と [要求・検証台帳](docs/requirements.md) を参照してください。

### 通信と保存

- 天気を有効にして市区町村を指定すると、地名と予報地点の座標を [Open-Meteo](https://open-meteo.com/) に送ります。予報データは CC BY 4.0、無料 API は非商用利用向けです。
- 通知本文は診断ログに出力しません。通知の永続履歴は有効にした場合だけ保存し、同じ Windows ユーザーで復号できる形式にします。
- 設定は `%LOCALAPPDATA%\DesktopExtension` に保存します。`--dev-profile` で起動した場合は `%LOCALAPPDATA%\DesktopExtension.Dev` です。

## 軽量性

常駐時の目標は、本体と復旧ガードの合計でプライベートワーキングセット（PWS）30 MB 以下、平均 CPU 0.1% 以下、入力を受け付けるまで 1 秒以内です。配布 ZIP は v0.1.0-alpha.5 で 573,436 バイトです。

以下は公開前の候補ビルドで測った値です。公開版の配布ファイルそのものは測っていません。

### Windows 11 実機

alpha.5 の統合候補 `3dac270`（alpha.5 の不具合修正より前）。Windows 11 Pro Build 26300、Ryzen 5 PRO 6650H（12 論理 CPU）、Radeon Graphics、2560×1600・150% DPI・120 Hz・1 画面、x64 Release、開発プロファイル、各条件 1 回。CPU は全論理 CPU に対する割合です。

| 条件 | 集計対象 | 時間 | PWS&nbsp;平均 | CPU&nbsp;平均 | GPU&nbsp;3D&nbsp;最大 |
| --- | --- | ---: | ---: | ---: | ---: |
| 待機（動画・メディア表示・通知・天気はオフ） | 本体と復旧ガード | 90&nbsp;秒 | 22.98&nbsp;MiB | 0.0203% | 0% |
| 設定画面を表示したまま（詳細トレース有効） | 本体 | 28&nbsp;秒 | 32.72&nbsp;MiB | 0.1122% | 0% |
| H.264 1080p30 の壁紙を再生 | 本体 | 32&nbsp;秒 | 78.74&nbsp;MiB | 0.1181% | 19% |

復旧ガードありの待機条件では、起動から 563 ms で入力を受け付けました。設定画面の表示中と動画の再生中は、待機時の目標を超えます。

### Windows Server 2025

公開版に近い候補 `6c99b21`。公開版 `d358fa2` との差は、文書と Dock・パネルの透けた部分のダブルクリックの扱いです。Windows Server 2025（10.0.26100）、RDP、2560×1600・150% DPI・32 Hz・1 画面、8 コア、x64 Release、開発プロファイル。本体と復旧ガードの合計で、待機は 30 秒の予熱後に 60 秒を 3 回測りました。

| 指標 | 値 |
| --- | --- |
| 起動して入力できるまで | 中央値 313 ms（9 回、297〜328 ms） |
| 待機時の PWS 平均（3 回） | 20.05 / 20.25 / 20.11 MiB |
| 待機時の CPU、全コア比（3 回） | 0.086 / 0.064 / 0.086% |

条件と生の値: [alpha.5 の計測](docs/alpha5-performance.md) · [alpha.4 の性能比較](docs/alpha4-performance.md) · [公開版に添付した性能メモ](https://github.com/tstyr/Luardex/releases/download/v0.1.0-alpha.5/DesktopExtension-alpha5-performance.md)

## 対応環境

- Windows 11 x64。画面の表示は日本語です。
- 公開版 alpha.6 の Windows 11 実機での確認範囲は、[リリースノート](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.6)に書いています。記載のない項目は未確認です。alpha.5 の実画面の確認は Windows Server 2025（RDP、1 画面、150% DPI）だけでした。
- alpha.4 は Windows 11 Pro 26H2（Build 26300）、1 画面、150% DPI・120 Hz で確認しました。100%・125%・200% DPI は形状と入力領域の計算を検証しています。

[検証環境](docs/environment.md) · [alpha.4 の実機検証](docs/alpha4-validation.md)

## 導入

インストーラーはなく、ZIP を展開して使います。追加のランタイムは不要です。

1. [v0.1.0-alpha.6 のリリースページ](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.6)から `Luardex-0.1.0-alpha.6-win-x64.zip` を取得します。
2. ファイルの SHA-256 を確認します。

   ```powershell
   (Get-FileHash .\Luardex-0.1.0-alpha.6-win-x64.zip).Hash
   ```

   リリースページの本文と、添付の `Luardex-alpha6-SHA256.txt` に記載した値と一致すれば、配布したファイルと同じです。
3. 旧版が動いている場合はバーを右クリックして「終了」を選び、ZIP を空のフォルダーに展開します。
4. 最初は、設定を通常版と分け、標準タスクバーを表示したまま試します。

   ```powershell
   .\Luardex.exe --dev-profile --keep-taskbar --settings
   ```

   終了するときは `.\Luardex.exe --dev-profile --exit` を実行します。
5. 普段使いは `Luardex.exe` を起動します。既定の設定では、復旧ガードの準備ができてから標準タスクバーを隠します。

署名していないため、起動時に Windows が警告を表示することがあります。

### 使い方

- 設定はバーの右クリックか「操作」パネルから開きます。`--open settings-appearance` で外観、`--open settings-plugins` でプラグイン、`--open search` で検索を直接開けます。
- Dock のアプリ一覧、または `--open apps` でランチャーを開けます。お気に入りを先頭に、すべてのアプリがページに並びます。文字を入力すると検索し、検索欄の右のボタンで、よく使う順や最近使った順に並べ替えられます。空いた場所のクリックか Esc で閉じます。
- 以前の小さなウィンドウで使うときは、設定の「ランチャー」で表示形式を「ウィンドウ」にします。お気に入りや最近使ったアプリの区分と、グリッドとリストの切り替えは、この形式で使えます。
- ランチャーから開いた記録（アプリのパスと回数、日時）は設定フォルダーの `launcher-usage.txt` に保存します。設定の「ランチャー」から消去できます。
- 設定画面の大きさは、端のドラッグか Alt+Space の「サイズ変更」で変えられます。
- 壁紙はサムネイルを選んで「適用」を押します。動画を止めたいゲームは「全画面で停止する実行ファイル名」に .exe 名を指定できます。

## 復旧

標準タスクバーは、次のいずれかで表示できます。

| 状況 | 操作 |
| --- | --- |
| すぐにタスクバーを表示したい | Ctrl+Alt+Shift+F12、バーの右クリック、または設定の「互換性・復旧」 |
| 画面を操作できない | 下の `--restore-windows` を実行 |
| 通常どおり終了したい | バーの右クリック「終了」、または `Luardex.exe --exit` |
| 設定が壊れて起動に問題がある | `Luardex.exe --safe-mode --settings` |

展開先で PowerShell を開いて実行します。

```powershell
Start-Process .\Luardex.exe -ArgumentList '--restore-windows' -Wait
```

取り除くときは、終了、`--restore-windows`、タスクバーの確認の順に行ってから、展開先を削除します。設定は `%LOCALAPPDATA%\DesktopExtension` に残ります（`--dev-profile` を使った場合は `DesktopExtension.Dev` にも残ります）。

[復旧手順の詳細](docs/recovery.md) · [重大な障害の報告](SECURITY.md)

## 既知の制約

公開版 alpha.6 には、次の項目の実際の操作での確認が残っています。サインアウトの取り消し後に標準タスクバーを隠し直す動作、通知パネルの一覧と「通知を閉じる」、`_` `%` `[` を含むファイル検索は、自動テストと模擬の入力でだけ確認しました。Dock の透けた部分からは、項目のドラッグを始められません（アイコンの上から始めます）。通知はポータブル版で最大約15秒遅れることがあります（[#156](https://github.com/tstyr/Luardex/issues/156)）。

混在 DPI、複数モニター、HDR、実ゲーム、スリープ復帰、Explorer の再起動、署名済み MSIX は未検証です。[既知の制約](docs/known-issues.md)

## 開発

Visual Studio 2022 または Build Tools 2022（MSVC v143）、Windows SDK `10.0.26100.0`、CMake 4.2 以上、Ninja が必要です。

```powershell
git clone https://github.com/tstyr/Luardex.git
Set-Location Luardex
.\Build.ps1
ctest --preset win-x64-release
.\work\ninja\Release\Luardex.exe --dev-profile --keep-taskbar --settings
```

Debug ビルドは `.\Build.ps1 -Configuration Debug` です。

- [開発ガイド](CONTRIBUTING.md) · [引き継ぎガイド](docs/handoff.md) · [アーキテクチャ](docs/architecture.md)
- [AI 共通ルール](AGENTS.md) · [バックログ](docs/backlog.md) · [Issues](https://github.com/tstyr/Luardex/issues)

Issue ごとに `main` から作業ブランチを作り、PR でレビューします。

## ライセンスと素材

`GPL-3.0-only`（[全文](LICENSE)）。名称とロゴには[別の条件](docs/brand-policy.md)があります。SDK とサンプルの条件、依存、素材は [docs/licenses.md](docs/licenses.md) にまとめています。
