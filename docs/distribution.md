# 配布・更新の設計

対象は Windows 11 x64 の Luardex を、GitHub Releases だけを使ってインストール・更新・復旧する仕組みです。有料の配信基盤は使いません。 [Issue #253](https://github.com/tstyr/Luardex/issues/253)

## 実装の状況

| 部分 | 状況 |
| --- | --- |
| 版の定義、SemVer、チャンネル、署名付きマニフェスト、再送・ダウングレード対策（`src/update`） | 実装済み。CTest `update-protocol` |
| ダウンロード、展開、バージョン別ディレクトリ、トランザクション、ロールバック、`LuardexUpdater.exe`、起動用の `Luardex.exe` | 実装済み。CTest `update-engine`、`update-http`。本体からは未呼び出し。Windows 11 実機と実際の配布元では未検証 |
| `LuardexSetup.exe` | 未実装 |
| 配布 CI、SBOM、リリースワークフロー | 未実装 |
| 更新 UI、起動確認の合図 | 未実装 |
| 本番の署名鍵 | 未発行。この状態のビルドは更新を適用しない |

## 役割の分担

- **Luardex 本体**: 更新の確認を依頼し、状態・リリースノート・進捗・設定を表示する。ダウンロードや展開は行わない。
- **LuardexUpdater.exe**: 取得、署名とハッシュの検証、ステージング、適用、ロールバック。必要なときだけ起動し、常駐しない。
- **LuardexSetup.exe**: インストール、修復、自動起動の設定、アンインストール。
- **復旧ガード**: これまでどおり本体の `--guard`。更新の適用は、本体とガードの終了と標準タスクバーの表示を確認してから行う。 [復旧手順](recovery.md)

## インストール先の構成

```text
<インストール先>\
  Luardex.exe          起動用。現在の版を起動する
  install.state        現在の版と直前の版
  versions\<版>\       Luardex.exe、LuardexUpdater.exe ほか。files.list に大きさとハッシュ
  updates\             ダウンロード、展開、設定の控え、transaction.state
```

設定、プラグイン、通知の履歴はこの外のデータフォルダー（`%LOCALAPPDATA%\DesktopExtension`、開発版は `.Dev`）に置き、版の切り替えでは動かしません。`install.state` のない場所で動く実行ファイルはポータブル版として扱い、新しい版を知らせるだけです。

## 更新の流れ

`LuardexUpdater.exe` は `check`、`download`、`apply`、`rollback`、`recover` のどれかを実行して終了します。状態はデータフォルダーの `update-status.json` に書き、本体はそれを読んで表示します。更新の設定（チャンネル、起動時の確認、自動ダウンロード、通知）は `update-settings.json` に置き、`settings.json` の形式は変えません。

- **取得**: WinHTTP、TLS 1.2 以上、Windows のプロキシ設定。案内先は GitHub の 4 ホストの HTTPS に限り、移動のたびに確かめます。一覧は ETag で再確認し、回数制限に達したら解除の時刻まで問い合わせません。パッケージはファイルへ順に書き、取り消しと時間切れに対応します。
- **パッケージ**: 無圧縮（stored）の ZIP だけを読みます。展開後の大きさはファイルの大きさを超えません。中身の名前、大きさ、SHA-256 はマニフェストの `files` と一対一で一致する必要があり、展開先にリンク（再解析ポイント）があれば中止します。
- **適用**: 展開した内容をもう一度署名済みの一覧と比べ、本体とプラグインを終了し、標準タスクバーの表示を確認します。設定を控えてから版のフォルダーを移し、`install.state` を切り替えます。起動用の `Luardex.exe` は版の切り替えでは書き換えません。
- **起動の確認**: 新しい版は `--update-health <合言葉>` を受け取り、設定の読み込みと復旧の準備を終えてから合図を出します。合図とウィンドウの応答の両方が 30 秒以内にそろわなければ失敗です。この合図を本体が出す処理は未実装のため、今の本体は確認に通りません。
- **戻し方**: 失敗したときと、途中で止まった `transaction.state` を次の起動で見つけたときは、直前の版へ戻します。新しい版を一度でも起動した場合だけ、設定を控えから戻します。手動のロールバックは、直前の版が読めない新しい形式の設定のときだけ、更新前の控えに戻し、置き換える前の設定も残します。

## 版

版は [cmake/LuardexVersion.cmake](../cmake/LuardexVersion.cmake) の `LUARDEX_VERSION` だけに書きます。実行ファイルの版情報と更新の比較はここから生成します。プレリリースの末尾の番号が 4 番目のファイル版になります（`0.1.0-alpha.6` は `0.1.0.6`）。プレリリースのない版の 4 番目は 65535 です。設定画面の表示文字列と、プラグインへ伝える版（`plugin_manifest.h`）は、まだ手で合わせます。後者は版の定義とずれると CTest `plugin-host` が失敗します。

比較は [SemVer 2.0.0](https://semver.org/lang/ja/) の順序で、現在の版より新しい場合だけ更新します。古い版へ戻るのは、インストール済みの直前の版へのロールバックだけです。

## チャンネル

| 利用者の選択 | 受け取るマニフェスト | 既定 |
| --- | --- | --- |
| Stable | `stable` | |
| Preview | `stable`、`preview` | 既定（現在の配布はすべて alpha のため） |
| Nightly | `stable`、`preview`、`nightly` | 無効。利用者が選んだ場合だけ |

`stable` のマニフェストにプレリリースの版は書けません。GitHub の `releases/latest` はプレリリースを含まないため、リリースの一覧から選びます。

## マニフェスト

各リリースは `luardex-update-win-x64.json` と、その署名 `luardex-update-win-x64.json.sig` を添付します。

```json
{
  "schemaVersion": 1,
  "product": "luardex",
  "version": "0.1.0-alpha.7",
  "channel": "preview",
  "architecture": "x64",
  "packageUrl": "https://github.com/tstyr/Luardex/releases/download/v0.1.0-alpha.7/Luardex-0.1.0-alpha.7-win-x64-update.zip",
  "packageSize": 1000000,
  "sha256": "（パッケージの SHA-256）",
  "files": [{ "path": "Luardex.exe", "size": 900000, "sha256": "…" }],
  "minimumUpdaterVersion": 1,
  "minimumWindowsVersion": "10.0.22000",
  "publishedAt": "2026-12-22T00:00:00Z",
  "expiresAt": "2027-06-20T00:00:00Z",
  "signingKeyId": "release-2027",
  "sequence": 1798761600,
  "revokedKeyIds": []
}
```

- 署名の対象は、**配布されたマニフェストファイルのバイト列そのまま**です。整形し直しや正規化はしません。
- 署名は ECDSA P-256 と SHA-256（Windows CNG）で、r と s を並べた 64 バイトを base64 で書きます。署名ファイルは `{"signatures":[{"keyId":"…","algorithm":"ecdsa-p256-sha256","signature":"…"}]}` です。
- SHA-256 は、受け取ったバイト列がマニフェストに書かれたものと同じかを調べます。誰が書いたかは署名で確かめます。
- 署名を確認するまで、マニフェストの中身は読みません。
- パッケージの取得元は、このリポジトリの `releases/download/` の下だけを受け付けます。
- `files` のパスは印字可能な ASCII と `/` に限り、`..`、ドライブやストリームの `:`、デバイス名、末尾の点と空白、短い名前の形（`~1`）を拒否します。大きさは合計 128 MiB、パッケージは 64 MiB までです。

## 再送と期限

- `sequence` は公開するたびに増やします（署名時の UNIX 秒を使う予定です）。受け付けた値より小さいマニフェストと、同じ値で内容の違うマニフェストは拒否します。チャンネルごとに記録します。
- `expiresAt` を過ぎたマニフェストと、PC の時刻より 1 日以上先の `publishedAt` を持つマニフェストは使いません。
- 受け付けた値と失効した鍵は、データフォルダーに保存します。この記録が壊れている場合は更新を適用せず、インストーラーの修復で作り直します。

## 鍵の管理

公開鍵は [src/update/trusted_keys.h](../src/update/trusted_keys.h) に、ID と世代を付けて書きます。**現在は 1 つもありません。** 鍵のないビルドは新しい版を知らせるだけで、適用しません。秘密鍵はリポジトリ、ログ、配布物に入れません。テストは実行のたびに鍵を作り、保存しません。

- **追加・交換**: 新しい鍵を一つ上の世代で追加した版を配布し、移行の間は古い鍵と新しい鍵の両方で署名します。古い版は古い署名で受け付けます。
- **失効**: マニフェストの `revokedKeyIds` に書くと、その鍵は以後使えません。失効できるのは、署名した鍵より**前の世代**の鍵だけです。漏れた古い鍵で、新しい鍵を失効させることはできません。最新の鍵が漏れた場合は、新しい鍵を入れた版をインストーラーで配り直します。
- **本番の鍵の登録**（未実施）: 鍵は GitHub Actions の外で作り、秘密鍵は保護した Environment の secret にだけ置きます。

Authenticode の署名者の確認は、コード署名証明書を入手してから追加します。現在の実行ファイルは署名していません。
