# 外部プラグインの開発

[C++ トップバー雛形](../sdk/templates/cpp-topbar/README.md) を別フォルダーへコピーし、同じ版の SDK と CLI を使用します。SDK は `cpp/` と `schemas/` を含むフォルダーです。Visual Studio 2022、C++ x64、Windows SDK と CMake でビルドします。

## CLI

```powershell
LuardexPluginTool.exe validate --plugin-dir .\dist --json
LuardexPluginTool.exe smoke --plugin-dir .\dist --json
LuardexPluginTool.exe smoke --plugin-dir .\dist --action greet --expect-change --json
LuardexPluginTool.exe pack --plugin-dir .\dist --out .\sample.luardex-plugin --json
LuardexPluginTool.exe inspect --package .\sample.luardex-plugin --json
```

`pack` と `inspect` はプラグインを実行せず、配布用の 1 ファイルを作成・確認します。条件は [パッケージ](plugins.md#パッケージluardex-plugin) を参照してください。

| 終了コード | 意味 |
| --- | --- |
| 0 | 要求された工程をすべて実施 |
| 2 | 引数が不正 |
| 3 | manifest、entry、API またはアプリの表示先が不適合。`pack` と `inspect` ではパッケージの拒否 |
| 4 | 実行検証に失敗 |

`validate` は実行せず、manifest・entry・アプリで提供する表示先を検査します。`smoke` は通常のユーザー権限で起動し、initialize、topbar render（`topbar` がある場合）、宣言したウィジェットの描画、shutdown、終了状態を検査します。`--action ID` は描画に存在するボタンだけを 1 回通知します。`--expect-change` はその通知の後に invalidate と描画の変化を確認します。`--json` の標準出力は 1 個の JSON オブジェクトで、`steps` に各工程の `phase`、`ok`、`code`、`message` が入ります。

`validate` と `smoke` はアプリの承認の記録を使いません。アプリで有効にした後に実行ファイルを作り直すと、承認した内容（SHA-256）と一致しないため起動しません。設定の「プラグイン」で一度オフにしてからオンにし、確認して有効にします。

## SDK の callback

本体の版と対応機能は、`plugin.connected` で最初の描画の前に一度だけ受け取ります。`host.has(L"theme")` のように確認してから、新しい機能を使ってください。必須の機能は manifest の `requires` に書くと、対応しない本体では起動せず理由を表示します。

```cpp
plugin.connected = [&](const luardex::Host& host) { themed = host.has(L"theme"); };
```

`run()` を呼んだスレッドが render、action、event を順に実行します。文字列 view は callback の呼び出し中だけ有効です。保存する場合は `std::wstring` にコピーし、JSON データの独立した写しが必要な場合は Stringify/Parse します。render は現在の状態を読み、短時間で返すようにします。

バックグラウンドスレッドは WinRT を初期化した上で `log()` と `invalidate()` を使用できます。stdout は SDK が行単位で直列化します。状態は mutex や atomic で共有し、`run()` の終了後に `std::jthread::request_stop()` と join で回収します。入出力が不要な処理は callback から外し、更新があったときだけ invalidate します。

`Items` の描画制限に違反すると `std::invalid_argument` が発生します。callback 内のこの例外は SDK がエラー応答に変換し、項目単位の診断を log へ送ります。 [通信契約](plugin-protocol.md)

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

### 公式サンプル

時計、CPU・メモリ、GPU、メディア操作、Pomodoro、水分補給、PC の状態の 7 つは、リポジトリの `samples/plugins`（SDK の zip では `sdk/samples`）にあります。ビルドと導入の手順は、そのフォルダーの README にあります。

## 配布物

Windows Release CI の `plugin-sdk-x64-<コミット>` artifact を展開すると、SDK、C++ 雛形、CLI、仕様、外部ビルドと実行検証の JSON が揃います。`sdk/VERSION.json` で SDK の版とコミットを確認します。

ローカルで生成する場合は、本体の Release をビルドしてから実行します。

```powershell
.\packaging\Build-PluginSdk.ps1 -Output .\outputs\Luardex-plugin-sdk-win-x64.zip
Expand-Archive .\outputs\Luardex-plugin-sdk-win-x64.zip .\work\plugin-sdk
.\tests\Plugin-External.ps1 -Sdk .\work\plugin-sdk\sdk -Template .\work\plugin-sdk\sdk\templates\cpp-topbar -Tool .\work\plugin-sdk\bin\LuardexPluginTool.exe -Report .\work\plugin-external.json
```

通常のポータブル ZIP と別の開発者用 artifact です。
