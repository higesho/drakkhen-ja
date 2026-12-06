# ドラッケン 日本語化パッチ

「Drakkhen」の Steam 版（PC）を日本語で遊べるようにする、非公式のファンメイド日本語化パッチです。
開発元・販売元とは関係ありません。

- Steam のストアページ: https://store.steampowered.com/app/781220/
- サイト（紹介・入れ方）: https://higesho.github.io/drakkhen-ja/
- ダウンロード: [リリース](https://github.com/higesho/drakkhen-ja/releases/latest) の `Drakkhen_JP.zip`
- 日本語化プロジェクトの一覧: https://higesho.github.io/ja/

## 入れ方

1. `Drakkhen_JP.zip` の中の `winmm.dll` を、ゲームのフォルダ（`dosbox.exe` があるフォルダ）に置きます。
2. いつもどおり Steam から起動し、起動メニューで画面の種類を聞かれたら「VGA」を選びます。

外すときは、`winmm.dll` を消せば英語版に戻ります。
ゲームのファイルは書き換えません。配布物には原作のプログラムやデータは入っていません。

確認した版: Steam 版（DOSBox SVN 2015-09 同梱）

## ご意見・誤訳の報告

誤訳や不自然な訳に気づいたら、Issues で教えてください。

## クレジット・権利

- 日本語の表示に東雲フォント 12 ドット（古川泰之 / efont、パブリックドメイン）と美咲フォント（Copyright(C) 2002-2021 Num Kadoma）を使っています。
- Drakkhen の権利は原作の権利者にあります。ゲームの画像・文章の権利は原作の権利者にあります。
- このリポジトリの自作のプログラム（`src/`）は MIT License です。
