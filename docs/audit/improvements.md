# 技術監査 ②　改善項目と負債

[現在地](current-state.md) ｜ [開発順](roadmap.md) ｜ [実験記録](verification.md)

全編共通で P0 は該当する出荷・公開を止める条件、P1 は次の品質向上、P2 は基盤が整ってから、P3 は検証用の試作。規模は1人の設計・実装・自動試験の概算で S は1〜3日、M は4〜10日、L は2〜4週、XL は分割必須の1か月超。機材・署名・権利判断の待ち時間を含めない。依存「なし」は現在の main から開始可能。提案値は採用前に測る。

## 対応状況

2026-12-30 時点の `main` と PR で確かめました。監査の項目に対応する PR が見つかったものだけを載せます。C01 と C02 は [配布戦略](plugin-compatibility.md) の項目です。以降の各節は監査したときの記述です。

| 項目 | 対応 | 残り |
| --- | --- | --- |
| A01 | [#510](https://github.com/tstyr/Luardex/pull/510)、[#511](https://github.com/tstyr/Luardex/pull/511)、[#538](https://github.com/tstyr/Luardex/pull/538)、[#558](https://github.com/tstyr/Luardex/pull/558) | 実機（HW-R01〜R03） |
| A02 | [#561](https://github.com/tstyr/Luardex/pull/561) | 実機（HW-S03） |
| A03 | [#560](https://github.com/tstyr/Luardex/pull/560) | なし |
| A08 | 復旧と更新の判断の一部を Linux で試験（[#538](https://github.com/tstyr/Luardex/pull/538)、[#564](https://github.com/tstyr/Luardex/pull/564)） | プラグインの再起動の判断など |
| A11 | [#563](https://github.com/tstyr/Luardex/pull/563) | 実機（HW-I01。更新を有効にする候補で行う） |
| A12 | [#564](https://github.com/tstyr/Luardex/pull/564) | 同上 |
| A13 | 終了時の設定の保存だけ [#567](https://github.com/tstyr/Luardex/pull/567) | プラグインの調査と停止、壁紙、履歴の待機に、全体の期限がない |
| A15 | [#562](https://github.com/tstyr/Luardex/pull/562)、[#566](https://github.com/tstyr/Luardex/pull/566) | 実機（HW-I02） |
| A16 | 裏の読み取りの例外 [#565](https://github.com/tstyr/Luardex/pull/565) | 表の他の経路 |
| C01 | スキーマと本体の判定 [#568](https://github.com/tstyr/Luardex/pull/568) | 互換試験の残り |
| C02 | 止めた情報の送信待ち [#569](https://github.com/tstyr/Luardex/pull/569) | 実行一式の承認 |

## A01　復旧操作の順序を固定する　P0・M・依存 #510、#511、#538 の判断

**実機報告、Cloud では条件分岐のみ確認。** [#494](https://github.com/tstyr/Luardex/issues/494) では明示復旧の直後に Explorer が再起動し、自動非表示が残る。[#495](https://github.com/tstyr/Luardex/issues/495) では副画面が再表示される。再非表示と復旧の意図は逆方向で、遅れて来るタイマーが現在の操作を取り消してはならない。

- 根拠は `src/recovery/recovery.cpp` の restoreOnce、hideTaskbar、runGuard、`src/recovery/recovery_journal.cpp` の restoreBarState、`src/app/app_display.cpp`、`src/app/app_messages.cpp`。両 PR は recovery と app_display を共有し、#526 も app_display に触れる。
- まず `tests/RecoveryJournalScenario.cpp` で時刻、Explorer 作成時刻、トレイ集合、操作世代を合成する。既存 PR のタイマーと #538 の記録直後の再検査を使う。保留中の復旧を非表示より優先し、別世代のコールバックは無効。再試行の上限後は標準表示を選び、理由と手動復旧経路を示す。
- 合格条件は、二重復旧が同じ結果、記録が読めない時は保持、手動復旧後の旧タイマーで再非表示ゼロ。実機では #6 の専用セッションで自動非表示ビット、全画面の作業領域、終了後のガード残留を開始前と照合。

## A02　未来版の設定を読み取り専用にする　P0・M・依存なし

**静的に追跡。** `src/services/config.cpp:98,413–450` の interpret が0/1以外を例外とし、loadFrom は読み取り失敗時に退避してバックアップか初期値を書き戻し得る。原本退避の保護はあるが、正常な新形式が現用の場所から外れる。旧版への復帰でユーザーが設定を失ったように見える。既知の版でも未知キーは再シリアライズ時の保存を保証しない。

- 読取結果を「対応・未知の新版・破損・一時ロック」に分ける。新版なら原本と .bak を変更せず、安全な一時設定、タスクバー表示、外部プラグイン停止で開く。`src/app/settings_save.h` の自動保存、終了時 flush、明示 import/reset を別々に検査する。書き出しは別ファイル、置換は明示確認と退避を要する。
- 旧形式は純粋関数で 0→1→次版へ順に変換し、権限停止一覧が壊れた時の無効化を維持。`src/core/storage.cpp:62` の flush・置換は再利用。`tests/ConfigScenario.cpp` に未来版、型違い、ロック、バックアップのみ、移行後の再読、開発プロファイルを入れ、起動・保存2回・終了後のバイト一致を確認。

## A03　本体とホストが同じ版を返すようにする　P0・S・依存なし

**生成実験あり。** `cmake/LuardexVersion.cmake` が版を生成する一方、`src/plugins/plugin_manifest.h:85` の luardexPluginHost は 0.1.0.8 固定。既定では一致する。alpha.9 を指定した実験では生成値が9でも宣言は8。これでは `pluginUnmetRequirement` が正しい新版を古いと判定し得る。CLI、パッケージ、ギャラリー、initialize に波及する。

生成ヘッダーの4成分を本体側だけで組み立て、SDK は生成物に依存させない。`src/tools/plugin_tool.cpp` と `src/plugins/plugin_host.cpp` の送出値を同じ fixture で確認。版の数値比較は `src/plugins/plugin_manifest.cpp:40` と `src/plugins/plugin_version.h` の二重実装を差分試験後に統合。本体更新の SemVer とプラグイン版の数値列は別仕様のまま。alpha.8、alpha.9、正式版の第4成分 8、9、65535 で境界前後を試す。

## A04　一覧と承認の同期 I/O を減らす　P1・M・依存なし

**呼び出し経路を確認、待ち時間は未測定。** `src/app/tool/settings_pane.cpp の discoverPlugins`、`src/app/tool/plugin_settings.cpp:255,381,432`、`src/app/panels/plugin_widgets.cpp:185` は発見または EXE のハッシュを UI 経路で実行。`src/plugins/plugin_manifest.cpp` の discoverPlugins は全フォルダーを列挙・整列して重複を判定する。無効な項目も対象。追加・更新の worker 化だけではこの経路は消えない。

表示専用の不変スナップショットをプロファイルと世代で管理し、ページを開いた時、パッケージ操作後、明示更新時に既存 stop_token を渡して走査。入力のたびの再走査をなくす。ハッシュ計算は非同期、質問にはその結果を束縛。承認と起動時は現在の実体・重複・宣言を再検査し、部分走査は拒否。閉じた画面に返信を配送しない。`src/app/tool/plugin_packages.cpp:29` の中断復旧は起動前の整合性に必要で、まず所要時間を別計測。通常起動に全件索引を足さない。

## A05　入力可能になるまでを性能指標にする　P1・M・依存 #2、#491 の測定条件

**履歴と静的仮説。** [PR 518](https://github.com/tstyr/Luardex/pull/518) では初回描画ログが改善しても、名前付きタイルを扱えるまでの中央値は交互3回で1229→1233 ms。採用されなかった。起動応答、ランチャー表示、検索可能、最初の選択可能、アイコン完成を別に測る。`src/app/app_lifecycle.cpp`、`src/app/tool/{app_grid,launcher_screen,launcher_icons}.cpp`、`tests/Read-CapsuleTrace.ps1` の時刻を同一試行 ID で結ぶ。個人の検索語・アプリ名は記録しない。

`src/app/app_messages.cpp:133–195` の tick ではガード、監視、時計、再同期が重なる。`src/app/refresh_delay.h` の100 ms静穏・500 ms上限の集約を生かす。まず分岐別回数・処理時間・再描画面積を取得。変化がない時の重複レイアウトだけを除き、ガード heartbeat、WinEvent 取りこぼしの再同期、動画の復帰経路を残す。P95 と最大遅延、CPU、GDI/USER が同時に悪化しないことを採用条件にする。

## A06　通知の遅れと欠落を区別する　P1・M・依存 #5 の合成入力

`src/services/notice_timing.h` は通常1.5秒、非表示・長い無操作10秒、失敗時12秒の間隔。ID 探索は最大6読取・連続2欠番で終了。順序を仮定した先読みで拾えない分は一覧照合に依存する。これは到着時間の保証ではない。`src/services/notice_session.h` の世代と順序、`notifications.cpp`、`history.cpp`（同ディレクトリ）の削除・永続化を一つの合成時系列で検査する。欠番、ID 再利用、取得中の許可取消→再許可、履歴 OFF 中の完了を注入。旧世代の再表示・再保存ゼロ、照合後の件数一致を確認。記録するのは経路別件数と遅延分布だけ。ポーリング短縮は実測まで保留。

## A07　状態の所有者を小さくする　P1・M／境界・依存なし

`src/app/app.h` と `src/app/tool/settings_pane.cpp`（1,944行）、`src/plugins/plugin_manager.cpp`（1,403行）の変更が寿命・ロック・描画にまたがる。[分割計画](../refactoring-plan.md) の R7/R8 に沿って、まず PluginManager::run の再開判定・キュー破棄を時刻入力の純粋な判断と I/O 実行に分ける。次に一覧の状態を A04 と共有。App は HWND 所有と通知配送を維持し、作成者と停止者を同一オブジェクトにする。各 PR は旧・新の動作列一致と終了中の応答破棄をテスト。

別の S 規模の保守作業として `src/app/tool/settings_layout.cpp:204` の両分岐で上書きされる初期値を整理し、隣接する幅・高さ・時刻などは新規変更箇所から名前付き構造体にする。静的警告12件は実害の件数ではない。既存 settings-layout、capsule-motion、panel-motion の出力を保つ。

## A08　Linux と Windows の試験の間を埋める　P1・M・依存なし

`tests/portable/CMakeLists.txt` に復旧・再起動の純粋判断はない。`src/plugins/plugin_recovery.h` は時刻注入可能だが plugin_host.h を取り込む。固定幅整数とエラー列挙だけの境界を抜き、ファイル操作は `src/recovery/recovery_journal.h` の TrayWindows と同様に注入。今回の一時モックで試したケースを恒久化する。OS のロック・共有の意味は Windows CTest に残す。`.github/workflows/sdk-schema.yml` に fixture と契約ソースの変更トリガーを加える部分は C01 に集約する。

## A09　出荷経路ごとの判断を記録する　P0・M・依存 管理者の鍵と権利判断は公開時

`src/update/policy.cpp` は期限・通番・新旧を判定し、`apply.cpp` は適用、健全性、復帰を管理。`src/setup/setup.cpp`、`src/updater/main.cpp` の導入・適用とポータブル ZIP は別経路。`.github/workflows/draft-release.yml` は本番鍵なしで拒否し、署名ジョブを分離している。これを維持する。

`packaging/Test-DistributionInventory.ps1` の既存 SBOM・ハッシュ検査に、候補 SHA、実ファイル版、SDK 版、本番鍵の有無、署名対象、実機記録、権利判断へのリンクを持つ候補票を添える。Windows の発行元署名、更新 manifest の署名、一覧署名、チェックサムを別欄にする。テスト鍵で期限切れ・失効・旧通番・ヘルス未応答・中断再開を検査し、既存 `tests/update/` と差分だけ補う。公開鍵・承認者・ライセンスが揃わない経路は無効のまま。文書は配布タグと main の差を [バックログ](../backlog.md) に反映する。

## A10　OS 機能ごとに縮退を決める　P1・S（整理）＋M（試験）・依存なし

`packaging/AppxManifest.xml` の下限と `src/resources/app.manifest` の宣言を混同しない。Windows 11 x64 を対象とし、22H2 相当のパッケージ下限、機能ごとの API 要件、24H2以降の省電力通知、混在 DPI、セッション復帰を表にする。`src/app/app_lifecycle.cpp` の登録失敗、`src/desktop/wallpaper.cpp` の親ウィンドウ喪失、`src/services/notifications.cpp` の購読不可を注入し、旧通知・静止画・許可範囲内の読み取りへ縮退。復旧の安全性が不明ならタスクバーを残す。Windows 10 はサポート外と明示し、将来扱う場合は PE インポート、遅延解決可能性、WinRT 契約、別の実機列を先に評価する。MSIX 下限だけは変更しない。

## A11　更新前に存在しなかった設定も復帰の対象にする　P0（自動更新）・M・依存 A02

**製品関数を抜き出したモックで確認。** `src/update/apply.cpp:43–129` の控えは既存ファイルを列挙し、復元の copySettings は控えに載ったファイルだけ上書き。更新の試行起動が作ったファイルの除去は行わない。旧 settings.json を復元して成功しても、試行中に初めて書かれた plugin-settings の JSON や .bak が残り得る。被害は設定の混在と次回読み込みの差。ユーザーの独立した変更を消す対応も危険。

- 控えに「有・無」を記録し、試行版が変更した物だけを区別する。プラグイン設定の対象を明示する。復帰ではそれぞれを置換・退避し、意図とエラーを記録する。新規ユーザーデータ、履歴、任意フォルダーは対象外。差分を判断できない時は退避を提示。既存 `snapshot.index` の世代互換・途中で再開する場合・全体の復元前検査を保つ。
- 既存 #253 と PR #326 は配布基盤と控えの完全性。追試は `tests/update/UpdateEngineScenario.cpp` に空の控え、試行開始後の新規 JSON、欠けたバックアップ、二度の復帰、失敗中のファイルロックを足す。復帰成功時に対象集合と各バイトが開始前と一致。新規 Issue 候補。

## A12　更新を復旧する起動経路に一つの期限と状態を使う　P1（本番更新前は P0）・M・依存なし

**無期限待ちはモックで確認、二重読取は静的指摘。** `src/launcher/main.cpp:28–42,58–78` の settle に90秒の期限があるが、復旧子の run は INFINITE で待つ。シェル、ドライバ、ストレージ等の処理が戻らない場合、入口の期限が効かない。通常の起動も復旧完了も確認できなくなる。ユーザーが明示したコマンド待ちとは別に扱う。

`src/updater/main.cpp:32–43` は updater mutex 取得前に interrupted が記録を読み、直後の readTransaction の optional を再検査なしで参照。別のセットアップ／復旧が間に記録を動かすか共有違反になれば、2回目は空になり得る。プロファイルの判定も一度の確定値を使う。この競合は Windows 未再現。

- 期限を子の終了待ちまで渡す。期限内に状態が確定しなければ設定を保護して、既存の復旧またはインストーラー修復経路を案内。子の結果は timeout、busy、失敗、成功を区別し、実行を継続している子がいれば別子を立ち上げない。通常起動と `--exit` 等の終了コード契約を保つ。
- mutex 取得後の1回の読み取りから正しいプロファイルと処理を選ぶ。読み取れない記録は missing と区別する。`tests/update/UpdateEngineScenario.cpp` の root launcher と `SetupScenario.cpp` の途中取引に、子が止まる、読みが2回で異なる、親2つの競合のテストを追加。新規 Issue 候補を待機と状態読取の2件に分けられる。

## A13　停止の期限を実際の待機すべてに適用する　P1・L・依存 A07、A08

**停止経路を静的に追跡。** `src/app/app_lifecycle.cpp:133–187` は先にタスクバー復旧を行い、その後、壁紙、履歴、プラグインの破棄へ進む。これは重要な順序。2秒の共通期限はそれらより後。最後の設定 flush にも到達しない条件がある。

- `src/plugins/plugin_manager.cpp:108,719,1398` は coordinator を無期限 join。ディレクトリ走査・ファイルの照合は I/O に入ると stop_token だけで中断できない。`src/plugins/plugin_host.cpp:631` の Stop も、Job を止めた後に pipe スレッドが戻るまで20 ms ごとに同期 I/O を取り消す。そこに累積期限がない。既存の RPC 500 ms と停止タイムアウトを、すべての待機に効く上限と解釈できない。
- `src/desktop/wallpaper.cpp:117,219` の D3D 準備 join と Media Foundation の Shutdown、`src/services/history.cpp:210` の join、`src/services/ime_status.{h,cpp}` の UIA/IMM 読み取りも別々の境界。UIA のタイムアウト指定は使える場合の保護。各終了呼び出しの上限の実測が必要。既存の #387 は detach 後の寿命対策。#542 の統計ログの例外、#543 の通知所有権の修正とは別に、絶対期限の検査が残る。
- 合成した低速ファイル、返らない I/O、終了開始後のコールバックで、画面の切断・保存・シェル復旧が進む順序を観測する。保護すべき保存は復旧直後に確定、読取や分離できる処理に期限と自前の寿命を持たせる。pipe は期限と同じキャンセルを扱える非同期 I/O 等を検討。保持中のオブジェクトを残したまま安全に終了できるかを先に設計。`tests/LifetimeScenario.cpp`、`PluginRecoveryScenario.cpp`、`VideoDeviceScenario.cpp` に追加。新規 Issue 候補。

## A14　作業領域の要求と確認を分ける　P1・M・依存 #106、A01

`src/app/app_display.cpp:228,248` の reserve/reserveDock は ABM_NEW を確認して ABM_SETPOS が返した承認矩形を保存する。次回は要求矩形と承認矩形を比較するため、両者が異なる時に設定を繰り返す余地がある。一方、同一矩形で早期 return するため、窓の移動だけ失敗すると再試行されない。ABM_SETPOS の戻り値は仕様上常に TRUE。`SetWindowPos`、解除、再登録も OS 側と順序がずれる。要求・承認・窓の配置を分けて保持する。ABM 通知と画面の実作業領域を比較し、配置確認後に確定、失敗時は少数の再試行後にオーバーレイへ縮退。画面移動、Explorer 再起動、終了、休止からの復帰、混在 DPI、利用者の自動非表示を維持。#106・#6 の受入条件に追記する候補。[Microsoft の ABM_SETPOS 仕様](https://learn.microsoft.com/windows/win32/shell/abm-setpos)

別の**要確認条件**として `src/recovery/recovery.cpp:14–46` の可視性記録は session ID 別、自動非表示の記録は利用者の製品プロファイルで共有、mutex は Local。ファイルを共有する同一ユーザーの並行セッションを製品が扱う場合、保留記録の所有者と復帰順を試す。再現・対象範囲を確定してから別 Issue に切り出す。

## A15　アンインストールの部分完了から再試行できるようにする　P1・M・依存なし

**順序を静的に追跡。** `src/setup/setup.cpp:457–492` は関連プロセスと復旧確認を行い、登録と marker を消し、その後 deleteData を実行。データ側だけが使用中で失敗した場合、次回は導入の識別を通れず、削除の再試行に戻れないことがある。`src/setup/main.cpp:320` の自己削除も成功の場合に限る。ショートカットとレジストリの削除結果の一部は成功を報告する前に拾っていない。

アンインストール済み／データ削除待ち／完全完了を区別し、再試行に必要なプロファイルと確認情報を安全に保持。残留物を正確に知らせる。ユーザーが残す選択、他プロファイル、ユーザーが置いた不明なファイルは保持。 `tests/update/SetupScenario.cpp` の既存「使用中」「他プロファイル」「任意ファイル」のケースに、最後のデータだけ失敗→再実行、ショートカットロック、自己削除の記録を加える。新規 Issue 候補。

## A16　非同期処理の終了とエラーを観測できるようにする　P1・M・依存 A05、A08

|経路|現在の保護と条件付きの残課題|確認方法|
|---|---|---|
|App の非同期通知|`src/core/background.h:38` の catch はスレッド起動側。子の Work の例外は呼出側で捕まえる設計。外へ出るとアプリ全体を停止し得る。動作中の脱落は #387 の終了時保証でも除けない|合成した例外を投入して、失敗・状態解放・通知が一度かを確認。Worker ごとの失敗処理と RAII でカウンター・COM を戻す。App 破棄後へ通知しない|
|UI Automation|`src/app/accessibility.cpp:63–112` は WM_NCDESTROY 前に弱参照の裏側を無効にし、STA の再入に対しローカルの参照を確保。#394、#523 の保持測定を踏まえる|UIA で画面を閉じる、中断、持っていたプロキシを再照会。PWS/Private Bytes と USER/GDI を別測定。過去の増分だけでリークと判定しない|
|通知とサービス|`src/services/services.cpp:22–38` は owner を解除してから通知・履歴を終了。後半はロック保持で外部 COM の購読解除|解除と同時に届いたイベント、遅延する COM、画面再作成を注入。再入時の同じロックの再取得や期限外の待ちがないこと。現時点でデッドロック実測なし|
|画像・アニメーション|`src/app/tool/launcher_screen.cpp` のタイル、`src/graphics/motion_stage.cpp` と `src/desktop/widget.cpp` の描画リソースは寿命が異なる。DIB サイズは物理画素で増える|4K/2画面、表示・非表示200往復、DWM リセットで CPU、GPU エンジン時間、Private Bytes、PWS、ハンドルの傾きと解放時刻。#532/#536 の差を同じ操作で測る|
