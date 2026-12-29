# Luardex 共同開発の引き継ぎ

Windows 11 x64 の標準デスクトップに、トップバー、Dock、ランチャー、壁紙、通知、ウィジェットを加える C++20／Win32 アプリです。

- **実装を始める**　[AGENTS.md](../AGENTS.md) → [開発状況と GitHub の確認先](status.md) → [共同開発の手順と担当別資料](development/workflow.md)。
- **試用・ビルド**　[公開版](https://github.com/tstyr/Luardex/releases) または [開発ガイド](../CONTRIBUTING.md) を参照し、標準タスクバーを表示したまま `Luardex.exe --dev-profile --keep-taskbar --settings` で起動します。実行中の版や通常プロファイルを扱うときは [安全手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#1-守ること) に従います。
- **実機結果を残す**　[実機台帳](testing/実機検証項目.md) から担当の ID を選び、SHA と環境を固定して検証します。復旧キーは **Ctrl+Alt+Shift+F12**、コマンドは `Luardex.exe --restore-windows` です。 [復旧手順](recovery.md)
- **作業を引き継ぐ**　[引き継ぎの必須項目](development/workflow.md#途中で引き継ぐ) を対象の Issue／PR に残します。

仕様、ビルド手順、監査、版別の記録は [ドキュメント索引](README.md) にあります。
