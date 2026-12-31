# デザイン資料

現行の再設計: [画面の統一](hig-refresh.md) · [トップバーと展開パネル](topbar-redesign.md) · [ランチャーの再設計](launcher-redesign.md)（[第1段階の Lunar Glass](launcher-lunar-glass.md)）

描画の仕様: [alpha.4 の描画とレイアウト](alpha4-rendering.md)

## alpha.3 デザイン原画

[設計ボード](alpha3.html) · [レンダリングしたボード](alpha3-board.jpg)

開発時のブラウザーで表示する。外部画像やスクリプトを取得しない。原画の背景、アート、アイコンは比較専用の図案。製品は Windows のアプリアイコンと既存の壁紙・メディアを表示する。

深緑の素材と明るい上稜線を基調に、ミントは状態、アンバーは補助情報に限定する。通常カプセルは38 DIP、上端余白は10 DIP、展開時の輪郭は26 DIP前後。操作群は円、連続量は太めのトラック、詳細画面への入口は行で区別する。

alpha.2 の実画面と比較し、展開パネルの周囲の四角い面、設定の疎らなボタン、細いスライダーを改善対象にした。第一稿をレンダリングした後、明るい壁紙と寒色の壁紙でも差が読めるよう背景条件を追加した。

## 参照

- 背景を受ける素材、コントロールの分類。 [Apple macOS Tahoe](https://www.apple.com/jp/newsroom/2025/06/macos-tahoe-26-makes-the-mac-more-capable-productive-and-intelligent-than-ever/)
- 共有トークン、壁紙とパネルの関係、状態間の連続した外形。 [illogical-impulse](https://github.com/end-4/dots-hyprland) · [Caelestia Shell](https://github.com/caelestia-dots/shell)
- 再生中の短い表示から大きいアートへ移る情報階層。 [Boring Notch](https://boringnotch.com/) · [Atoll](https://github.com/Ebullioscopic/Atoll)
- 検索欄、選択行、項目の種類、キー操作の表示。 [Raycast for Windows](https://www.raycast.com/windows) · [プレス資料](https://www.raycast.com/press)
- Windows 上での Dock とパネル・壁紙の関係。 [Seelen UI](https://seelen.io/apps/seelen-ui) · [Seelen UI リポジトリ](https://github.com/eythaann/seelen-ui)

参考先のコード、画像、製品ロゴは組み込んでいない。
