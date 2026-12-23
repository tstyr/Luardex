# UI Automation での検証

Luardex の画面は、UI Automation（UIA）と MSAA から読み取り、操作できます。Cua Driver、Inspect、スクリーンリーダーなどから利用できます（#315）。設定や起動引数は不要です。問い合わせがあったときだけ応答を作り、待機中のタイマーや描画は増やしません。

## 読み取れるもの

| 部品 | 種類 | 状態と操作 |
| --- | --- | --- |
| ボタン | Button | `Invoke` |
| 設定のトグル、プラグインのビューのトグル | CheckBox | `Toggle` |
| 設定のカラーモード、素材、ギャラリーの選択 | RadioButton | `SelectionItem` |
| 設定のカテゴリー、壁紙のタブ | TabItem | `SelectionItem` |
| スライダー | Slider | `RangeValue`。値は DIP や % など、その項目の単位 |
| 設定、アプリ一覧、音量ミキサー、ネットワークのスクロール | Pane | `Scroll` |
| 描画だけの文字 | Text | 名前と位置 |

- 名前は表示中の文言です。設定のトグルは、名前に「オン」「オフ」を含めず、状態を `Toggle` で返します。
- 値を選ぶボタンと「開く」は「アクセント、ミント」のように、項目名を前に付けます。
- コントロールセンターの接続タイル、壁紙のタブ、ミキサーの出力は、状態を名前にも含めます。Cua Driver がこれらのパネルで名前と種類だけを読むためです。
- AutomationId は Win32 のコントロール ID です。画面を作り直すと別の部品に使われることがあるため、名前と種類を優先してください。ミキサーとネットワークの行にはありません。
- スクロールで隠れた部品は `IsOffscreen` になります。

## 手順

設定を保存せず、標準のタスクバーも変えない起動を使います。

```powershell
$luardex = '.\work\ninja\Release\Luardex.exe'
Start-Process $luardex '--dev-profile --safe-mode --keep-taskbar'
Start-Process $luardex '--dev-profile --open settings-appearance'
# ここで検証する
Start-Process $luardex '--dev-profile --exit'
```

Cua Driver では `list_windows` で「Luardex 設定」などの窓を探し、`get_window_state` の `element_token` を `click` や `set_value` に渡します。CLI から 1 回ずつ呼ぶときは、すべての呼び出しに同じ `session` を付けます。付けないと token が `stale_element_token` で拒否されます。

操作の結果は、部品を探し直してから読み取ります。設定のトグルなどは操作のたびに画面を作り直すため、操作前に取得した要素は `UIA_E_ELEMENTNOTAVAILABLE` を返すことがあります。押下は画面のスレッドへ送るので、反映まで少し待ってください。

自動化からも、実際の音量、接続、壁紙が変わります。「終了」「初期化」、タスクバーの設定は、必要なときだけ操作してください。読み取った内容には、アプリ名、曲名、通知、ウィンドウのタイトルが含まれます。そのまま Issue や PR に貼らないでください。

## 制限

- Cua Driver 0.84.1 は、トップバー、Dock、パネルを MSAA で読みます。この経路ではスライダーが操作対象に出ず、チェックや選択の状態も返りません。スライダーは UIA を直接使うツールか、座標で操作します。設定、検索、アプリ一覧は UIA で読むため、この制限はありません。
- ガラス表示のトップバーとパネルでは、UIA の `ElementFromPoint` が手前の入力用の窓を返します。要素の一覧と `Invoke`、MSAA の座標からの取得、座標でのクリックは使えます。
- `WM_VSCROLL` を送る方式のスクロールは、設定とアプリ一覧では動きません。`Scroll` か、ホイールを使います。
- アプリ一覧が空のときの文、デスクトップウィジェット、ツールチップの文字は公開していません。
- 変化のイベントは、スライダーの値、フォーカス、ウィンドウの文字など、Windows が送っていたものに限ります。トグル、選択、描画だけの文字の変化は、読み直して確認します。

## 画面を追加するとき

- 子ウィンドウの部品は `App::button` などの共通処理で作ります。独自のサブクラスでは、`WM_GETOBJECT` を `App::answerAutomation` に渡します。
- トグルや選択肢は `App::accessibleTraits` に種類と状態を加えます。
- 文字は `ui::label` で描きます。子ウィンドウが描く文字は、`App::paintedTexts` にその描画関数を加えます。
- スライダーと一覧は `nameControl` で名前を付け、破棄の前に空の名前で外します。

CTest の `accessibility` は、別スレッドのクライアントから各パターンの読み取りと操作、窓が消えた後の応答を確認します。
