# PosterSprout / Poster Rain

ポスターの床にクレイ風のオブジェクトが降ってきて歩き回る作品です。
動画（Unreal Engine 5.6）と Web 版（three.js）の両方のデータが、このリポジトリにまとまっています。

## フォルダの中身

| 場所 | 中身 |
|---|---|
| `PosterSprout.uproject`、`Content/`、`Config/`、`Source/` | 動画を作る Unreal Engine 5.6 のプロジェクト。マップは `/Game/NewMap_Rain`、動画の書き出しは `LS_PosterRain` + `MRQ_PosterRain_Video` |
| `Tools/` | Unreal 用の補助スクリプト（`Tools/PosterRain`）と、やわらかさの仕組み（`Tools/SoftBody`） |
| `Renders/PosterRain_30s.mp4` | できあがった 30 秒の動画 |
| `Web/` | Web 版のサイト一式。くわしくは [`Web/README_制作担当者向け.md`](Web/README_制作担当者向け.md) |

## 取ってくるとき（Git LFS が必要）

`.uasset`、`.umap`、`.mp4` などの大きいファイルは Git LFS で管理しています。
先に [Git LFS](https://git-lfs.com/) を入れてから `git clone` してください。

## Web 版をすぐ見るには

`Web/start_local.bat` をダブルクリックして、ブラウザで http://127.0.0.1:8765/ を開きます（Python が必要です）。
公開用には `Web/` の中の `index.html`、`style.css`、`js/`、`assets_web/` の 4 つをアップロードします。

## 入っていないもの

- `Web/assets/`（Web 用に軽くする前の書き出しデータ）：Unreal から `Web/tools/export_glb.py` で作り直せます。
- 動画のプレビュー連番画像、ポスターの EXR・PSD：書き出し直せるので入れていません。
- `Saved/`、`Intermediate/`、`Binaries/`、`DerivedDataCache/`：Unreal が自動で作るフォルダです。
