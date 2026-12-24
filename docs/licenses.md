# 依存・素材

Luardex（旧称 DesktopExtension）本体の公開ライセンスは未決定です。採用する利用条件は開発者二人で合意した上で記録します。

- Win32、C++/WinRT、Media Foundation、D3D11、Common Controls は Windows の API と SDK を使用。外部ランタイムや OSS のバイナリを同梱していません。
- 実アプリのアイコンは Windows Shell から取得します。各アプリのアイコンファイルは同梱せず、MSIX アイコンはプロジェクトのスクリプトで生成します。
- ベクター操作アイコンと Luardex のブランドマークは本プロジェクトで作成しました。Pillow は ICO と PNG の再生成にのみ使用します。Release の実行時は Python/Pillow を必要としません。
- README の Luardex ロゴ（`docs/assets/luardex-logo.webp`）はリポジトリ管理者が提供した画像です。文書の表示にだけ使い、実行ファイルと配布 ZIP には含めません。
- README の画面の画像（`docs/assets/readme/`）は、本体の描画を合成したアプリ名、アイコン、曲、天気、壁紙で撮ったものです。ほかの製品のアイコンや壁紙は含みません。
- Open-Meteo の予報データは CC BY 4.0。取得値は日本語ラベルに変換し、温度を表示用に丸めます。無料 API は非商用利用向けです。地名と予報地点の座標を送信します。 [Open-Meteo](https://open-meteo.com/) · [データライセンス](https://open-meteo.com/en/licence) · [利用条件](https://open-meteo.com/en/terms)
- FFmpeg は試験パターンの生成だけに使用し、同梱しません。Lively は Explorer の互換性問題の調査資料です。
