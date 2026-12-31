# v0.1.0-alpha.8 のリリース記録

公開したコミットは `8cd7adc`、[リリース](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.8)のタグは `v0.1.0-alpha.8`（署名なしの注釈付きタグ）です。変更点は [CHANGELOG](../../CHANGELOG.md)、手順は [alpha.7 の記録](alpha7.md) にあります。

## 確かめたこと

| 確認 | 対象 | 結果 |
| --- | --- | --- |
| CTest 77 件 | CI の Release と Debug、手元の Release | すべて成功 |
| AddressSanitizer 付きの CTest | CI | 成功 |
| `Smoke.ps1` の `Taskbar`、`Topbar`、`Dropdown`、`Video` | 配布する `Luardex.exe` | 成功。`Video` は検査用の動画で実行した |
| 29 の画面を順に開く操作を 5 周と 12 周 | 配布する `Luardex.exe` | 異常終了なし。GDI、USER、ハンドルは増え続けない。プライベート バイトは少しずつ増えた（次の行） |
| 同じ操作を 20 周、alpha.7 と比較 | 両方の版の `Luardex.exe`、動画の壁紙なし | alpha.7 は 39.8 → 46.8 MB、alpha.8 は 38.0 → 43.9 MB。退行ではないが、残る分がある（[#394](https://github.com/tstyr/Luardex/issues/394)） |
| 同じ操作を 2 周 | AddressSanitizer 付きの、公開前の候補 | 報告なし |
| alpha.7 の形式の設定 | 配布する `Luardex.exe` | 飛ばした項目なし。ファイルの値も変わらない |
| 待機時と起動 | 公開前の候補。公開版との違いは、止まった理由の文言、版の番号、文書だけ | [alpha.8 の性能](../archive/alpha8/performance.md) |
| 配布したファイル | GitHub から取得した ZIP とソース | SHA-256 が一覧と一致 |
| Windows 11 の実機 | — | **していない**（[バックログ](../backlog.md#実機での確認)） |

手元の確認は Windows Server 2025（build 26100、1 画面、150%、リモート デスクトップ）で行いました。

コードを変えた PR は、実装したものとは別の AI がレビューしました。版の番号を上げた [PR 392](https://github.com/tstyr/Luardex/pull/392) は、文書の照合だけです。人によるレビューは通していません。

1 つ前のコミット（`33a0669`）の CI では、プラグインのテストが 2 件、時間切れで失敗しました。公開したコミットでは成功しています。1 件はほかのテストと同時に動いて終了の上限を超えたもの、もう 1 件は原因が確定していません（[#393](https://github.com/tstyr/Luardex/issues/393)）。
