# プラグインの一覧（レジストリ）

GitHub Releases に置いたプラグインのパッケージを、GitHub の静的な一覧から探す仕組みです。サーバーは持ちません。 [Issue #400](https://github.com/tstyr/Luardex/issues/400)

取得元は 3 つに分け、画面と導入前の確認で必ず示します（`PluginTrustTier`）。

| 区分 | 取得元 | 確かめること | 使える条件 |
| --- | --- | --- | --- |
| 公式・署名済み | 署名した `index.json`（下の「仕組み」） | 一覧の署名、`sequence`、大きさ、SHA-256、宣言 | 鍵を組み込んだビルド |
| GitHub 一覧・未署名 | [registry/catalog.json](../registry/catalog.json)（[下の節](#署名のない一覧とリポジトリからの取得)） | HTTPS、大きさ、宣言。SHA-256 は記載がある場合だけ | 鍵のないビルド |
| GitHub 直接・未署名 | 利用者が入力したリポジトリの Releases | HTTPS、大きさ。SHA-256 は同じリリースに `.sha256` がある場合だけ | いつも |

鍵を組み込んだビルドは、署名した一覧だけを使います。署名した一覧を使えないときも、署名のない一覧には切り替えません。

**一覧に載っていることは、安全の保証ではありません。** プラグインは利用者の権限で動きます（[セキュリティ](plugins.md#セキュリティ)）。

## 今の状態

| 部分 | 状況 |
| --- | --- |
| 一覧の形式、検査と作成のスクリプト、PR での検査、静的なページ | 実装済み。CTest `registry-build` |
| 本体側の読み取り、検索、更新の判定、取得と展開（`src/plugins/plugin_registry.h`） | 実装済み。CTest `plugin-registry` |
| ストアのウィンドウと、設定での導入済みの更新の表示 | 実装済み。状態と並びは CTest `plugin-gallery`、配置は `settings-layout` |
| 署名のない一覧とリポジトリからの取得（`src/plugins/github_store.h`） | 実装済み。規則は [移植用のテスト](../tests/portable/README.md) `github-store`、取得と展開は代わりのサーバーを使う `plugin-gallery`。今のビルドはこちらを使う |
| 一覧の署名の鍵 | 未発行。このソースから作るビルドは、署名した一覧を使わない |
| GitHub Pages | 未公開。有効化と公開は管理者が行う |
| 載っているプラグイン | 署名する一覧はなし。署名のない一覧には公式サンプル 14 件があり、どれもパッケージは未公開（ソースの案内だけ） |

Windows 11 の実機と、実際の GitHub Pages・Releases に対しては確認していません。

## 仕組み

```text
registry/plugins/<id>.json          一覧の元。1 プラグイン 1 ファイル
  └ registry/Build-Registry.ps1     検査して index.json を作る（同じ入力から同じバイト列）
registry/revoked-keys.txt           失効させた鍵の ID。すべての一覧に入る
registry/published/index.json       署名する一覧と index.json.sig（管理者が作ってコミットする）
  └ Plugin Registry ワークフロー    手動で GitHub Pages へ公開する
https://tstyr.github.io/Luardex/    index.json、index.json.sig、一覧のページ
GitHub Releases                     パッケージ（.luardex-plugin）
```

`index.json` は `registryVersion`（1）、`sequence`、`generatedAt`、`plugins` を持ちます。鍵を失効させるときだけ `revokedKeyIds` が加わります。形式は [index](../registry/schemas/index.schema.json) と [項目](../registry/schemas/plugin.schema.json) の schema にあります。署名ファイルの形式と計算は [更新のマニフェスト](distribution.md#マニフェスト) と同じです（ECDSA P-256、ファイルのバイト列そのままに署名）。鍵は更新用と分け、[src/plugins/registry_keys.h](../src/plugins/registry_keys.h) に置きます。

### 本体の扱い

署名した一覧の扱いです。署名のない一覧は[下の節](#署名のない一覧とリポジトリからの取得)にあります。

- 信頼する鍵が 1 つもないビルドは、通信せずに「一覧はまだ用意されていません」という結果を返します。鍵があり、一覧の場所が 404 を返し、控えも受け付けた記録もない場合も同じです。どちらも故障とは区別します（`RegistryFailure::notPrepared`）。404 でも、控えや記録が壊れていればその誤りを返し、前に受け付けた記録があるのに控えがなければ通信の失敗にします。
- 署名を確かめるまで中身を読みません。大きさ（一覧は 2 MiB、500 件まで）、署名、形式、`sequence` の順に確かめ、どれかで失敗した一覧は使いません。
- `sequence` が前に受け付けた値より小さい一覧と、同じ値で内容の違う一覧は拒否します。例外は、その PC にとって新しい失効を含む一覧です。署名を確かめたあと先に失効を記録し、受け付けた値を忘れてから比べます（忘れる値は、失効した鍵が署名した一覧のものかもしれないためです）。受け付けた値と失効した鍵は `plugin-registry\trust.state` に保存し、保存できない一覧は使いません。記録が壊れている場合も使いません。
- 1 件の誤りは、その 1 件を外して理由ごとに数えます。知らないキーは読み飛ばします。同じ `id` が複数ある場合は、どれも外します。
- 通信先は、一覧が `tstyr.github.io`、パッケージが `github.com`、`objects.githubusercontent.com`、`release-assets.githubusercontent.com` の HTTPS だけです。転送のたびに確かめます。
- 取得した一覧は控えを残し、次からは ETag で確認します。何も受け取れない場合（接続できない、時間切れ、エラー応答など）は、控えをもう一度検証して、理由と一緒に返します。受け取った内容を信頼できない場合は、控えも返しません（控えは別に読めます）。
- 控えは、一覧と署名を 1 つにまとめたファイルです（1 行目が一覧の長さ、続けて一覧と署名）。`plugin-registry\index-a.signed` と `index-b.signed` の 2 か所を使い、記録が指している控えを残してもう一方へ書き、そのあとで `sequence` を記録します。読むときは両方を確かめ、使える控えのうち `sequence` の大きい方を使います。控えか記録を保存できないときは、受け取った一覧を使わず、それまでの控えを理由と一緒に返します。新しい失効は、控えを保存できなくても記録します。記録の保存に失敗して残った新しい控えは、あとで読むときに署名と `sequence` を確かめて使うことがあります。
- 一覧と署名は別々に取得します。公開の直後は、片方だけが新しく、署名が合わないことがあります。その場合は控えも返しません。時間をおいてもう一度取得します。
- 時間の上限は、一覧（署名を含む 2 回の通信）が 60 秒、パッケージが 10 分です。上限と取り消しは、待ちの合間と、受け取った区切りごとに確かめます。通信の 1 回の待ち（接続は 10 秒、受信は 15 秒が上限）の途中では止まらないため、上限を超えることがあります。画面のスレッドで通信の終了を待たないでください。全体の上限で中止したときは「時間の上限を超えたため中止しました」と示し、配布元が応答しない場合と分けます。
- `downloadRegistryPackage` は始めに `downloads` を片付け、`openPluginPackage` は前に展開したフォルダーを片付けます。取得は、ほかの取得や、パッケージの追加が進んでいないときに、1 つだけ呼びます。
- 控えや記録を保存できないときは、何が失敗したかとエラー番号をログに残します。URL とパスは書きません。
- パッケージは `plugin-registry\downloads` の一時ファイルへ書きながら大きさを数え、一覧の大きさか SHA-256 と違えば消します。
- 取得しただけでは導入しません。`openPluginPackage` で開いたあと、`registryPackageMismatch` で `id`、版、SHA-256、権限、表示先が一覧と同じことを確かめ、いつもの確認画面を通します。導入しても有効にはなりません。

### 画面から呼ぶ関数

| 関数 | 内容 |
| --- | --- |
| `fetchPluginList` | 一覧を取得して検証します。利用者が操作したときだけ呼びます |
| `keptPluginList` | 控えをもう一度検証して返します。通信しません |
| `searchPluginRegistry` | すべての語を名前、作者、概要、タグ、`id` のどれかに含むものを、分類で絞って返します。入力と同じ名前、入力で始まる名前、そのほかの順（語の間は半角空白 1 つにそろえて比べます）で、それぞれは一覧の順です |
| `registryPluginStatus` | 未導入、同じ版、更新がある、この版では使えない、判定できない（`unknown`。導入済みの版を読めない場合で、取得は勧めません）、を返します。必要な版や機能が足りない版と、この版が知らない表示先を含む版は勧めず、そういう新しい版があるときは理由を添えます。導入済みの版が一覧のどれよりも新しいときは `installedNewer` を立て、版を戻す取得は勧めません |
| `fetchListedPlugin` | 検証し直した控えから `id` と版を引き、取得して大きさと SHA-256 を確かめ、展開して一覧と比べます。返した `PluginPackage` は、パッケージファイルから追加するときと同じ `describePluginPackage` の確認と `installPluginPackage` に渡します。導入しないときは `discardPluginPackage` で片付けます |

`fetchPluginList` と `fetchListedPlugin` は、ビルドに含めた鍵、URL、接続先だけを使います。設定、引数、環境変数で変える方法はありません。どちらも呼び出し元を止めるため、作業スレッドから 1 件ずつ呼びます。取り消しは `std::stop_token` で伝えます。取得だけでは、導入も、有効化も、承認も、起動もしません。

失敗は、表示する文と `RegistryFailure` で分けます。

| 値 | 場合 |
| --- | --- |
| `notPrepared` | 鍵がない、一覧が公開されていない、まだ取得していない |
| `cancelled` | 取り消した |
| `network` | 接続できない、時間切れ、エラー応答、全体の時間の上限 |
| `refused` | 署名や形式を信頼できない、転送先が許可外、大きさや SHA-256 や宣言が一覧と違う |
| `storage` | データフォルダー、記録、控えを使えない。展開先を作れない、導入先に同じ名前のフォルダーがあるなど、この PC のフォルダーの問題 |
| `notListed` | 一覧にその `id` か版がない |
| `incompatible` | この本体では使えない版（必要な版や機能、表示先）。一覧で分かる場合は取得しません |
| `unreadable` | パッケージを開けない（壊れている、`plugin.json` がない、展開の途中の書き込み失敗を含む） |

プラグインを 1 件ずつ失効させる仕組みは、一覧の形式にありません。一覧から項目を消すと、新しく取得できなくなります（導入済みのものはそのままです）。失効できるのは署名の鍵で、失効した鍵が署名した控えは使わないため、そこから更新を勧めることも取得することもありません。

## 署名のない一覧とリポジトリからの取得

署名の鍵がないビルドが使う取得元です。規則は `src/plugins/github_store_rules.h`（窓も通信も持たない）、取得は `src/plugins/github_store.cpp` にあります。

| 通信 | 接続先（転送先を含む） | 上限 |
| --- | --- | --- |
| 一覧 `https://raw.githubusercontent.com/tstyr/Luardex/main/registry/catalog.json` | `raw.githubusercontent.com`、`tstyr.github.io` | 1 MiB、60 秒 |
| Releases API | `api.github.com` | 1 MiB、60 秒 |
| パッケージと `.sha256` | `github.com`、`objects.githubusercontent.com`、`release-assets.githubusercontent.com` | 64 MiB と 4 KiB、10 分 |

HTTPS だけを使い、転送のたびに接続先を確かめます。トークンやサインインは使いません。`User-Agent` は `Luardex` です。

### 署名のない一覧

- 取得した一覧は形式を確かめてからデータフォルダーの `github-store\catalog.json` に残します。取得できないか、形式が正しくないときは、残した一覧を理由と一緒に表示します。
- 本体には、ビルドした時の `registry/catalog.json` を入れてあります。残した一覧がないか、`updatedAt` がそれより古いときに使い、「本体に付属の一覧」と表示します。
- 1 件の誤りは、その 1 件を外して数えます。形式は [catalog の schema](../registry/schemas/catalog.schema.json) にあります。分類には、署名する一覧の 7 つに `ai` を加えています。
- `status` は `available`（`packageUrl`、`size`、`publishedAt` が必須、`sha256` は任意）か `source`（パッケージは未公開。その 4 つを書くと誤り）です。`packageUrl` は `repository` と同じリポジトリの Releases に限ります。
- 載せ方: `registry/catalog.json` に項目を足し、`updatedAt` を進めます。サンプルの項目は `plugin.json` と同じ `id`、名前、権限、表示先、必要な機能にします。CI の `github-store` が確かめます。

### リポジトリから導入

- `owner/repo`、`https://github.com/owner/repo`、`https://github.com/owner/repo/releases/tag/<タグ>` を受け付けます。ほかのサイト、`http`、クエリ、`..` を含むものは断ります。
- 最新のリリースを確認します。正式なリリースがなければ、プレリリースのうち最も新しいものを、そうと示して表示します。
- 名前が `.luardex-plugin` で終わるファイルを一覧にします。同じリリースに `<名前>.sha256` があれば先に読み、合わないものは使いません。その内容は、小文字 64 桁の SHA-256、またはそのあとに空白とファイル名を続けた 1 行です。`.sha256` があるのに読めない、形式が違う場合も中止します。「なし」として続けることはありません。
- リポジトリの名前が変わっていて、ファイルが別のリポジトリのものになる場合は断ります。

どちらも、取得したパッケージは `openPluginPackage` で開き、取得元の区分と SHA-256 を照合したかを添えて、ファイルから追加するときと同じ確認を出します。導入しても有効にはなりません。

## 設定画面

導入済みのものは設定の「プラグイン」に、公開の一覧はプラグインストアのウィンドウに表示します。ストアは、設定の「プラグイン」の「ストアを開く」、コントロールセンター右上の設定ボタンの左のストアのボタン、アクションパレットの `> プラグインストア`、起動引数の `--open plugin-store` で開きます。ストアでは「ストア」と「GitHubから導入」を切り替えます。操作は [プラグイン](plugins.md#ストア) にあります。

| 部品 | 内容 |
| --- | --- |
| `src/plugins/plugin_gallery` | 状態ごとの文と次にできること、行の操作と並び、ページ、取得の順番。窓、スレッド、通信を持ちません |
| `src/plugins/plugin_gallery_source` | 使う一覧とその区分の判定、画面が使う取得（控え、一覧、パッケージ、リリース、リリースのパッケージ） |
| `src/app/tool/plugin_gallery_page.cpp` | 取得の開始と取り消し、ボタンの処理 |

- 一覧と控えと導入済みの容量は専用の作業スレッドで、パッケージの取得と展開はパッケージの追加・削除と同じ作業スレッドで行います。一覧の取得とパッケージの取得は同時に行いません。
- サーバーへ聞くのは、ストアを開いたとき、「再読み込み」「入手」「アップデート」を押したとき、「GitHubから導入」で「リリースを確認」「ダウンロードして確認」を押したときだけです。設定の「プラグイン」は控えと付属の一覧だけを読みます。定期的な確認はありません。
- ストアから始めた取得はストアを閉じると、設定から始めた取得は設定を閉じるか別のページへ移ると、中止を伝え、終わりを待ちません。待ちの途中の通信は 20 秒ほど残ることがあり、その間に開き直すと、終わってから取得し直します。導入と削除は中止しません。
- 取得したパッケージは、ファイルから追加するときと同じ確認を通します。
- 一覧の形式に見本の項目はないため、導入前の詳細には見本を出しません。

### 画面の確認用のビルド

通信せずに、いろいろな状態の画面を確かめるためのビルドです。 `plugin_gallery_source.cpp` の代わりに [tests/gallery/GalleryStandIn.cpp](../tests/gallery/GalleryStandIn.cpp) を組み込んだ別の実行ファイルで、名前を指定したときだけ作ります。製品の実行ファイルには、一覧の取得元を変える方法はありません。

先に `.\Build.ps1` を一度実行します。続けて「x64 Native Tools Command Prompt for VS 2022」で、リポジトリのフォルダーから次を実行します。

```bat
cmake --build work/ninja --config Release --target LuardexGalleryQa
work\ninja\Release\LuardexGalleryQa.exe --dev-profile --keep-taskbar --open plugin-store
```

起動中の Luardex（開発版を含む）があると、確認用の実行ファイルは何もせず終わります。先に終了してください。

表示する状態は、開発プロファイルのフォルダーの `gallery-qa.txt` に 1 語で書きます（`ok`、`cached`、`bundled`、`notPrepared`、`network`、`refused`、`storage`、`empty`、`slow`）。開発プロファイル以外では何も返しません。

## 一覧に載せる（作者）

1. `LuardexPluginTool pack` でパッケージを作り、自分のリポジトリの GitHub Releases に添付します。公開したファイルは差し替えません（直すときは版を上げます）。
2. `registry/plugins/<id>.json` を書きます。`<id>` は `plugin.json` の `id` と同じで、ファイル名も同じにします。
3. `powershell -ExecutionPolicy Bypass -File registry\Build-Registry.ps1 -CheckOnly` で確かめます。
4. Pull Request を作ります。CI が同じ検査を Windows PowerShell と PowerShell 7 で実行します。

| キー | 条件 |
| --- | --- |
| `id` | a-z、0-9、内側の `-` からなる部分を `.` で 2 つ以上つないだもの。64 文字まで |
| `name`、`author` | 64 文字まで |
| `summary` / `description` | 160 文字まで / 1000 文字まで |
| `category` | `productivity`、`system`、`media`、`search`、`information`、`developer`、`fun` のどれか |
| `tags` | 省略可。8 個まで、各 32 文字まで |
| `homepage` | 省略可。`https://` のみ |
| `license` | 64 文字まで |
| `versions` | 新しい順に 32 個まで |

版の項目は `version`、`minHostVersion`（省略可）、`requires`（省略可）、`permissions`、`contributes`、`packageUrl`、`size`、`sha256`、`publishedAt` です。`packageUrl` は `https://github.com/<owner>/<repo>/releases/download/<tag>/<file>` の形だけ、`size` は 64 MiB まで、`publishedAt` は `YYYY-MM-DDTHH:MM:SSZ` です。どの文字列にも、[名前と説明に使える記号](plugins.md#名前と説明に使える記号)の規則を使います。制御文字（改行を含む）、文字の向きを変える記号、見えない記号、片割れのサロゲートは使えません。結合した絵文字は使えます。

`name`、`permissions`、`contributes` はパッケージの `plugin.json` と同じにします。違うパッケージは、本体が導入しません。プラグインを改名したら、旧名の版を `versions` から外します（`name` は項目に 1 つで、旧名のパッケージは導入されないためです）。クイックアクションの名前にも、上の使えない記号を含むパッケージは導入しません。

公式サンプルは、ビルドのあとに次のコマンドでパッケージと項目の下書きを作れます。下書きの `author`、`summary`、`description`、`category`、`license` は空で、書くまで検査を通りません。`registry/` には何も書きません。

```powershell
.\packaging\Build-PluginPackages.ps1 -BaseUrl https://github.com/<owner>/<repo>/releases/download/<tag>/
```

## 管理者の手順

### 鍵の作成と保管（最初の 1 回）

1. `packaging\New-UpdateSigningKey.ps1 -PrivateKeyPath <リポジトリの外のパス> -KeyId registry-<年>` で鍵を作ります。更新用の鍵は使い回しません。
2. 表示された公開鍵の行を、`src/update/trusted_keys.h` ではなく **`src/plugins/registry_keys.h`** の一覧に加えます（形は更新用と同じです）。世代は既存の最新より 1 つ上にします。
3. 秘密鍵はリポジトリ、ログ、CI に入れず、保護した場所に保管します。公開の手順は秘密鍵を CI に渡しません。
4. 鍵を含む版の本体を配布します。それより前の版は、一覧を使いません。

### 本番の鍵を入れる前に必須の確認

鍵のないビルドでは `fetchPluginList` と `fetchListedPlugin` が通信に至らないため、自動テストは次を確かめていません。最初の鍵を入れた版を配布する前に、そのビルドで確かめてください。

- `fetchPluginList` が一覧を、`fetchListedPlugin` がパッケージを取得できること（一覧用とパッケージ用の通信を取り違えると、接続先の制限ですべて拒否されます）。
- それぞれの取得の途中で取り消すと、中止すること。

### GitHub Pages の有効化（最初の 1 回）

最初の公開の前に、次の 2 つを両方行います。

1. リポジトリの Settings の Pages で、Source を「GitHub Actions」にします。
2. Settings の Environments の `github-pages` で、配備できるブランチを main だけに制限します。ワークフローの条件はそのブランチのファイルで書き換えられるため、この設定が公開を main に限ります。必要なら承認者も設定します。

### 署名と公開

載せる内容を main へマージしたあと、次を行います。

```powershell
.\registry\Build-Registry.ps1 -Sequence ([DateTimeOffset]::UtcNow.ToUnixTimeSeconds()) -Output registry\published\index.json
$env:LUARDEX_REGISTRY_SIGNING_KEY = Get-Content -Raw <秘密鍵のファイル>
.\packaging\Sign-UpdateManifest.ps1 -Manifest registry\published\index.json -KeyId <鍵の ID> `
    -Output registry\published\index.json.sig -KeyVariable LUARDEX_REGISTRY_SIGNING_KEY
Remove-Item Env:\LUARDEX_REGISTRY_SIGNING_KEY
```

1. `registry/published/` の 2 ファイルを Pull Request でマージします。`index.json` はバイト列に署名しているため、編集しないでください。
2. Actions の「Plugin Registry」を main で手動実行します。ジョブは `index.json` を項目から再生成して照合し、本体と同じ公開鍵で署名を検証します。公開後はアプリから一覧を開けることを確かめます。

Pull Request では、公開済み一覧の履歴と照合します。同じ版の `sha256` や `packageUrl` が変わった場合や、新しい一覧の `sequence` が公開済みの値以下の場合は検査が失敗します。パッケージを変更する場合は版を上げてください。

`sequence` は公開のたびに大きくします。下げると、前の一覧を受け付けた PC は拒否します。大きすぎる値を一度公開すると、その後も同じかそれより大きい値が必要です。

項目を消すときは、ファイルを削除して同じ手順で公開します。取得済みのプラグインと、GitHub Releases に残るパッケージには影響しません。

### 鍵の交換と失効

1. 世代を 1 つ上げた新しい鍵を `registry_keys.h` に加えた版の本体を配布します。
2. 漏れた鍵や使わない鍵の ID を `registry/revoked-keys.txt` に 1 行で書き、Pull Request でマージします。`Build-Registry.ps1` は常にこのファイルを読み、すべての一覧に `revokedKeyIds` を入れます（`-RevokedKeyIds` を指定する場合は、ファイルと同じ ID でなければエラーです）。
3. 一覧を新しい鍵で署名して公開します。失効できるのは、署名した鍵より前の世代の鍵だけです。
4. 失効を受け取った PC は、以後その鍵を使いません。一覧を一度も取得し直していない PC には届きません。

**一度失効させた鍵は、`registry/revoked-keys.txt` からも `registry_keys.h` からも消しません。** ファイルから消すと、その間の一覧を取得しなかった PC に失効が届きません。`registry_keys.h` から消すと、本体は失効を記録できず、漏れた鍵で受け付けた大きな `sequence` が残って、新しい一覧を拒否し続けます。`registry_keys.h` では、行の ID と世代を残し、公開鍵の値だけを 0 にします。0 の鍵の署名は受け付けないので、失効をまだ受け取っていない PC も、漏れた鍵を信頼しません。

古い版の本体は新しい鍵を知らないため、新しい鍵だけで署名した一覧を使えなくなります。新旧の両方の署名を付ける手順は、まだ用意していません。最新の世代の鍵が漏れた場合は、失効できません。新しい鍵を入れた版を配布します。

### 記録が壊れたとき

本体が「一覧の確認の記録を読めない」と表示する場合は、本体を終了して、データフォルダー（`%LOCALAPPDATA%\DesktopExtension`、開発版は `.Dev`）の `plugin-registry\trust.state` を削除します。受け付けた `sequence` と失効した鍵の記録も消えます。控えが残っていれば、新しい方から記録し直します。

## 守れることと守れないこと

守れること:

- Pages や経路で一覧が書き換えられても、署名が合わないため使いません。
- 一度受け付けた一覧より古い一覧へは戻りません（新しい失効を初めて受け取る場合と、記録とその一覧の控えの両方を失った場合を除きます）。
- Releases のファイルが差し替えられても、大きさか SHA-256 が合わないため取得に失敗します。
- 許可していないホストへの転送、大きすぎる一覧とパッケージは途中で打ち切ります。

守れないこと:

- **プラグインが安全かどうか。** 署名は「この一覧に載せた」こと、SHA-256 は「同じファイルである」ことを示すだけです。作者の本人確認も、コードの審査の保証もありません。
- 一覧には期限がありません。配信側が古いままの一覧を出し続けても、新しい一覧を見ていない PC は気付きません。初めて取得する PC は、正しく署名された古い一覧を受け付けます。
- 署名の秘密鍵が漏れた場合、失効を受け取るまで、その鍵で作った一覧は受け付けられます。最新の世代の鍵は失効できません。
- 同じ利用者の権限で動くプログラムは、記録、控え、取得したファイルを書き換えられます。
- 静的なページは署名を確かめません。
