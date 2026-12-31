# Windows Server 2025 新機能群の実機コンソール検証記録

プロジェクトオーナー承認済みの非 RDP ローカル対話コンソール（`windows-server`）で、2026-12-31 に実施した新機能群の検証記録です。**Windows 11 の実機ではありません。** 項目ごとの判定は [実機検証項目](実機検証項目.md) に集約し、ここに記録する 9 項目はすべて `partial` です。復旧経路の検証は [別の記録](windows-server-2025-validation.md) にあります。本記録は [SECURITY.md](../../SECURITY.md) に従い、利用者名・コンピューター名・ローカルパス・SSID・個人情報を除いて記載しています。

## 対象ビルドと自動検証

- **検証日**: `2026-12-31`
- **機能統合の基準 SHA**: `e2aa868780e0963ca3946b954e39b65ab3e31d03`（PR [#583](https://github.com/tstyr/Luardex/pull/583)・[#586](https://github.com/tstyr/Luardex/pull/586)・[#588](https://github.com/tstyr/Luardex/pull/588)・[#589](https://github.com/tstyr/Luardex/pull/589)・[#590](https://github.com/tstyr/Luardex/pull/590)・[#591](https://github.com/tstyr/Luardex/pull/591)・[#592](https://github.com/tstyr/Luardex/pull/592)・[#593](https://github.com/tstyr/Luardex/pull/593)・[#594](https://github.com/tstyr/Luardex/pull/594)・[#596](https://github.com/tstyr/Luardex/pull/596)・[#598](https://github.com/tstyr/Luardex/pull/598)・[#599](https://github.com/tstyr/Luardex/pull/599) を含む）
  - portable テスト: `27/27` PASS
  - Windows Release CTest: `136/136` PASS
  - SDK の zip をリポジトリの外へ展開した公式サンプル 20 件のビルド: 全件 PASS（うち 16 件は `test.json` の操作も PASS、`test.json` のない 4 件は起動確認だけ）
  - 実画面の確認: 下の Suite 1〜5、起動時間、開閉の繰り返し
- **ストアの停止を直した版**: `a3a77a5000082ec90083a8433948a3bfc444a993`。[PR #606](https://github.com/tstyr/Luardex/pull/606) の Squash 前のコミットで、`main` には `25397a10ce724f24812e6a63d83b12cde39fd550` として取り込まれた
  - この版で実画面を確認したのは、ストアの停止時間と線の再測定、設定の各ページの表示、ほかのビルドがない状態の待機負荷だけ
  - CTest `redraw-hold`・`settings-layout`・`setting-choices`・`plugin-gallery`: PASS
- **後続の PR**（どれも `e2aa8687` には含まれない）

| PR | 確認した先頭 | 内容と自動検証 | `main` の SHA |
| --- | --- | --- | --- |
| [#604](https://github.com/tstyr/Luardex/pull/604) | `3ddddb1f0b29beca698b3098eb4361121603019f` | 進捗ピル、私的ウィジェットの保護、OBS 用 Lua スクリプト。portable `27/27`、対象を絞った CTest `6/6`、CI の 8 検査すべて合格 | `f8d7bb8da337e4c808d28175d7cd563a5ca57848` |
| [#605](https://github.com/tstyr/Luardex/pull/605) | `1ec7145ef6211bad8c60e83eaf783e1eee3c6ec0` | `.github/workflows/registry.yml` の `LuardexPackageTool.exe` の場所の修正と再発防止の検査。`Test-Registry.ps1` は失敗 0 件、CI の 10 検査すべて合格 | `63d7bbc9d8b9f5c543ed9e67d005507c7ac67107` |
| [#606](https://github.com/tstyr/Luardex/pull/606) | `c3065b42a9d65c7471487234b8229a98a2e07499` | ストアの一覧が届いたときの停止の修正（`RedrawHold`）。CI の 8 検査すべて合格 | `25397a10ce724f24812e6a63d83b12cde39fd550` |

検証に使った実行ファイルの SHA-256 は、この記録に残していません。出荷候補の判定では、候補の SHA と成果物を固定してやり直します。

## 検証環境

- **実施環境区分**: `windows-server`（非 RDP のローカル対話コンソール、セッション 2、`remote: false`、プロジェクトオーナー承認済み）
- **OS**: Microsoft Windows Server 2025 Standard、24H2、Build `26100.33438`
- **CPU / RAM / GPU**: Intel Core i7-6700 @ 3.40GHz、47.9 GiB RAM、NVIDIA GeForce GTX 1070 + Virtual Display Driver
- **ディスプレイ構成（2 画面）**: Primary `2560x1440`、100%、59 Hz。Secondary `1920x1080`、100%、120 Hz
- **プロファイル**: 合成した利用者フォルダーと `--dev-profile --keep-taskbar`。実際の利用者の記録と通知は使っていない

## 結果の一覧

| Suite | 対象 | 結果 | 台帳の ID |
| --- | --- | --- | --- |
| 1 | ウィジェットと重ね置き | 確認した範囲は合格 | HW-T09、HW-G12 |
| 2 | AI 使用量のトップバープラグイン | 確認した範囲は合格 | HW-G11 |
| 3 | プラグインストア | 停止の不具合を 1 件修正したうえで合格 | HW-W11 |
| 4 | アクションパレットとオンデマンド起動 | 確認した範囲は合格 | HW-L04、HW-G12、HW-G13 |
| 5 | プライバシーシールド、シーン、テーマパック | `partial` | HW-D11、HW-D12、HW-F10 |
| 6 | 性能と資源の簡易計測 | 参考値。台帳の性能項目は判定しない | — |

検証の記録した範囲で、クラッシュのイベントは 0 件でした。Suite の「合格」は挙げた操作についての結果で、台帳の項目の `pass` ではありません。

## 項目ごとの結果

### HW-T09 ウィジェットの描画の刷新と重ね置き

- **関連**: [PR #588](https://github.com/tstyr/Luardex/pull/588) · [手順](candidate-procedures.md#hw-t09-ウィジェットの描画の刷新と重ね置き)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 1）
- **結果**:
  - 標準 3 種のスタイルと大きさの組み合わせ 7 通りを、ライトとダークで表示した。
  - プラグインは承認した後も、ウィジェットを置くまでプロセスを作らなかった。
  - ドラッグで重ね、ホイール 45/45、点のクリック 6/6 で正しく切り替わった。切り替え中の 4024 サンプルに欠けはなかった。
  - 前にあるウィジェットと順は、再起動後も同じだった。
  - 後ろに隠れたプラグインは、12 秒間の読み取り 0 回・CPU 0 ms で、31 秒後にプロセスが終了した。前に出すと戻った。
- **残条件**: Explorer の再起動、重ねたプラグインの無効化、Alt を押した移動、ドラッグの元に戻す・キャンセル、150／200%、コントラスト テーマ、タッチパッド、手順にある残りの操作、Windows 11。

### HW-W11 導入済みの一覧とギャラリーの有無

- **関連**: [PR #593](https://github.com/tstyr/Luardex/pull/593) · [PR #606](https://github.com/tstyr/Luardex/pull/606) · [手順](CODEX_REAL_HARDWARE_VALIDATION.md#hw-w11-導入済みの一覧とギャラリーの有無)
- **判定**: `partial`（台帳の SHA は `a3a77a5000082ec90083a8433948a3bfc444a993`、Suite 3）
- **結果（機能の確認。`e2aa8687`）**:
  - ストアに 20 件が並び、分類ごとの件数の合計も 20。AI の絞り込みは 3 件。
  - 形の誤った GitHub の入力 4 通りを拒否し、リリースのないリポジトリはそのことを表示した。
  - 最小の大きさ 640x480 で、右端からはみ出す部品はなかった。
  - 合成した `.luardex-plugin` の追加では SHA-256 が表示され、無効のまま導入されてプロセスは 0 個。削除するとフォルダーと承認が消えた。
- **結果（停止の修正の比較。修正後は `a3a77a50`）**:
  - 一覧が届いたときに UI が応答しない時間は、修正前の約 1.05 秒（5/5）から約 0.16 秒（5/5）になった。
  - その間に出ていた幅 1 px・高さ 33 px の線は、5/5 回から 0/5 回になった。検索欄の文字とフォーカスは残った。
- **残条件**: 「導入済み」の絞り込み、容量と受け取る情報の表示、情報を止めたときの表示、100%・200% の比較、実際の GitHub Release からの導入、Windows 11。

### HW-G11 AI 使用量トップバープラグインとアイコン付きボタン

- **関連**: [PR #591](https://github.com/tstyr/Luardex/pull/591) · [手順](candidate-procedures.md#hw-g11-ai-使用量トップバープラグインとアイコン付きボタン)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 2）
- **結果**:
  - トップバーの 3 つの値は 37%・64%・92% で、合成した `quota.json` と一致した。
  - 3 つのパネルを、ライトとダークの両方で開閉した。
  - 合成した利用者フォルダーに、`.claude`・`.codex`・`.gemini` は作られなかった。
- **残条件**: 実際の Claude Code と Codex の記録での値、記録がないときの表示、100% を超える倍率、コントラスト テーマ、読み上げ、Windows 11。

### HW-G12 オンデマンド起動・休止と `@provider` 検索ルーティング

- **関連**: [PR #590](https://github.com/tstyr/Luardex/pull/590) · [PR #592](https://github.com/tstyr/Luardex/pull/592) · [PR #598](https://github.com/tstyr/Luardex/pull/598) · [PR #599](https://github.com/tstyr/Luardex/pull/599) · [手順](candidate-procedures.md#hw-g12-オンデマンド起動休止と-provider-検索ルーティング)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 1・4）
- **結果**:
  - `@everything` で起動したのは `LuardexEverythingSearchPlugin.exe` だけだった。
  - 待機中の検索プロセスは 0 個で、入力を消すと 30.3 秒後に終了した。
  - 重ね置きで隠れたウィジェットのプラグインは 31 秒後に終了し、前に出すと戻った。
- **残条件**: 有効 32 個・同時実行 8 個の上限と空き待ちの表示、操作したプロセスの維持、`@app`・`@file`・不明や複数に当たる名前、IME の変換中、複数の検索プラグイン、Windows 11。上限と寿命の負荷は HW-G10 でも扱う。

### HW-G13 外部ツール連携ブリッジプラグインと OBS Lua 補助スクリプト

- **関連**: [PR #583](https://github.com/tstyr/Luardex/pull/583) · [PR #604](https://github.com/tstyr/Luardex/pull/604) · [手順](candidate-procedures.md#hw-g13-外部ツール連携ブリッジプラグインと-obs-lua-補助スクリプト)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 4 と自動テスト）
- **結果**:
  - 実画面で動かしたのは `everything-search` だけで、`es.exe` は合成した代役（Everything は未導入）。
  - 出力の読み取りは portable `bridge-plugins`、サンプルの操作は CTest と SDK の外部ビルドで確認した。
  - OBS 用の `luardex-obs-status.lua` は `e2aa8687` に含まれない。PR #604 の `bridge-plugins` が、書き出す JSON の書式と、ブロックと括弧の対応を確認した。Lua としては実行していない。
- **残条件**: **実際の GlazeWM、komorebi、Everything、OBS Studio は未確認。** `workspace-bridge` と `obs-status` の実画面、Lua スクリプトの実行、Windows 11。Suite 5 の合成 `obs64.exe` はシールドの確認用で、`obs-status` の確認ではない。

### HW-L04 アクションパレット `>` コマンド実行

- **関連**: [PR #590](https://github.com/tstyr/Luardex/pull/590) · [PR #596](https://github.com/tstyr/Luardex/pull/596) · [PR #599](https://github.com/tstyr/Luardex/pull/599) · [手順](candidate-procedures.md#hw-l04-アクションパレット--コマンド実行)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 4）
- **結果**: `>` のシーン、プライバシー、テーマ（ダーク／ライト）のコマンドが反映された。
- **残条件**: 出力デバイス、ミュート、壁紙の一時停止・再開・次へ、プラグインストア、ウィジェット配置、設定、タスクバー復旧、診断レポートの各コマンド、IME の変換中、キーだけの操作、Windows 11。

### HW-D11 Smart Live Capsule（プライバシーシールド・マイク・進捗ピル）

- **関連**: [PR #589](https://github.com/tstyr/Luardex/pull/589) · [PR #599](https://github.com/tstyr/Luardex/pull/599) · [PR #604](https://github.com/tstyr/Luardex/pull/604) · [手順](candidate-procedures.md#hw-d11-smart-live-capsuleプライバシーシールドマイク進捗ピル)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 5）
- **結果**:
  - 合成した `obs64.exe` の起動から盾の印が出るまで 0.34／2.35／2.35 秒、終了から消えるまで 3.05／3.08／3.01 秒（3/3）。
  - 手動のオフとオンが反映された。
- **残条件**:
  - 実際の通知の本文が隠れることは未確認（実通知へのアクセスが必要なため、印の状態とコードだけを確認）。
  - マイクの印とミュートは実画面で確認していない。
  - PR #604 の進捗ピルと私的ウィジェットの保護は `e2aa8687` に含まれず、**自動テストでの確認だけで、実画面は未確認。**
  - 実際の OBS・Teams・Zoom、読み上げ、Windows 11。

### HW-D12 テーマパック出力・取込・元に戻すとアンビエント色共鳴

- **関連**: [PR #594](https://github.com/tstyr/Luardex/pull/594) · [手順](candidate-procedures.md#hw-d12-テーマパック出力取込元に戻すとアンビエント色共鳴)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 5）
- **結果**:
  - 偽の個人情報を設定に植えて書き出し、外観の 15 キーだけで、漏れは 0 件だった。
  - 読み込みは一覧にある値だけを適用し、余分なキーは無視した。版 2 のファイルと U+202E を含むファイルは拒否した。
  - 拒否とキャンセルでは `settings.json` がバイト単位で変わらず、1 回の「元に戻す」で適用前に戻った。
- **残条件**: **アルバムアートの色共鳴は実際の再生で確認していない。** 色が落ち着いた後の CPU、ハイコントラスト、他の倍率、Windows 11。

### HW-F10 コンテキスト適応シーンとマルチモニター構成の自動復元

- **関連**: [PR #586](https://github.com/tstyr/Luardex/pull/586) · [PR #599](https://github.com/tstyr/Luardex/pull/599) · [手順](candidate-procedures.md#hw-f10-コンテキスト適応シーンとマルチモニター構成の自動復元)
- **判定**: `partial`（`e2aa868780e0963ca3946b954e39b65ab3e31d03`、Suite 5）
- **結果**:
  - コントロールセンターの 6 つのシーンは欠けずに表示された。
  - 「プレゼン」でウィジェットが隠れ、4 つのプラグインのプロセスがすべて終了した。「通常」で戻った。
  - 2 画面を認識し、構成の記録が 1 件保存された。
- **残条件**: **画面の抜き差しと並べ替えによる復元は未確認。** 「プレゼン」の通知本文を隠す設定はコードの確認だけで、録画アプリの検出や手動の切り替えがなければ盾の印は出ない。バッテリー駆動、Windows のプレゼンテーション モード、前面アプリの規則、Windows 11。

## 性能と資源（Suite 6）

短時間の簡易計測です。HW-P01・HW-P04・HW-X15 の条件を満たさないため、台帳の判定は変えていません。

| 項目 | 値 | ビルド |
| --- | --- | --- |
| 起動の `Input answered`（5 回） | 433／422／432／417／415 ms | `e2aa8687` |
| 起動の `barVisible`（5 回） | 372／330／318／319／336 ms | `e2aa8687` |
| `control`・`calendar`・`search` の開閉を 20 周 | 開く 60/60、閉じる 60/60 | `e2aa8687` |
| GDI オブジェクト（20 周の前 → 後） | 135 → 135 | `e2aa8687` |
| USER オブジェクト（20 周の前 → 後） | 130 → 126 | `e2aa8687` |
| ハンドル（20 周の前 → 後） | 977 → 922 | `e2aa8687` |
| 待機、ウィジェットとプラグインなし（1 プロセス、40 秒） | プライベート ワーキング セット 12.0 MiB、CPU 0.068% | `a3a77a50` |
| 待機、ウィジェット 7 個とプラグイン 4 個（9 プロセス、30 秒） | プライベート ワーキング セット 25.4 MiB、CPU 0.53% | `a3a77a50` |

- 20 周の「前」は、ウォームアップ 2 回の後の値です。起動直後の値として 90／101 も記録されています。
- 待機の 2 行は、測定の前後ともビルドが動いていない状態の値です。
- `e2aa8687` で先に採った待機の 2 回（0.107% と 0.384%）は、並行するビルドが重なったため判定に使いません。

## 未修正の軽微な事項

- 角の丸い設定ウィンドウのいちばん角では、ドラッグがデスクトップへ抜ける（辺は正常）。
- 「GitHubから導入」のページの 1 文で、末尾の「。」が欠けている。
- ストアのページを最初に組み立てるときは、まだ約 0.5 秒かかる。

## Windows 11 実機と不足する機材で未確認の項目

次は `windows-11-physical` でも、この記録の環境でも確認していません。

- Windows 11 の物理機、125／150／200% の倍率、コントラスト テーマ、タッチパッドとタッチ
- 重ね置きがある状態の Explorer 再起動、重ねたプラグインの無効化、Alt ドラッグ、ドラッグの元に戻す・キャンセル
- 実際の通知本文を隠すこと、実際の OBS・Teams・Zoom・Everything・GlazeWM・komorebi
- 画面の抜き差しと並べ替え、バッテリー、Windows のプレゼンテーション モード
- 実際の GitHub Release からの取得、長時間の待機、GPU の使用率
- タスクバーを隠す経路（すべての起動で `--keep-taskbar` を使った）
