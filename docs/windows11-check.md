# Windows 11 での確認手順

短時間のスモーク手順です。ここで得た結果の集計と候補ごとの判定は [実機台帳](testing/実機検証項目.md) に記録します。

Windows 11 の実機で、まだ確かめていない項目を上から順に試すための 1 枚です。ビルド環境は要りません（8 だけは必要です）。

画面操作の道具を持つ Codex などに任せるときと、ここに手順のない項目まで行うときは、[実機検証の指示書](testing/CODEX_REAL_HARDWARE_VALIDATION.md) を使います。

開発者向けに、[設定を切り替えたときのメモリと応答時間](testing/settings-lifetime.md) を UI Automation の参照の有無で比較する手順もあります。

- 時間が足りないときは **1・2・3・7** を先に行います。[ベータの条件](release/readiness.md#beta-の条件)のうち、いちばん大きな残りです。
- 機材がない項目は飛ばして、[結果の用紙](#結果の用紙)に「機材なし」と書きます。
- 困ったときは <kbd>Ctrl</kbd>+<kbd>Alt</kbd>+<kbd>Shift</kbd>+<kbd>F12</kbd>、画面を操作できなければ `.\Luardex.exe --restore-windows` で標準タスクバーが戻ります。[復旧手順](recovery.md)

## 準備

1. 作業中のファイルを保存します。2 で、エクスプローラーの再起動とサインアウトを行います。
2. ふだん使っている Luardex が動いていれば、終了します。
3. [main の成功した実行](https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml?query=branch%3Amain+is%3Asuccess)のいちばん上を開き、下の Artifacts から `portable-x64-…` を取得します。GitHub へのサインインが必要で、14 日で消えます。中にある `Luardex-win-x64.zip` を、新しい空のフォルダーに展開します。
4. 展開したフォルダーで PowerShell を開き、次をまとめて貼り付けます。サインアウトした後は、もう一度貼り付けます。`--exit` の後は、画面から消えるのを待ってから次を打ちます。

```powershell
$log = "$env:LOCALAPPDATA\DesktopExtension.Dev\diagnostics.log"

# すべての画面を 3 秒ずつ開く
function Show-All {
    $names = 'control', 'mixer', 'media', 'notifications', 'wallpaper', 'weather', 'calendar', 'monitor', 'apps', 'search'
    $names += 'general', 'appearance', 'bar', 'dock', 'wallpaper', 'widgets', 'media', 'notifications', 'weather', 'monitor',
        'shortcuts', 'performance', 'recovery', 'about', 'plugins', 'launcher' | ForEach-Object { "settings-$_" }
    foreach ($name in $names) { .\Luardex.exe --dev-profile --open $name; Start-Sleep 3 }
}

# 診断ログから、その語を含む最後の 3 行を出す
function Show-Log($text) {
    Get-Content $log -Encoding UTF8 | Select-String $text -SimpleMatch | Select-Object -Last 3 | ForEach-Object Line
}

# 本体だけを強制終了する。見張り役のガードは残す
function Stop-Main {
    Get-CimInstance Win32_Process -Filter "Name='Luardex.exe'" | Where-Object CommandLine -NotLike '*--guard*' |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force }
}

# ふだんの設定と通知の履歴が変わっていないかを見る
function Show-NormalHash {
    Get-ChildItem "$env:LOCALAPPDATA\DesktopExtension\*" -File -Include settings.json*, notification-history.dat* |
        Get-FileHash | ForEach-Object { $_.Hash.Substring(0, 12) + '  ' + (Split-Path $_.Path -Leaf) }
}

# 本体とガードの合計を 60 秒測る
function Measure-Idle {
    $read = {
        $rows = @(Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "Name LIKE 'Luardex%'")
        [pscustomobject]@{
            Count = $rows.Count; Time = [double]$rows[0].Timestamp_Sys100NS
            Cpu = ($rows | Measure-Object PercentProcessorTime -Sum).Sum
            MiB = ($rows | Measure-Object WorkingSetPrivate -Sum).Sum / 1MB
        }
    }
    $a = & $read; Start-Sleep 60; $b = & $read
    '{0} プロセス、メモリ {1:n1} MiB、CPU {2:n3} %' -f $b.Count, $b.MiB,
        (100 * ($b.Cpu - $a.Cpu) / ($b.Time - $a.Time) / [Environment]::ProcessorCount)
}

# サインアウトを止める窓を出す。閉じると終わる
function Show-Blocker {
    Add-Type -AssemblyName System.Windows.Forms
    $form = New-Object Windows.Forms.Form -Property @{ Text = 'サインアウトを止める窓'; Width = 420; Height = 120 }
    $form.add_FormClosing({ $_.Cancel = $_.CloseReason -eq 'WindowsShutDown' })
    [void]$form.ShowDialog()
}
```

## 1. 起動、終了、設定の分離

[#1](https://github.com/tstyr/Luardex/issues/1) · [#8](https://github.com/tstyr/Luardex/issues/8)

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 1-1 | `Show-NormalHash` の結果を控える。続けて `.\Luardex.exe --dev-profile --keep-taskbar --settings` | トップバー、Dock、設定が出る。標準タスクバーは見えたまま |
| 1-2 | 設定の「外観」でカラーモードを変え、`.\Luardex.exe --dev-profile --exit`。続けて `.\Luardex.exe --dev-profile` | 変えた設定が残る。標準タスクバーが隠れ、最大化したウィンドウが画面の下端まで広がる |
| 1-3 | Ctrl+Alt+Shift+F12、続けて Ctrl+Alt+Shift+F11 | 標準タスクバーが出て、また隠れる |
| 1-4 | トップバーの右クリックで「標準タスクバーを一時表示」。設定の「互換性・復旧」で「隠す」 | 同上 |
| 1-5 | `.\Luardex.exe --restore-windows` | 標準タスクバーが出たままになる |
| 1-6 | `--dev-profile --exit` で終え、`Show-NormalHash` をもう一度 | 1-1 と同じ（何も出なければ、両方とも何も出ない） |
| 1-7 | `.\Luardex.exe` でふだんの設定のまま起動し、`.\Luardex.exe --dev-profile --exit`。最後に、トップバーの右クリックで「終了」 | ふだんの設定で動く。コマンドでは終わらず、「終了」で終わって標準タスクバーが戻る |

## 2. 異常終了、エクスプローラー、サインアウト

[#6](https://github.com/tstyr/Luardex/issues/6) · [#2](https://github.com/tstyr/Luardex/issues/2)。設定の「壁紙」で動画を、「ウィジェット」で時計を出し、`.\Luardex.exe --dev-profile` で動かしておきます。

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 2-1 | `Stop-Main` | 数秒で標準タスクバーが戻る |
| 2-2 | 起動し直して `Stop-Process -Name Luardex -Force`（本体とガードの両方を止める） | 標準タスクバーが見える（後に止まった側が戻す）。見えなければ `.\Luardex.exe --restore-windows` で戻る。タスク バーの「自動的に隠す」が元の設定になっている |
| 2-3 | 起動し直して `Stop-Process -Name explorer -Force` | エクスプローラーが戻った後、標準タスクバーは隠れ直し、動画の壁紙とウィジェットも戻る。1-3 の操作も効く |
| 2-4 | `Show-Blocker` で窓を出し、スタートからサインアウト。止められた画面で「キャンセル」 | 標準タスクバーが隠れ直し、トップバーと Dock がそのまま使える |
| 2-5 | 窓を閉じる。デスクトップに `Luardex.exe` のショートカットを作り、プロパティの「リンク先」の最後に ` --dev-profile` を足す。Luardex を動かしたままサインアウトして、入り直す | 標準タスクバーが見え、「自動的に隠す」が元の設定になっている |
| 2-6 | 入り直したらすぐに、そのショートカットを開く。落ち着いたら準備の 4 をやり直し、`Show-Log 'Input answered'` | 1000 ms 以内。2 つの数値を控える |

## 3. 表示倍率と複数の画面

[#3](https://github.com/tstyr/Luardex/issues/3) · [#106](https://github.com/tstyr/Luardex/issues/106) · [#296](https://github.com/tstyr/Luardex/issues/296)。先に曲を流し、設定の「天気」で市区町村を入れておくと、パネルの中身も一緒に見られます。

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 3-1 | Luardex を動かしたまま、Windows の拡大率を 100・125・150・200% に変え、それぞれで `Show-All`。100 と 150 はライト、125 と 200 はダーク | どの画面も、文字の切れ、重なり、はみ出しがない。起動し直さなくても大きさが合う |
| 3-2 | トップバーの両端と Dock の端のアイコンを、ふちぎりぎりで押す | 押したものが反応し、後ろのウィンドウは反応しない |
| 3-3 | Windows の解像度を変え、「元に戻す」までの 15 秒の間に Dock の左端のボタンでランチャーを開いて待つ | 解像度が戻ったとき、開いたままのランチャーが画面に合う |
| 3-4 | 設定の「Dock」で「Dock の表示中は作業領域を確保」をオン。ウィンドウを最大化し、Dock を出し入れする | Dock が出ている間は Dock の上で止まり、隠れている間は下端まで広がる。確かめたらオフに戻す |
| 3-5 | <kbd>Win</kbd>+<kbd>←</kbd>、<kbd>Win</kbd>+<kbd>Z</kbd>、<kbd>Alt</kbd>+<kbd>Tab</kbd>、<kbd>Win</kbd>+<kbd>D</kbd> | どれもふだんどおりに動く |
| 3-6 | 倍率の違う 2 枚の画面で、メインの画面を入れ替え、片方を外して付け直す | トップバー、Dock、ランチャー、ウィジェットがメインの画面に正しい大きさで出る |
| 3-7 | 設定の「天気」で「横浜」、「中野市 長野県」、「中野市」を順に保存し、そのたびに天気のパネルを開く | 横浜（神奈川県）、中野（長野県）の天気が出る。「中野市」だけでは「見つかりません」と出て、都道府県を添える案内が 1 行で読める |

## 4. ランチャーと検索

[#142](https://github.com/tstyr/Luardex/issues/142) · [#191](https://github.com/tstyr/Luardex/issues/191) · [#257](https://github.com/tstyr/Luardex/issues/257) · [#265](https://github.com/tstyr/Luardex/issues/265) · [#273](https://github.com/tstyr/Luardex/issues/273) · [#285](https://github.com/tstyr/Luardex/issues/285) · [#300](https://github.com/tstyr/Luardex/issues/300) · [#340](https://github.com/tstyr/Luardex/issues/340) · [#346](https://github.com/tstyr/Luardex/issues/346)

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 4-1 | 起動し直し、すぐに Dock の左端のボタンで開く。`Show-Log 'Launcher opened'` | アイコンが欠けたり黒い四角になったりしない。開くまでの ms を控える |
| 4-2 | 開閉を素早く 10 回くり返す | 下からせり上がり、途中からでも自然に折り返す。ちらつかず、開かない回がない |
| 4-3 | ホイール、タッチパッド、ドラッグ、矢印キー、下の点でページを送る | 1 回の操作で 1 ページ進み、引っかからない |
| 4-4 | フォルダーを開き、Esc を 2 回 | その場で開き、1 回目でフォルダー、2 回目でランチャーが閉じる |
| 4-5 | アプリの右クリックで「お気に入りに追加」。別のアプリをクリックで開く | お気に入りが先頭に並び、アプリが 1 回だけ開く |
| 4-6 | Ctrl+Alt+Space で検索を開き、日本語入力で「めも」と打って変換し、確定する | 変換中も確定後も入力が乱れない。アプリ・設定・ファイルに分かれて出る |
| 4-7 | 検索の結果から、矢印と Enter だけでアプリ、ファイル、Windows の設定を開く。ファイルの右クリックで「ファイルの場所を開く」 | 選んだものが開く。遅れて結果が増えても、選んだ行が飛ばない |
| 4-8 | 設定の「ランチャー」で「表示形式」を「ウィンドウ」にし、間隔 3 種、並び順 4 種、表示位置 3 種を試す | そのとおりに変わり、トップバーと Dock に重ならない。4-5 で開いたアプリが「最近使ったアプリ」に出る |
| 4-9 | 設定の「一般」でエクスポートし、「ランチャー」を変えてからインポートする | 4-8 の設定に戻る。確かめたら「全画面」に戻す |

## 5. 設定、トップバー、パネル

[#107](https://github.com/tstyr/Luardex/issues/107) · [#149](https://github.com/tstyr/Luardex/issues/149) · [#187](https://github.com/tstyr/Luardex/issues/187) · [#269](https://github.com/tstyr/Luardex/issues/269) · [#307](https://github.com/tstyr/Luardex/issues/307) · [#314](https://github.com/tstyr/Luardex/issues/314) · [#341](https://github.com/tstyr/Luardex/issues/341)

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 5-1 | 「外観」のカラーモードを「システム」にし、Windows のライトとダークを切り替える | 開いたままの画面も、読める色に変わる |
| 5-2 | 設定をいちばん小さくして全ページをスクロールし、次に Tab、矢印、Enter だけで動かす | 切れや重なりがなく、どの項目にも届く |
| 5-3 | 「外観」の「表示フォント」で「読み込む…」を選び、別の書体にする | 一覧を最後まで動かせて、画面の書体が変わる。Esc で閉じる |
| 5-4 | トップバーのパネルを、動いている途中で次々に切り替える | 前の内容や影が残らない |
| 5-5 | 曲を流してメディアのパネルを開き、一時停止、シーク、曲名のクリックを試す | 波形が左端から右端まで音に合わせて動き、止めると静まる。再生しているアプリが前に出る |
| 5-6 | 常駐アプリの「•••」から「Windows の通知領域を表示」を選び、隠れたアイコンを右クリックして使う | 使っている間は隠れず、終えて数秒で標準タスクバーが隠れ直す |
| 5-7 | ナレーター（Win+Ctrl+Enter）で、トップバー、ランチャー、設定を Tab で移動する | 項目の名前と、オン・オフなどの状態を読む |
| 5-8 | Windows の「コントラスト テーマ」「透明効果」オフ「アニメーション効果」オフを 1 つずつ試し、それぞれ `Show-All` | 文字とボタンの境目が分かる。アニメーション オフでは、すぐに最後の姿になる |

## 6. 音、無線、明るさ

[#278](https://github.com/tstyr/Luardex/issues/278) · [#281](https://github.com/tstyr/Luardex/issues/281) · [#295](https://github.com/tstyr/Luardex/issues/295) · [#311](https://github.com/tstyr/Luardex/issues/311)。どれも、コントロールセンターの該当する画面を開いたまま行います。電池の表示と、Wi-Fi の位置情報の許可・拒否は、2026-12-23 に確認済みです。

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 6-1 | 2 つのアプリで音を出し、「アプリ音量」で片方だけ下げる、消音する。Windows の音量ミキサーからも変える | もう片方は変わらない。Windows 側の変更も表示に出る |
| 6-2 | 「オーディオ出力」で、ヘッドホンを抜き差しする | 一覧と「既定の出力」が付いてくる |
| 6-3 | Wi-Fi の画面で「再検索」「切断」、保存済みのネットワークへの「接続」。Windows 側でオフとオン | 状態がその都度変わる。つながらないときは理由が出る |
| 6-4 | Bluetooth の画面で「機器を追加」からペアリングし、機器の電源を切る | 一覧に加わり、「未接続」に変わる。電池の残量は、Windows が出す機器だけに出る |
| 6-5 | 明るさのスライダーを動かす（ノート PC か、DDC/CI に対応した画面） | 画面の明るさが変わる |

## 7. 通知、ゲーム、スリープ

[#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#156](https://github.com/tstyr/Luardex/issues/156)

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 7-1 | 設定の「通知」で「Windows の通知と連携」をオンにし、アクセスを許可する。Win+Shift+S で画面を切り取り、通知を 5 回出す。`Show-Log 'Notice latency'` | トップバーに新着が出る。最後の行の `median` と `max`（ms）を控える |
| 7-2 | Windows の設定で、通知へのアクセスを取り消す。続けて許可し直す | 通知センターに案内が出て、許可し直すと戻る |
| 7-3 | 「永続履歴を保存」をオンにして通知を出し、起動し直す。次にオフにして `Test-Path "$env:LOCALAPPDATA\DesktopExtension.Dev\notification-history.dat"` | 起動し直しても残る。オフの後は `False` |
| 7-4 | 動画の壁紙を流し、ウィンドウを最大化する | 最大化しても流れ続ける |
| 7-5 | ゲームを全画面とボーダーレスで動かし、それぞれ終える。`Show-Log 'Wallpaper p'` | トップバーと Dock がゲームに重ならない。動画が止まり（`paused`）、終えると再開する（`playing`）。止まらなければ、「壁紙」の「全画面で停止する実行ファイル名」に登録して試す |
| 7-6 | Win+L のロックと、スリープからそれぞれ戻る | トップバー、Dock、時計、動画、ウィジェット、音量が元どおりに動く |

## 8. プラグイン（ビルド環境が必要）

[#241](https://github.com/tstyr/Luardex/issues/241) · [#251](https://github.com/tstyr/Luardex/issues/251) · [#271](https://github.com/tstyr/Luardex/issues/271)。[公式サンプル](../samples/plugins/README.md#ビルドと導入)をビルドし、設定の「プラグイン」の「フォルダーを開く」で開く場所へ入れて「再読み込み」を押します。

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 8-1 | `system-monitor`、`media-control`、`pomodoro`、`clock` を有効にする | 確認画面に表示先と受け取る情報が出て、承認すると動く |
| 8-2 | トップバーのボタンからパネルを開き、マウス、ホイール、Tab、Enter、Esc で動かす | どの部品も動く。開いた直後に大きさが変わっても崩れない |
| 8-3 | ウィジェットをデスクトップに置き、ドラッグと右下の角で動かす。デスクトップのアイコンも動かす | 起動し直しても同じ場所に出る。アイコンの操作を妨げない |
| 8-4 | タスク マネージャーで、プラグインを 1 つだけ終了する | 「まもなく再開します」（ウィジェットは「まもなく再開」）と出て、約 2 秒後に戻る。ほかのプラグインと本体は動き続ける |
| 8-5 | 2-3 のエクスプローラーの再起動、3-1 の倍率の変更、7-6 のスリープを、ウィジェットとパネルを出して行う | 元の場所に、正しい大きさで戻る |
| 8-6 | 終了する。次に `.\Luardex.exe --dev-profile --safe-mode --settings` | 終了後にプラグインのプロセスが残らない。セーフモードでは 1 つも起動しない |
| 8-7 | `file-search` を有効にし、パネルで自分のファイル名の一部を打つ。1 つ選んで「フォルダーで表示」を押す | Everything か Windows Search の結果が出て、エクスプローラーでそのファイルが選ばれる |
| 8-8 | `clock` のウィジェットを画面の下端に置き、ほかのアプリを最大化して 5 秒待ち、最小化する | 戻るとすぐ今の時刻になる。止まったままにならない |
| 8-9 | 音楽アプリで再生し、`media-control`（音楽）のパネルで、一時停止、次へ、シークをする | 曲名、画像、位置が合い、操作がそのアプリに届く。曲が替わった直後の約 1 秒は、前の曲名が残ることがある |
| 8-10 | `notes` と `todo` のウィジェットに日本語で打ち、終了して起動し直す | 確定した文字が残る |
| 8-11 | `clock`、`calendar`、`weather` のウィジェットを出したまま、日付が変わるのを見る | 1 分以内に新しい日になる |
| 8-12 | `clock` のウィジェットを置いて終了し、`plugins` の中の `clock` のフォルダーを外へ移して起動する。設定を見てから、戻して「再起動」を押す | ウィジェットの場所と設定の行に「見つかりません」と出る。戻すと、同じ場所に同じ設定で出る |

## 9. 待機時の負荷と、動きの滑らかさ

[#2](https://github.com/tstyr/Luardex/issues/2)。動画の壁紙とプラグインを止め、ほかのアプリをできるだけ閉じて行います。

| 番号 | すること | 合格の目安 |
| --- | --- | --- |
| 9-1 | `.\Luardex.exe --dev-profile` で起動し直して 1 分待ち、`Measure-Idle`。終わるまで触らない。3 回くり返す | 2 プロセスの合計で、メモリ 30 MB 以下、CPU 0.1% 以下 |
| 9-2 | そのまま、タスク マネージャーで Luardex の GPU の列を見る | 0% のまま |
| 9-3 | 設定を開いて ↑↑↓↓←→←→BA と打ち、増えた「デバッグ」の「アニメーション確認」を開く。「パネルの開閉」と「ランチャーの開閉」を再生する | 「平均間隔」が、「表示」の Hz の横に出る ms とほぼ同じ。「最大間隔」も控える |

## 終わったら

`.\Luardex.exe --dev-profile --exit` で終え、標準タスクバーが見えることを確かめます。確認用の設定がいらなければ、`%LOCALAPPDATA%\DesktopExtension.Dev` と展開したフォルダーを削除します。Windows の拡大率、通知へのアクセス、コントラスト テーマも戻します。

## 結果の用紙

コピーして、新しい [Issue](https://github.com/tstyr/Luardex/issues) に貼ります。途中まででもかまいません。画像とログには、通知の本文、ネットワークや機器の名前、個人のフォルダー名、位置を残さないでください。

```text
版: portable-x64-（最初の 7 文字）
Windows: 11 25H2 / ビルド 26200.0000（winver で表示）
CPU と GPU:
画面 1: 2560×1600 / 150% / 120 Hz
画面 2: なし

問題なし: 1-1〜1-7、2-1、2-2
問題あり:
  3-1 … 200% の「設定 > 外観」で、右端の文字が切れる
機材なし: 3-6、6-5
行っていない: 8

数値
  2-6 起動: 　 ms（processor time 　 ms）
  4-1 ランチャー: 　 ms
  7-1 通知: median 　 ms、max 　 ms
  9-1 待機: メモリ 　 MiB、CPU 　 %（3 回）
  9-3 平均間隔 　 ms、最大間隔 　 ms
```
