# トップバーと詳細パネル

通常のカプセルはモジュールの順序と寸法を維持する。詳細を開いたタブだけをアクセントで示し、パネルの中心を選んだタブの真下に合わせる。画面端にかかる場合は、パネルが収まる範囲だけ内側に寄せる。選択中のタブを再度押す、Esc を押す、または外側をクリックすると閉じる。検索と設定は独立したウィンドウで開く。

時計を押すと今月のカレンダーを表示する。今日の日付を強調し、前月・翌月に移動できる。「今日」で今月に戻る。週の始まりは Windows の地域設定に合わせる。CPU/RAM 使用率を押すと Windows のタスク マネージャーが開く。内蔵のシステム監視は `DesktopExtension.exe --open monitor` から開ける。 [週の開始曜日](https://learn.microsoft.com/windows/win32/intl/locale-ifirstdayofweek)

## 描画と入力

詳細は最終寸法のまま表示する。開くときは約240 msで素材が6 DIP下がりながら現れ、開始から35%を過ぎてから文字とアイコンがフェードインする。閉じるときは約170 msで、中身を先に消しながら素材を4 DIPだけ上げる。タブ切り替え時は元の位置で約80 msかけて消え、新しいタブの下で約120 msかけて現れる。開閉を反転した場合は現在の位置と透明度から続ける。素材を描けず不透明の代替表示になる場合は、全体を一緒にフェードする。

ガラスのピクセルバッファは寸法と素材が変わる時に描画する。開閉中は同じバッファの透明度と、中身のウィンドウの透明度を別々に変える。通常バーの幅は曲名などの表示内容に応じて変わる。詳細を選択したことによる通常バーの再配置は発生しない。 [Windows のアルファ合成](https://learn.microsoft.com/windows/win32/api/wingdi/ns-wingdi-blendfunction)

開閉は `QueryPerformanceCounter` の経過時刻で補間する。モニターのリフレッシュレートから次の更新時刻を求め、高分解能の待機タイマーを使う。処理が遅れた場合は経過時刻に追いつく位置へ更新する。Windows のアニメーション無効またはアプリの「動きを抑える」が有効なら即時に開閉する。 [Windows の待機タイマー](https://learn.microsoft.com/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw) · [ウィンドウリージョン](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwindowrgn)

## 検証方法

実行中の DesktopExtension を終了し、全画面アプリを抜けた対話デスクトップで実行する。ビルドに必要なツールは [開発ガイド](../CONTRIBUTING.md#環境と初回ビルド) を参照する。

```powershell
.\Build.ps1
./tests/Smoke.ps1 -Case Dropdown
```

この試験は、メディアサービスのない起動で時計と操作ボタンが表示されること、選んだタブの直下へ開くこと、開閉中にトップバーの座標が変わらないことを確認する。パネル全体のフェード、切り替えと反転、Esc、カレンダーの月移動、「今日」への復帰、`--open monitor` の監視表示も検査する。CPU/RAM からのタスク マネージャー起動は通常のデスクトップで確認する。`work/smoke/Dropdown.log` の `Dropdown opened` と `Dropdown closed` にはアプリの更新回数と最大間隔を記録する。モニターが提示したフレーム数は画面キャプチャや DWM の計測で別途検証する。
