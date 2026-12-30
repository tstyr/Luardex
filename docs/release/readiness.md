# Beta と正式版のリリース判定

変更管理の入口は [開発状況](../status.md)、作業の順は [ロードマップ](../backlog.md)、配布操作は [配布と更新](../distribution.md) です。過去の alpha.8／alpha.9 監査判断は [当時の記録](../qa/alpha8/README.md) にあります。PR #546 の判断は [固定 SHA の監査資料](https://github.com/tstyr/Luardex/blob/36fe8f96480c8afc1a888b6c31b8ee8240c97955/docs/audit/beta-readiness.md) に残します。

## 候補を固定する

リリース PR／実施記録に候補の40桁 SHA、公開する経路、対象 OS、タグ、成果物インベントリ、`VERSION.json`、SHA256SUMS、署名・来歴、必須 CI のリンクを記録します。実機判定は同じ SHA の [実機台帳](../testing/実機検証項目.md) を参照し、詳細報告へリンクします。必須条件に未実施・不合格・前提待ち・旧 SHA の証跡が残る場合は保留します。経路を見送る場合は、候補の既定構成でその経路を提供しないことを確認し、リリース記録と利用者向け説明に残します。

## Beta の条件

| 判定条件 | 確認先 |
| --- | --- |
| Explorer、Taskbar、AppBar を復旧でき、終了不能がない。通常・強制終了、明示復旧、ガード、Explorer 再起動・直後、主画面変更、サインアウト取消を含む。 | HW-A01〜A08、HW-B04/B05、HW-R01〜R04 の該当条件と [復旧](../recovery.md)。 |
| 設定・原本と控えを保全し、NTFS／ReFS、破損と将来版、候補の切り戻しで復元できる。 | HW-X01/X02 と HW-S01〜S04 の該当条件。 |
| 既定の UI、DPI/Hz、入力・読み上げ、無線・実通知・GSMTC、ゲーム・スリープ、性能が候補のサポート範囲で合格する。 | 実機台帳の B〜G、P と横断項目のうち提供範囲。 [性能目標](../performance-targets.md) |
| プラグインの権限、旧 SDK、異常停止、セーフモード、表示が公開範囲で合格する。レジストリを有効にする候補は公開・更新・撤回の運用も実証する。 | HW-G01〜G10、HW-W01〜W13、HW-X10/X11、[公開契約](../plugin-protocol.md)、[レジストリ](../plugin-registry.md)。 |
| 配布 ZIP と提供する setup/MSIX がクリーン環境で作動し、修復、更新、取消と削除の対象範囲を確認できる。更新を有効にする候補では同等の署名経路と復帰を確認する。署名を省く経路は理由と利用者による照合方法を明記する。 | HW-U01〜U03、HW-I01〜I04 の該当条件、[配布と更新](../distribution.md)。 |
| 候補 SHA の Windows Release／Debug／ASan、Linux CTest、SDK と候補成果物の検証を照合できる。該当する必須ジョブの未実行、0件、失敗は合格数に入れない。 | [Actions](https://github.com/tstyr/Luardex/actions)、[開発ガイド](../../CONTRIBUTING.md)、[配布](../distribution.md)。 |
| 公開ライセンスと権利者の同意を確定し、配布単位に必要な文書を同梱する。発行元、素材、SDK とサンプル、報告窓口を確認する。 | [ライセンス状況](../licenses.md) · [PR #294](https://github.com/tstyr/Luardex/pull/294) · [報告窓口](../../SECURITY.md) |

## 正式版で追加する条件

- Beta からの更新・取り消し・復旧が2組の候補で再現できる。対象 Windows 11 ビルド・機器範囲を明示し、長時間、ショートカット競合、セッション切替、動画・通知の負荷を記録する。HW-I05、HW-F09、HW-P06/P07。
- SDK と wire の互換表、非互換時の移行と非推奨、パッケージ撤回・信頼の方針が公開されている。新しい API 版は両側の互換試験を通す。HW-G08/G09、[プロトコル](../plugin-protocol.md)。
- リリース、署名の更新・失効、切り戻し、問い合わせと復旧の担当・代替担当を記録し、公開取り消しを含めてリハーサルする。 [GitHub 管理](../github-maintenance.md) · [配布と更新](../distribution.md)
