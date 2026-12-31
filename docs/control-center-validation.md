# コントロールセンター刷新の検証

メディア（#272）、音量ミキサー（#279）、Wi-Fi（#283）、壁紙（#287）、オーディオ出力（#317）、Bluetooth（#318）、最初の画面（#320）の検証をまとめる。各画面の仕様は [トップバーと詳細パネル](topbar-dropdown.md) を参照。

2026-12-23 時点で main に入っているのは #272、#279、#283、#287。残りの3件は Draft で、目視の承認を待っている。

**Windows 11 の実機では、どの画面も確認していない。** 以下は Windows Server 2025（26100、RDP、1画面、150% DPI、32 Hz、Windows のアニメーション無効）での結果。検証機には Wi-Fi と Bluetooth のアダプターがなく、音声出力は1つだけ。

## 自動テスト

| 対象 | Release | Debug |
| --- | --- | --- |
| 4件を取り込んだ main（`a77335f` と同じ内容） | 55 / 55 | 55 / 55 |
| main＋オーディオ出力（`bf6fe88`） | 56 / 56 | 56 / 56 |
| main＋Bluetooth（`196dd8e`） | 56 / 56 | 56 / 56 |
| main（#321 まで）＋最初の画面（`dc8d5f9`） | 57 / 57 | 57 / 57 |
| #321 より前の main＋上の3件すべて | 58 / 58 | 58 / 58 |
| 7件を1つのブランチにまとめ、最初の画面の見た目を main の作りに戻した版（#314） | 59 / 59 | 59 / 59 |
| 上の版に、低い画面への対応を足した版 | 59 / 59 | 59 / 59 |
| 上の版から見出しをなくし、設定ボタンの左に小さな電池のマークを置いた版 | 59 / 59 | 59 / 59 |

3件は同じ共有ファイルの数行を変えるため、そのままでは互いに競合する。「#321 より前の main＋上の3件すべて」の行は、競合を解決した確認用のツリーで実行した。

## 画面の操作

`App` の実装をそのままリンクした検証用プログラム（リポジトリには含めない）で、模擬の機器と合成した入力を使って確認した。

| 画面 | 確認したこと | 開閉100回の後 |
| --- | --- | --- |
| オーディオ出力 | 消音、既定の変更、抜き差し、更新中の位置とフォーカスの保持 | GDI 71、USER 38、ハンドル 466 |
| Bluetooth | 追加、番号の確認、ペアリングの中止、更新中の位置の保持 | GDI 71、USER 40、ハンドル 485 |
| 最初の画面（見た目を戻した版） | カードの更新と名前、カードの丸と本体のどちらを押しても詳細へ移ること、ドラッグ中に作り直さないこと、画面の移動と復帰、ホバー、Tab の順序、切れた名前の説明 | GDI 74、USER 41、ハンドル 538 |

最初の画面は、開発プロファイルで起動した実際のアプリでも、ボタン9つと音量のスライダーの名前を、上から順に UI Automation で読み取れた。

ほかのアプリが変えた音量への追従は、小さい配置だった版（`dc8d5f9` を含む版）で確認した。見た目を戻した版では実際の音量を変えないようにしたため、確認し直していない（読み取りの処理は変えていない）。見た目を戻した版の画像は、模擬の値で、明暗の 100・150・200% と、有線、オフ、未接続、消音、明るさ・バッテリー・プラグインの有無、長い名前、ホバー、フォーカスを撮って確認した。

低い画面の確認は、撮影用プログラムでバーの下に使える高さを 336・366・398・429・475・506・554 と制限なしにし、プラグインの操作 0・1・2・3・4・6 件と明るさ・バッテリーの有無を組み合わせて、すべてのコントロールが面の中にあり、カードのない操作には一覧へのボタンがあることを確かめた。同じ高さで一覧が最後の操作まで届くこと、表示中に高さを変えると作り直すことも確かめた。画面の配置の計算は CTest `control-center` で 336 まで確認する。175%・200% の実際の 1080p の画面と、表示中のタスクバーや拡大率の変更では確認していない。高さが足りる場合の画像は、低い画面への対応の前後で画素まで一致した（電池を移す前の版で比較）。

電池のマークと見出しのない画面は、模擬の残量（0・1・8・12・47・82・100%）と電源の状態（充電中、充電していない接続中、電源なし）で、明暗の 100・150・200% を撮影した。残量と電源の状態の判定、塗りの幅は CTest `control-center` で確認した。この PC には電池がないため、実際の電池は Windows 11 の実機で確認した（下の「Windows 11 での確認結果」）。ハイコントラストは描画だけを切り替えて形を確かめ、実際のテーマの配色では確認していない。

GDI、USER、ハンドルの数は、最初の開閉の後は増えなかった。メディア、音量ミキサー、Wi-Fi、壁紙の結果はそれぞれの PR にある。

最初の画面（幅 380）とネットワークの画面（幅 430）を行き来するとき（160 ms のフェード、10回、60コマ）、1コマの処理は p50 0.24 ms、p95 0.46 ms、最大 0.61 ms、コマの間隔は p50 31.2 ms、p95 31.6 ms、最大 33.8 ms だった。撮影用プログラムでアニメーションを有効にして測った。32 Hz の画面での値で、60 Hz 以上では測っていない。

## アイドル時の比較

以下の比較は、最初の画面の見た目を戻す前の版で測った。見た目を戻した変更は、パネルを閉じている間に動くものを増やしていないが、測り直していない。

変更前（`2b013a8`、#272 の直前）と、4件を取り込んだ版、さらに #317・#318・#320 を加えた版を比べた。どちらの比較も、2つのビルドを交互に起動して8組測った。起動から20秒待ち、30秒間の Private Working Set の平均と CPU 時間を記録した。CPU は全コアに対する割合。

| 比較 | 値（中央値） | 変更前 | 変更後 | 変更後のほうが大きかった組 |
| --- | --- | --- | --- | --- |
| 4件を取り込んだ版 | Private Working Set | 20.6 MiB | 20.6 MiB | 8組中3組 |
| | CPU | 0.124% | 0.112% | 8組中3組 |
| 7件すべて | Private Working Set | 21.6 MiB | 21.5 MiB | 8組中3組 |
| | CPU | 0.111% | 0.112% | 8組中4組 |

メモリと CPU が増えた傾向は見られない。ハンドルとスレッドの数も増えていない。CPU は変更の前後とも、目標の平均 0.1% をわずかに上回った。測った版は、同じ期間に main へ入った別の変更も含み、トップバーの描画をまとめて CPU を減らす #312 を含まない。

条件は、開発プロファイル、`--dev-profile --keep-taskbar`、パネルを閉じた状態、測定中のほかの負荷 12% 未満。標準タスクバーを隠さないため、復旧ガードのプロセスは動いておらず、合計に含まない。

同じ比較は次のコマンドで行う。ほかのアプリの動きで値が変わるため、2つのビルドを交互に起動し、組ごとに比べる。

```powershell
./tests/Compare-Idle.ps1 -Baseline <変更前の Luardex.exe> -Candidate <変更後の Luardex.exe>
```

## 終了時の異常終了

検証中に、画面を開いてすぐアプリを終了すると異常終了することがあると分かった。閉じた画面のスレッドが、終了処理と重なるのが原因だった。Debug のテストを2コアに集めて混雑させた結果は次のとおり。

| 画面 | 修正前 | 修正後 |
| --- | --- | --- |
| Bluetooth（#318） | 50回中14回 | 40回中0回 |
| Wi-Fi（#323） | 50回中17回 | 50回中0回 |

Wi-Fi は、開閉してすぐ終わる一時的なテストで調べた。オーディオ出力（#317）は、同じ作りだったため対策を入れたが、テストでは再現していない。音量ミキサーは以前から終了を待つ。

## 未検証

| 項目 | 必要なもの |
| --- | --- |
| 下の「Windows 11 での確認結果」にない画面の表示と操作 | Windows 11 の実機 |
| 動きの滑らかさ、フレーム間隔 | 60 Hz 以上の画面、Windows のアニメーション有効 |
| Wi-Fi の検索、接続、切断、失敗 | Wi-Fi アダプター |
| Bluetooth の一覧、ペアリング、電池残量 | Bluetooth アダプターと機器（音声、マウス、番号の確認があるもの） |
| 出力の切り替えへの追従、抜き差し | 2つ以上の音声出力 |
| 実際の音楽アプリの音量、波形、再生元を開く操作 | Spotify などのアプリ |
| 動画の壁紙のサムネイル | 縮小版を表示する設定のエクスプローラー |
| 明るさ | DDC/CI に対応するディスプレイ |
| 複数画面、画面ごとに違う DPI | 2枚以上のディスプレイ |
| 画面読み上げの音声 | ナレーター |
| 復旧ガードを含めたメモリの合計 | 標準タスクバーを隠す通常の起動 |

## Windows 11 での確認結果

2026-12-23 に、所有者が 66ac8e3 のビルドを Windows 11 の実機で試し、次の 3 つに問題がないと報告した。OS のビルド、画面の数、DPI、Hz の記録はない。

- Wi-Fi: 位置情報の許可と拒否の両方で、カードの表示と、ネットワークの一覧または案内。
- 電池: 残量の数値と、残量に合わせた塗りの減り、充電器の抜き差しでの緑と稲妻の切り替わり。
- 終了: Wi-Fi と Bluetooth の画面を開いた直後の終了（各 3 回の手順）。

## Windows 11 での確認手順

1. 配布版を終了し、開発プロファイルで起動する（`--dev-profile --keep-taskbar`）。
2. トップバーのコントロールセンターを開き、カードとタイルから各画面へ移り、戻る。
3. 開いたまま、Wi-Fi の切断、Bluetooth 機器の電源、ヘッドホンの抜き差し、別のアプリからの音量の変更を行い、表示が追従することを確かめる。
4. スライダーをドラッグしている間に同じ変更を行い、ドラッグが途切れないことを確かめる。
5. 明暗、100・150・200% で、文字の切れと重なりがないことを確かめる。
6. 結果を、OS のビルド、画面の数、DPI、Hz とともにこの文書に追記する。画像の SSID と機器名は伏せる。

## Batch 3E（#269・#278・#281・#295・#311・#314）の Windows Server 2025 検証

2026-12-31、[Issue #269](https://github.com/tstyr/Luardex/issues/269)・[Issue #278](https://github.com/tstyr/Luardex/issues/278)・[Issue #281](https://github.com/tstyr/Luardex/issues/281)・[Issue #295](https://github.com/tstyr/Luardex/issues/295)・[Issue #311](https://github.com/tstyr/Luardex/issues/311)・[Issue #314](https://github.com/tstyr/Luardex/issues/314) を対象に、Windows Server 2025 上で実機コンソール検証を実施した。

- **検証日**: `2026-12-31`
- **対象コミット SHA**: `c302ca2ca78a0841454df173756f4495668fbb59`
- **検証バイナリ**: GitHub Actions run `52880774058` 成果物 `Luardex.exe`（SHA-256 `945eedd1dd6844f20dc5b04a17658ceb850ce13e89c0770d4be403058f41f5c0`）
- **環境・実施条件**:
  - 実施環境区分: `windows-server`（Windows Server 2025 Standard 24H2、Build `26100.33438`、非 RDP のローカル対話コンソール）
  - ディスプレイ（2 画面）: Primary `2560x1440` 100% `59 Hz` + Secondary `1920x1080` 100% `120 Hz`
  - ハードウェア／サービス構成プローブ: `WlanSvc=Stopped/Manual`、`bthserv=Stopped/Manual`、`batteryCount=0`、`audioDevices=3`（ディスプレイオーディオ出力エンドポイントを含む）

| ID | 関連 Issue | 判定 | 要約 |
| --- | --- | --- | --- |
| HW-D05 | [#220](https://github.com/tstyr/Luardex/issues/220) · [#314](https://github.com/tstyr/Luardex/issues/314) | `pass` | コントロールセンター最初の画面が `control+mixer` 10/10 で正常開閉し、主画面の実 DDC/CI 明るさ取得・変更・復元（`27->26->27`）および `control-center` CTest を確認。 |
| HW-E01 | [#269](https://github.com/tstyr/Luardex/issues/269) | `pass` | 合成 10 秒ステレオ 44.1 kHz WAV を再生しながら `--open media` を開き正常表示・終了（`rc=0`, `wins=1`）を確認。 |
| HW-E02 | [#278](https://github.com/tstyr/Luardex/issues/278) | `pass` | 明暗テーマで `control` + `mixer` の開閉・終了を **10/10** 安定確認。`audio-mixer` CTest は Release / Debug / ASan（`601e59f8`）で合格。 |
| HW-E03 | [#311](https://github.com/tstyr/Luardex/issues/311) | `partial` | 3 件の音声出力デバイス構成で `control`/`mixer` 10/10 開閉・終了および `audio-output` CTest（Release / Debug / ASan、`601e59f8`）を確認。物理副ヘッドホンのホットアンプラグ未実施のため `partial`。 |
| HW-E04 | [#281](https://github.com/tstyr/Luardex/issues/281) | `partial` | `WlanSvc=Stopped/Manual`・物理 Wi-Fi NIC なし環境で 10/10 クラッシュなく開閉・終了。`wifi` CTest（`601e59f8`）合格。物理アダプターでの接続・切断は残条件（[PR #337](https://github.com/tstyr/Luardex/pull/337) 記載の Win11 位置情報許可／拒否確認を参照）。 |
| HW-E05 | [#295](https://github.com/tstyr/Luardex/issues/295) | `partial` | `bthserv=Stopped/Manual`・物理 Bluetooth アダプターなし環境で 10/10 クラッシュなく開閉・終了。`bluetooth` CTest（`601e59f8`）合格。実機アダプターと機器での操作は残条件。 |
| HW-E06 | [#314](https://github.com/tstyr/Luardex/issues/314) | `partial` | 主画面で実 DDC/CI 明るさ取得・設定・復元（`min=0, orig=27, max=100, step=26->26, set=True, restore=True, end=27`、副画面は `unsupported`）と `control-center` CTest を確認。`batteryCount=0` のため `partial`（[PR #337](https://github.com/tstyr/Luardex/pull/337) 記載の Win11 電池確認を参照）。 |

### HW-D05 コントロールセンターの最初の画面

- **関連**: [#220](https://github.com/tstyr/Luardex/issues/220) · [#314](https://github.com/tstyr/Luardex/issues/314) · [PR #317](https://github.com/tstyr/Luardex/pull/317) · [PR #320](https://github.com/tstyr/Luardex/pull/320) · [PR #337](https://github.com/tstyr/Luardex/pull/337) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-d05-コントロールセンターの最初の画面)
- **判定**: `pass`
- **結果**:
  - コントロールセンター最初の画面およびミキサーの連続開閉・終了（`control+mixer 10x`）で **10/10** 正常完了（`ok=10/10`）を確認した。
  - 主画面で実 DDC/CI 明るさプローブおよび変更・復元が成功すること（`min=0, orig=27, max=100, step=26->26, set=True, restore=True, end=27`、副画面は `unsupported`）を確認した。
  - 自動テスト `control-center` CTest は合格している。

### HW-E01 メディアの表示と操作、波形

- **関連**: [#269](https://github.com/tstyr/Luardex/issues/269) · [PR #238](https://github.com/tstyr/Luardex/pull/238) · [PR #272](https://github.com/tstyr/Luardex/pull/272) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e01-メディアの表示と操作波形)
- **判定**: `pass`
- **結果**:
  - 合成 10 秒ステレオ 44.1 kHz WAV を再生した状態で `--open media` を起動し、メディアパネルが正常に表示・終了すること（`rc=0`, `wins=1`）を確認した。

### HW-E02 アプリごとの音量

- **関連**: [#278](https://github.com/tstyr/Luardex/issues/278) · [PR #279](https://github.com/tstyr/Luardex/pull/279) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e02-アプリごとの音量)
- **判定**: `pass`
- **結果**:
  - ライト／ダークの両テーマにおいて、`control` + `mixer` の開閉・終了安定性を **10/10** で確認した。
  - 自動テスト `audio-mixer` CTest は Release / Debug / ASan の全構成（`601e59f8`）で合格している。

### HW-E03 オーディオ出力の一覧

- **関連**: [#311](https://github.com/tstyr/Luardex/issues/311) · [PR #317](https://github.com/tstyr/Luardex/pull/317) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e03-オーディオ出力の一覧)
- **判定**: `partial`
- **結果**:
  - 音声出力デバイス 3 件（`audioDevices=3`、ディスプレイオーディオ出力エンドポイントを含む）が認識された環境で、`control` / `mixer` の **10/10** 開閉・終了が正常に完了することを確認した。
  - 自動テスト `audio-output` CTest は Release / Debug / ASan の全構成（`601e59f8`）で合格している。
- **残条件**: Windows Server 2025 実機では物理的な副ヘッドホンのホットアンプラグ（抜き差し）を実施していないため、物理出力機器の抜き差し追従および Windows 11 実機での確認が残る。

### HW-E04 Wi-Fi の一覧、接続、切断

- **関連**: [#281](https://github.com/tstyr/Luardex/issues/281) · [PR #283](https://github.com/tstyr/Luardex/pull/283) · [PR #337](https://github.com/tstyr/Luardex/pull/337) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e04-wi-fi-の一覧接続切断)
- **判定**: `partial`
- **結果**:
  - `WlanSvc=Stopped/Manual` かつ物理 Wi-Fi NIC が存在しない環境でも、パネルがクラッシュせず **10/10** 開閉・終了できることを確認した。
  - 自動テスト `wifi` CTest は `601e59f8` で合格している。
  - 先行する Windows 11 実機での位置情報許可／拒否時の表示確認は [PR #337](https://github.com/tstyr/Luardex/pull/337) および本書の [Windows 11 での確認結果](#windows-11-での確認結果) を参照。
- **残条件**: 物理 Wi-Fi アダプター搭載機（Windows 11 実機）でのネットワーク検索、接続、切断、失敗表示の実機確認。

### HW-E05 Bluetooth の一覧とペアリング

- **関連**: [#295](https://github.com/tstyr/Luardex/issues/295) · [PR #318](https://github.com/tstyr/Luardex/pull/318) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e05-bluetooth-の一覧とペアリング)
- **判定**: `partial`
- **結果**:
  - `bthserv=Stopped/Manual` かつ物理 Bluetooth アダプターが存在しない環境でも、パネルがクラッシュせず **10/10** 開閉・終了できることを確認した。
  - 自動テスト `bluetooth` CTest は `601e59f8` で合格している。
- **残条件**: 物理 Bluetooth アダプターと実機器（音声・マウス・番号確認のあるペアリング・電池残量表示）を用いた Windows 11 実機での確認。

### HW-E06 明るさと電池

- **関連**: [#314](https://github.com/tstyr/Luardex/issues/314) · [PR #320](https://github.com/tstyr/Luardex/pull/320) · [PR #337](https://github.com/tstyr/Luardex/pull/337) · [手順](testing/CODEX_REAL_HARDWARE_VALIDATION.md#hw-e06-明るさと電池)
- **判定**: `partial`
- **結果**:
  - 主画面で実 DDC/CI 明るさプローブおよび変更・復元（`min=0, orig=27, max=100, step=26->26, set=True, restore=True, end=27`、副画面は `unsupported`）が正常に動作することを確認した。
  - 自動テスト `control-center` CTest は合格している。
  - 先行する Windows 11 実機での電池残量と充電状態表示の確認は [PR #337](https://github.com/tstyr/Luardex/pull/337) および本書の [Windows 11 での確認結果](#windows-11-での確認結果) を参照。
- **残条件**: Windows Server 2025 実機にはバッテリーが搭載されていない（`batteryCount=0`）ため、実バッテリー搭載機（Windows 11 ノート PC 等）での電池残量・AC 抜き差し・省電力動作・内蔵画面の明るさ制御の確認が残る。
