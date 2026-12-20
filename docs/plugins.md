# プラグイン基盤（API バージョン 0）

Luardex のプラグインは、アプリとは別のプロセスで動くプログラムです。標準入出力で JSON-RPC 2.0 をやり取りするだけなので、`.exe` を作れる言語なら書けます（`entry` に指定できるのは `.exe` だけで、スクリプトは直接指定できません）。API バージョン 0 は**安定していません**。互換性を保たずに変わることがあります。

## 現在の範囲

実装して CTest（`plugin-host`）で確認しているもの:

- `plugin.json` の読み取りと検証、フォルダーの列挙
- プラグインの起動と停止、API バージョンの確認、時間切れと異常の検出
- 描画データ（テキスト、アイコン、数値、ボタン）の受け取りと検証
- 権限に応じたイベントの送信、ボタン操作の通知
- C++ 用 SDK（`sdk/cpp/luardex_plugin.h`）と、サンプル 2 つ

まだ実装していないもの:

- **アプリ本体への組み込み。** 現在の Luardex はプラグインを読み込みません。
- 受け取った描画データをトップバーやウィジェットに描くこと
- 設定の「プラグイン管理」画面、有効・無効の切り替えと保存
- ステータス、メディア、クイック操作、テーマ、外部サービス、ランチャーの各種類
- プラグインごとの設定の保存、C++ 以外の SDK

## フォルダー構成と plugin.json

1 つのプラグインは 1 つのフォルダーです。直下に `plugin.json` と実行ファイルを置きます。

```json
{
  "manifestVersion": 1,
  "apiVersion": 0,
  "id": "io.github.example.hello",
  "name": "Hello World",
  "version": "1.0.0",
  "entry": "HelloPlugin.exe",
  "contributes": ["topbar"],
  "permissions": []
}
```

| 項目 | 内容 |
| --- | --- |
| `manifestVersion` | `1` |
| `apiVersion` | `0`。ホストと一致しない場合は読み込みません |
| `id` | `a-z`、`0-9`、`-` をドットで区切った 2 つ以上の部分。64 文字以内。重複した ID は 2 つ目以降を拒否します |
| `name` | 表示名。64 文字以内 |
| `version` | `1.0.0` の形の 3 つの数字 |
| `entry` | フォルダー内の `.exe` への相対パス。絶対パス、`..`、フォルダーの外を指すリンクは拒否します |
| `contributes` | `topbar`、`widget` |
| `permissions` | `events:theme`、`events:media`、`events:window`。知らない値があると読み込みません |

ファイルは UTF-8 で 64 KiB 以内です。

## 通信

1 行が 1 メッセージの UTF-8 です。改行は `\n`、1 行は 64 KiB 以内にします。標準エラー出力は捨てます。

ホストからプラグインへ:

| メッセージ | 種類 | 内容 |
| --- | --- | --- |
| `initialize` | 要求 | `{"apiVersion":0,"id":"..."}`。`{"apiVersion":0}` を返します |
| `render` | 要求 | `{"target":"topbar"}` または `{"target":"widget"}`。`{"items":[...]}` を返します |
| `action` | 通知 | `{"id":"ボタンの id"}` |
| `event` | 通知 | `{"name":"theme.changed","data":{...}}`。名前の最初の部分に対応する権限がある場合だけ送ります |
| `shutdown` | 通知 | 終了します |

プラグインからホストへ:

| 通知 | 内容 |
| --- | --- |
| `log` | `{"message":"..."}`。直近 50 件、各 512 文字まで保持します |
| `invalidate` | もう一度 `render` してほしいことを伝えます |

API バージョン 0 では、プラグインからホストへの要求はすべて `-32601`（Method not found）で断ります。

### 描画データ

`items` は 8 個までです。1 つでも不正な項目があると全体を拒否し、プラグインを終了します。

| `type` | 項目 |
| --- | --- |
| `text` | `text`（128 文字以内） |
| `icon` | `glyph`（Windows のアイコンフォントの 1 文字、U+E000～U+F8FF） |
| `number` | `value`、省略できる `unit`（8 文字以内） |
| `button` | `id`（`a-z 0-9 . - _`、32 文字以内）、`label`（32 文字以内） |

どの項目にも `"color":"#RRGGBB"` を付けられます。

## 制限と異常時の動作

| 対象 | 制限 |
| --- | --- |
| 起動 | 3 秒以内に `initialize` へ応答 |
| 要求 | 500 ミリ秒以内に応答 |
| 終了 | `shutdown` の後 500 ミリ秒で強制終了 |
| 出力 | 未読 256 行、または 64 KiB を超える行で終了 |
| 入力 | 読まないプラグインは、未送信 64 件で終了 |
| プロセス | プラグインと、そこから起動したものを合わせて 4 個。1 プロセス 256 MiB |

時間切れ、不正なメッセージ、終了の場合、ホストはプラグインと、そのプラグインが起動したプロセスをまとめて終了し、理由を `error()` に残します。自動では起動し直さず、1 つの `PluginProcess` は一度しか起動できません。

メッセージの JSON は 32 階層までです。

まとめて終了できるのは、プラグインと同じジョブに入っているプロセスです。WMI やタスク スケジューラを使って起動したものは、ジョブの外で動き続けます。

## セキュリティ

**プロセスの分離はサンドボックスではありません。** プラグインは利用者の権限で動き、利用者のファイルを読み書きでき、ネットワークにも接続できます。`permissions` が制限するのは、ホストがプラグインへ渡すイベントだけです。信頼できるプラグインだけを使ってください。

- ホストは、プラグインを自動でダウンロード・実行しません。
- プラグインが受け継ぐハンドルは標準入出力の 3 つだけです。環境変数はアプリと同じものを受け継ぎます。
- 作業フォルダーはプラグインのフォルダーです。

## チュートリアル: C++ でトップバーのモジュールを作る

```cpp
#include "luardex_plugin.h"

int main() {
    luardex::Plugin plugin;
    plugin.render = [](std::wstring_view) {
        luardex::Items items;
        items.icon(L'\uE76E').text(L"Hello").button(L"greet", L"Greet");
        return items;
    };
    plugin.action = [](std::wstring_view id) {
        if (id == L"greet") luardex::log(L"pressed");
    };
    return luardex::run(plugin);
}
```

Windows SDK の C++/WinRT を使うため、C++20 でビルドし、`windowsapp.lib` をリンクします。

サンプルはテストを有効にしたビルドで一緒に作られます。

```powershell
.\Build.ps1
```

| サンプル | 内容 |
| --- | --- |
| `samples/plugins/hello` | トップバーのモジュール。アイコン、テキスト、ボタン |
| `samples/plugins/counter` | ウィジェット。数値、ボタン、テーマ変更イベント |

`work\ninja\Release` にできた `LuardexHelloPlugin.exe` と `samples\plugins\hello\plugin.json` を同じフォルダーに置くと、1 つのプラグインになります。

## デバッグ

アプリに組み込むまでは、ターミナルから直接動かして確認します。プラグインを起動し、次の行を 1 行ずつ入力すると、応答が 1 行ずつ返ります。

```json
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"io.github.example.hello"}}
{"jsonrpc":"2.0","id":2,"method":"render","params":{"target":"topbar"}}
{"jsonrpc":"2.0","method":"action","params":{"id":"greet"}}
{"jsonrpc":"2.0","method":"shutdown","params":{}}
```

- 応答以外の文字を標準出力に書くと、ホストは不正なメッセージとして終了させます。調査用の出力は `log` 通知か標準エラー出力へ書きます。
- ホストから使う場合は `PluginProcess::error()` と `takeLog()` を確認します。
- 停止した位置を調べるときは、起動したプロセスに Visual Studio のデバッガーをアタッチします。時間切れを避けるには `PluginLimits` の時間を延ばします。

## ホスト側（開発者向け）

`src/plugins` の `discoverPlugins()` で一覧を作り、`PluginProcess` で 1 つずつ動かします。呼び出しは制限時間まで待つため、ウィンドウを持つ側は作業スレッドから呼びます。1 つの `PluginProcess` は 1 つのスレッドから使います。
