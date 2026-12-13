# Poster Rain Web版：制作担当者向けハンドオーバー資料

この資料は、Unreal Engine 5.6 のシーン「Poster Rain」を three.js で再現した Web サイトのソースを受け取った制作担当の方向けです。
編集・ローカルでの確認・公開に必要なことをまとめています。

---

## 1. 概要

- **中身**：Unreal Engine 5.6 のシーン「Poster Rain」を three.js に移植したインタラクティブなページです。元のシーンは粘土風のポスターの床で、レベル名は `NewMap_Rain` です。
- **技術構成**
  - three.js **0.170.0** を jsDelivr の CDN から読み込みます（軽い `three.module.min.js`）。`index.html` の importmap で `three` と `three/addons/` を指定しています。
  - **ビルドも npm も不要**です。素の ES Modules をそのまま配信します。
  - 3D データは Draco 圧縮のメッシュと WebP テクスチャの GLB です。置き場所は `assets_web/` です。
  - Draco デコーダも jsDelivr から読み込みます（`js/config.js` の `dracoPath`）。
- **画面構成**
  - 3D の場面は `<canvas id="scene">` で、画面の後ろに固定（`position: fixed`）されています。
  - 手前の文章カード（`<main id="content">`）がその上をスクロールします。
  - 文章は SPROUT 展（2027年1月22日〜24日）の告知文です（2026-12-12 に仮の文言から差し替え）。デザインは藝大ゲームコース展のサイト（GEIDAI GAMES 06 / 07）を参考にしています。
- **動き**
  - ページを開くと（3D の準備ができると同時に）、ポスターで宙に浮いていた物が一斉に落ち、着地して歩き回ります。
  - **物をタップ**すると（地球以外のすべて：落ちてきた物・落ちている途中の物・床の元の物・入れ替わる物・草）、その物が**すぐに**（ふくらまずに）はじけて消え、同時に消えた場所へ新しい物が 1 個落ち始めます（2026-12-12 追加。`main.js` の `tapThing()`）。カードや上の帯の上・地球をタップしたときは はじけません。
    - 変身する物（3 つ）は、消えるとすぐ同じ場所に新しい変身する物が毎回ランダムな形（画面に出ていないもの）で上から落ちてきて、着地後はまた 5 秒ごとに変わり続けます（ふつうの物は落ちてきません。`main.js` の `dropShifter()`、落ちる高さ `SHIFT_DROP_CM`）。
    - 草は消えたままで、新しい物はその分 1 個増えます（ただし端末ごとの床の数 + 6 個まで。それ以上は近くの物と入れ替わります。`TAP_GROW_MAX`）。
  - はじけたときの粒は、花火のように全方向へ均等に飛び散り、ぱっと開いて 約 0.5 秒ですぐ消えます（小さめの粒 28 個。粒の寿命は `spawnCrumbs()` の `life`。`config.js` の `popParticles`、`main.js` の `spawnCrumbs()` と `CRUMB_DRAG` / `CRUMB_GRAVITY`）。入れ替えで はじけるときも同じ粒です。
  - ポスターで床に置いてある物（以下「元の物」）は、自分の場所のまわりをうろうろします。
  - **何もない所をタップ**すると、指の位置に小さい物が 1 個落ちてきます。同時に、地面の 3 つの入れ替わる物のうちランダムな 1 つが入れ替わります（5 秒ごとの自動の入れ替わりも続きます）。
  - **長押し**すると、離したときに大きい物が落ちてきます。押した長さで大きさが決まります（0.4 秒で 0.4 倍 〜 2 秒以上で最大 0.8 倍。`js/config.js` の `hold`）。
  - 読み込み中も**文字はすぐ表示**されます。3D の場所は白いままで、右下で小さな地球が回ります（`assets_web/loading_globe.webp`、1 コマ 160px。作り直すときは `tools/make_loading_globe.py` を Blender で実行）。3D の準備ができると白いおおいが消えて 3D が現れます。
  - すぐ起動するために、`index.html` で JSON・three.js を最初から並行して読み込み始めます（preload / modulepreload）。`scene.glb` は、スマホ・タブレットだけ最初から読み始めます（`index.html` の小さなスクリプト）。パソコンは端末ランクで細かい方と軽い方のどちらを使うかが決まるので、`js/main.js` が決めてから読みます。
  - **端末ランクで 3D データを切り替えます**（2026-12-12〜）：強いパソコン（ランク「高」）は細かい形と大きい色の画像（`assets_web/fine/`）、それ以外（スマホ・タブレット・ふつうや弱いパソコン）は軽い形と小さい画像（`assets_web/`）を使います。どちらにするかは `layout-config.js` の `tiers.*.fineAssets` で決まります。`?tier=high` を付けると、どの端末でも細かい方になります。
  - **スクロール**すると、次々に落ちてきます。ページの上端・下端で、ホイールやスワイプを続けた場合も落ちます。
  - 落ちてきた物が着地すると、床にある物が 1 個ポンと消えます（入れ替え）。こうして床の物の数を一定に保ちます。
  - 地球はふだん 8 度/秒で回り、スクロールの速さと向きに合わせて速く回ります。
  - 3 か所の「変身する物」が 5 秒ごとに別のモデルへ変わります。草は風になびきます。
- **端末への合わせ方**
  - 画面の縦横比や端末に合わせた構図と、端末ランク（高・中・低）ごとの設定は `js/layout-config.js` にあります。
  - 見た目（もや、奥のぼかし、色味）は `js/post.js` にあります。
- **状態の共有**：訪問者ごとに独立した世界です。サーバーとの通信や状態の共有はありません。

---

## 2. 動かし方（ローカル確認）

ES Modules と `fetch()` を使うため、**`file://` で index.html を直接開いても動きません**。必ず http(s) で配信してください。

### A. 同梱の Python サーバー（推奨）

Python 3 が必要です。

```
cd <この Web フォルダ>
python tools/serve.py          # この PC だけ   → http://127.0.0.1:8765/
python tools/serve.py --lan    # 同じ Wi-Fi のスマホからも開ける。スマホ用のアドレスが表示されます
```

`tools/serve.py` は次のように動きます。

- ポートは `8765` 固定です（ファイル先頭の `PORT`）。
- 常に `Cache-Control: no-cache` を付けるので、編集後は再読み込みするだけで最新のファイルが反映されます。
- 公開しないファイルは 404 を返します。対象は `/tools`、`/assets/`（フルサイズ素材）、`/start_*`、ドットで始まるパスです。

### B. Windows のバッチファイル

- **`start_local.bat`**：ブラウザで `http://127.0.0.1:8765/` を開き、`python tools\serve.py` を起動します。止めるときはウィンドウを閉じます。
  - ブラウザがサーバーの起動より先に開くため、最初に「接続できません」と出ることがあります。その場合は再読み込みしてください。
- **`start_phone.bat`**：`python tools\serve.py --lan` を起動します。画面に出る `PHONE: http://<PCのIP>:8765/` を、同じ Wi-Fi のスマホで開いてください。
  - 起動している間は、同じ Wi-Fi の他の人も開けます。
  - 初回は Windows ファイアウォールの許可を求められることがあります。

どちらも `python` コマンドに PATH が通っている必要があります。

### C. 任意の静的サーバー

フォルダのルートを `index.html` のある場所にして、静的に配信できれば何でも構いません。例を挙げます。

- `npx serve`
- VS Code の Live Server
- `python -m http.server`

ただし、これらは `tools/` や `assets/` の配信を止めないので、ローカル確認用と割り切ってください。
また、`.js` が JavaScript の MIME タイプ（`text/javascript`）で返ることを確認してください（「7. 公開のしかた」参照）。

---

## 3. フォルダとファイルの役割

| パス | 役割 | 公開に必要 |
|---|---|---|
| `index.html` | ページ本体。importmap（three.js 0.170.0 の CDN）、canvas、読み込み中の表示、仮の文章カード、デバッグ表示枠 | ○ |
| `style.css` | 文章のレイアウトと装飾。`html[data-text="top" / "left" / "side"]` で 3 種類の並べ方を切り替える | ○ |
| `js/main.js` | 入口。レンダラー・ライト・影、読み込み、モデルのプール、落とす物の選び方、入れ替え、入力（タップ・スクロール）、リサイズ、メインループ、FPS による自動軽量化 | ○ |
| `js/config.js` | 動きの数値（`CONFIG`）。ほぼ Unreal の設定値そのままで、コメントに UE の設定名がある | ○ |
| `js/layout-config.js` | 画面サイズ・端末ごとの設定（`LAYOUT`）。構図プロファイル、スマホ横、着地範囲、端末ランク、タッチ端末の制限、FPS 自動調整、影。コメントは日本語 | ○ |
| `js/layout.js` | `layout-config.js` を使う側。端末ランク判定（`detectTier`）、構図の計算（`Composer`）、太陽の影の範囲合わせ（`fitSunShadow`）、FPS 監視（`FpsGovernor`） | ○ |
| `js/post.js` | 描画後の見た目（ポストプロセス）。もや → 奥のぼかし → 色味 → トーンマップ → 色数をまとめる → 白背景を純白に。設定は `POST_DEFAULTS` | ○ |
| `js/item.js` | 落ちてくる物 1 個（`Item`）。落下・バウンド・ひらひら・着地・歩行・ぶつかり・消える。`toGL()`（座標変換）もここ | ○ |
| `js/originals.js` | ポスターの床に置いてある元の物（`FloorOriginal`）。うろうろ・揺らめき・押されて戻る・入れ替えで消える | ○ |
| `js/space.js` | 床の上の「誰がどこにいるか」と、重ならないようにする処理（接触・押し出し・空いている方への移動） | ○ |
| `js/shapeshift.js` | 変身する物（`ShapeShifter`）。変身先の候補 45 種（`SHAPE_SHIFT_TARGET_NAMES`）と設定（`SHIFT_DEFAULTS`） | ○ |
| `js/soft.js` | 柔らかさ（ゼリー・水風船・ゴム）の揺れ（`SoftWobble`）。設定は `SOFT_DEFAULTS` | ○ |
| `js/grass.js` | 草のなびき。頂点シェーダーを差し替えて実現。設定は `GRASS_DEFAULTS` | ○ |
| `js/util.js` | 小さな共通関数（乱数、補間、ノイズなど） | ○ |
| `assets_web/scene.glb` | 床・地球・元の物・草・背景・カメラが入ったシーン。軽い方（約 3.3 MB）。ランク「高」以外で使う | ○ |
| `assets_web/models/*.glb` | 落ちてくる物・変身先のモデル 142 個。軽い方（全部で約 8.1 MB）。必要な分だけ順次読み込む | ○ |
| `assets_web/fine/scene.glb`、`assets_web/fine/models/*.glb` | 上の 2 つの細かい方（2026-12-12 に軽くする前のもの。場面 約 7.6 MB、モデル 全部で約 18 MB、1 個 55〜260 KB 程度）。ランク「高」（強いパソコン）だけが使う。ノード名・マテリアル名は軽い方と同じ | ○ |
| `assets_web/export_info.json` | モデル一覧（名前、大きさ、バウンド範囲、許可される動き方など）と、アクター名とラベルの対応 | ○ |
| `assets_web/originals.json` | ポスターの物の分類（`floater` / `floor` / `shifter` / `grass` / `globe` / `ignored`）、並び順、足元の位置、カメラの縦横比 | ○ |
| `tools/serve.py` | ローカル確認用サーバー | × |
| `start_local.bat` / `start_phone.bat` | 上のサーバーを起動するバッチ（Windows） | × |
| `tools/export_glb.py` | Unreal から GLB を書き出すスクリプト（UnrealEditor-Cmd で実行） | × |
| `tools/slim_glb.py` | GLB を Web 用に軽くするスクリプト（Blender 5.0 のバックグラウンドで実行）。今の `assets_web/` は 2026-12-12 に次の設定で作り直したもの：場面 `-- assets/scene.glb assets_web/scene.glb 128 256 0.5 12,8,10`（7.6 MB → 3.3 MB）、モデル `-- --batch assets/models assets_web/models 128 128 0.5 12,8,10`（18 MB → 8.1 MB）。数字は「テクスチャの最大 px」「色テクスチャの最大 px」「三角形を残す割合」「Draco の量子化ビット 位置,法線,UV」 | × |
| `tools/make_originals.py` | `originals.json` を作る（Python 3 単体で実行） | × |
| `tools/dump_scene.py` / `tools/dump_settings.py` | Unreal のレベルから配置と設定を JSON に書き出す（UnrealEditor-Cmd で実行） | × |
| `tools/scene_dump.json` / `tools/settings_dump.json` | 上の書き出し結果。`make_originals.py` の入力で、Unreal 側の実際の設定値の一覧でもある | × |
| `tools/spec/*.md` | Unreal 版から移植したときの仕様メモ（英語）。UE のソースの該当行が書いてある | × |

**同梱していないもの**：Unreal から書き出したフルサイズの素材（`assets/`）は、このパッケージに入っていません。
サイトは `assets_web/` だけで動きます。

---

## 4. よく変える所

### 4-1. 文章（`index.html` / `style.css`）

- **文章の差し替え**
  - `index.html` の `<title>`、上の帯 `.topbar`、`.hero`（`.eyebrow` / ロゴ `.wordmark` / `.en-title` / `.date-big` / `.venue-short` / `.hint`）、各カード（NEWS・INFORMATION・FOLLOW）と `.foot` に文章があります。
  - 文字の大きさ・カードの幅・余白は、文字の列の幅（`#content`、`container-type: inline-size`）を物差しにした `cqi` で決めていて、画面の大きさに比例して拡大縮小します。カード同士のすき間は `.card` の `margin`（1.5em）です。カードの横幅は画面いっぱい（左右の余白は文字の列の左端と同じ）で、`js/site.js` が測って `--card-w` に入れています。
  - 読み込み中の地球は、`.globe-spin` の `filter: saturate(0.62) brightness(1.02)` でサイトの中の地球と同じ鮮やかさにしています。
  - `.venue-short` は `.hero` の最後に置いたままにしてください（`main.js` がその下端を測り、縦長スマホでは場面をその下に収めます）。
  - ロゴの文字は `assets_web/logo/sprout_0〜5.png`（ポスターのロゴを 1 文字ずつ切り分けた画像）を型（マスク）にして、ポスターと同じグレーをのせています。文字は動きません。
  - カードや `<div class="spacer">` は増やしても減らしても構いません。
  - **ページの長さ＝スクロールできる量＝スクロールで落ちる物の量**です。`.spacer` は `height: 70vh` で、`side` レイアウトでは `60vh` です。
- **3 種類の並べ方**：`main.js` が画面に合う構図プロファイルの `text` を `<html data-text="...">` に書き込み、`style.css` がそれに合わせて切り替えます。
  - `top`：縦長の画面（スマホ縦、タブレット縦）。1 列で、タイトルが上に来ます。列の幅は `--col: 30rem` で、画面幅 700px 以上は `34rem` です。
  - `left`：タブレット横、パソコン、ワイド画面。左に文章の列、右に場面が来ます。列の幅は `--col: clamp(20rem, 32vw, 30rem)` で、1600px 以上は `34rem`、2400px 以上は `40rem` です。
  - `side`：スマホ横。左端に細い列（`max(15rem, 40vw)`）を置きます。
  - 切り替わる目安：縦横比（横÷縦）がおよそ 1.31 未満なら `top`、それ以上なら `left`（`square` と `tablet` の構図の中間で切り替わるため）。`square`（ほぼ正方形）では文字の下に場面を大きく収めます（`belowText`）。さらに横長（1.25 以上）で高さがおよそ 610px 未満なら `side` です（`phoneLandscape` の `maxHeight` 520 / `fadeHeight` 700 の中間）。
- **列の幅は自由に変えて構いません。**
  - `left` / `side` では、`main.js` が `#content` の実際の右端を測ります。
  - 3D の構図と物の着地範囲は、その右側に自動で収まります。数値を JS と合わせる必要はありません。
- **タップの扱い**
  - `#content` は `pointer-events: none` になっていて、タップは文章の下の 3D 場面に届きます。そのため文章の上でも物が落ちます。
  - 例外は `#content a` と `#content button` で、ここだけ `pointer-events: auto` です。
  - フォーム部品などを追加するときは、CSS で `pointer-events: auto` を付けてください。
  - タップしても物を落としたくない要素には、`data-no-drop` 属性を付けてください。`main.js` の pointerdown は `a, button, input, select, textarea, label, [data-no-drop]` を無視します。
    - ただし `#content` の中では、その要素に `pointer-events: auto` も付けないとタップが 3D 場面に素通りするので、`data-no-drop` だけでは効きません。
- **「いちばん上へ戻る」**：`id="to-top"` のリンクは `main.js` が拾って、スムーズにスクロールさせます。
- **配色**：色は `style.css` の `:root`（`--gray` がポスターと同じグレー。文字・ロゴ・見出し・線はすべてこの色）と、各カードの `--accent` で決めています。
- **ノッチ対策**：`viewport-fit=cover` と `env(safe-area-inset-*)` で、ノッチにかからないようにしています。
- **カードの白**：`style.css` の `--card`（白 60%、2026-12-13 に決定）と、`.card` の後ろのぼかし `blur(5px)` です。白を薄くしたぶん、カードの文字には白いふち（`text-shadow`）を付けて読みやすくしています（色付きの札 `.badge` には付けません）。
- **ふちだけガラスのカード（パソコンでの標準）**：パソコンでは、カードの中央は 白 60% ＋ 軽いぼかしのまま、外周の細い帯だけが iPhone のガラス（Liquid Glass）のようになります（2026-12-13 ユーザーの決定）。アドレスに `?cards=plain` を付けると ガラスなしの版になります（比較用）。配置・大きさ・文字・操作は いつもの版と同じです。
  - **外周の屈折**：外周の帯（`--glass-band` 8px）に、後ろの 3D を 法線方向に押しつぶして（反転して）映し、赤・緑・青を 少しずらして読みます（`js/post.js` の `prGlass()`、3D の最後の工程）。虹色は描いた線ではなく、後ろに形や明暗の差がある所にだけ出ます。真っ白な所では ほぼ見えません。カードの文字は曲がりません（文字は 3D の上の HTML なので）。
  - **中央のぼかし**も `js/post.js` が描きます。この版では CSS の `backdrop-filter` を使いません。ぼかしは 帯の途中（`blurFrom`）から内側へ 少しずつ強くなるので、くっきりした外周と ぼけた中央の間に 線が出ません（2026-12-13 追加）。
  - **屈折の調整**（`js/layout-config.js` の `glass`）：
    - `strength`：屈折の強さ（0〜1）。`falloff`：外周から中央への弱まり方
    - `reach`：帯に押しこむ背景の範囲（CSS ピクセル、48 = ふち 16px の時の曲がり具合）。帯の幅を変えても曲がり具合は変わりません。`null` にすると代わりに `compress`（帯の幅の何倍の範囲を押しこむか）を使います
    - `flip`：1 = 押しつぶした像を反転（鏡像）、0 = 反転しない（外側の背景を映す）
    - `split`：色収差。画面上で 赤と青が ずれて見える幅（CSS ピクセル、2）。帯の中だけ
    - `centerBlur`：中央のぼかしの半径（CSS ピクセル。6 で いつもの版の `blur(5px)` と同じくらい）
    - `blurFrom`：ぼかしが始まる位置（0 = 帯の外側の端、1 = 帯の内側の端。今は 0.35）。0.8 にすると以前の くっきりした境目、0 にすると帯全体がぼけて しま模様が消えます
    - `levels` / `touch`：どの端末で ふちのガラスにするか。`refract: false` で どの端末も いつもの版
  - **見た目の調整**（`style.css` の `html.cards-glass` の `--glass-*`）：`--glass-white`（中央の白さ 0.6）、`--glass-rim-white`（外周の帯の白さ 0.2）、`--glass-band`（帯の幅）、`--glass-highlight` / `--glass-highlight-width`（最外周の細い反射光の 不透明度と幅 0.75px）、`--glass-hairline`（その内側の細い影）。
  - **白さの比較**：`?white=70` のように付けると、カードの白さが その % になります（30〜95。いつもの版にも効きます）。
  - **端末ごと**：`main.js` が `<html data-glass="...">` を付けます。
    - `full`：パソコン（性能ランク 高・中）。ふちのガラス
    - `off`：スマホ・タブレット（軽さ優先。ユーザーの決定）、性能ランク 低、「透明度を下げる」設定の端末。いつもの版のまま
    - 重いと判定されたときの自動調整は、いつもの手順の最後に「いつもの版に戻す」を行います。

### 4-2. 構図・端末ごとの設定（`js/layout-config.js` の `LAYOUT`）

ファイル内のコメントは日本語で丁寧に書いてあります。主な項目は次のとおりです。

| 項目 | 内容 |
|---|---|
| `easeSeconds`（0.8） / `settleMs`（160） | 画面サイズが変わったとき、カメラが新しい構図に移るまでの時間と、リサイズが落ち着くまでの待ち時間 |
| `maxPullCm`（3000） | カメラを UE の位置から後ろへ下げてよい最大距離（cm） |
| `textGap`（0.02） | 文章の列と 3D の場面の間のすき間（画面幅に対する割合） |
| `cardGap`（`vh` 0.08 / `vw` 0.045） | 最初のカード（NEWS）と 3D の絵の下端のすき間。「画面の高さ × vh」と「画面の横幅 × vw」の小さい方。開いたとき、カードは絵の下端からこれだけ下で始まります（`main.js` の `fitHeroToPicture()` が `.hero` の高さ `--hero-fit` を決める。絵の下端は `Composer.sceneBottom()` が虹の道の描かれた部分と地球から計算）。いちばん大きい画面では今までと同じ位置（高さの 92%）で、それより下には行きません |
| `avoidBrowserBar`（true） | スマホのブラウザのバーに隠れる部分を、下の余白に加える |
| `originalsReach`（1） | 元の物が歩き回る範囲を、画面端で切れないように何倍まで見込むか |
| `profiles[]` | 縦横比ごとの構図。`tall-phone`（0.46）、`poster`（ポスターと同じ 0.707）、`square`（1.15）、`tablet`（1.5）、`desktop`（1.778）、`wide`（2.4）。間の比率はなめらかに混ぜる。各プロファイルに `margin`、`weight`、`center`、`lookOffset`、`closer`、`fit`、`extraDistance`、`fov`、`maxTurn`、`edgeGuard`、`text` がある |
| `phoneLandscape` | スマホ横の構図。`maxHeight` 520px 以下で完全に適用し、`fadeHeight` 700px までは混ぜる。`minAspect` は 1.25（`fadeAspect` 0.15 だけ手前から混ぜ始める）。`text: 'side'` |
| `landing` | 雨が着地する画面範囲（`side` 0.85、`top` 0.75、`bottom` 0.9、`slack` 0.08） |
| `tiers.high / mid / low` | 端末ランクごとの設定。`pixelRatioMax`、`shadows`（`'soft'`/`'pcf'`/`'off'`）、`shadowMapSize`、`blur`、`msaa`、`floorTarget`（37/31/25）、`maxFalling`（40/25/15）、`maxActive`（120/90/60）、`poolSize`、`poolSpare`、`maxLoads`、`shiftReserve`、`fineAssets`（`true` = `assets_web/fine/` の細かい 3D データを使う。高だけ `true`） |
| `desktop` | パソコンだけの軽さの設定（2026-12-13 ユーザーが選択）。`msaaOffAtPixelRatio: 1.75`（細かい画面はギザギザ消しなし）、`highRefreshHalf: true`（120〜144Hz の画面はスクロールやマウスを動かしていない時 コマ数半分）、`idleFps: 30` と `idleAfterSeconds: 10`（10 秒さわらなければ 30 コマ）。あわせて `tiers.*.maxPixels`（大きい画面で描く点の数の上限: 高 410 万・中 250 万・低 150 万）、`msaa` は高・中とも 2、内蔵グラフィック（`detect.integratedGpu`）は最初から「中」 |
| `touch` | タッチ端末にはランクに関係なくかかる上限。`floorTargetMax: 25`、`blur: false`、`msaa: 0`、`shiftReserveMax: 3`。見た目を変えずに軽くする設定: `maxFps: 30`（3D は 1 秒 30 コマまで。ユーザーの決定）、`shadowEvery: 1`（影は毎コマ。60 コマにするなら 2 が目安）、`poolSpareMax: 2`（予備のモデルは 2 個まで）。見た目が少し変わる設定（ユーザーが選択）: `pixelRatioMax: 1.25`（描く細かさ）、`idleFps: 30` と `idleAfterSeconds: 10`（10 秒さわらなければ 30 コマ）。スマホのカードと上の帯はぼかしなしで白 75%（`style.css` の最後の `@media (pointer: coarse)`） |
| `detect` | ランク判定の目安。`weakGpu` / `strongGpu` は GPU 名の正規表現、`phoneMaxShortSide` は 540 |
| `fpsGovernor` | 重いときの自動軽量化。`enabled` true（false で無効）、`minFps` 45、`seconds` 3、`waitSeconds` 3、`minGain` 0.1、`pixelRatioStep` 0.75、`minPixelRatio` 0.75 |
| `shadow` | 影の濃さ・バイアスなど。`intensity` 0.7、`bias` -0.0004、`normalBias` 0.02、`liftCm` 150、`paddingCm` 40 |

**ランクの決まり方**（`js/layout.js` の `detectTier`）
- タッチ端末は `mid` か `low` のどちらかになります。
- パソコンは、コア数・メモリ・GPU 名から `high` / `mid` / `low` を決めます。
- 決まった値は `main.js` の起動時に `CONFIG.poolSize`、`poolSpare`、`maxLoads`、`maxActiveItems`、`shiftReserve` を上書きします。

### 4-3. 動きの数値（`js/config.js` の `CONFIG`）

- 値は Unreal のレベルに保存されていた値です。主に `BP_PosterManager`（`APosterRainManager`）と `APosterRainItem` の既定値から取っています。
- 各行のコメントに **UE の設定名**（例：`GroundZ`、`FeatherShare`、`SpinSecondsPerTurn`）が書いてあります。
- 単位は Unreal と同じで、cm・秒・度です。
- 「web」と書いた行は Web 版独自の値です。

| よく触る項目 | 既定値 | 意味 |
|---|---|---|
| `timeScale` | 0.5 | 全体の動きの速さ。UE の MotionTimeScale は 0.333 だが、Web 版は 1/2 に決めた |
| `tapCooldownMs` | 150 | タップで落とす間隔の下限（ms） |
| `hold` | holdMs 400 / fullMs 2000 / sizeFrom 0.4 / sizeTo 0.8 | 長押し：この長さ以上で大きい物。押した長さに応じて sizeFrom〜sizeTo の大きさ |
| `tapShiftsOne` | true | タップで入れ替わる物をランダムに 1 つ入れ替える |
| `scrollDistancePx` | 100 | スクロールでこれだけ進むごとに 1 個落とす（px） |
| `scrollMinIntervalMs` | 120 | スクロール中に落とす間隔の下限（ms） |
| `pendingSeconds` / `maxPending` | 2.5 / 4 | モデル読み込み待ちのタップを保留する時間と数 |
| `sizeMin` / `sizeMax` / `smallShare` | 0.2 / 0.7 / 0.7 | 落ちてくる物の大きさの範囲と、小さい物の割合 |
| `featherShare` / `featherShareSmall` | 1/3 / 2/3 | ひらひら落ちる物の割合（大きい物／小さい物） |
| `favorite` | `{ name: 'SM_GeidaiKun_Mic', chance: 0.1, largeShare: 0.7 }` | 「お気に入り」モデルの出る確率と、大きく出る割合 |
| `gravity` / `restitution` / `maxSquash` など | 980 / 0.58 / 0.34 … | 落下・バウンド・つぶれ |
| `walkSpeed` / `wanderRadius` / `travelShare` | 35 / 80 / 1/3 | 歩く速さ、うろうろする範囲、遠くへ移動する割合 |
| `keepFloorCount` / `aimAtVanishingSpots` | true / true | 床の数を保つ入れ替えと、消える物の場所を狙って落とすか |
| `uniqueModels` | true | 同じモデルを同時に 2 つ出さない |
| `popDuration` / `popParticles` | 0.3 / 12 | 消えるときの時間と、飛び散る粒の数 |
| `globeDegreesPerSecond` | 8 | 地球のふだんの回転速度（度/秒） |
| `globeScrollGain` / `globeMaxSpeed` / `globeSpinUpRate` / `globeEaseSeconds` | 0.12 / 360 / 6 / 0.5 | スクロールで地球が速く回る強さ、上限、追従の速さ、元に戻る速さ |
| `dracoPath` | jsDelivr の three@0.170.0 Draco デコーダ | Draco デコーダの場所 |
| `assets` | `'assets_web'` | 3D データのフォルダ |

注意点が 2 つあります。

- `poolSize`、`poolSpare`、`maxLoads`、`shiftReserve`、`maxActiveItems` は、起動時に端末ランク（`layout-config.js` の `tiers`）の値で上書きされます。`config.js` の値は予備です。
- `phoneFloorTarget` は今は使われていません。床に置く物の数は `layout-config.js` の `tiers.*.floorTarget` と `touch.floorTargetMax` で決まります。

ほかのモジュールの設定は、`CONFIG` にキーを足すと上書きできます。

- `CONFIG.soft`：`soft.js` の `SOFT_DEFAULTS` に重ねます。
- `CONFIG.grass`：`grass.js` の `GRASS_DEFAULTS` に重ねます。
- `CONFIG.shapeShift`：`shapeshift.js` の `SHIFT_DEFAULTS` に重ねます。変身の間隔 `interval` は 5 秒です。

### 4-4. 見た目（`js/post.js` の `POST_DEFAULTS`）

| 項目 | 既定値 | 意味（UE の設定名） |
|---|---|---|
| `colorGrade` | true | 色味の補正を使う（bColorGrade） |
| `gradeSaturation` | 1.0 | 鮮やかさ（GradeSaturation） |
| `gradeDensity` | 0.94 | 色の濃さ（GradeDensity） |
| `colorUnifyStrength` / `colorUnifyCount` | 0.8 / 6 | 色数をまとめる強さと、まとめる色の数 |
| `blackLift` / `blackTint` | 0.15 / [0.25, 0.45, 1.0] | 黒の浮かせ（0〜0.15）とその色 |
| `gamutExpand` | true | UE の ExpandGamut |
| `fogStrength` | 0.4 | もやの強さ。UE は 1 だが、Web のライトは UE の物理単位ではないため、目で合わせて 0.4 にした |
| `fogStartDistance` | 800 | もやが始まる距離（cm） |
| `fogBaseDensity` / `fogBaseMaxOpacity` / `fogInscattering` | 0.9 / 0.75 / 1.8 | もやの密度・最大の濃さ・明るさ |
| `backBlur` | true | 奥をぼかす（bBackBlur）。端末ランクの `blur` が true の場合だけ有効 |
| `blurFocusDistance` / `blurStrength` | 1000 / 1 | ピントの距離（cm）とぼけの強さ |
| `toneCurve` | `'aces'` | `'aces'` は three.js の ACES Filmic。`'ue'` は UE の Filmic カーブだが、露出やライトの調整も必要（`tools/spec/spec_look_post.md` 参照） |
| `exposure` | 1.0 | 露出 |
| `skyWhite` | true | 何も描かれていない所を白にする |

- **ブラウザのコンソールから試す**：`window.__posterRain.post.config` を書き換えると、毎フレーム読み直されるのでその場で反映されます。
  - 例：`__posterRain.post.config.fogStrength = 0.6`
  - 決まった値は `POST_DEFAULTS` に書き戻してください。
- **触らなくてよい値**：`cameraPullBack`、`ueAspect`、`ueFovY` は `main.js` が設定するので、手で変える必要はありません。

### 4-5. デバッグ用 URL パラメータ

- **`?debug=1`**：右下に状態を表示します（`debug` という名前があれば値は問わないので、`?debug` だけでも出ます）。内容は次のとおりです。
  - fps
  - 床の数と目標数（UE の場合の数）
  - 元の物と落ちてきた物の数
  - 入れ替えの予約数と、保留中のタップ数
  - 読み込み済みのモデル数と、読み込み中の数
  - draw call 数と三角形数
  - 端末ランク、pixel ratio、影、ぼかし
  - 自動軽量化の履歴
  - 今の構図プロファイル、FOV、カメラ距離
  - 文章のレイアウトと画面サイズ
- **`?tier=high` / `?tier=mid` / `?tier=low`**：端末ランクを強制します。ただしタッチ端末では、`touch` の制限が常にかかります。
- **`?cards=plain`**：カードの ふちのガラスを なくします（4-1 の「ふちだけガラスのカード」）。**`?white=70`**：カードの白さを 70% にします（30〜95）。
- 2 つは併用できます。例：`?debug=1&tier=low`
- **コンソールからの操作**：`window.__posterRain` に `world`、`camera`、`renderer`、`scene`、`post`、`CONFIG`、`LAYOUT`、`tier`、`composer`、`sun`、`governor`、`models`、`spawn(kind, point)` などがあります。
  - 例：`__posterRain.spawn()` で 1 個落とせます（スクロールと同じ扱い）。戻り値は `'ok'`（落とした）、`'later'`（モデルの読み込み待ち）、`'wait'`（空いている場所がない）、`'full'`（数の上限）のどれかです。

---

## 5. しくみの説明

### 5-1. 読み込みの流れ（`main.js`）

1. **モジュールを読み込んだ直後**
   - レンダラーを作り、`detectTier()` で端末ランクを決めます。
   - ライト、影、カメラ、`Composer`、`createPost()` を用意します。
   - 最初の `resize(true)` を呼びます。
2. **`load()` で 3 つのファイルを並行して取得**：`assets_web/export_info.json`、`assets_web/originals.json`、`scene.glb`（ランク「高」は `assets_web/fine/scene.glb`、それ以外は `assets_web/scene.glb`）。
3. **シーンの下ごしらえ**
   - glTF に含まれるライトを削除します（ライトは JS 側で作ります）。
   - `Plane2`（白い背景）に `markPureWhite()` を付けます。
   - `Plane8`（床）だけが影を受けるようにします。
4. **カメラ**
   - 位置・向き・縦の画角は glTF のカメラから取ります。
   - 縦横比は `originals.json` の `camera.aspect`（0.7072）から取ります。
   - これを `composer.setBase()` に渡します。
5. **ポスターの物を分類**（`originals.json` の `category` で振り分け）
   - `globe`：回転用の pivot に入れ、障害物として登録します。
   - `floor`：`FloorOriginal` にします。
   - `floater`：開始時に落とす物として控えておきます。
   - `shifter`：変身スポットにします。
   - それ以外はそのまま表示します（草・背景）。
6. **床の数を端末に合わせる**
   - 端末の `floorTarget` が UE の数（元の物 18 + 浮いている物 19 = 37）より少ない場合は、元の物と浮いている物の両方から間引いてから表示します。
7. **残りの準備**
   - `ShapeShifter` を作ります（3 個）。
   - `setupGrass()` で草のなびきを付けます。
   - 構図用の点（床の四隅、地球、元の物）を `composer.setFramePoints()` に渡します。
   - `fitSunShadow()` で影の範囲を合わせます。
   - `ensurePool()` で、落とすモデルの読み込みを始めます。
8. **読み込み完了後**
   - `composer.layoutNow(true)` で最初の構図を作ります。
   - 3D の前の白いおおい（`#loading`。文字の後ろにある）をフェードアウトします。
   - `startDrop()` で浮いていた物を一斉に落とします。
   - メインループを開始します。
9. **個別モデルの読み込み**
   - `models/<名前>.glb`（ランク「高」は `assets_web/fine/models/`、それ以外は `assets_web/models/`）は必要な分だけ読み込みます。
   - 「すぐ落とせる数（`poolSize`）＋変身用の予備（`shiftReserve`）」を保ち、同時ダウンロード数は `maxLoads` までにします。
   - 使っていないモデルが `poolSize + poolSpare` を超えたら、古いものから GPU メモリを解放します。

### 5-2. メインループ（`frame()`、毎フレーム）

1. 時間を決めます。
   - `dt`：実時間を最大 `CONFIG.maxFrame`（0.05 秒）で切った「映像の時間」です。
   - `itemDt`：`dt × CONFIG.timeScale` で、UE の「item time」にあたります。
2. `composer.tick(dt)` で構図を補間し、`post.config.cameraPullBack` を更新します。続いて `governor.tick()` で FPS を監視します。
3. 入れ替えの予約を整理し（`purgeClaims`）、`space.rebuild()` を行います。消える予定の物は、新しい物の着地に合わせて少し早めに消し始めます。
4. 落ちてきた物を動かします（`item.step()`。1/120 秒単位のサブステップ）。続いて元の物を動かします（`tickOriginals`）。
5. 接触の跳ね返り（`space.tickContacts`）と、重なりの押し出し（`space.separate`）を行います。そのあと姿勢を反映します（`updatePose` / `poseOriginals`）。
6. 変身する物を更新し、消え終わった物を片付けます。`enforceGroundLimit()` で床の数を保ちます。
7. 粒（消えるときのかけら）、地球の回転、草を更新します。
8. 保留中のタップを処理し、0.5 秒ごとに `ensurePool()` を呼びます。
9. `world.onTick` で登録した関数を呼び、最後に `world.render(dt)`（＝`post.render`）で描画します。

### 5-3. `world` オブジェクトとフック

`main.js` の `world` にすべての状態がまとまっています。`window.__posterRain.world` からも参照できます。

| 名前 | 内容 |
|---|---|
| `world.onTick(fn)` | `fn(dt, itemDt, world)` を毎フレーム呼びます。動きの更新のあと、描画の前です |
| `world.onItem(fn)` | 新しい `Item` ができるたびに `fn(item)` を呼びます。浮いていた物にも、雨にも呼ばれます |
| `world.onResize(fn)` | リサイズのたびに `fn(w, h)` を呼びます |
| `world.render(dt)` / `world.resize()` | 描画と、強制リサイズ |
| `world.items` / `world.originals` | 落ちてきた物（`Item`）と元の物（`FloorOriginal`）の一覧 |
| `world.globe` | `{ pivot, speed, baseSpeed, boost }` |
| `world.composer` / `world.tier` | 構図と端末ランク |
| `world.shapeShiftSpots` / `world.shifters` / `world.grass` | 変身スポット、変身する物、草 |
| `world.floorTarget` | 床に保つ数。`floorTargetUE` は UE の場合の数、`floorTargetTier` はこの端末の上限 |

**スクロールや画面と連動する演出を足す方法**：`main.js` に手を入れず、別のモジュールから `window.__posterRain.world.onTick(...)` を使うのが簡単です。

### 5-4. 座標系

- 動きの計算は、すべて **Unreal の単位**（cm、Z が上、左手系）で行っています。
- three.js では、メートル単位・Y が上に変換して表示します。変換は `js/item.js` の `toGL()` です。

```
gl = (X, Z, Y) / 100        // toGL(x, y, z) = new THREE.Vector3(x / 100, z / 100, y / 100)
```

- **向き**：UE の向き（heading）h は、three.js では `rotation.y = -h` になります。
- **床**：床の高さは `CONFIG.groundZ = 290`（cm）です。歩ける範囲は `CONFIG.walkArea`（中心 `(290, -160)`、yaw 37° だけ回した、中心から縦横 440 cm ずつ＝ 880 cm 四方の箱。`ex` / `ey` は半分の長さ）です。
- **書き出しとの一致**：`scene.glb` も同じ変換（Unreal の glTF 書き出しで 0.01 倍、Y が上）になっているので、シーンのノードと計算上の位置が一致します。

### 5-5. 時間のスケール

- **映像の時間（video time）`dt`**：画面上の実際の秒数です。使う所は次のとおりです。
  - 地球の回転
  - 草のなびき
  - 構図の補間
  - 変身の間隔
  - ひらひらの長さ（`featherSeconds`）
  - 元の物の待ち時間
- **item time `itemDt = dt × timeScale`**：落下・バウンド・歩行など、物の動きに使います。`timeScale` 0.5 なので、UE の数値のまま半分の速さで動きます。
- **`maxFrame`**：1 フレームの時間を 0.05 秒で切ります。タブが裏に回っていた後などに、物が飛ばないようにするためです。

---

## 6. 3D データの作り直し方（Unreal プロジェクトが必要）

Unreal 側でシーンやモデルを変えた場合の手順です。

**前提**
- 元の Unreal プロジェクト（`MyProject4`、レベル `/Game/NewMap_Rain`）と UE 5.6 が必要です。このパッケージには含まれていません。
- `export_glb.py`、`dump_scene.py`、`dump_settings.py` には作者の PC の絶対パスが書いてあります（`C:/Users/.../MyProject4/...`）。環境に合わせて書き換えてください。`slim_glb.py` はパスを引数で受け取り、`make_originals.py` は自分の場所からの相対パスで動くので、書き換えは不要です。
- `dump_settings.py` は設定名を C++ のヘッダー `Source/MyProject4/PosterRain.h` から読むので、プロジェクトの C++ ソースも必要です。

1. **Unreal から書き出す**（UnrealEditor-Cmd、Python スクリプト実行。読み取りのみで、プロジェクトは変更しません）
   - `tools/export_glb.py`：`Web/assets/scene.glb`、`Web/assets/models/<名前>.glb`、`Web/assets/export_info.json` を書き出します。
     - 0.01 倍、JPEG 85、マテリアルを 512px でベイクします。
   - `tools/dump_scene.py`：`tools/scene_dump.json` を書き出します。
   - `tools/dump_settings.py`：`tools/settings_dump.json` を書き出します。
   - 実行例：`UnrealEditor-Cmd.exe <MyProject4.uproject> -run=pythonscript -script=<スクリプトのパス> -unattended`
2. **Web 用に軽くする**（Blender 5.0 のバックグラウンド）
   - コマンド：`blender -b --factory-startup --python tools/slim_glb.py -- <入力.glb> <出力.glb> <テクスチャ最大px> [<ベースカラー最大px>]`
   - 処理内容：テクスチャの縮小、WebP（品質 80）への変換、ほぼ黒のエミッションテクスチャの削除、Draco 圧縮（レベル 7）。
   - 出力先：`assets_web/scene.glb` と `assets_web/models/*.glb` に出力します（ファイルごとに実行）。
   - **虹の道（床の絵、マテリアル `Bitworld3_Mat_Inst`）だけは別に作り直しています**（2026-12-13）。Unreal の書き出しでは 512px に焼かれて線が粗くなるため、Unreal の元画像 `/Game/Artwork/Tex/Bitworld3`（4096px）を `tools/export_road_texture_ue.py`（UnrealEditor-Cmd の pythonscript、出力先は中のパスを書き換え）で取り出し、`tools/make_road_texture.py`（Blender、Unreal のコントラスト 1.4 に合わせた色に変換）で 1024px と 2048px の WebP を作り、`tools/glb_swap_image.py <入力.glb> <出力.glb> Bitworld3_Mat_Inst <画像.webp>` で `assets_web/scene.glb`（1024px）と `assets_web/fine/scene.glb`（2048px）の床の画像だけを差し替えました。`scene.glb` を作り直したときは、この差し替えもやり直してください。**2026-12-13 に軽い方とスマホ用を作り直しました（形が裂ける問題の修正）。** 書き出した GLB は頂点が継ぎ目で分かれているので、そのまま三角形を減らすと表面が破片のように裂けます。`slim_glb.py` は今、頂点をつないだ（weld）作業用の形で三角形を減らし、そのあと**元の形の面の向き（法線）を写し戻します**（Data Transfer。元の なめらかさ・角の硬さが そのまま残ります。元に法線の情報がない物だけ、角度 60° 以上の辺を硬い角にします）。減らしても 95% 以上残る物は、書き出したままの形で残します。使っていない 2 枚目の UV は捨てます（残すなら `SLIM_KEEP_UV2=1`）。光る色（エミッシブ）の画像は 色の画像と同じ大きさまで残し、`SLIM_EMIT_PX` で別の上限にできます。小さな部品が集まった物は 1 部品あたり 24 三角形を残します（`SLIM_SHELL_TRIS`）。環境変数：`SLIM_KEEP`（主役の名前。地球と藝大くん）、`SLIM_KEEP_RATIO`（主役の三角形を残す割合）、`SLIM_KEEP_PX`（主役の画像の最大 px）、`SLIM_DROP`（ファイルから抜くノード名）。今の設定 — 共通：`SLIM_KEEP=SM_EarthRound_Mic,SM_GeidaiKun_Mic`。軽い方（パソコンの中ランク）：場面 `SLIM_KEEP_RATIO=0.6 SLIM_KEEP_PX=1024 … -- assets/scene.glb <一時.glb> 128 256 0.5 12,10,10 300`、モデル `SLIM_KEEP_RATIO=0.6 SLIM_KEEP_PX=1024 … --batch assets/models assets_web/models 128 256 0.5 12,10,10 300`。スマホ・タブレット用 `assets_web/phone/`（光る色の画像は 128px まで：`SLIM_EMIT_PX=128`。256px だと合計が 3 MB ほど増えるため）：場面 `SLIM_DROP=<下の 12 個> SLIM_EMIT_PX=128 SLIM_KEEP_RATIO=0.5 SLIM_KEEP_PX=512 … -- assets/scene.glb <一時.glb> 64 256 0.35 12,10,10 300`、モデル `SLIM_EMIT_PX=128 SLIM_KEEP_RATIO=0.5 SLIM_KEEP_PX=512 … --batch assets/models assets_web/phone/models 64 256 0.35 12,10,10 300`。どちらの場面も、作った後に床の画像を 1024px のものへ差し替えます（下の `glb_swap_image.py`）。スマホ用の場面から抜く 12 個は、タッチ端末（床 25 個）では最初から出さない置き物です（`originals.json` の floor を queue_order 順に先頭 6 個、floater を drop_order 順に最後 6 個）：`SM_Dia_Actinoptychus,SM_Mic_Siphonophore,SM_Mic_JellyLantern,SM_Mic_CombJelly,SM_Mic_Trochophore,SM_Ngt_OrangeBear,SM_Mic_Euglena,SM_Mic_Paramecium,SM_Mic_PhronimaBarrel,SM_Mic_SunOrb,SM_Ngt_DarkConeTree,SM_Ngt_GlowBowlLamp`。`touch.floorTargetMax` や置き物を変えたら、この一覧も作り直してください。スマホ用を使うかどうかは `layout-config.js` の `touch.phoneAssets` です。細かい方 `assets_web/fine/` は、軽くする前の設定（三角形を減らさず、テクスチャを大きめ）で作ったものです。作り直したら、`assets_web/` と `assets_web/fine/` の両方を同じ元データから作ってください（ノード名がずれると動きません）。
   - `export_info.json` は `assets/` から `assets_web/` にそのままコピーします（現在の 2 つは同一です）。
3. **ポスターの物の分類を作り直す**
   - コマンド：`python tools/make_originals.py`
   - `scene_dump.json` と `settings_dump.json` から、UE の `CollectOriginals` と同じ規則（固定シードの並び順を含む）で `assets_web/originals.json` を作ります。
4. **確認と注意**
   - ブラウザで確認します。
   - ノード名（UE のアクターのラベル）は JS から名前で参照しています。`Plane2`、`Plane8`、`originals.json` の `label` などです。名前を変えないでください。

---

## 7. 公開のしかた

**必要なもの**
- 静的ホスティングならどこでも動きます。サーバー側のプログラムは不要です。例：Netlify、GitHub Pages、Cloudflare Pages、S3 + CloudFront、自前の Apache / nginx。
- **http(s) で配信すること**が必須です（`file://` では動きません）。本番は HTTPS にしてください。

**アップロードするもの**
- `index.html`、`style.css`、`js/`、`assets_web/` の 4 つだけです。
- `tools/`、`start_*.bat`、`assets/`（あれば）、この README は不要です。
- `tools/` には作者の PC のパスや仕様メモが含まれるので、公開しないことをおすすめします。

**サブディレクトリでの公開**
- パスはすべて相対パス（`style.css`、`js/main.js`、`assets_web/...`）です。
- `https://example.com/poster/` のようなサブディレクトリでもそのまま動きます。

**MIME タイプ**
- `.js` は `text/javascript`（または `application/javascript`）で返す必要があります。ES Modules は MIME を厳密にチェックします。
- `.glb` は `model/gltf-binary` か `application/octet-stream`、`.json` は `application/json` で返してください。
- 主要なホスティングサービスは最初から正しく設定されています。

**圧縮**
- `.js` / `.json` / `.css` / `.html` は gzip または brotli を有効にすると軽くなります。
- `.glb` は中身がすでに Draco + WebP で圧縮されているので、効果は小さめです。

**キャッシュ**
- ファイル名にハッシュが付いていないので、長期キャッシュ（`immutable`）を付けると、更新が反映されないことがあります。
- おすすめは次のとおりです。
  - HTML / JS / CSS / JSON：短め、または `no-cache`（ETag で再検証）
  - `assets_web/**/*.glb`：数日〜数週間
- 3D データを差し替えたときは、ファイル名を変えるか、キャッシュを短くしてください。
- ローカルの `tools/serve.py` は常に `no-cache` です。

**CORS**
- 同じオリジンから配信する場合は設定不要です。
- `assets_web/` だけを別ドメイン（CDN など）に置く場合は、そのサーバーで `Access-Control-Allow-Origin` を許可したうえで、`js/config.js` の `assets` をその URL にしてください。

**外部 CDN への依存**
- three.js 本体・アドオン（importmap）と Draco デコーダ（`CONFIG.dracoPath`）は jsDelivr から読み込んでいます。
- jsDelivr に届かない環境（社内ネットワークの制限、オフライン展示など）では動きません。
- 自前で配信する場合は、three@0.170.0 の `build/three.module.js`、`examples/jsm/` 以下、`examples/jsm/libs/draco/gltf/` を同じサーバーに置きます。そのうえで、`index.html` の importmap と `js/config.js` の `dracoPath` を書き換えてください。
- **バージョンは 0.170.0 に固定してください**（API の互換性のため）。

**CSP**
- Content-Security-Policy を設定する場合は、次を許可する必要があります。
  - `script-src`：`'self'`、`cdn.jsdelivr.net`、インラインの importmap（ハッシュか `'unsafe-inline'`）、wasm の実行（`'wasm-unsafe-eval'`）
  - `connect-src`：`'self'`、`cdn.jsdelivr.net`（Draco デコーダ）、`blob:`（GLB 内のテクスチャ）
  - `img-src`：`'self'`、`blob:`、`data:`
  - `worker-src`：`blob:`（Draco の展開は Web Worker で動きます）

**データ量の目安**
- 最初に読み込むのは `scene.glb`（ランク「高」は細かい方 約 7.6 MB、それ以外は軽い方 約 3.3 MB）と JSON 2 つ（計 約 130 KB）、それに three.js です。
- Draco デコーダ（wasm）も jsDelivr から読み込みます。
- 続けて、すぐ落とせるモデル（`poolSize` ＋ `shiftReserve`。高ランクで約 16 個、約 1.5〜2 MB）を裏で読み込み始めます。
- 以降、モデルを 1 個ずつ必要に応じて読み込みます（細かい方 55〜260 KB、軽い方はその半分ほど）。
- `assets_web/` 全体は約 37 MB（軽い方 約 12 MB ＋ `fine/` 約 25 MB）ですが、1 台の端末が読むのはどちらか一方だけで、全部を一度に読むこともありません。

---

## 8. 注意点・既知の制限

コードのコメントに書かれている仕様上の制限と、運用上の注意です。

**ブラウザ・端末**
- **WebGL2 が必要**です。three.js r163 以降は WebGL1 に対応していません。importmap にも対応したブラウザが必要です（Safari は 16.4 以降）。
- **half float の描画先がない GPU**では、8 bit の描画先で動きます。この場合、もやの色が 1 で頭打ちになります（`post.js`）。
- **端末ランクの判定は目安**です。
  - `navigator.deviceMemory` は Chrome / Edge しか返しません。
  - iOS はメモリも実際の GPU 名も返しません。
  - そのためタッチ端末は `mid` か `low` にしかなりません。調整は `?tier=` で試し、`layout-config.js` の `detect` を変えてください。
- **自動軽量化（FPS governor）は「下げる」だけ**です。
  - 下げる順は、pixel ratio → 影の細かさ → 影なし → 奥のぼかしなし です。一度下げた品質は、そのページを開いている間は戻りません。
  - 1 段下げても速くならない場合（iOS の低電力モードや 30 Hz 固定などのフレームレート制限）は、その段を元に戻して止まります。
- **床に置く物の数（`floorTarget`）はページを開いたときに一度だけ決まります**。あとからウィンドウサイズを変えても変わりません。
- **読み込みに失敗した場合**（`assets_web/` が見つからない、jsDelivr に届かないなど）は、読み込み画面に「読み込みに失敗しました: …」と原因が出たまま止まります。詳しくはブラウザのコンソールを見てください。
  - プログラムの部品（`js/main.js` とその先）が届かなかったときは、1 回だけ自動で読み込み直します（`index.html` の `onerror`、`sessionStorage` の `pr-retry`）。

**軽くする工夫（2026-12-13 追加。見た目は変わりません）**
- **草はまとめて描きます**（`js/grass.js`）：21 個の草を 5 回の描画にまとめました（同じ形ごとの `InstancedMesh`）。元のノードは場面の外に持っていて、タップの判定・はじける動きは それを通します。`js/grass.js` の設定 `instanced: false` で以前の描き方に戻せます。
- **使い終わった画像の控えを捨てます**（`js/main.js` の `freeImages()` / `freeSceneImages()`）：画像を GPU に送ったあと、ブラウザが持っている控え（`ImageBitmap`）を閉じます。パソコンで 約 40〜120 MB 減ります。確認用の数字は `window.__posterRain.images`。
  - **タッチ端末では捨てません**（`keepImages`）。スマホは 裏に回したときに 3D の描画先（WebGL コンテキスト）を失いやすく、控えがあれば 次のコマで元に戻せるためです。
  - パソコンで描画先を失ったときは、ファイルをブラウザのキャッシュから読み直して戻します（`restoreImages()` / `reloadImages()`。その間 3D は描きません。読めないファイルは 3 秒おきにやり直し、20 秒 何も届かない通信は打ち切ります）。three.js の内部の持ち物（`renderer.properties`）を見ているので、three.js を上げるときは `onGpu()` を確かめてください。
- **読み込み中の作業を小分けにします**（`js/main.js` の `breathe()` / `prepareScene()`、`js/post.js` の `warm()` / `drawHidden()`）：シェーダーの準備・画像の転送・形の転送を 数ミリ秒ずつに分け、合間にブラウザへ順番を返します。開いた直後の 0.2〜0.5 秒の固まりが 約 0.06 秒になりました（合計の読み込み時間は ほぼ同じ）。`post.warm()` は `render()` と同じ工程を選ぶので、`render()` の工程を変えたら `warm()` も合わせてください。
- **毎コマ作っては捨てるデータを減らしました**：2 つの数の `Math.hypot` を `util.js` の `hypot2()` に（Chrome は呼ぶたびに小さな配列を作るため。1 コマ 約 330 回）、床の物の一覧などは 同じ配列を上書きして使い回します。`freeSpotNear()` は 使い回しの点を返すので、受け取ったら すぐ x / y を写してください。

**Unreal 版との違い**
- **見た目は Unreal と完全には一致しません。**
  - ライトは UE の物理単位ではありません。そのため `fogStrength` は UE の 1 ではなく、目で合わせた 0.4 にしてあります。
  - トーンカーブも、既定は three.js の ACES（`toneCurve: 'aces'`）です。
  - 何も描かれていない所は、UE のもや色（約 230/255）ではなく白にしています（`skyWhite`）。
- **ユーザーが決めた Web 独自の変更**
  - 動きの速さは 1/2 です（UE は 1/3）。
  - タッチ端末は床の数が最大 25（UE は 37）で、奥のぼかしとアンチエイリアス（MSAA）はありません。
  - 雨はタップとスクロールのときだけ降ります（自動では降りません）。
  - 落ちてくる物は画面の上端のすぐ上から、着地点の真上に落ちます（UE の出現位置の弧は使いません）。
- **重なり防止は Web 版独自**で、UE より厳しくしています（足元の円全体で判定）。
  - そのため、空いている場所がないとスクロールの雨は「待ち」になり、落ちないことがあります。
  - 空中にある数の上限 `maxFalling` や、合計の上限 `maxActive` に達した場合も同様です。
- **同じモデルは同時に 2 つ出ません**（`uniqueModels`）。
  - 全モデルが画面に出ている場合は、床の物を 1 個早めに消します（その回は落ちず、次のタップやスクロールで落ちます）。
  - モデルの読み込みが間に合わないタップは、最大 4 件・2.5 秒まで保留し、それを過ぎると捨てます。
- **変身先の候補 45 種**は、レベルの設定に含まれていなかったため、C++ の既定リストを使っています（`shapeshift.js`）。

**ページ・スクロール**
- **リサイズや回転の直後 0.5 秒間のスクロール**は、レイアウトの組み直しによるものとして無視します（雨も地球の加速も起きません）。
- **`scene.glb` の glTF カメラには 16:9 の縦横比が入っています**が、使っていません。正しい縦横比は `originals.json` の `camera.aspect` から取ります。
- **影の範囲は読み込み時に一度だけ**、床と地球に合わせて決めます。影のカメラは太陽の方向へ 25 m の余裕しか取っていないので、それより高い所にある物の影は描かれません（`layout.js` の `fitSunShadow`）。
- **草のなびきは頂点シェーダーで行っています**。草は影を落とさない設定なので、影の側はなびきません（`grass.js`）。
- **文章のテキストは選択できません**。`#content` が `pointer-events: none` だからです。リンクとボタンだけは操作できます。選択可能にしたい場合は、その要素に `pointer-events: auto` と `data-no-drop` を付けてください。

**素材**
- **3D データの作り直しには、Unreal プロジェクトと UE 5.6、Blender 5.0 が必要**です。フルサイズの書き出し素材（`assets/`）は同梱していません。
- **`tools/spec/*.md` は移植時の内部メモ**です。UE のソースの行番号などを含み、英語です。
  - 冒頭の `BRIEF.md` に書かれた仕様メモの置き場所は作者の PC の一時フォルダなので、無視してください（同じ内容がこの `tools/spec/` にあります）。
  - 動きの細かい意図を確かめたいときの参考にしてください。
