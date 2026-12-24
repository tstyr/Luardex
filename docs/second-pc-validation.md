# 別の Windows 11 PC での確認

ソースからビルドして、別の PC でも同じ結果になるかを確かめる手順です。ビルド済みの版で画面と操作を確かめるときは、[Windows 11 での確認手順](windows11-check.md) を使います。

共同開発者は検証対象のコミットと手元の `git rev-parse HEAD` を揃えます。OS ビルド、GPU、表示倍率、解像度、Hz、画面数、接続方式を PR に記録します。 [Issue #1](https://github.com/tstyr/DesktopExtension/issues/1) · [開発ガイド](../CONTRIBUTING.md)

1. [開発ガイド](../CONTRIBUTING.md#環境と初回ビルド) のツールを用意します。PowerShell で、クローンしたリポジトリのルートから以下を実行します。

```powershell
.\Build.ps1
ctest --preset win-x64-release
.\Build.ps1 -Configuration Debug
ctest --test-dir work/ninja -C Debug --output-on-failure
```

2. 配布版を通常終了してから `Luardex.exe --dev-profile --keep-taskbar --settings` で起動します。配布版の設定・通知履歴のハッシュを起動前後に記録し、開発版の設定を変更して再起動したときも一致することを確認します。画面キャプチャには個人の通知、位置情報、ファイル名を残さないでください。
3. 利用可能な倍率とHzごとに、トップバー両端のクリック、パネル開閉と途中反転、設定のリサイズ・スクロール、明暗、入力欄、ランチャーのページとフォルダーからの戻りを確認します。明るさスライダーは対応・非対応の両環境で確認します。 [Issue #3](https://github.com/tstyr/DesktopExtension/issues/3)
4. 終了し、`--restore-windows` で標準タスクバーが表示されることを確認します。標準タスクバー非表示とガードの試験は、作業を中断できる環境で開発プロファイルを使って行います。Explorer再起動などは事前に利用者と調整します。 [復旧手順](recovery.md)

```powershell
.\tests\Smoke.ps1 -Case Taskbar -DevelopmentProfile
```

報告には対象 SHA、環境、ビルドと CTest の結果、実機で操作した項目、再現手順、未検証の条件を添えます。実ゲームと検証用 EXE、実際の表示倍率と形状テストは別々に記録します。
