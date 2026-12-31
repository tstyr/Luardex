# Linux で Luardex の計算部分をテストする

C++20 コンパイラー、CMake 3.26 以上、Make または Ninja を使います。
リポジトリのルートで、テスト専用の CMake プロジェクトを指定します。
Windows SDK、管理者権限、テスト用プラグインは不要です。

```sh
cmake -S tests/portable -B work/portable-tests -DCMAKE_BUILD_TYPE=Debug -DLUARDEX_SANITIZE=ON
cmake --build work/portable-tests --parallel 4
ctest --test-dir work/portable-tests --parallel 4 --output-on-failure --no-tests=error
```

`LUARDEX_SANITIZE=ON` で AddressSanitizer と UndefinedBehaviorSanitizer を有効にします。
未定義動作が見つかると、そのテストは失敗します。コンパイラーを替えるときは初回の
`cmake` に `CXX=clang++` などを付け、別のビルド先を指定してください。
[GitHub Actions](../../.github/workflows/portable-tests.yml) では Ubuntu 上の GCC と Clang を使います。

## 調べられること

- Windows の CTest と同じソースで、見た目エディタの値、フレーム計測、キー列、通知の間隔、
  トレイの候補、カプセルとパネルの動き、設定の配置を検査します。
- `notice-timeline` は通知の世代、順序、削除待ちを 1 本の合成時系列で検査します。欠番の後の一覧照合、
  ID の再利用、一覧の取得・ID 読み・削除の途中の許可取消と再許可、取得の失敗を含みます。
  Windows の型だけを [代替](notices/services/app_catalog.h) にします。結果の反映は
  `notifications.cpp` の順序を写したもので、本体の反映処理は実行しません。
- `update-rules` は版の長さ・順序とパッケージ内のパスの制限、`plugin-counters` は
  応答時間の集計、直近 64 件の入れ替えと高負荷の判定を検査します。`plugin-demand` は、
  有効なプラグインのどれを起動し、待たせ、終えるかの判断を検査します。実際のプロセスでの動きは
  Windows の `plugin-on-demand` が受け持ちます。この 3 件はこのプロジェクトでのみ登録しています。
- `plugin-list-cache` は設定ページが持つプラグイン一覧の控えについて、読み直す条件と、古い読み取りや空の結果を
  残さないことを検査します。このプロジェクトでのみ登録しています。
- `github-store` はリポジトリの入力、Releases API の応答、`.sha256`、署名のない一覧、接続先の規則を検査します。
  公開する [catalog.json](../../registry/catalog.json) がサンプルの `plugin.json` と合うことも確かめます。
- `widget-arrange` は Windows と共通の配置・吸着・履歴・複数画面のシナリオを実行します。
- `widget-stacks` は、重ねたウィジェットの順、切り替え、出入り、ホイールと点の計算を検査します。
  この 2 つのターゲットだけ [Win32 の矩形と倍率計算の代替](geometry/core/common.h) を使います。
  実際の DPI 通知と Explorer のデスクトップ上の操作は Windows で確認します。
- `theme-pack-ambient` はテーマパックの読み書き、個人の設定が入らないこと、範囲と拒否、適用と元に戻す、
  アルバムアートの色の抽出、コントラスト、色の移り変わりが止まることを検査します。アプリと同じ `Config` を使い、
  Windows のヘッダーだけ [代替](config/core/common.h) に替えます。ファイルの選択、確認画面、実際の表示は
  Windows で確認します。このプロジェクトでのみ登録しています。
- 対象を増やすときは [CMakeLists.txt](CMakeLists.txt) の `scenario` にテスト名と実際のソースを
  指定します。既存のテストは Windows と名前を合わせます。リリース構成でも検査が残るように、
  条件を満たさないときはメッセージを出して非ゼロで終了します。

Linux と Windows では `wchar_t` の幅が違います。UTF-16 の境界、実際のファイル操作、レジストリ、
プラグインとの通信、描画、更新と復旧は Windows で確認してください。
[Windows のビルドと CTest](../../CONTRIBUTING.md) と
[Windows 11 実機の検証手順](../../docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md) も参照してください。

## SDK の JSON を検査する

[Plugin SDK schemas](../../.github/workflows/sdk-schema.yml) は、公開する Draft 2020-12 スキーマと、
サンプル・雛形の manifest と台本を Ubuntu で検査します。[manifest の例](../plugins/fixtures/manifest-cases.json)
は、Windows の CTest `plugin-authoring` が本体のパーサーでも読み、両方の判定を照合します。
manifest の規則を変えるときは、この例にも加えてください。SDK 内の参照は同梱のファイルから解決します。リポジトリのルートで、Linux の Python 3.12 を使って再現できます。

    python3.12 -m venv work/sdk-schema-venv
    work/sdk-schema-venv/bin/python -m pip install --only-binary=:all: --require-hashes -r tests/portable/sdk-schema-requirements.txt
    work/sdk-schema-venv/bin/python tests/portable/test_plugin_script_schema.py -v

検査用の Python パッケージは本体や SDK の配布物に含まれません。
