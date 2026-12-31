# 外部プラグインの開発

必要なものは Visual Studio 2022（または Build Tools）の C++ x64、Windows SDK、CMake と、展開した SDK です。SDK の `sdk` フォルダーには `cpp`、`cmake`、`schemas`、`templates`、`samples` が、`bin` フォルダーには CLI があります。

作り終えたら、[プラグインを配る](#プラグインを配る)で、今できる配り方と、公開の一覧の状況を確かめます。

## SDK を手に入れる

GitHub の Releases にあるのは本体とソースで、SDK の zip はまだ添付していません。次のどちらかで用意します。

- **ソースから作る。** リポジトリを clone し、[README](../README.md#開発に参加する) の環境（Visual Studio 2022、Windows SDK `10.0.26100.0`、CMake 4.2 以上、Ninja）で次を実行します。

  ```powershell
  .\Build.ps1
  .\packaging\Build-PluginSdk.ps1 -Output .\outputs\Luardex-plugin-sdk-win-x64.zip
  Expand-Archive .\outputs\Luardex-plugin-sdk-win-x64.zip .\work\plugin-sdk
  ```

  git の情報がないソース（zip で取得したもの）からも作れ、`sdk/VERSION.json` のコミットは `unknown` になります。ただし alpha.8 以前のソースはこの手順の 2 行目に git の情報が必要なので、clone してください。
- **CI の成果物を使う。** GitHub の Actions の「Windows Release」の実行にある `plugin-sdk-x64-<コミット>` を取得し、中の `Luardex-plugin-sdk-win-x64.zip` を展開します。GitHub へのログインが必要で、14 日で消えます。

展開したフォルダーの `sdk` と `bin` が、以下の例の `C:\用意した SDK\sdk` と `C:\用意した SDK\bin` です。リポジトリの `sdk` フォルダーをそのまま `LUARDEX_SDK` にすると、ビルドはできますが CLI が隣にないため、`ctest` は「Nothing was checked」と示して失敗します。

## 新しいプラグインを作る

```powershell
$tool = 'C:\用意した SDK\bin\LuardexPluginTool.exe'
& $tool new --template cpp-widgets --id io.github.someone.my-clock --name "わたしの時計" --out .\my-clock
```

雛形を写し、ID、表示名、プログラム名（この例では `MyClock`）を自分のものに変えます。続けて実行するビルドのコマンドも表示します。`--out` のフォルダーに中身がある場合は、何も書かずに終わります。

| 雛形 | 内容 |
| --- | --- |
| [`cpp-topbar`](../sdk/templates/cpp-topbar/README.md) | トップバーの文字とボタン、個別設定、テーマ |
| [`cpp-panel`](../sdk/templates/cpp-panel/README.md) | ボタンから開くパネル。すべての部品の例 |
| [`cpp-widgets`](../sdk/templates/cpp-widgets/README.md) | デスクトップウィジェット 3 個 |
| [`cpp-search`](../sdk/templates/cpp-search/README.md) | ランチャー検索の候補 |

表示されたコマンドで、ビルド、確認、配置用フォルダーの作成まで進みます。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 "-DLUARDEX_SDK=C:\用意した SDK\sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix dist
```

`CMakeLists.txt` で書くのは、プログラム名と、必要ならソースとライブラリだけです。コンパイルの設定、`plugin.json` のコピー、`entry` とプログラム名の照合、`ctest` への登録は [`LuardexPlugin.cmake`](../sdk/cmake/LuardexPlugin.cmake) が行います。

```cmake
include("${LUARDEX_SDK}/cmake/LuardexPlugin.cmake")
luardex_add_plugin(MyClock SOURCES main.cpp clock.cpp LIBRARIES pdh SCRIPT test.json)
```

`ctest` は、SDK に付いている CLI で `smoke` と `test.json` を実行します。CLI が SDK の `bin` にない場合、ビルドは通りますが、`ctest` は何も確かめていないことを示して失敗します。別の CLI を使うときは `-DLUARDEX_TOOL=<パス>`、テストを登録しないときは `-DLUARDEX_TOOL=OFF` を指定します。0.8.0 までの雛形の `CMakeLists.txt` も、そのまま使えます。

## 開発プロファイルに入れる

`cmake --install` が作る `dist` は、そのまま 1 つのプラグインです。開発プロファイルの `plugins` の下にこのプラグインだけのフォルダーを作り、`dist` の**中身**を写します。フォルダーごと写すと、2 回目は中に `dist` ができます。本体はフォルダーの直下の `plugin.json` を読むため、古い内容のままになります。

```powershell
$to = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev\plugins\MyClock'
New-Item -ItemType Directory -Force $to | Out-Null
Copy-Item dist\* $to -Recurse -Force
```

`Luardex.exe --dev-profile` で起動し、設定の「プラグイン」で「再読み込み」の後に有効にします。

作り直して入れ直すとき:

1. 先に設定でこのプラグインをオフにします。動いている間は、実行ファイルを上書きできません。
2. 上の 3 行をもう一度実行します。同じ名前のファイルは上書きし、`dist` からなくなったファイルは残ります。残したくないときは、フォルダーを消してから写します（プラグインがそのフォルダーに保存したファイルも消えます）。
3. 「再読み込み」の後にオンにすると、内容の確認がもう一度出ます。

同じ `id` のフォルダーが 2 つ以上あると、どれも読み込みません。以前の雛形の手順で作ったフォルダー（`topbar-hello`、`system-status`、`sample-widgets`、`sample-search`）が残っていれば、プラグインをオフにしてから、そのフォルダーごと消します。自分で足したファイルがあれば、先に移します。[パッケージ](plugins.md#パッケージluardex-plugin)にして設定の「追加」で選ぶと、同じ `id` のフォルダーを入れ替えます。

## CLI

```powershell
LuardexPluginTool.exe new --template cpp-topbar --id io.github.someone.hello --out .\hello
LuardexPluginTool.exe validate --plugin-dir .\dist --json
LuardexPluginTool.exe smoke --plugin-dir .\dist --show
LuardexPluginTool.exe smoke --plugin-dir .\dist --action greet --expect-change --json
LuardexPluginTool.exe test --plugin-dir .\dist --script .\test.json --show
LuardexPluginTool.exe pack --plugin-dir .\dist --out .\sample.luardex-plugin --json
LuardexPluginTool.exe inspect --package .\sample.luardex-plugin --json
```

`pack` と `inspect` はプラグインを実行せず、配布用の 1 ファイルを作成・確認します。条件は [パッケージ](plugins.md#パッケージluardex-plugin) を参照してください。

`smoke` と `test` は、プラグインに実行ごとの一時フォルダーを保存先（`dataFolder`）として渡し、終わると消します。実際のプロファイルは使いません。残して中を見る場合や、前の実行の内容を読ませる場合は、`--data-dir FOLDER` を付けます。

`plugin.json` の名前と説明には、[使える記号の規則](plugins.md#名前と説明に使える記号)があります。使えない記号があると、`validate`、`smoke`、`test`、`pack`、`inspect` は終了コード 3 で項目と記号を示します。`new` は、`--name` にそうした記号があるか見える文字がないと、何も作らず終了コード 3 で理由を英語で示します（項目と記号は示しません）。`preview` の中の文字と、動作中にプラグインが送る文字は対象外です。

| 終了コード | 意味 |
| --- | --- |
| 0 | 要求された工程をすべて実施 |
| 2 | 引数が不正 |
| 3 | manifest、entry、API またはアプリの表示先が不適合。`new` では作成できない、`test` ではスクリプトの誤り、`pack` と `inspect` ではパッケージの拒否 |
| 4 | 実行検証に失敗（`test` では、書いた内容と合わなかった場合を含む） |

`validate` は実行せず、manifest・entry・アプリで提供する表示先を検査します。`smoke` は通常のユーザー権限で起動し、initialize、topbar render（`topbar` がある場合）、宣言したウィジェットの描画、shutdown、終了状態を検査します。`--action ID` は描画に存在するボタンだけを 1 回通知します。`--expect-change` はその通知の後に invalidate と描画の変化を確認します。`--json` の標準出力は 1 個の JSON オブジェクトで、`steps` に各工程の `phase`、`ok`、`code`、`message` が入ります。`--show` を付けると、描いた内容とプラグインの `log()` も表示します（JSON では `drawn`）。画面に置かなくても、何が描かれるかを文字で確かめられます。

```text
widget ok Widget "counter" drawn with 6 parts.
    column
      row
        button minus "減らす" disabled
        number 0 "回"
        button plus "増やす"
      button reset "0 に戻す" disabled
```

### スクリプトで確かめる

`test` は、JSON に書いた順にプラグインを操作し、描いた内容を照合します。`contains` と `lacks` は、`--show` が表示する文字の中を探します。

```json
{
  "steps": [
    {"do": "widget", "id": "counter", "contains": ["number 0 \"回\"", "button minus \"減らす\" disabled"]},
    {"do": "use", "widget": "counter", "id": "plus", "redraw": true},
    {"do": "widget", "id": "counter", "contains": "number 1 \"回\"", "lacks": "disabled", "changes": true}
  ]
}
```

| `do` | すること | 項目 |
| --- | --- | --- |
| `topbar` | トップバーを描く | `contains`、`lacks`、`changes` |
| `press` | トップバーのボタンを押す | `id`、`redraw` |
| `panel`、`close-panel` | パネルを開いて描く、閉じる | `id`。描くときは `contains`、`lacks`、`changes` も |
| `widget`、`hide-widget` | ウィジェットを画面に出して描く、外す | `id`。描くときは `settings`（その個体の設定）、`size`（置いた大きさ）、`style`（選んだ見た目）、`contains`、`lacks`、`changes` も |
| `use` | パネルかウィジェットの部品を操作する | `panel` か `widget`、`id`、`value`（スライダーは数、切り替えは `true`・`false`）か `item`（一覧の行）か `text`（入力欄の文字。`committed` を `false` にすると、Enter の前の入力途中）、`redraw` |
| `settings` | 個別設定を送る | `values`、`redraw` |
| `event` | イベントを送る | `name`、`data`（省略時は見本の値）、`redraw` |
| `search`、`activate` | 検索する、候補を選ぶ | `query`、`contains`、`lacks`。選ぶときは `id`、`redraw` |
| `quick-action` | クイックアクションを実行する | `id`、`ok`（省略時は `true`）、`contains`（返した文）、`redraw` |
| `wait` | 待つ | `ms`、または `redraw` |

- `changes` は、同じ場所を前に描いたときから変わったことを確かめます。
- `redraw` は、`within` ミリ秒（省略時は 500、最大 10000）以内に `invalidate()` が呼ばれることを確かめます。個別設定とテーマの後は本体が自動で描き直すため、`invalidate()` は必要ありません。
- 数えるのは、その操作を送った後の要求だけです。前の操作への反応が残っているときは、先に描かせて片付けます。定期処理からの要求は見分けられないので、`redraw` を確かめる間は止めておくか、続けて `changes` でも確かめてください。描く場所のないプラグインでは、前の操作への反応も数えます。`wait` の `redraw` は、まだ描いていない要求があればすぐに終わります。裏で続く処理の完了を待つときは、始める操作のすぐ後に置きます。
- ウィジェットは、宣言した大きさで置いたものとして `size` を伝えて描かせます。`smoke` も同じです。別の大きさは、`widget` の手順の `"size": {"width": 260, "height": 96}` で指定します。幅は 120〜480、高さは 48〜480 の整数（DIP）で、manifest と同じ範囲です。`settings` と同じく、次に指定するまでそのウィジェットはその大きさのままです。`"style": "simple"` は、manifest の `styles` のうち利用者が選んだものとして渡します。指定するまでは先頭です。
- `press` と `use` は、本体と同じく、描き直しを求められた後の新しい表示に対して操作します。そこにないボタンや部品、無効な部品、トップバーのボタンが開かないパネル、直前の検索にない候補は、失敗になります。
- 途中で終わる、規約にない行を出す、といった異常は、最後の手順の後に起きても失敗になります。`log()` の行数は常に、内容は `--show` で表示します。callback の例外は SDK が `log()` に書いて続けるので、行数にも気を付けてください。
- `widget` と `panel` は、出したままになります。`hide-widget` と `close-panel` までは、定期処理も動きます。
- 知らない項目、宣言していないウィジェット・設定・クイックアクション、権限のないイベントは、プラグインを起動する前に「Step 3: ...」の形で断ります（終了コード 3）。
- 構造は [`script.schema.json`](../sdk/schemas/script.schema.json) です。雛形とサンプルの `test.json` が例になります。

`validate`、`smoke`、`test` はアプリの承認の記録を使いません。アプリで有効にした後に実行ファイルを作り直すと、承認した内容（SHA-256）と一致しないため起動しません。設定の「プラグイン」で一度オフにしてからオンにし、確認して有効にします。

## SDK の callback

本体の版と対応機能は、`plugin.connected` で最初の描画の前に一度だけ受け取ります。`host.has(L"theme")` のように確認してから、新しい機能を使ってください。必須の機能は manifest の `requires` に書くと、対応しない本体では起動せず理由を表示します。

```cpp
plugin.connected = [&](const luardex::Host& host) { themed = host.has(L"theme"); };
```

### データの保存先

保存する内容は、`host.dataFolder` のフォルダーに置きます。本体のプロファイルの下の、そのプラグインだけの場所で、更新や削除では消えません。実行ファイルの場所から組み立てないでください。

```cpp
std::filesystem::path data;
plugin.connected = [&](const luardex::Host& host) { data = host.dataFolder; };
// 書くとき
if (!data.empty()) {
    std::error_code error;
    std::filesystem::create_directories(data, error); // 本体は作りません。
    // ...
}
```

- `data-folder` のない本体と、フォルダーがリンクになっている場合は空です。空のときに保存しないか、別の場所を使うかはプラグインで決めます。必ず必要なら、manifest の `requires` に `data-folder` を書きます。
- `connected` の中で例外を投げると、起動に失敗します。`std::filesystem` は `std::error_code` を受ける形を使ってください。
- 一時ファイルに書いてから置き換えると、途中で終了しても前の内容が残ります。短い例はウィジェット雛形のカウンター（[`main.cpp`](../sdk/templates/cpp-widgets/main.cpp)）、項目の多い例は公式サンプル `notes` の `store.h` です。
- パスには利用者名が入るので、`log()` に書かないでください。通信上の決まりは [プロトコル](plugin-protocol.md#データの保存先) を参照してください。

### 設定とイベントを受け取る

`luardex_data.h` は、個別設定とイベントの JSON を C++ の値に変えます。欠けている値や型の違う値は既定値になり、callback は失敗しません。`onEvents` に渡す関数は、下の表の順に書きます（C++20 の指示付き初期化の決まりです）。使わないものは省けます。

```cpp
#include "luardex_data.h"

plugin.event = luardex::onEvents({
    .settings = [&](const luardex::Settings& values) { goal = values.whole(L"goal", 8); },
    .theme = [&](const luardex::Theme& now) { light = now.light; },
    .power = [&](const luardex::Power& now) {
        saving = now.source == luardex::Power::Source::battery;
        luardex::invalidate();
    },
});
plugin.widget = [&](std::wstring_view, const luardex::JsonObject& settings) {
    const luardex::Settings chosen(settings); // このウィジェットの設定
    luardex::View view;
    if (chosen.flag(L"date", true)) view.label(today());
    return view;
};
```

| 関数 | 型 | 権限 |
| --- | --- | --- |
| `settings` | `Settings`（`flag`、`text`、`number`、`whole`、`has`） | 不要（`settings` の宣言） |
| `theme` | `Theme{light, highContrast, accent}` | `events:theme` |
| `media` | `Media{state, title, artist}` | `events:media` |
| `foreground` | `Foreground{app}` | `events:window` |
| `power` | `Power{source, percent, resumes}` | `events:power` |
| `display` | `Display{count, width, height, scale}` | `events:display` |
| `network` | `Network{reach, metered}` | `events:network` |
| `apps` | `Apps{names}` | `events:apps` |
| `weather` | `Weather{available, stale, city, updated, fetched, temperature, code, days, hours}` | `events:weather` |
| `other` | 名前と JSON | この SDK が知らないイベント |

CTest の `plugin-authoring` が、本体の作るイベントをこの型で読み、権限の一覧、schema、仕様の表と一致することを確かめます。

### スレッドと描画

`run()` を呼んだスレッドが render、action、event を順に実行します。文字列 view は callback の呼び出し中だけ有効です。保存する場合は `std::wstring` にコピーし、JSON データの独立した写しが必要な場合は Stringify/Parse します。render は現在の状態を読み、短時間で返すようにします。

バックグラウンドスレッドは WinRT を初期化した上で `log()` と `invalidate()` を使用できます。stdout は SDK が行単位で直列化します。状態は mutex や atomic で共有し、`run()` の終了後に `std::jthread::request_stop()` と join で回収します。入出力が不要な処理は callback から外し、更新があったときだけ invalidate します。

`Items` の描画制限に違反すると `std::invalid_argument` が発生します。callback 内のこの例外は SDK がエラー応答に変換し、項目単位の診断を log へ送ります。 [通信契約](plugin-protocol.md)

`button` と `panelButton` には、ラベルの前に描くアイコン（`glyph`）と色（`color`）を続けて渡せます。アイコンを描くのは `features` に `topbar-button-glyph` がある本体だけです。`connected` で `host.has(L"topbar-button-glyph")` を確かめ、ない本体ではアイコンが表していた内容をラベルに入れてください。

```cpp
if (glyphs) items.panelButton(L"open", L"42%", L"usage", L'\uE99A', L"#E5A93C");
else items.panelButton(L"open", L"Claude 42%", L"usage", 0, L"#E5A93C");
```

`LuardexPluginTool` の `--show` と `test.json` の `contains` では、アイコンのあるボタンは `button open "42%" glyph U+E99A opens usage #E5A93C` の形です。

`run()` は戻るときに、自分で行った WinRT の初期化を解きます。`run()` の後で WinRT を使う場合（終了時の保存で `JsonObject` を使うなど）や、WinRT のオブジェクトを `run()` の後まで持つ場合は、`main()` の最初で `winrt::init_apartment()` を呼び、それらを片付けた後に `winrt::uninit_apartment()` を呼びます。公式サンプル `notes` の `kept::Apartment` が例です。

### 展開パネル

`contributes` に `panel` を加え、ボタンを `panelButton` で作ります。次のコールバックは任意で、指定しなければ何も起きません。全部品を使う例は [sdk/templates/cpp-panel](../sdk/templates/cpp-panel/README.md) です。manifest の `requires` に `panel` と `native-ui` を書いてください。`smoke` はパネルを 1 回描画して検査します。

```cpp
plugin.render = [](std::wstring_view) {
    luardex::Items items;
    items.panelButton(L"open", L"状態", L"main"); // パネルのない本体では action(L"open") になります
    return items;
};
plugin.panel = [&](std::wstring_view) {
    luardex::View view;
    view.slider(L"volume", L"音量", volume, 0, 100, 5).toggle(L"sync", L"同期", sync);
    return view;
};
plugin.input = [&](const luardex::Input& input) {
    if (input.number) volume = *input.number;
    if (input.on) sync = *input.on;
    luardex::invalidate(); // 開いていれば描き直します
};
plugin.panelState = [&](std::wstring_view, bool open) { watching = open; };
```

文字の入力には `field` を使います。確定した文字は `input.text` に、Enter を押したかは `input.committed` に入ります。`live` を付けない欄では、常に確定した文字です。

```cpp
plugin.connected = [&](const luardex::Host& host) { typed = host.has(L"view-field"); };
plugin.panel = [&](std::wstring_view) {
    luardex::View view;
    if (typed) view.field(L"add", L"新しい項目", {}, L"入力して Enter"); // value を空で返すと、確定の後に欄が空になります
    for (const auto& item : items) view.text(item);
    return view;
};
plugin.input = [&](const luardex::Input& input) {
    if (input.id == L"add" && input.committed && !input.text->empty()) items.push_back(*input.text);
    luardex::invalidate();
};
```

`live` を付けた欄では、受け取った `input.text` を次のビューの `value` に返してください。そうしておくと、消すボタンなどで `value` を空にしたときに、書きかけも消えます。`image` は 1 つのビューに 4 個までです。

SDK 0.10 で加えた部品（`image`、`field`、`grid`、`chart`）は、対応しない本体ではビュー全体が拒否されます。上のように `host.has` で確かめるか、`requires` に `view-field` などの機能名を書いてください。

`panelState` は、開いている間だけ必要な処理（値の監視など）の開始と停止に使います。`input` はすぐに返し、時間のかかる処理は別のスレッドで行います。

### ウィジェット

manifest の `widgets` で宣言し、次のコールバックでビューを返します。CLI の `smoke` で描画を確認し、開発プロファイルに置いて設定の「デスクトップに置く」で表示します。時計、システム情報、カウンターの全体の例は [sdk/templates/cpp-widgets](../sdk/templates/cpp-widgets/README.md) です。 [仕様](plugin-protocol.md#ウィジェット)

```cpp
plugin.widget = [&](std::wstring_view id, const luardex::JsonObject& settings) {
    luardex::View view;
    view.text(id == L"clock" ? now() : L"", L"title"); // now() はプラグイン側の関数
    return view;
};
plugin.widgetState = [&](std::wstring_view, bool shown) { if (!shown) stopTimer(); };
```

置いた大きさに合わせて描き分けるときは、`widget` の中で `luardex::widgetSize()` を呼びます。部品を置ける範囲が DIP で返り、大きさが変わると本体がもう一度描かせます。大きさを伝えない本体と、`widget` の外では空です。

```cpp
plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
    const auto room = luardex::widgetSize().value_or(luardex::Size{200, 80}); // 伝えない本体での仮の値
    luardex::View view;
    view.text(now(), L"title");
    if (room.height >= 160) view.grid(7, month()); // 低いウィジェットでは時刻だけ
    return view;
};
```

### ランチャー検索

`contributes` に `search`、`permissions` に `launcher:query` を書き、次の 2 つを指定します。四則演算、単位換算、コピーするコマンドの全体の例は [sdk/templates/cpp-search](../sdk/templates/cpp-search/README.md) です。 [仕様](plugin-protocol.md#ランチャー検索)

```cpp
plugin.search = [&](std::wstring_view query) {
    luardex::Results results;
    if (query == L"hello") results.add(L"hello", L"こんにちは", L"選ぶと記録します", L"例");
    return results;
};
plugin.activate = [&](std::wstring_view id) { luardex::log(L"chosen " + std::wstring(id)); };
```

語は、検索ウィンドウとアプリ一覧（ランチャー）の入力欄の両方から届きます。送る条件は[仕様](plugin-protocol.md#ランチャー検索)にあります。

`search` はすぐに返してください。500 ms を超えた結果は表示されません。CLI の `smoke --search "語"` は 1 回だけ問い合わせて件数を表示します。

#### 検索ごとに候補を管理する

C++ SDK 0.15.0-preview.1 から、同じ ID が別の検索にも現れる場合は、世代番号を使って選択と候補を照合できます。次の例は直近の検索だけを保持します。入力した語や `query` の参照は保存しません。

```cpp
std::optional<std::uint64_t> current;
plugin.searchWithContext = [&](const luardex::SearchRequest& request) {
    current = request.generation;
    luardex::Results results;
    if (request.query == L"hello") results.add(L"hello", L"こんにちは");
    return results;
};
plugin.cancelSearch = [&](std::uint64_t generation) {
    if (current == generation) current.reset();
};
plugin.activateWithContext = [&](std::wstring_view id, std::uint64_t generation) {
    if (current != generation || id != L"hello") return;
    current.reset();
    luardex::log(L"chosen hello");
};
```

- `searchWithContext` と `activateWithContext` は、指定した方だけそれぞれ `search` と `activate` に優先します。`request.limit` は 1〜8 件で、SDK は先頭からこの件数までを返します。世代番号と件数を省略する従来の検索では 0 と 8 を使います。
- `run` は受信順に同じスレッドで処理します。`cancelSearch` は実行中の `search` が戻った後に届きます。重い索引作成は別スレッドで進め、検索では準備済みの候補を返してください。すべての世代にキャンセル通知が届く保証はないので、新しい検索でも古い候補を破棄します。

### クイックアクション

manifest の `quickActions` に ID と名前を書き、`quickAction` で実行します。[公開契約](plugin-protocol.md#クイックアクション)

```cpp
plugin.quickAction = [&](std::wstring_view id) {
    if (id != L"reset") return luardex::ActionResult{false, L"この操作はありません"};
    counter = 0;
    return luardex::ActionResult{true, L"戻しました"};
};
```

3 秒以内に返してください。CLI の `smoke --quick-action reset` は 1 回実行して結果を表示します（指定しなければ実行しません）。

### バックグラウンドで状態を更新する例

ボタン操作から処理を 1 件渡し、完了した値だけを render が取得します。以下は標準ヘッダー `<atomic>`、`<condition_variable>`、`<thread>`、`<utility>` を追加する場合の例です。

```cpp
std::mutex mutex;
std::condition_variable_any ready;
unsigned pending = 0;
std::atomic<unsigned> count = 0;
std::jthread worker([&](std::stop_token stop) {
    winrt::init_apartment();
    while (!stop.stop_requested()) {
        std::unique_lock lock(mutex);
        if (!ready.wait(lock, stop, [&] { return pending != 0; })) break;
        const auto presses = std::exchange(pending, 0u);
        lock.unlock();
        count.fetch_add(presses);
        try { luardex::invalidate(); } catch (const std::runtime_error&) { break; }
    }
    winrt::uninit_apartment();
});

luardex::Plugin plugin;
plugin.render = [&](std::wstring_view) {
    luardex::Items items;
    items.number(count.load()).button(L"add", L"Add");
    return items;
};
plugin.action = [&](std::wstring_view id) {
    if (id != L"add") return;
    {
        std::lock_guard lock(mutex);
        ++pending;
    }
    ready.notify_one();
};
const int result = luardex::run(plugin);
worker.request_stop();
worker.join();
return result;
```

### 表示中だけ定期処理を動かす

`sdk/cpp/luardex_refresher.h` の `luardex::Refresher` は、専用のスレッドで一定の間隔ごとに処理を呼びます。処理を省くと `invalidate` を送ります。`panelState` と `widgetState` で開始と停止を切り替え、何も表示していない間は動かさないでください。`start`、`every`、`stop` は `run()` の callback のスレッドから呼びます。間隔は 100 ms より短くなりません。

callback の後ろでは本体の次の要求が待っているため、`start` と `stop` は実行中の処理の終了を待たずに戻ります。処理が使うハンドルなどは処理のスレッドだけで扱い、後始末は `stopped`（最後の処理の後に同じスレッドで呼びます）で行ってください。`Refresher` は、処理が使う物より後に宣言します。

```cpp
luardex::Refresher timer;
plugin.widgetState = [&](std::wstring_view, bool shown) {
    if (shown) timer.every(std::chrono::seconds(2), [&] { sample(); luardex::invalidate(); }, true);
    else timer.stop();
};
```

### 見本（preview）

`plugin.json` の `preview` に、表示の例を書けます。設定の「詳しく」に、プログラムを起動せずに描きます。部品は[ビュー](plugin-protocol.md#ビュー)と同じで、押しても何も起きません。実際の値と取り違えないように、例だと分かる内容にしてください。個人の情報は書かないでください。4 つの雛形の `plugin.json` に例があります。`new` で作ったら、自分のプラグインの内容に直してください。

```json
"preview": {"view": {"type": "column", "children": [
  {"type": "label", "text": "例"},
  {"type": "number", "value": 25, "unit": "分"},
  {"type": "button", "id": "start", "label": "開始"}
]}}
```

上限は JSON で 4096 文字、部品 24 個です。見本は幅 360 DIP までで、ウィジェットと違って高さに合わせて全体を描きます（一覧はウィジェットと同じく 6 行までで、見本では残りを「ほか N 行」と示します）。高さが 4000 DIP を超える分は切り、「続きは表示していません」と示します。`image` は使えません。`LuardexPluginTool validate` が確かめ、誤りがあれば終了コード 3 で理由を示します。本体は、誤った見本を出さないだけで、プラグインは動かせます。

### 公式サンプル

時計、CPU・メモリ、GPU、音楽、Pomodoro、水分補給、PC の状態、ファイル検索、天気、カレンダー、メモ、やること、GitHub、ストップウォッチ、ワークスペース連携、Everything 検索、OBS の状態の 17 個は、リポジトリの `samples/plugins`（SDK の zip では `sdk/samples`）にあります。ビルドと導入の手順は、そのフォルダーの README にあります。`obs-status` のフォルダーには、OBS Studio の側で状態ファイルを書き出す Lua スクリプト（`luardex-obs-status.lua`）もあります。OBS への入れ方は、同じ README の「OBS の状態」にあります。

## プラグインを配る

今できる配り方は、ファイルを渡すことです。

1. `LuardexPluginTool pack` で、1 つの `.luardex-plugin` ファイルにします。`inspect` は `id`、版、宣言、ファイルの SHA-256 を表示します。条件は [パッケージ](plugins.md#パッケージluardex-plugin) にあります。
2. そのファイルを渡します（自分のリポジトリの GitHub Releases に添付するなど）。受け取った人は、設定の「プラグイン」の「追加」でファイルを選びます。追加しただけでは動かず、確認して有効にしてから動きます。SHA-256 も一緒に示すと、受け取った人がファイルを確かめられます。

**公開の一覧から探して導入することは、まだできません。** 一覧の公開先（GitHub Pages）は未公開で、一覧に署名する本番の鍵もまだありません。一覧の形式と登録の手順は、リポジトリの [プラグインの一覧](https://github.com/tstyr/Luardex/blob/main/docs/plugin-registry.md#一覧に載せる作者) にありますが、今は登録しても利用者の画面には出ません。状況は同じ文書の[今の状態](https://github.com/tstyr/Luardex/blob/main/docs/plugin-registry.md#今の状態)で確かめてください。

## 配布物

Windows Release CI の `plugin-sdk-x64-<コミット>` artifact には、SDK の zip（SDK、C++ 雛形、CLI、仕様）と、外部ビルドと実行検証の JSON があります。`sdk/VERSION.json` で SDK の版とコミットを確認します。

ローカルで[作った SDK](#sdk-を手に入れる) を外部ビルドで確かめるには、次を実行します。

```powershell
.\packaging\Build-PluginSdk.ps1 -Output .\outputs\Luardex-plugin-sdk-win-x64.zip
Expand-Archive .\outputs\Luardex-plugin-sdk-win-x64.zip .\work\plugin-sdk
.\tests\Plugin-External.ps1 -Sdk .\work\plugin-sdk\sdk -Template .\work\plugin-sdk\sdk\templates\cpp-topbar -Tool .\work\plugin-sdk\bin\LuardexPluginTool.exe -Report .\work\plugin-external.json
```

通常のポータブル ZIP と別の開発者用 artifact です。
