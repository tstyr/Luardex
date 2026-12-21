# プラグイン基盤の検証

基準は `dd6acca` の x64 Release です。各段階の Issue は #196～#200 です。

| 観点 | 自動検証 |
| --- | --- |
| 互換性と異常入力 | plugin-host の JSON fixture、旧 hello と counter、型・ID・不正 UTF-8・深さ・長さ・不正描画 |
| 実行管理 | initialize・render の待機ゲートを解放する前の別個体の起動、クリック、対象再起動、無効化。世代と描画ボタン ID、RPC エラー、容量超過、停止無視、ジョブの後始末 |
| 開発者経路 | 日本語と空白を含むリポジトリ外のパスで、展開した SDK と雛形をビルド。validate、初期化、設定、テーマ、render、action、invalidate、再描画、shutdown |
| 設定 | 型と範囲、追加・削除、schemaVersion、保存失敗、破損復旧、プロファイル分離、権限宣言変更 |
| 配送順 | 設定と許可済みテーマを最初の render より前に配送。変更と再起動を検証し、許可なしの個体には配送を拒否 |

## 再現コマンド

```powershell
.\Build.ps1
ctest --preset win-x64-release
.\packaging\Build-PluginSdk.ps1 -Output .\outputs\Luardex-plugin-sdk-win-x64.zip
Expand-Archive .\outputs\Luardex-plugin-sdk-win-x64.zip .\work\plugin-sdk
.\tests\Plugin-External.ps1 -Sdk .\work\plugin-sdk\sdk -Template .\work\plugin-sdk\sdk\templates\cpp-topbar -Tool .\work\plugin-sdk\bin\LuardexPluginTool.exe -Report .\work\plugin-external.json
```

実画面では [開発プロファイルの手順](../sdk/templates/cpp-topbar/README.md) を使います。明暗、100%・125%・150%・200% DPI、Hz、幅不足、キーボード、押下中の更新、設定画面の選択、OS 追従・高コントラスト・アクセントの切り替えを記録します。

## 性能計測

`Measure-Plugins.ps1` は標準タスクバーを表示した合成開発プロファイルで、基準と候補を順に起動します。待機は 0 / 1 / 4 / 8 個、更新と RPC エラーは 1 / 4 / 8 個です。プロセス別カウンターから、Luardex 単独と関連合計（親、起動したガード、管理するプラグイン）の CPU、Private Working Set、スレッド、ハンドル、入力準備を記録します。CPU は論理プロセッサ全体に対する割合です。

```powershell
.\tests\Measure-Plugins.ps1 -Baseline <基準のLuardex.exe> -Candidate .\work\ninja\Release\Luardex.exe -Fixture .\work\ninja\Release\PluginTestProcess.exe -Report .\work\plugin-performance.json
```

目標は合計 PWS 30 MB 以下、アイドル CPU 0.1% 以下、入力準備 1 秒以内です。プラグイン個数、稼働した個数、集計時間を結果と一緒に残します。対話操作の反映時間や GPU は別の測定です。
