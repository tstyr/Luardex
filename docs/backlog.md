# 開発ロードマップ

受け入れ条件の詳細、担当、着手・完了の状態は [Issues](https://github.com/tstyr/Luardex/issues?q=is%3Aissue+is%3Aopen) と [PR](https://github.com/tstyr/Luardex/pulls?q=is%3Apr+is%3Aopen) に記録します。候補の完成度は [リリース判定](release/readiness.md) と [実機台帳](testing/実機検証項目.md) で確認します。

1. **復旧とデータ保全**　タスクバー・AppBar・Explorer の異常系を先に閉じ、NTFS／ReFS の設定・バックアップ、旧版への切り戻しを候補で確認する。 [#6](https://github.com/tstyr/Luardex/issues/6) · [#494](https://github.com/tstyr/Luardex/issues/494) · [#495](https://github.com/tstyr/Luardex/issues/495)
2. **標準操作の品質**　混在 DPI、高 Hz、ランチャーの初回入力、実通知とデバイス、電源、支援技術を確認する。機能追加と性能改善は比較条件を固定する。 [#2](https://github.com/tstyr/Luardex/issues/2) · [#3](https://github.com/tstyr/Luardex/issues/3) · [#4](https://github.com/tstyr/Luardex/issues/4) · [#5](https://github.com/tstyr/Luardex/issues/5) · [#491](https://github.com/tstyr/Luardex/issues/491)
3. **配布とプラグインを公開範囲に合わせる**　同一候補の出荷証跡を集め、公開前にライセンス、発行元、対応 OS、更新の復帰を確認する。プラグインは権限、旧 SDK、画面、障害分離、運用手順の確認を続ける。 [#253](https://github.com/tstyr/Luardex/issues/253) · [#241](https://github.com/tstyr/Luardex/issues/241) · [#251](https://github.com/tstyr/Luardex/issues/251) · [#271](https://github.com/tstyr/Luardex/issues/271) · [PR #294](https://github.com/tstyr/Luardex/pull/294)
4. **正式版と拡張**　SDK の互換性と非推奨手順、サポート範囲、配布運用を固める。描画とモジュール分割は受け入れ試験を先に揃え、依存する PR が落ち着いた境界ごとに進める。 [分割計画](refactoring-plan.md) · [構成監査](development/repository-review.md)

以前の候補には画面ごとのバーや Dock、追加ローカライズ、描画効果、公開ギャラリー、UIA の参照保持改善が含まれていました。main の画面選択・英語の主要画面・静止壁紙の遷移を踏まえ、残りは現行動作を確認してから Issue に記録します。公開ギャラリーの条件は [レジストリ](plugin-registry.md)、UIA の経緯は [参照保持の測定](ui-automation.md) を参照します。

<a name="ベータの条件"></a>
<a name="実機での確認"></a>
<a name="ベータまでに直すもの"></a>

整理前の出荷チェックリスト、9段階の確認項目と候補一覧は [旧バックログ（調査時の main）](https://github.com/tstyr/Luardex/blob/3fb513dab8046872c532c9f95c2a76a8f3ed425e/docs/backlog.md) にあります。
