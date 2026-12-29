# 外部作者から見た Luardex API 0 の実験

対象は [main の 5e5e45f](https://github.com/tstyr/Luardex/tree/5e5e45f3003f0bf5f1540fe16216d29b65824af5)、
manifest 1、C++ SDK 0.14.0-preview.1。[公開契約](../../../docs/plugin-protocol.md) と
[スキーマ](../../../sdk/schemas) を使い、Linux の模擬ホストから 4 言語の実プロセスへ接続した。
このディレクトリだけで試す実験で、本体・SDK・配布物のビルドには組み込まない。

**通信には 4 言語とも使える。配布では実行形式と同梱物が選択を左右する。**
たとえば C# はランタイム同梱方法だけで、同じ機能が現行のパッケージ容量を超える場合と収まる場合に分かれた。
既存資産を移すときは、検索結果やコマンド出力を変換し、表示と入力を Luardex の部品に接続するところから始められる。

## 再現する

リポジトリのルートから実行する。検証環境は Debian 13 x86-64、Python 3.12.14、jsonschema 4.26.0、
Node.js 24.22.3（型除去で .mts を実行）、Rust 1.101.0 と Cargo、.NET SDK 10.0.405。
初回はパッケージ取得のためにネットワークが必要。Python の検査依存は既存テストと共通。
Rust の serde_json はテスト用プログラムだけで使う。C# は標準の System.Text.Json を使用。

```sh
python3.12 -m venv work/interop
. work/interop/bin/activate
python3 -m pip install --only-binary=:all: --require-hashes -r tests/portable/sdk-schema-requirements.txt
python3 tests/portable/test_plugin_script_schema.py -v
tests/plugins/interop/run.sh
tests/plugins/interop/publish.sh
```

`run.sh Flow` のようにクラス名で絞れる（ビルドは共通）。CI への追加はしていない。
[模擬ホスト](test_interop.py) はパイプを開いたまま応答 ID、通知と結果の形を検査する。
5 秒はテストの停止判定用であり、Windows の応答時間を保証しない。テスト入力はすべて合成データ。
型検査だけを追加で行う場合は次のとおり。

```sh
npm install --prefix work/types --ignore-scripts typescript@5.9.3 @types/node@24.19.5
work/types/node_modules/.bin/tsc --strict --target esnext --module nodenext --noEmit \
  --types node --typeRoots work/types/node_modules/@types tests/plugins/interop/widget/plugin.mts
```

### 確認した範囲

| 対象 | 検証結果と作者への注意 |
| --- | --- |
| 共通 | [既存 fixture](../fixtures/v0) の valid / invalid / negotiation と公開スキーマを照合。各プロセスに旧 initialize、未知キー、不正 JSON・envelope、初期化前 render、異なる API 版、未知要求・通知、最大 ID、shutdown を送った。起動前の manifest 適合判定は模擬していない |
| フレーム | BOM、CRLF、64 KiB ちょうどと超過、改行なし EOF を確認。Rust の split と C# の ReadLine は末尾断片を渡すため初版が誤応答した。LF を確認してから処理するよう修正し、4 言語共通の回帰テストを追加 |
| [Python](flow/plugin.py) | UTF-16 の検索語上限、候補の件数・一意性・並び、取消、旧世代と候補外 ID の選択を検査。選択するとタイトルをトップバーに表示。検索語を保存・外部送信しない |
| [TypeScript](widget/plugin.mts) | 実際に Python を子プロセスとして実行し、更新操作、非ゼロ終了、壊れた UTF-8・JSON、複数行、長すぎる文字列、フォーカスなしを確認。20 秒待つ処理の途中で render を返し、非表示で中止して終了できた |
| [Rust](rust/src/main.rs)・[C#](csharp/Program.cs) | 電源イベントが来る前も描画可能。合成した power.changed の残量 72 と残量なしに対して invalidate と 72% / — を確認。Windows の電源 API と権限設定は呼ばない |
| [manifest](csharp/plugin.json) と台本 | 4 個の manifest、[検索台本](flow/test.json)、[電源台本](power-test.json) をスキーマ検査。entry 名は Windows 配布時の想定。CLI による台本の実行は未検証 |

新規 12 件と既存スキーマ 7 件が通過。各実装は担当する API の最小例で、完全な SDK ではない。
例えば全入力での JSON 深さ 32 の強制、重複キー、過大入力の回収、連続通知の負荷は保証しない。
スキーマとネイティブ検査にも差がある。検索タイトルの「😀」41 個は 41 コードポイントだが
82 UTF-16 単位。同一 ID の 2 候補とともに schema を通り、[ホストの判定](../../../src/plugins/plugin_protocol.cpp) では拒否対象になる。
アダプターで無効な行を省き、元の行番号から ID を作る。起動中に候補集合を差し替える設計なら世代ごとの対応表を保持する。

## 何を再利用できるか

参照先は確認したリビジョンに固定した。各製品の起動・プラグインの直接ロードは行っていない。

| 製品 | 再利用の単位と境界 |
| --- | --- |
| [Flow Launcher](https://github.com/Flow-Launcher/Flow.Launcher/blob/603d3bfe99fae217e812324ee55d4979e8290afd/Flow.Launcher.Plugin/Result.cs) | **変換を検証**。[例](flow/results.json) のように Result の Title、SubTitle、Score をローカル配列に取り出す。Python がタイトルを部分一致検索し、得点順で返す。JSON-RPC プラグインの起動、Action、IcoPath、クリップボード操作は引き継がない |
| [PowerToys Run](https://github.com/microsoft/PowerToys/blob/2497df127931d6b9a668f0107304669b0e257580/src/modules/launcher/Wox.Plugin/Result.cs) | **ソース照合**。同じ 3 フィールドに射影できる。[IPlugin](https://github.com/microsoft/PowerToys/blob/2497df127931d6b9a668f0107304669b0e257580/src/modules/launcher/Wox.Plugin/IPlugin.cs) の Init、Query と Action デリゲートは .NET 側に依存する。作者が共通ロジックをライブラリ化し、選択時だけローカル ID で呼ぶ案。Command Palette は別契約で対象外 |
| [YASB](https://github.com/amnweb/yasb/blob/2e5cf2ddaec84814041e257d1ebdb717baf3b2be/schema.json#L5506) | **出力を検証**。CustomWidget の return_format が string なら 1 行、json ならこの例では独自に text キーを選ぶ。既存スクリプトだけ再利用し、YAML、run_cmd 文字列、CSS、ラベル式や更新周期は取り込まない |
| [GlazeWM](https://github.com/glzr-io/glazewm/blob/5709ad0a3c7c386bbc3e38166a865ffc12937515/packages/wm-cli/src/lib.rs) | **合成応答を検証**。query workspaces の [data.workspaces](https://github.com/glzr-io/glazewm/blob/5709ad0a3c7c386bbc3e38166a865ffc12937515/packages/wm-common/src/ipc.rs) から [hasFocus](https://github.com/glzr-io/glazewm/blob/5709ad0a3c7c386bbc3e38166a865ffc12937515/packages/wm-common/src/dtos/workspace_dto.rs) が真の 1 件を選ぶ。[複数画面の例](widget/workspaces.json) では isDisplayed が 2 件ある。表示のみでフォーカスやウィンドウ配置を変えない |
| [Rainmeter](https://github.com/rainmeter/rainmeter/blob/3213a6e96db42e35a9668addfae36a4cf4eb10f0/Library/CommandHandler.cpp) | **設計のみ**。Measure が参照する元スクリプトの値を共有する。スキンそのものが必要なら既存の Rainmeter に任せ、利用者が登録した特定のスキンと [Bang の受け渡し](https://github.com/rainmeter/rainmeter/blob/3213a6e96db42e35a9668addfae36a4cf4eb10f0/Library/Rainmeter.cpp) を quickAction ID に対応付ける案。自由入力のコマンド、INI の解釈、DLL のロードは扱わない |

### 手元のスクリプトで表示だけを試す

次はリポジトリのルートから、信頼するコマンドを絶対パスと引数に分けて与える例。
起動後に下の JSON を 1 行ずつ入力する。`invalidate` が届いてから render を送ると「23°C」を含む view が返る。

```sh
node tests/plugins/interop/widget/plugin.mts json "$(command -v python3)" -c 'import json; print(json.dumps({"text":"23°C"}))'
```

```jsonl
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"io.github.example.snapshot","features":["widget","native-ui"]}}
{"jsonrpc":"2.0","method":"widget.shown","params":{"widget":"status"}}
{"jsonrpc":"2.0","id":2,"method":"render","params":{"target":"widget","widget":"status"}}
{"jsonrpc":"2.0","method":"shutdown"}
```

`json` の代わりに `string` または `glazewm` を指定できる。後者は実行ファイルの後に
`query workspaces` を渡す想定。実行するプログラムは開発者が固定する。RPC や表示データから
コマンドは作らない。execFile はシェルを使わないが、任意のスクリプトは利用者権限で動く。
このデモの 5 秒と出力 1 MiB は単発取得の例に限る。中止対象は直接の子だけで、終了要求を無視する子や孫の回収は未検証。

## 開発と配布で詰まるところ

[作者向け CLI](../../../docs/plugin-development.md) は new → validate → smoke → test → pack → inspect まで揃い、
C++ は宣言 UI、型付きイベント、描画通知を SDK で扱える。一方、[wire](../../../sdk/cpp/luardex_wire.h) は
Windows.h と WinRT JSON を使う。Linux で他言語の作者が手軽に流用できるのは JSON 契約とテストデータ。
[起動処理](../../../src/plugins/plugin_host.cpp) が渡すコマンドラインは entry のみ。インタープリターに
ファイル名を渡す方式はそのまま使えない。

- Python はコードと results.json を含む専用 exe にまとめるか、専用のランチャーから Python を起動する。
  TypeScript は JS にビルドし、実行先と引数を固定した専用 exe に収める。どちらも Windows 用には未作成。
- Rust は Windows ターゲットでビルドした power-probe.exe と manifest が候補。今回ビルドしたのは Linux 版。
- C# は次の 3 通りを比較した。ランタイムを事前導入できるなら framework、同梱が必要なら compressed をまず試す。
  初回展開、起動時間、Job 内でのメモリは別途計測が必要。

### Windows x64 の配布サイズ

[publish.sh](publish.sh) で Linux 上から .NET 10.0.405、Release、win-x64、単一ファイル、デバッグ記号なしで
発行し、PowerProbe.exe が PE32+ x86-64 であることを確認した。単位はバイト。
[現行の格納方式](../../../src/update/package.cpp) に合わせ、exe と 249 バイトの plugin.json を
ZIP_STORED にしたサイズを測った。LuardexPluginTool で作ったパッケージの数値ではない。

| 発行方式 | exe 実測 | ZIP 推定 | 64 MiB との比較 |
| --- | ---: | ---: | --- |
| framework（.NET 10 が必要） | 178,655 | 179,128 | 範囲内 |
| self-contained（同梱） | 73,552,893 | 73,553,366 | 超過 |
| compressed（同梱、.NET 内部圧縮） | 37,604,917 | 37,605,390 | 範囲内 |

SDK 更新などで値は変わる。[配布条件](../../../docs/plugins.md) は 64 ファイル、展開後 128 MiB、
パッケージ 64 MiB。内部圧縮は exe 内だけに用いる。容量に収まっても起動成功は保証されない。
承認で照合する SHA-256 は entry のもの。別ファイルの JS、DLL、設定で実行するコードが変わる配布では
更新時に同一 exe でも挙動が変わり得る。コードを同梱するか、補助ファイルの一覧とハッシュを承認に含めることを提案する。

## 実装から導いた改善案（未実装）

1. **応答と計算を分離する。** 現行の 1 個体 1 worker と描画キャッシュを活用する。
   TypeScript 例は shown / 更新で取得を始め、render は直近の値を返し、完了時に invalidate を送る。
   長時間処理にはプラグイン内でジョブ ID を付け、進捗表示と取消ボタンを view に置ける。表示終了時の継続可否は作者が決める。
   定期監視は必要なプラグインだけで行い、常駐が要らない処理には既存の quickAction 単独の遅延起動を使う。
2. **検索の非同期処理を SDK から扱えるようにする。** [現在の C++ ループ](../../../sdk/cpp/luardex_plugin.h) は
   search(query) の間に次の通知を処理できず、activate(id) に generation が届かない。
   既存コールバックを残し、query・generation・limit・取消トークンを受ける版を追加する。
   入力ループを空け、応答は元の RPC ID に一度だけ返す。取消時は空配列で完了し、遅着した結果と選択は世代で捨てる。
   現行ホストは検索を 500 ms で打ち切るため、重い索引作成は検索の外で行う。検索語は記録・外部送信しない。
3. **ホスト保護と作者の資源選択を分ける。** [現行の既定値](../../../src/plugins/plugin_host.h) は
   Job 内 4 プロセス、各 256 MiB、CPU はマシン全体の 25%（Windows が拒否すれば CPU 上限なし）。
   高機能なプラグインでは、利用者が個別に選べる上限と上限なしを用意し、作者の推奨値と実測値を分けて表示する案がある。
   上限なしでは Job のメモリ・個数・CPU の該当フラグを設定しない。終了時の一括回収、承認、セーフモード、
   ホスト側のキュー・行長・応答期限は維持する。コアの待機負荷と利用者が選んだ処理の負荷は別々に計測し、合計も表示する。
   この PR は本体の既定値や制限を変更しない。
4. **配布と診断を言語に依存させない。** SDK の版ごとに schema、fixture、台本と Linux で使える模擬ホストを
   一緒に公開する。manifest の静的検査、実ファイル・起動可否、同梱物容量の判定を分ける。
   本体では標準エラーが破棄されるので、開発用 CLI で RPC ID、method、所要時間、サイズ、終了理由だけを記録できるとよい。
   検索語、入力値、実パス、通知本文は残さない。新しい能力は features と requires で判定し、
   未対応の環境では既存の表示・検索手段に戻すか、必須の場合は有効化前に理由を示す。

## Windows 実機検証待ち

- [C++ ホスト](../../../src/plugins/plugin_host.cpp)・WinRT パーサーとの実通信、Windows のパイプ、Job・子プロセス回収、
  CPU 制御、起動 3 秒・通常応答 500 ms・停止 500 ms の適合、CPU・PWS・GPU、スリープと復旧。
- 発行した 2 方式（framework / compressed）を別々に validate、smoke、test（power-test.json）、
  pack、inspect し、開発プロファイルで承認・更新・権限取消・再起動を確認する。Windows 向け CLI は今回未実行。
- 実画面の入力・DPI・マルチモニター、各外部製品との実 IPC とバージョン差。公開契約上の適合と Windows 動作は別々に判定する。
