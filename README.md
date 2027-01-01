<p align="center">
  <img src="docs/assets/luardex-logo.webp" alt="Luardex" width="560">
</p>

<p align="center">
  <strong>Windows 11 を置き換えずに、美しくする。</strong><br>
  トップバー、Dock、全画面ランチャー、動く壁紙、ウィジェットを加える、軽いネイティブアプリです。
</p>

<p align="center">
  <strong>日本語</strong> · <a href="README.en.md">English</a>
</p>

<p align="center">
  <a href="https://github.com/tstyr/Luardex/releases"><img src="https://img.shields.io/github/v/release/tstyr/Luardex?include_prereleases&label=release" alt="最新のリリース"></a>
  <a href="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml"><img src="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="#動作環境"><img src="https://img.shields.io/badge/Windows%2011-x64-0078D4" alt="Windows 11 x64"></a>
  <a href="#開発に参加する"><img src="https://img.shields.io/badge/C%2B%2B20-Win32-00599C" alt="C++20 / Win32"></a>
</p>

<p align="center">
  <a href="#できること">できること</a> ·
  <a href="#ほかと違うところ">ほかと違うところ</a> ·
  <a href="#軽さの実測">軽さの実測</a> ·
  <a href="#はじめる">はじめる</a> ·
  <a href="#プラグイン">プラグイン</a> ·
  <a href="#いまの状態とロードマップ">ロードマップ</a>
</p>

![Luardex のトップバー、Dock、全画面ランチャー](docs/assets/readme/hero.jpg)

> [!NOTE]
> 公開中の版は **v0.1.0-alpha.9**（プレリリース、署名なし）です。日常のメイン環境に入れる前に、[標準タスクバーを残したまま試す手順](#はじめる)から始めてください。画面の表示は日本語が基本で、設定から主な画面を英語にできます。この版で変わったことは[変更履歴](CHANGELOG.md)にあります。

[開発ドキュメント索引](docs/README.md) · [Windows 11 実機検証台帳](docs/testing/実機検証項目.md)

## ほかと違うところ

デスクトップの見た目を変えるソフトには、Explorer やウィンドウの管理を自分のものに置き換えるものもあります。Luardex は逆に、**Windows に任せられることはすべて任せます。**

| | Luardex の選び方 | それで何が変わるか |
| --- | --- | --- |
| **Explorer** | 置き換えない。上に重ねるだけ | Snap、Alt+Tab、仮想デスクトップ、通知領域、ふだんのショートカットがそのまま使えます。 |
| **画面の描画** | C++20 と Win32。Electron も WebView2 も使わない | ブラウザーが常駐しません。追加のランタイムも要りません。[実測値](#軽さの実測)を条件と一緒に公開しています。 |
| **異常が起きたとき** | 本体とは別のプロセスが見張る | 本体が落ちても、隠していた標準タスクバーを自動で戻します。[ショートカットとコマンド](#困ったとき)でも戻せます。 |
| **拡張機能** | 1 つずつ別のプロセスで動かす | プラグインが固まっても落ちても、止まるのはそのプラグインだけです。 |
| **Windows の設定** | 恒久的な変更をしない | 終了すると標準タスクバーが戻ります。管理者権限も求めません。残るのは、自分で選んだ静止画の壁紙だけです。 |

## できること

### トップバー

内容に合わせて幅が変わるカプセルです。再生中の曲、時計、CPU とメモリ、日本語入力の状態、通知領域のアプリを 1 本にまとめ、押すとその場でパネルに広がります。

![メディア、コントロールセンター、天気のパネル](docs/assets/readme/panels.jpg)

- **メディア** — アートワーク、シーク、再生するアプリの切り替え、音に合わせて動く波形
- **コントロールセンター** — 音量、アプリごとの音量、出力先、明るさ、Wi-Fi の接続と切断、Bluetooth
- **天気とカレンダー** — 指定した地点の時間別と 7 日間の予報、月間カレンダー
- **通知** — Windows が許可した場合に一覧を表示。本文を診断ログに残しません

### ランチャーと Dock

壁紙をぼかした画面全体に、アプリを大きなアイコンで並べます。ホイール、矢印キー、ドラッグでページを送り、フォルダーはその場で開きます。`Ctrl` + `Alt` + `Space` で検索を開き、アプリ、設定、ファイルをまとめて探せます。Dock はウィンドウと重なると隠れ、必要なときに出てきます。

![ライトのランチャーと、ダークで開いたフォルダー](docs/assets/readme/launcher.jpg)

### 壁紙とウィジェット

静止画と動画を 1 つのライブラリで切り替えます。ゲームと判断した全画面アプリがある間は動画を止めます。時計、監視、天気と、プラグインのウィジェットをデスクトップに置けます。窓で隠れていても、`Ctrl` + `Alt` + `W` で手前に出せます。

### 見た目を自分で決める

ライト、ダーク、システム連動、壁紙に合わせたアクセント色、素材の透け方、角の丸み、書体、トップバーに並べる項目を、サイドバー型の設定から変えられます。

![設定のライトとダーク](docs/assets/readme/settings.jpg)

余白、文字、色、動きの決め方は[デザインの記録](docs/design/hig-refresh.md)に、動いている様子は[ランチャー](docs/design/hig-refresh/launcher.mp4)と[設定](docs/design/hig-refresh/settings.mp4)の録画にあります。画像はどれも製品の描画をそのまま撮ったもので、アプリの一覧、曲、天気は合成したデータです。

## 軽さの実測

常駐するソフトなので、目標を先に決めて測っています。**本体と復旧ガードの合計**で、メモリ（プライベート ワーキング セット）30 MB 以下、平均 CPU 0.1% 以下、起動から 1 秒以内に操作を受け付けることです。

| 待機時（初期設定） | 目標 | alpha.8 | **alpha.9** |
| --- | ---: | ---: | ---: |
| メモリ | 30 MB 以下 | 15.2 MiB | **15.2 MiB** |
| 平均 CPU | 0.1% 以下 | 0.068% | **0.068%** |
| 起動から操作に応じるまで | 1 秒以内 | 0.46 秒 | **0.50 秒** |

Windows Server 2025（build 26100）、Core i7-6700、2560×1440・100% の画面での中央値です。2 つの版を交互に 5 回ずつ起動して測りました。待機時は変わらず、起動は約 0.04 秒長くなっています。**Windows 11 の実機では、alpha.9 をまだ測っていません。**

動画の壁紙を再生している間と、設定やランチャーを開いている間は、待機時の値を超えます。条件、測り方、生の値は[リリース記録](docs/release/alpha9.md#性能)にあり、過去の版は [alpha.8](docs/archive/alpha8/performance.md)、[alpha.7](docs/archive/alpha7/performance.md)、[alpha.5](docs/archive/alpha5/performance.md)、[alpha.4](docs/archive/alpha4/performance.md) に残しています。

## はじめる

### 動作環境

Windows 11 x64。追加のランタイムは要りません。

### 入れる

1. [リリースページ](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.9)から `Luardex-0.1.0-alpha.9-win-x64.zip` を取得し、空のフォルダーに展開します。
2. 展開したフォルダーで PowerShell を開き、まず**標準タスクバーを表示したまま**、設定を通常版と分けて試します。

   ```powershell
   .\Luardex.exe --dev-profile --keep-taskbar --settings
   ```

   やめるときは次のコマンドです。

   ```powershell
   .\Luardex.exe --dev-profile --exit
   ```

3. 気に入ったら `Luardex.exe` をそのまま起動します。復旧ガードの準備ができてから、標準タスクバーを隠します。

署名していないため、起動時に Windows が警告を表示することがあります。ダウンロードしたファイルは、次の値をリリースページの SHA-256 と比べて確かめられます。

```powershell
(Get-FileHash .\Luardex-0.1.0-alpha.9-win-x64.zip).Hash
```

### よく使う操作

| したいこと | 操作 |
| --- | --- |
| 検索を開く | `Ctrl` + `Alt` + `Space` |
| ウィジェットを手前に出す | `Ctrl` + `Alt` + `W` |
| アプリ一覧を開く | Dock の左端のボタン |
| 設定を開く | トップバーを右クリック |
| 標準タスクバーを表示する | `Ctrl` + `Alt` + `Shift` + `F12` |
| もう一度隠す | `Ctrl` + `Alt` + `Shift` + `F11` |
| 終了する | トップバーを右クリックして「終了」 |

### 困ったとき

| 状況 | 操作 |
| --- | --- |
| 標準タスクバーをすぐに出したい | `Ctrl` + `Alt` + `Shift` + `F12` |
| 画面を操作できない | `.\Luardex.exe --restore-windows` |
| 設定が原因で起動できない | `.\Luardex.exe --safe-mode --settings` |

取り除くときは、終了し、標準タスクバーが出ていることを確かめてから、フォルダーを削除します。設定は `%LOCALAPPDATA%\DesktopExtension` に残ります（以前の名称 DesktopExtension から引き継いでいます）。[復旧手順の詳細](docs/recovery.md) · [既知の制約](docs/known-issues.md)

## プラグイン

トップバーの項目、パネル、デスクトップウィジェット、ランチャー検索の候補を、自分で足せます。表示する内容を宣言すると、描画、明暗、表示倍率、読み上げは Luardex が受け持ちます。これで 1 つのプラグインです。

```cpp
#include "luardex_plugin.h"

int main() {
    bool greeted = false;
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.icon(L'\uE76E').text(greeted ? L"こんにちは" : L"Hello").button(L"greet", L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view) { greeted = !greeted; luardex::invalidate(); };
    return luardex::run(plugin);
}
```

- 雛形が 4 種類、動く[公式サンプル](samples/plugins/README.md)が 20 個あります。main のサンプルは開発中の本体の機能を使うことがあるため、公開中の版で使うときは [alpha.9 のソース](https://github.com/tstyr/Luardex/tree/v0.1.0-alpha.9/samples/plugins)から作ります。
- 通信は標準入出力の JSON-RPC なので、`.exe` を作れる言語なら C++ 以外でも書けます。
- 置いただけでは動きません。表示先と受け取る情報を確認画面で見てから有効にします。実行ファイルが変わると、もう一度確認します。

プロセスを分けるのは、障害を広げないためです。プラグインは通常のプログラムと同じ権限で動くので、信頼できるものだけを有効にしてください。

[作り方](docs/plugin-development.md) · [配り方](docs/plugin-development.md#プラグインを配る)（ストアの公式サンプルは一覧だけで、まだ直接は導入できません） · [しくみと制限](docs/plugins.md) · [通信の仕様](docs/plugin-protocol.md)

## 通信とプライバシー

- 利用状況を集めて送る機能はありません。
- 天気を有効にして地点を指定すると、地名と座標を [Open-Meteo](https://open-meteo.com/) に送ります。予報データは CC BY 4.0、無料 API は非商用利用向けです。
- ポータブル版は、更新の確認のための通信をしません。
- 設定の「プラグイン」でストアを開くと、一覧を GitHub から取得します。「GitHubから導入」は、指定したリポジトリの Releases を GitHub から取得します。
- 通知の履歴は、有効にした場合だけ、同じ Windows ユーザーだけが復号できる形で保存します。
- ランチャーから開いたアプリの記録（パス、回数、日時）は、設定フォルダーの `launcher-usage.txt` にだけ保存します。中身が壊れていて読めないときは、`launcher-usage.txt.bak` に残してから作り直します。どちらも、設定の「ランチャー」から消せます。
- プラグインが行う通信は、それぞれのプラグインによります。

## いまの状態とロードマップ

アルファ版です。上に挙げた機能はすべて動きますが、確かめた環境がまだ足りません。

| 段階 | 内容 |
| --- | --- |
| **alpha.9（公開中の版）** | 通知センターの作り直し、ウィジェットの追加と配置・大きさ・見た目の編集と重ね置き、主要画面の英語表示、トップバーと Dock を置く画面の選択、用途別のレイアウト、アクションパレット、プラグインのストアと自動再開・渡す情報の停止。復旧と設定の保存も見直した |
| alpha.8 | 新しい画面は加えず、安定性を見直した版。設定の一部が壊れたとき、プラグインの追加・更新中、混んでいる PC での起動、終了時の動きを直した |
| alpha.7 | 全画面ランチャー、設定とパネルの作り直し、プラグインのパネル・ウィジェット・検索。復旧、設定の保存、負荷の見直し |
| **ベータまでに終えること** | Windows 11 実機での確認（倍率の違う複数画面、実際の通知とゲーム、スリープ、Explorer の再起動、サインアウト）· 公開ライセンスの決定 · 配布物への署名。詳しい条件は[リリース判定](docs/release/readiness.md#beta-の条件) |
| **その後の候補** | 残りの画面の英語表示 · インストーラーと自動更新の公開 · プラグインの公開一覧 · 背景の本物のぼかし · 画面ごとのトップバーと Dock |

alpha.9 の開発中の確認も、主に Windows Server 2025 で行いました。**Windows 11 の実機では、まだ全体を確認していません。** 版ごとの実測値は [alpha.9 のリリース記録](docs/release/alpha9.md)、候補ごとの検証は [実機台帳](docs/testing/実機検証項目.md) を参照してください。

## 開発に参加する

いちばん助かるのは、**手元の Windows 11 で試した結果**です。表示倍率、リフレッシュ レート、画面の数、うまくいかなかった操作を [Issue](https://github.com/tstyr/Luardex/issues) に書いてください。英語でも構いません。何を試すかは、[Windows 11 での確認手順](docs/windows11-check.md)に順番でまとめています。

ビルドには Visual Studio 2022 または Build Tools 2022（MSVC v143）、Windows SDK `10.0.26100.0`、CMake 4.2 以上、Ninja を使います。

```powershell
git clone https://github.com/tstyr/Luardex.git
Set-Location Luardex
.\Build.ps1
ctest --preset win-x64-release
.\work\ninja\Release\Luardex.exe --dev-profile --keep-taskbar --settings
```

外部のライブラリは同梱していません。使っているのは Windows の API と SDK だけです。

| フォルダー | 中身 |
| --- | --- |
| [`src/`](src/) | 本体。`app` が画面と操作、`services` が設定とデータの取得、`recovery` が標準タスクバーの復旧、`plugins` がプラグインの実行。更新とインストーラーもここにある |
| [`sdk/`](sdk/)、[`samples/plugins/`](samples/plugins/) | プラグインの SDK、スキーマ、雛形と、公式サンプル |
| [`tests/`](tests/) | Windows の CTest。`portable` は Linux でも動く試験、`hardware` は実機検証の補助 |
| [`packaging/`](packaging/)、[`registry/`](registry/) | 配布物の作成と検査、プラグインの一覧を作る仕組み |
| [`docs/`](docs/README.md) | 設計、開発手順、検証の記録。索引から探せる |

[開発ガイド](CONTRIBUTING.md) · [開発状況](docs/status.md) · [アーキテクチャ](docs/architecture.md) · [ロードマップ](docs/backlog.md) · [実機検証の手順](docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md) · [AI で開発するときのルール](AGENTS.md) · [重大な障害と脆弱性の報告](SECURITY.md)

## ライセンス

**公開ライセンスはまだ決まっていません。** 決まるまでの間、ソースコードは公開していますが、再配布や改変版の配布を許可するものではありません。決定はベータまでに行います。依存と素材は [docs/licenses.md](docs/licenses.md) にまとめています。
