# ベータまでのバックログ

基準は `v0.1.0-alpha.8`。次の版で何を終えるか、どの Issue がそれに当たるかをまとめます。状態は [Issues](https://github.com/tstyr/Luardex/issues) を正とし、ここには順番と理由だけを書きます。

## ベータの条件

次のすべてを満たしたら、ベータと呼びます。

1. **Windows 11 の実機で、下の「実機での確認」を終えている。** alpha.8 までの開発は主に Windows Server 2025 で確かめており、これがいちばん大きな残りです。
2. 標準タスクバーが戻らない、設定を失う、本体が終了できない、といった重大な不具合が残っていない。
3. 公開ライセンスが決まり、配布物に同梱している。
4. 配布物に署名しているか、署名しない理由と確かめ方を利用者へ示している。

## 実機での確認

コードを変えずに進められます。操作と合格の目安は、同じ番号で [Windows 11 での確認手順](windows11-check.md) にまとめています。1 台の Windows 11 で、上から順に行うと準備が無駄になりません。

| 順 | 確かめること | Issue |
| --- | --- | --- |
| 1 | 展開、起動、終了、復旧のショートカットとコマンド。通常版と開発プロファイルの切り替え | [#1](https://github.com/tstyr/Luardex/issues/1) · [#8](https://github.com/tstyr/Luardex/issues/8) |
| 2 | 本体の強制終了、Explorer の再起動、サインアウト（取り消しを含む） | [#6](https://github.com/tstyr/Luardex/issues/6) |
| 3 | 100・125・200% と、倍率の違う複数画面。Dock の作業領域の確保 | [#3](https://github.com/tstyr/Luardex/issues/3) · [#296](https://github.com/tstyr/Luardex/issues/296) · [#106](https://github.com/tstyr/Luardex/issues/106) |
| 4 | ランチャー（全画面の表示と動き、検索、間隔と並び順、初めて開いたときのアイコン） | [#142](https://github.com/tstyr/Luardex/issues/142) · [#191](https://github.com/tstyr/Luardex/issues/191) · [#340](https://github.com/tstyr/Luardex/issues/340) · [#346](https://github.com/tstyr/Luardex/issues/346) · [#257](https://github.com/tstyr/Luardex/issues/257) · [#265](https://github.com/tstyr/Luardex/issues/265) · [#273](https://github.com/tstyr/Luardex/issues/273) · [#285](https://github.com/tstyr/Luardex/issues/285) · [#300](https://github.com/tstyr/Luardex/issues/300) |
| 5 | 設定、トップバー、パネル（明暗、書体、常駐アプリ、キーボード操作、読み上げ） | [#107](https://github.com/tstyr/Luardex/issues/107) · [#149](https://github.com/tstyr/Luardex/issues/149) · [#187](https://github.com/tstyr/Luardex/issues/187) · [#341](https://github.com/tstyr/Luardex/issues/341) · [#307](https://github.com/tstyr/Luardex/issues/307) · [#314](https://github.com/tstyr/Luardex/issues/314) · [#269](https://github.com/tstyr/Luardex/issues/269) |
| 6 | 音量、出力、Wi-Fi、Bluetooth の実際の機器 | [#278](https://github.com/tstyr/Luardex/issues/278) · [#281](https://github.com/tstyr/Luardex/issues/281) · [#295](https://github.com/tstyr/Luardex/issues/295) · [#311](https://github.com/tstyr/Luardex/issues/311) |
| 7 | 実際のゲーム、スリープからの復帰、実際の通知 | [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) |
| 8 | プラグインのパネル、ウィジェット、検索の候補 | [#241](https://github.com/tstyr/Luardex/issues/241) · [#251](https://github.com/tstyr/Luardex/issues/251) · [#271](https://github.com/tstyr/Luardex/issues/271) |
| 9 | 待機時の PWS と CPU、カプセルのフレーム間隔。サインイン直後の起動の時間（診断ログの `Input answered`） | [#2](https://github.com/tstyr/Luardex/issues/2) |

この表にない項目、合否の基準、証跡と復旧の手順は、[実機検証の指示書](testing/CODEX_REAL_HARDWARE_VALIDATION.md) に項目ごとにまとめています。

結果には、Windows のビルド番号、表示倍率、リフレッシュ レート、画面の数、使った版（配布 ZIP かコミット）を添えます。 [結果の用紙](windows11-check.md#結果の用紙) · [実機検証の例](alpha4-validation.md)

## ベータまでに直すもの

| 内容 | 理由 | Issue |
| --- | --- | --- |
| 通知の遅れ | ポータブル版で 15 秒以上遅れることがあり、alpha.7 で読む間隔と読み方を見直した（[7b10eca](https://github.com/tstyr/Luardex/commit/7b10eca)）。残りは、Windows 11 の実機で遅れが縮んだかを確かめること | [#156](https://github.com/tstyr/Luardex/issues/156) |
| 更新とインストーラー | 仕組みはあるが、本番の署名鍵がなく、公開していない | [#253](https://github.com/tstyr/Luardex/issues/253) |
| 公開ライセンスの決定 | 決まるまで、再配布と改変版の配布を許可できない。権利者全員の同意が要る | [PR 294](https://github.com/tstyr/Luardex/pull/294) |

## その後の候補

着手する前に Issue を作り、範囲と完了条件を書きます。

- **英語の画面表示** — 今は日本語だけです。文字列をまとめる仕組みから必要です。
- **背景の本物のぼかし** — 今は壁紙の色、透過、縁、影の合成です。待機時の負荷を増やさない方法が条件です。
- **複数画面** — トップバーと Dock を画面ごとに出すかを選べるようにする。
- **プラグインのクイックアクションをコントロールセンターにも並べる** — ランチャーからは実行できます（[#220](https://github.com/tstyr/Luardex/issues/220)）。
- **壁紙を切り替えるときのクロスフェード**
- **プラグインの公開の一覧を使えるようにする** — ギャラリーは実装済みですが、公開先と本番の鍵がないので製品では出ません（[#400](https://github.com/tstyr/Luardex/issues/400)、[#404](https://github.com/tstyr/Luardex/issues/404)）。GitHub Pages の有効化と鍵の作成は所有者が行います。公開の前に、次を足します。
  - 公開済みの版の SHA-256 と URL が変わったら、一覧の検査で止める
  - 公開のジョブで、できた署名を確かめる
  - `Build-Registry.ps1` で、パッケージの中の名前と一覧の名前を照合する
  - `package_tool manifest` で `revokedKeyIds` を書けるようにする
  - リリースの公開の手順で、`VERSION.json` のコミットを確かめる
- **天気の都市の残り** — 名前のまま別の県の場所になるもの（[#478](https://github.com/tstyr/Luardex/issues/478)）と、ウィジェットに「見つからない」理由を出すこと（[#482](https://github.com/tstyr/Luardex/issues/482)）。
- **パネルの入力欄が 2 つ以上あるときの、変換中の表示**（[#483](https://github.com/tstyr/Luardex/issues/483)）
- **画面が閉じたあとに残る UI Automation の部品を減らす** — 人が操作する速さでは増えなかったため、後回しにしています。試した方法と理由は [UI Automation での検証](ui-automation.md#切り離しを入れていない理由) にあります（[#394](https://github.com/tstyr/Luardex/issues/394)）。

終えたものは [変更履歴](../CHANGELOG.md)、要求ごとの実装と確認の状況は [要求・検証台帳](requirements.md) にあります。
