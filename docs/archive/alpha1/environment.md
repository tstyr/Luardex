# 検証環境

- 2026-12-16 JST。開始ディレクトリには空の work と outputs のみ。Git ルート、祖先の AGENTS.md、関連する既存プロジェクトは確認できなかった。現在のディレクトリで Git を初期化し、添付仕様 v1.0 を [docs/specification.md](specification.md) に保管した。
- Windows 11 Pro 26H2 x64、10.0.26300.9974。対話セッション 1 に Explorer・DWM・実行シェルが存在。
- AMD Ryzen 5 PRO 6650H、6 コア / 12 論理 CPU。AMD Radeon Graphics 32.0.21045.29003。Virtual Display Driver 11.30.4.434 にも 2560×1600 120 Hz の情報あり。Parsec / USB の仮想ドライバーもインストール済み。
- 実際の Release は Visual Studio 2022 Build Tools 17.14、MSBuild 17.14.60、MSVC 14.44.35207（cl 19.44.35230）、Windows SDK/C++/WinRT 10.0.26100.0、CMake 4.4.4 を使用。VS Community 2026 18.3 も検出されたが CMake が有効なインスタンスとして選択しなかった。FFmpeg で動画の試験素材を生成。
- シェル上の対象画面は 2560×1600、144 DPI（150%）、120 Hz。複数画面構成としての検証は未実施。
