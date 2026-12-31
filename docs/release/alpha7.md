# v0.1.0-alpha.7 のリリース記録

2026-12-25（日本時間）の公開で決めたこと、行ったこと、残したことの記録です。次の版を出すときの手順としても使います。

## 決めたこと

| 項目 | 決めた内容 | 理由 |
| --- | --- | --- |
| 配る形 | ポータブル ZIP、ソース、SHA-256 の一覧 | インストーラーと自動更新は動くが、本番の署名鍵がない。鍵の作成と保管は人が行う |
| 署名 | なし。プレリリースとして公開する | 上と同じ。README とリリースノートに、警告が出ることと確かめ方を書く |
| 更新用のマニフェスト | 付けない | 署名のないマニフェストは受け付けない設計のため |
| ライセンス | 未決定のまま | [GPL-3.0-only の案](https://github.com/tstyr/Luardex/pull/294) は権利者全員の同意を待っている |
| Windows 11 の実機での確認 | 終えていないことを明記して公開する | 開発機が Windows Server 2025 のため。ベータの条件に残す（[バックログ](../backlog.md#実機での確認)） |

## 公開の手順

1. 入れる PR をすべてマージする。
2. 下の「版を書いている場所」と CHANGELOG を変える PR をマージする。このときの `main` のコミットを、以後の検証の対象に固定する。
3. そのコミットの `Windows Release`（`release-x64`、`debug-x64`、alpha.8 からは `sanitize-x64` も）が成功していることを確かめる。`main` へ続けてマージしても、実行はコミットごとに最後まで進む。
4. 配布する ZIP を `packaging/Build-Portable.ps1` で作る。ビルドした PC のパスが実行ファイルに残っていると、ここで止まる。
5. ZIP を新しいフォルダーに展開し、起動、終了、標準タスクバーの復旧を確かめる。
6. 注釈付きタグを作り、ZIP、ソース、SHA-256 の一覧を付けて、プレリリースとして公開する。
7. 下書きの段階で、GitHub が計算した各ファイルのハッシュ（`gh release view <タグ> --json assets` の `digest`）が手元の値と一致することを確かめてから、公開に切り替える。

署名鍵を用意した後は、`Draft Release` のワークフローを使います。 [CI とリリース](../distribution.md#ci-とリリース)

## 版を書いている場所

| ファイル | 内容 |
| --- | --- |
| `cmake/LuardexVersion.cmake` | `0.1.0-alpha.7`。実行ファイルの版と更新の比較の元 |
| `packaging/AppxManifest.xml` | `0.1.0.7` |
| `packaging/Build-Msix.ps1` | 既定の出力名 |
| `packaging/Portable-Start.txt` | 1 行目 |
| `src/plugins/plugin_manifest.h` | alpha.7・8 では、プラグインへ伝える版を手で合わせた。alpha.9 からは `cmake/LuardexVersion.cmake` から生成するので、書き換えは要らない（#560） |
| `README.md`、`README.en.md` | 公開中の版、ダウンロードするファイル名 |
| `CONTRIBUTING.md`、`docs/status.md`（alpha.8 までは `docs/handoff.md`）、`docs/backlog.md` | 基準の版 |

設定の「情報」に出す版はビルド時に作られるので、書き換えは要りません。`docs/plugins.md`、`docs/plugin-protocol.md`、SDK のコメントにある以前の版は、例とその版の説明です。

## 確かめたこと

公開したコミットは `037a7a0`、[リリース](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.7)のタグは `v0.1.0-alpha.7`（署名なしの注釈付きタグ）です。

| 確認 | 対象 | 結果 |
| --- | --- | --- |
| CTest 75 件 | CI の Release と Debug、手元の Release | すべて成功 |
| `Smoke.ps1` の `Taskbar`、`Topbar`、`Dropdown` | 配布する `Luardex.exe` | 成功 |
| `Smoke.ps1` の `Video`（全画面のアプリで動画を止める） | 同じコードの手元のビルド | 成功。配布する実行ファイルでは、リモート デスクトップの表示が途中で止まり、検査用の窓が前面になれず、確かめられなかった |
| 29 の画面を順に開く操作を 6 周 | 配布する `Luardex.exe` | 異常終了なし。GDI オブジェクトとハンドルは 1 周目から増えない |
| 待機時、起動、負荷 | 版の番号を上げる前の、同じコード | [alpha.7 の性能](../archive/alpha7/performance.md) |
| Windows 11 の実機 | — | **していない**（[バックログ](../backlog.md#実機での確認)） |

監査で見つけて残した項目は [既知の制約](../known-issues.md) と [バックログ](../backlog.md#ベータまでに直すもの) にあります。

経緯は [2026-12-23 の作業レポート](../archive/alpha7/overnight-report-2026-12-23.md) を参照してください。
