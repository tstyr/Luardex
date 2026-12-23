# Apple HIG を参考にした画面の統一

[Issue #307](https://github.com/tstyr/Luardex/issues/307)、[#340](https://github.com/tstyr/Luardex/issues/340)（ランチャー）、[#341](https://github.com/tstyr/Luardex/issues/341)（設定）の設計です。色、透過の素材、ミントのアクセントという Luardex の見た目は保ち、余白・文字・大きさ・動きを Apple の [Human Interface Guidelines](https://developer.apple.com/design/human-interface-guidelines/layout) を参考にそろえます。

Luardex は Windows のアプリなので、HIG への準拠をうたうものではありません。macOS の数値はそのまま使わず、Windows の書体と入力に合わせています。

## 段階

この文書は、全部の段階が終わった姿を書いています。

| 段階 | 内容 | 状態 |
| --- | --- | --- |
| 共通の値（[#307](https://github.com/tstyr/Luardex/issues/307)） | `ui::space`、角丸、文字の段階、時間、`MotionStage` を用意する。補助文字の色、設定の見出しの大きさ、窓とパネルの角丸と時間をこの値に変える | 実装済み。`MotionStage` は部品だけで、使う画面はまだない |
| ランチャー（[#340](https://github.com/tstyr/Luardex/issues/340)） | 「ランチャー（全画面）」の節 | 未実装 |
| 設定（[#341](https://github.com/tstyr/Luardex/issues/341)） | 「設定」の節 | 実装済み。ページのせり上がりと開くときの拡大は入れていない |
| パネル、トップバー、Dock、ウィジェット（#307） | 最後の節。画面の `.cpp` に残る余白と角丸を共通の値へ置き換える | 実装済み |

どの段階も Windows 11 の実機では未検証です。

## 参照した内容と採用した値

| HIG のページ | 書かれている内容 | Luardex での採用 |
| --- | --- | --- |
| [Layout](https://developer.apple.com/design/human-interface-guidelines/layout) | 大事なものを上と先頭に置く。余白、面、線でまとまりを示す。大きさが変わっても同じ操作ができるようにする。macOS の余白の数値はない。 | 4 DIP 刻みの `ui::space`。数値は Luardex で決めたもの。 |
| [Accessibility](https://developer.apple.com/design/human-interface-guidelines/accessibility) | macOS の部品は標準 28×28 pt、最小 20×20 pt。面のある部品の周りは約 12 pt、ない部品は約 24 pt あける。小さな文字の明暗比は 4.5:1 以上。動きを減らす設定では、拡大や移動をやめる。 | 押せるものは 28 DIP 以上（`ui::hitTarget`）。文字と補助の文字は、窓、カード、サイドバー、浮いた面の下地に対して 4.5:1 以上（`motion` テストで検査）。ポインターの下の面とつまみの溝は検査の対象外。 |
| [Typography](https://developer.apple.com/design/human-interface-guidelines/typography) | macOS の本文は 13 pt、最小 10 pt。細すぎる太さを避ける。階層は太さ、大きさ、色で示す。 | 本文は Windows に合わせて 14 DIP、補助 12、グループの見出し 13 セミボールド、ページの見出し 26。 |
| [Motion](https://developer.apple.com/design/human-interface-guidelines/motion) | 目的のある動きだけを使う。よく使う操作では短くする。終わるのを待たせず、途中で取り消せるようにする。 | 時間は `ui::motion` の 8 段階。どの動きも途中で向きを変えられ、終わる前に次の操作を受ける。 |
| [Settings](https://developer.apple.com/design/human-interface-guidelines/settings)、[Sidebars](https://developer.apple.com/design/human-interface-guidelines/sidebars) | 一般的な設定を設定ウィンドウにまとめる。サイドバーの絞り込みの検索欄は上に置く。サイドバーの下端に大事なものを置かない。 | 検索欄を先頭に置き、項目を意味ごとに分ける。 |
| [Toggles](https://developer.apple.com/design/human-interface-guidelines/toggles)、[Buttons](https://developer.apple.com/design/human-interface-guidelines/buttons) | まとまりの中の 1 行には小さいスイッチを使う。色だけで状態を示さない。押した状態を必ず示す。 | スイッチは 36×20 DIP で、つまみの位置でも示す。 |
| [Page controls](https://developer.apple.com/design/human-interface-guidelines/page-controls) | 下の中央に置く。点は 10 個程度まで。macOS には標準の部品がない。 | ランチャーのページの点。10 を超えるときは「3 / 14」の文字にする。 |
| [Focus and selection](https://developer.apple.com/design/human-interface-guidelines/focus-and-selection)、[Search fields](https://developer.apple.com/design/human-interface-guidelines/search-fields) | 入力欄は輪郭で、一覧は面でフォーカスを示す。入力に合わせて結果を絞る。 | 今の考え方と同じ。 |

## 共通の値

`src/graphics/design.h` と `src/graphics/motion.h` に置きます。画面の `.cpp` には、部品に固有の寸法だけを書きます。

| 名前 | 値（DIP） | 使う場所 |
| --- | --- | --- |
| `space::xs / s / m / l` | 4 / 8 / 12 / 16 | 部品の中、名前と値の間、カードの中 |
| `space::xl / xxl / huge` | 20 / 24 / 32 | パネルの左右、グループの間と窓の左右、全画面の区切り |
| `panelInset / rowInset` | 20 / 8 | パネルの見出し・文字・アイコンの左右の端、行の面がそこから外へ広がる分 |
| `panelRadius / widgetRadius / cardRadius` | 26 / 18 / 14 | パネルと窓、ウィジェット、パネルの中のカード |
| `groupRadius / rowRadius / controlRadius` | 12 / 10 / 8 | 設定のグループとバーの項目、行と高さ 32 前後のボタン、小さな部品 |
| `innerRadius(外側の角丸, 端からの距離)` | 差 | 入れ子の角。中心がそろい、すき間が均一になる |

| 名前 | 時間 | 使う場所 |
| --- | --- | --- |
| `motion::press / hover` | 80 / 120 ms | 押下 / ポインターの下、フォーカス |
| `motion::change` | 160 ms | スイッチ、選択の移動、同じ面の中のページ |
| `motion::morph` | 220 ms | 大きさが変わる面 |
| `motion::open / close` | 240 / 170 ms | 面の出入り |
| `motion::stage / stageOut` | 320 / 200 ms | 画面全体の切り替え |

Windows のアニメーション無効とアプリの「動きを減らす」では、どの動きもすぐ最終の見た目にします（`animationsEnabled()`）。広い面を動かすランチャーは、リモート接続、省電力、セーフモードでも止めます（`gridMotionEnabled()`）。設定ウィンドウの開閉とページの切り替えも、リモート接続とセーフモードで止めます（`settingsMotion()`）。サイドバーの選択の面とスイッチは小さいので、`animationsEnabled()` だけに従います。静止したらタイマーを止めます。

## 動きの仕組み

`ui::MotionStage` は、描き終えた画像を DirectComposition で動かします。画像はウィンドウ マネージャーが持ち、グラフィックスのデバイスは作りません。各フレームで渡すのは位置・拡大率・不透明度だけなので、全画面でも UI スレッドの負荷が小さく、入力もさえぎりません。本物の画面は下で先に最終の状態へ変わります。

1. 舞台を開き、動かす画像を `add()` で渡す。透明な下地が要るときは `paintTransparent()` で描く。
2. `place()` と `commit()` で最初の位置を見せてから、下の画面を最終の状態にする。
3. `App::animate()` の時計で `place()` と `commit()` を続け、終わったら `close()` する。

どの段階も失敗しうるため、失敗したら `close()` し、すぐ最終の見た目にします。`dcomp.dll` は最初の動きで System32 から読み込み、読み込めないときも同じ扱いです。既存の `ui::Crossfade` は、フェードだけで足りる場所で引き続き使います。

## ランチャー（全画面）

表示形式は「全画面」（既定）と「ウィンドウ」から選びます。ウィンドウは [これまでの設計](launcher-redesign.md) のままです。

| 部分 | 寸法と動作 |
| --- | --- |
| 窓 | プライマリ画面の全体。トップバーと Dock は手前に残し、内容はその間に置く |
| 背景 | 壁紙を小さく縮めてぼかし、テーマの下地を重ねる。文字の明暗比 4.5:1 を、白と黒の壁紙でも保つ。透明効果オフ、ハイコントラストでは無地 |
| 検索欄 | 上の中央。幅 420、高さ 40、上のすき間 28。右に並び順と絞り込みのボタン |
| 格子 | 最大 7 列 × 5 行、中央そろえ。左右のすき間は 64 以上。列と行は画面に合わせて減らす |
| アイコン | 設定のアイコンサイズの 1.8 倍（標準 72）。名前は下に 1 行、中央そろえ、13〜14 DIP |
| ページの点 | 下の中央。直径 7、間隔 20、押せる範囲 28 |
| ページ送り | ホイール、横スクロール、ドラッグ、矢印、PageUp と PageDown、Home と End、点のクリック |
| フォルダー | 押したアイコンの位置から中央のカードへ広がる。後ろは薄くする。外側のクリックと Esc で戻る |
| 空いた場所のクリック | フォルダーを閉じる。フォルダーの外ではランチャーを閉じる |
| 検索 | 検索欄の下に、これまでと同じ行の一覧をカードで出す |

お気に入りは先頭に並べます。Launchpad の 1 ページ目に当たる場所です。

## 設定

| 部分 | 寸法と動作 |
| --- | --- |
| 窓 | 既定 860×640、最小 640×480。作業領域が足りないときは作業領域に合わせる。角丸 `panelRadius`。開くときはフェード（`motion::open`）、閉じるときは `motion::close` |
| サイドバー | 幅 220。検索欄は上 16、高さ 32。行は高さ 32、左右 10、角丸 `rowRadius`、色つきのタイル 22（角丸 6、白い記号 14）、名前まで 10。グループの間は 12。選択の面は `motion::change` で次の行へ移る。収まらないときだけスクロールする |
| 見出し | 26 セミボールド、上 20。説明は 12。閉じるボタンは 28。区切り線は、本文をスクロールしたときだけ出す |
| 本文 | 左右 24、幅は 680 まで、残りの幅の中央。見出し、グループ名、行の名前は同じ縦線にそろえる。グループの間 24、見出しとカードの間 8、カードどうしは 12 |
| 行 | 高さ 44 以上、左右 16。線はカードの左右 16 の内側 |
| 部品 | 右端をそろえ、高さ 28。ボタンの幅は文字 + 左右 12（最小 64）。選択欄の幅は 188。スイッチは 36×20。名前と部品が横に並ばない幅では、部品を名前の下へ置く |
| 補足 | カードの下に 12 DIP（間隔 8）。名前と一緒に読む状態（プラグイン、復旧、ショートカットの「アプリ一覧」）は、その行の 2 行目に置く |
| ページの切り替え | 本文と見出しだけを `motion::change` で重ね替える |

サイドバーの項目は「一般・外観」「トップバー・Dock・ランチャー・壁紙・ウィジェット」「メディア・通知・天気・監視」「ショートカット・パフォーマンス・互換性と復旧・プラグイン・情報（開発プロファイルではデバッグ）」の順に分けます。並びだけを `settingsNavOrder` で決め、ページの番号とコマンドラインの経路は変えません。タイルの色はグループごとに 1 色で、白との明暗比は 3:1 以上です（`settings-layout` テストで検査）。ハイコントラストではシステムの色を使います。

ページの中身を 8 DIP せり上げる動きは入れていません。子ウィンドウを持つ本文を毎フレーム動かすと全体を描き直すためで、切り替えはフェードだけです。開くときの拡大も同じ理由でフェードだけにしました。どちらも描画の負荷は計測していません。

![設定の外観ページ（ライト）とランチャーのページ（ダーク）の変更前と変更後](hig-refresh/settings-before-after.jpg)

開閉、ページの切り替え、スイッチの動きは [録画](hig-refresh/settings.mp4) にあります。画像と録画は、試験用に動かした本物の画面を合成した内容で撮ったものです（Windows Server 2025、リモート接続、150%。リモート接続では止まる動きを、録画のために有効にした）。

## パネル、トップバー、Dock、ウィジェット

- パネルの左右は 20、見出しは 20 DIP の標準の太さで統一する。下の階層のページでは、戻るボタンを見出しの左に置き、行の名前を見出しの左端にそろえる（音量ミキサーの出力デバイスの行は、開閉の印が入るため 8 DIP 右）。
- パネルの中のカードは角丸 14、カードどうしの間隔は 8。素材の上に置くボタンとカードは面の明るさで区別する。ハイコントラストと、素材を使えないときは線も引く（`chipEdge()`）。
- 下端のリンクは、どのパネルでも左の端から始めて山形の印を付ける（`drawPanelLink()`）。
- 通知センターは、許可が必要な間は一番必要な操作を 1 つだけ強調し、その内容の高さにする。
- コントロールセンターの構成（丸いアイコンのカード、5つの丸いボタン、太い音量）は変えない。
- Dock、トップバー、ウィジェットは寸法を保ち、角丸と動きの値だけを共通のものにする。

![通知センター、アプリ別の音量、システム監視、カレンダーの変更前と変更後](hig-refresh/panels-before-after.jpg)

内容はすべて合成したもの。Windows Server 2025、リモート接続、150% で撮影した。

## 検証

検証の結果と残件は [ランチャー検証](../launcher-validation.md) と [要求・検証台帳](../requirements.md) に記録します。
