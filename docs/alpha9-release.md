# v0.1.0-alpha.9 のリリース記録

2026-12-31（日本時間）の版の記録です。変更点は [CHANGELOG](../CHANGELOG.md)、手順は [alpha.7 の記録](alpha7-release-prep.md) にあります。

## 決めたこと

| 項目 | 決めた内容 | 理由 |
| --- | --- | --- |
| 配る形 | 署名なしのポータブル ZIP、ソース、SHA-256 の一覧。プレリリース | 本番の署名鍵がない。インストーラーと自動更新は公開しない |
| Windows 11 の実機での確認 | 終えていないことを明記して公開する | 開発機が Windows Server 2025 のため。[Beta の条件](release/readiness.md#beta-の条件)には残す |
| ライセンス | 未決定のまま | [GPL-3.0-only の案](https://github.com/tstyr/Luardex/pull/294) は権利者全員の同意を待っている |
| [alpha.9 候補の監査](qa/alpha8/README.md)の「公開は保留を推奨」 | 公開する | 保留の主な理由だった Debug の失敗は、その後の `main` で解消した。設定の往復は直っていないので、下の戻し方と[既知の制約](known-issues.md#全体)に書く |

## 監査で残った設定の項目

- **旧版の保存で新しい項目が消える**　残っている。設定の形式の番号（`schemaVersion`）は 1 のままなので、alpha.8 はこの版の設定を読んで保存できるが、知らない項目を捨てる。番号が上がった将来の設定を alpha.9 が置き換えない対策（[#561](https://github.com/tstyr/Luardex/pull/561)）は、alpha.8 以前には効かない。
- **本体と控えが両方壊れているとき、控えが次の保存で置き換わる**　残っている。
- **インポートが全般の設定を置き換える**　残っている。確認の画面はない。

## 以前の版へ戻すとき

1. alpha.9 を入れる前に、Luardex を終了し、`%LOCALAPPDATA%\DesktopExtension` を別の場所へコピーする。`--dev-profile` で使っていた場合は `%LOCALAPPDATA%\DesktopExtension.Dev` もコピーする。前の版のフォルダーも残す。
2. 戻すときは alpha.9 を終了し、`Luardex.exe --restore-windows` で標準タスクバーが出ることを確かめる。
3. 今の設定フォルダーも別の場所へ控えてから、1 の `settings.json`、`settings.json.bak`、`plugin-settings`、`plugin-approvals` を戻し、前の版を起動する。`taskbar-space.state` などの復旧の記録は、古いものを戻さない。
