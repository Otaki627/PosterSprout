# PosterSprout / Poster Rain

> **🎬 本番版（2026-12-16）：世界が芽吹く／遊びがはじまる**
> [`Renders/SPROUT_v5_Final_30s.mp4`](Renders/SPROUT_v5_Final_30s.mp4)。30 秒・900 コマ・1080×1920・30 fps。
> - 本編は前の版（v5）より速く、白が明けてポスター構図に切り替わるのは 23.7 秒です。タグラインは 18.15 秒と 19.75 秒に 1 行ずつ出て、23.7 秒までに消えます。音はこのタイミングに合わせてください。
> - 本編のピントは地球に合わせています（f/0.35）。タイトルは画面の横幅いっぱいで、虹の道路と物より後ろに置いています。
> - タグラインの文字は書き出したあとに重ねたもので、Unreal の中には入っていません。
> - 書き出しは `MRQ_Sprout_v5_Flyby_v2_Final`（1080×1920）。ポスター構図の最初の 1 コマ（23.7 秒）はタイトルなしで出るので、直前の白いコマに置き換えてください。

> **🎬 Flyby 前の版（v5）：タグライン → ポスター構図 → 藝大映像研究科ロゴ**  
> [`Renders/SPROUT_v5_Flyby_v5.mp4`](Renders/SPROUT_v5_Flyby_v5.mp4)。30 秒・900 コマ・540×960・30 fps。
> - 21.7 秒でタグライン（「世界が芽吹く。」「遊びがはじまる！」）がぱっと出て、ふわっと消えます。
> - 23.7 秒から最後のポスター構図。27.7 秒で白に溶け、28.2 秒から藝大映像研究科の文字ロゴがふわっと出ます。
> - 本編は、最後のポスター構図に近い、鮮やかだけど強すぎない色味にまとめています。地球の紫〜水色はなめらかなグラデーションです。
> - 色味は本編の監督役（SPROUT_v5_Director）の「8. 見た目」で変えられます（色数をまとめる強さ 0.6、まとめる色の数 12 など）。色をまとめる材質は `M_FlybyColorUnify` です。
> - 最後のロゴは、最後のポスター構図の監督役（SPROUT_v5_End_Overlay）のカード（画像 `T_FlybyLogoCard`、「絵が出始めるまで」「絵のフェードイン」）で調整できます。
> - 編集の仕方は下の v3 と同じです（`L_Sprout_v5_Drift_Flyby_v2_Full` と `MRQ_Sprout_v5_Flyby_v2_Full`）。

> **🎬 Flyby 修正版（v3）：ロゴ版と文字版**  
> [`Renders/SPROUT_v5_Flyby_v3_logo.mp4`](Renders/SPROUT_v5_Flyby_v3_logo.mp4)（紋章＋大学名）／[`Renders/SPROUT_v5_Flyby_v3_text.mp4`](Renders/SPROUT_v5_Flyby_v3_text.mp4)（「世界が芽吹く。」「遊びがはじまる！」）。30 秒・900 コマ・540×960・30 fps。2 本の違いは 21.5〜23.7 秒のカードだけです。
>
> **Unreal で編集するとき（本編と最後のポスター構図が 1 本のタイムラインに入っています）**
> - `Content/Sprout/V5/Drift/L_Sprout_v5_Drift_Flyby_v2_Full` を開き、`LS_Sprout_v5_Drift_Flyby_v2_Full` を開きます。0〜23.7 秒が本編（ショット `LS_Sprout_v5_Drift_Flyby_v2`）、23.7〜30 秒が最後のポスター構図（ショット `LS_Sprout_v5_Drift_Flyby_v2_End`）です。ショットをダブルクリックすると中を編集できます。
> - 2 つの場面はサブレベル（`L_Sprout_v5_Drift_Flyby_v2` と `L_Sprout_v5_Drift_Flyby_v2_End`）で、タイムラインの「レベルの表示」トラックが 23.7 秒で切り替えます。
> - カードの絵は、本編の監督役（SPROUT_v5_Director）の「カード画像」で `T_FlybyLogoCard`（ロゴ）か `T_FlybyTextCard`（文字）を選びます。
> - 地球の弾け方は「2. 地球」の「ゴムのように弾けて出る強さ／弾けて跳ぶ高さ／跳んでいる秒数／弾ける速さ」、地球の手前の生えかけの草は Drift の「地球の手前に足す草」で変えられます。
> - 書き出しは Movie Render Queue で `MRQ_Sprout_v5_Flyby_v2_Full`（540×960、奥のぼけ入り）を選びます。

> **🎬 共有：SPROUT 最後のポスター構図の動画**  
> [`Renders/SPROUT_v5_draft10_poster_ending.mp4`](Renders/SPROUT_v5_draft10_poster_ending.mp4)  
> draft 10（[`Renders/SPROUT_v5_draft10_30s.mp4`](Renders/SPROUT_v5_draft10_30s.mp4)）の 23.7〜30 秒（白からポスター構図に切り替わる所から最後まで）だけを切り出したものです。コマは draft 10 と同じ（6.3 秒・189 コマ・540×960・30 fps）。draft 10 の 0:23.7 に合わせると音がそのまま合います。
>
> **編集用データ**
> - 動画編集ソフト（Premiere・After Effects など）用の 1 コマずつの画像：[`Renders/SPROUT_v5_draft10_poster_ending_frames/`](Renders/SPROUT_v5_draft10_poster_ending_frames)（`poster_ending.0000.jpeg`〜`0188.jpeg`、30 fps。`0000` が draft 10 の 711 コマ目＝23.7 秒）
> - Unreal の元データ：レベル `Content/Sprout/V5/L_Sprout_v5_End`、シーケンス `Content/Sprout/V5/LS_Sprout_v5_End`（ポスター構図で物が降る場面。白が明けてロゴ・タイトルが出るまで入っています）。`L_Sprout_v5_End` を開いてから `LS_Sprout_v5_End` を開くと編集できます。書き出しは Movie Render Queue で `MRQ_Sprout_v5_End_Draft`（確認用 540×960）か `MRQ_Sprout_v5_End_Frames`（本番用）を選びます。作り直す時のスクリプトは `Tools/Sprout/setup_sprout_v5_end.py` です（`L_Sprout_v5` の設定を読むので、先に `setup_sprout_v5.py` が要ります）。

ポスターの床にクレイ風のオブジェクトが降ってきて歩き回る作品です。
動画（Unreal Engine 5.6）と Web 版（three.js）の両方のデータが、このリポジトリにまとまっています。

## フォルダの中身

| 場所 | 中身 |
|---|---|
| `PosterSprout.uproject`、`Content/`、`Config/`、`Source/` | 動画を作る Unreal Engine 5.6 のプロジェクト。マップは `/Game/NewMap_Rain`、動画の書き出しは `LS_PosterRain` + `MRQ_PosterRain_Video` |
| `Tools/` | Unreal 用の補助スクリプト（`Tools/PosterRain`）と、やわらかさの仕組み（`Tools/SoftBody`） |
| `Renders/PosterRain_30s.mp4` | できあがった 30 秒の動画 |
| `Renders/SPROUT_v5_draft10_30s.mp4` | SPROUT の 30 秒動画の最新版（確認用その10、540×960・30 fps・900 コマ。音を合わせる用。本番の画質ではありません）。作り方は `/Game/Sprout/V5`（`LS_Sprout_v5` と `LS_Sprout_v5_End`） |
| `Web/` | Web 版のサイト一式。くわしくは [`Web/README_制作担当者向け.md`](Web/README_制作担当者向け.md) |

## 取ってくるとき（Git LFS が必要）

`.uasset`、`.umap`、`.mp4` などの大きいファイルは Git LFS で管理しています。
先に [Git LFS](https://git-lfs.com/) を入れてから `git clone` してください。

## Unreal で開くには

Unreal Engine 5.6 を入れて、`PosterSprout.uproject` をダブルクリックします。
組み立て済みのプログラム（`Binaries/Win64`）が入っているので、Visual Studio はいりません。
開くときに「モジュールを組み立て直しますか」と聞かれたら、Unreal のバージョン（5.6.1 で作成）が違うか、
`Source/` を書き換えたためです。そのときは Visual Studio 2022（C++ によるゲーム開発）を入れて「はい」を選んでください。

## SPROUT v5 の制作手順

### プレビュー

1. コンテンツブラウザの `Content/Sprout/V5` で、`L_Sprout_v5` を開いてから `LS_Sprout_v5` を開きます。
2. Sequencer の Camera Cuts（カメラカット）トラックでカメラアイコンをオンにし、パースペクティブのビューポートをカットに連動させます。
3. **ウィンドウ → 出力ログ（Output Log）** を開き、入力モードを **Cmd** にして次を実行します。別の場所にクローンした場合は実際のパスに置き換えます。

   ```text
   py "C:/Users/shion/Desktop/PosterSprout/Tools/Sprout/preview_sprout_v5.py"
   ```

4. `Director preview sync enabled` が出たら、Sequencer 内の再生ボタンを押します。まず **3秒・90フレーム** に移動すると地球を確認できます。開始直後や白フェードでは、演出上ほぼ白一色になるフレームがあります。Sequencer を閉じると補助が終了するので、開き直したらコマンドを再実行します。

Sequencer はカメラのキーと `TimelineSeconds` を持ち、`SPROUT_v5_Director` がその秒数から地球、虹、芽、雨、ロゴを計算します。UE 5.6.1 の通常のエディタ再生で、カメラだけが進み、Director の時刻が停止することを確認しました。Sequencer がプロパティセッターとして呼ぶ `SetTimelineSeconds` は通常のエディタワールドでの実行を許可する `CallInEditor` がありません。補助スクリプトは既存のタイムトラックを読み、UE Python のエディタ用実行経路で同じセッターを呼びます。UE 内蔵 Python を使うので、作業にコンパイラは不要です。エディタで静止画だけ確認する場合は Director の `Use Preview Time` と `Preview Time` を使えます。カメラの再生位置は Sequencer で合わせ、連続再生に戻る際は `Use Preview Time` をオフにします。

`L_Sprout_v5_End` と `LS_Sprout_v5_End` がエンディングの組です。こちらは `PosterRainManager` がゲームワールドの経過時間で落下・雨を動かし、Director が白フェードとタイトルを担当します。補助スクリプトでエディタ上のオーバーレイも確認できます。落下から雨までの動きは下記の **MRQ の Render (Local)** で確認します。レベルに置かれたシーケンスアクターは自動再生オフです。メインツールバーの Play だけではシーケンスは開始しません。

### 絵作りと音の編集箇所

本編では Outliner で `SPROUT_v5_Director` を選び、Details の `SPROUT v5` を開くと項目が分かれています。変更前後は同じフレームで比較します。必要に応じて `Rebuild Plan` でオブジェクトを生成し直せます。

| 変更したいこと | UE の GUI で編集する場所 | Python / C++ を使う場面 |
|---|---|---|
| カメラ・構図・ピント | 本編は Sequencer の `SproutCam_v5` の Transform、CameraComponent の焦点距離・絞り・フォーカス距離・センサー縦オフセット。キーが毎フレームにあるため、数フレームの範囲を選択してカーブを調整できます。エンディングはレベル上の `SproutEndCam` の位置・向きと Filmback。 | Director の `Cut1Distance`、`Cut2Pitch` などからカメラを再計算する場合は Python でベイク。カメラが何を追うかなど、軌道の計算自体は C++ の `CameraPose`。 |
| 照明・色彩・露出 | 本編の `DirectionalLight`、`PointLight`、`SPROUT_v5_Haze` と Director の「見た目」。露出は `SproutCam_v5` の Sequencer の Exposure Compensation。絞りと露出に連動したキーが入っています。エンディングの色とフォグは `PosterRainManager` と、Director の `PostProcessSource` に指定された元カメラを確認します。 | 絞りに合わせて露出カーブを全区間作り直す処理は `setup_sprout_v5.py` の `build_sequence`。 |
| マテリアル・質感 | `MI_EarthSoft` や Director の `EarthSoftMaterial`、`JellyMaterialMap`、`TrailMaterial`。元の素材を共有している場合は、複製したマテリアルインスタンスを対象に割り当てます。虹の色、幅、隙間は Director の「虹の帯」。 | `JellyTime`、`JellyAmp`、`BloomOpen` などを使う動的な変形の計算は `SproutRoll.cpp` の `Evaluate` と各ポーズ関数。 |
| 配置・数・大きさ | 本編は Director の `EarthItem`、`PosterItems`、`SkyItems` の Mesh・Materials・Transform。生成数や分布は `FillMax`、`SproutSpacing`、`SproutScale`、`RainCount`、`NearCount`、`RandomSeed`。エンディングはレベルの Static Mesh Actor と `PosterRainManager`。 | 配置ルールや候補の選び方を変更する場合は C++ の `BuildPlan`。 |
| 出現・落下・移動・タイミング | 本編は `EarthPopTime`、`RollStart`、`RollSpeed`、`Bounces`、`SproutDelay`、`EmergeSeconds`、`RainStart`、`RainSpeed`、`CrossTime` など。エンディングは `PosterRainManager` の `FloatingDropDelay`、`StartDelay`、`AirDrag`。本編の Sequencer マーカーは目印です。 | 軌跡やポーズの式は `SproutRoll.cpp` の `PiecePose` など。エンディングの雨のルールは `PosterRain.cpp`。尺や継ぎ目を変更する際は、カメラキー、カット、両シーケンスの範囲と MRQ の切り出し位置も合わせます。 |
| ロゴ・最終画面 | `LogoTexture`、`LogoWidth`、`LogoStartTime`、`TitleTexture`、`TitleWidth`、`TitleY`、白フェードの時刻を Director の「白・ロゴ・タイトル」で調整。最終画面は `L_Sprout_v5_End` の `SPROUT_v5_End_Overlay` と `SproutEndCam` を確認します。 | 画面内のオーバーレイの追従・ワイプ形状は `SproutRoll.cpp` の `EvaluateOverlay`。 |
| 効果音・BGM | Ableton Live で30秒の確認用 MP4 を時刻0に配置し、48 kHzの WAV ミックスを映像と合わせられます。UE 内で確認する場合は WAV をインポートし、Sequencer の **+ Track → Audio** で Sound Wave を並べます。エンディングのシーケンスは全編の23.7秒をローカル0秒として扱います。 | 動画と別に書き出したミックスを編集ソフトか FFmpeg で映像に合わせます。 |

Director の設定を変えたら、[カメラキーを更新](#director-を調整してカメラキーを更新する)できます。初期のレベルとシーケンスを組む `setup_sprout_v5.py` と `setup_sprout_v5_end.py` は制作時の生成スクリプトです。実行すると既存シーケンスや MRQ プリセットを作り直し、条件によってレベルも作り直します。

### Director を調整してカメラキーを更新する

1. `L_Sprout_v5` と `LS_Sprout_v5` を開き、再生を停止します。Outliner の `SPROUT_v5_Director` → Details で `Roll Speed` や `Cut 2 Distance` を変更します。`Use Preview Time` はオフにします。
2. UE の **ツール（Tools）→ SPROUT v5 カメラキーを更新** を選びます。メニューはプロジェクトを開くと自動で追加されます。既に起動中なら、出力ログの Cmd 欄で `py "C:/Users/shion/Desktop/PosterSprout/Content/Python/init_unreal.py"` を1回実行すると追加できます。
3. ビューポートのカメラカットをオンにし、Sequencerで再生します。更新コマンドがプレビュー補助も有効にします。速度と追従確認には10秒付近、構図の確認には開始直後と追従中を見比べます。仕上がりを採用するときにレベルとシーケンスを保存します。カメラキーの更新は UE の Undo で1操作として戻せます。Director の値は別操作として扱われます。

更新対象は本編のカメラの位置・向き、焦点距離、センサー縦オフセット、フォーカス距離、絞り、露出補正の自動生成キーです。本編で実際に評価される `TimelineSeconds` を使って `GetCameraPoseAt`、`GetFocusAt`、`GetLensAt` をサンプリングします。 `RollSpeed` を変えると、元のトラックを再生するだけでは地球の移動とカメラがずれます。

自動生成キーは配布時または直前のベイクの値・補間方式と照合します。同じトラックの中で値や補間を変えたキー、追加・削除したキーも手編集として残ります。焦点距離とセンサー縦オフセットは少数のキーで切替を作るため、手編集があるチャンネルは曲線全体を保持します。ロックしたセクションも保持されます。音声、追加トラック、追加セクション、TransformのScale、カメラカット、マーカー、シーケンス範囲は編集対象外です。手編集したキー周辺も含め、更新後のつながりを再生して確認できます。

再ベイクは対応する本編シーケンスとその複製で使えます。複製ではレベルに対するカメラとDirectorのバインディングが必要です。生成キーの照合情報はシーケンスのエディタ用メタデータに記録されます。履歴をさらにさかのぼった場合など、照合できないキーは保持します。 `PosterCutTime` や `TotalDuration` を変える場合は、Camera Cuts、マーカー、編集・書き出し範囲も意図に合わせて調整します。エンディングは別マップと別カメラで制作します。

### Drift試作を調整する

起動中のUEが古いDLLを読み込んでいる場合は、保存してプロジェクトを開き直すと新しいDrift設定が出ます。

`Content/Sprout/V5/Drift` の **`L_Sprout_v5_Drift_Flyby`** と **`LS_Sprout_v5_Drift_Flyby`** を開きます。以前のDriftは `L_Sprout_v5_Drift` と `LS_Sprout_v5_Drift`、元のv5は `L_Sprout_v5` と `LS_Sprout_v5` です。Flybyでも **ツール → SPROUT v5 カメラキーを更新** でカメラとピントを再計算し、Sequencerで再生できます。

| 調整内容 | 操作場所 |
|---|---|
| 生える物の候補 | 本編のDirector → **Drift → 生える物の候補**。元から `Poster Items` に入っているメッシュを選びます。空なら元の候補全体を使います。通常の芽と余白を埋める物に適用します。 |
| そばを通る一箇所 | 同じDirectorの **カメラがそばを通る物** と **そばを通る時刻（秒）**。`Poster Items` から指定した物を経路の一区間に配置し、時刻に合わせて姿を現します。 |
| カメラの通り道 | **ツール → Drift・カメラ調整**。横方向、カメラを下げる高さ、通過区間の長さを日本語で編集できます。OKで生成キーを更新します。地球と並走する経路を保ちながら、選んだ物へ一時的に視線とピントを移します。 |
| 地球のゴロン | Directorの **地球のゴロンの間隔（秒）** と **ゴロンの強弱**。転がる1周期の前半と後半で速度が切り替わり、見かけの形や接地位置を保ったまま、進んだ距離で回転します。 |
| 本編の落下物 | Directorの **本編の落下物** で、沈む速さ・横に流される幅・回転の速さの最小と最大を設定します。個体ごとに値を引き、下へ沈むにつれて横の移動が収まります。 |
| ポスターの落下物 | `L_Sprout_v5_End_Drift` の `PosterRainManager` → **Drift → ポスターの落下物**。同じ形式の範囲を別々に設定し、浮いていた物が地面の所定位置・向きに収まります。 |

Flybyを書き出す場合は、本編を `L_Sprout_v5_Drift_Flyby` / `LS_Sprout_v5_Drift_Flyby`、エンディングを `L_Sprout_v5_End_Drift` / `LS_Sprout_v5_End_Drift` に置き換えます。MRQプリセットと範囲は本編0〜710フレーム、エンディング0〜188フレームの組み合わせです。

### 確認用と本番用の書き出し

**ウィンドウ → シネマティクス → Movie Render Queue** で、次の2ジョブを作ります。

| ジョブ | Map / Sequence | 確認用（540×960 JPG） | 本番用（1080×1920 PNG） | 30秒版の出力範囲 |
|---|---|---|---|---|
| 本編 | `L_Sprout_v5` / `LS_Sprout_v5` | `MRQ_Sprout_v5_Draft` | `MRQ_Sprout_v5_Frames` | Custom Start **0**、Custom End **711** |
| エンディング | `L_Sprout_v5_End` / `LS_Sprout_v5_End` | `MRQ_Sprout_v5_End_Draft` | `MRQ_Sprout_v5_End_Frames` | ローカル **0–188**（全範囲、または Custom End **189**） |

Custom End はそのコマを含まない設定です。保存済みプリセットの Output Directory は制作者のPCのパスなので、各ジョブの Output で `Saved/SproutRenders/Main` と `Saved/SproutRenders/End` など、このPC上の別フォルダに変更します。フレーム間引きは1、フレームレートは30 fpsとし、既存のウォームアップ設定を使って **Render (Local)** を実行します。書き出した本編711枚とエンディング189枚を、編集ソフトでこの順に30 fpsでつなぐとちょうど30秒になります。本編側の「Main visual」マーカーは24.1秒ですが、現行 draft 10 の継ぎ目は白画面の **23.7秒（711フレーム目）** です。

FFmpegでつなぐ場合は、MRQ の各ジョブで File Name Format を `{frame_number}`、連番を4桁・0始まりにした上で、プロジェクトルートのターミナルで実行します。本番では入力の拡張子を `png` に置き換えます。

```powershell
ffmpeg -framerate 30 -i "Saved/SproutRenders/Main/%04d.jpeg" -framerate 30 -i "Saved/SproutRenders/End/%04d.jpeg" -filter_complex "[0:v][1:v]concat=n=2:v=1:a=0,format=yuv420p[v]" -map "[v]" -c:v libx264 -crf 18 -movflags +faststart "Saved/SproutRenders/SPROUT_v5_30s.mp4"
```

Ableton Live で時刻0から30秒のステレオミックスを `Mix.wav` として書き出したら、映像を再圧縮せずに音を付けられます。

```powershell
ffmpeg -i "Saved/SproutRenders/SPROUT_v5_30s.mp4" -i "Mix.wav" -map 0:v:0 -map 1:a:0 -c:v copy -c:a aac -b:a 320k -ar 48000 -t 30 -movflags +faststart "Saved/SproutRenders/SPROUT_v5_with_audio.mp4"
```

Web版は `Web/js` と `Web/assets_web` を使う独立した Three.js 作品です。Web側にも同じ絵作りを反映する場合は、Web側の編集や `Web/tools/export_glb.py` による素材の再出力を別途行います。

### SPROUT v5 Director の全パラメータ

表の名前は `SproutRoll.h` のプロパティ名です。Details では単語の間に空白が入り、`b` で始まるチェック項目は先頭の `b` が省かれます。距離と位置は UE のワールド単位（cm）、カメラの焦点距離とセンサーのオフセットは mm です。時刻はDirectorが受け取る秒数です。

- **プレビュー** は Details 変更後にそのまま確認できます。時刻の編集中は姿勢だけが更新され、それ以外の変更では Director が計画を再計算します。必要に応じて `Rebuild Plan` を実行します。
- **カメラ更新** は、プレビューに加えて **ツール → SPROUT v5 カメラキーを更新** を実行します。特定のパラメータがカメラの一部にだけ影響する場合も、コマンドは同じです。
- **MRQ** は、その効果をゲームワールドで確認する項目です。 **条件付き** は、表にある入力や素材と組み合わせたときに効きます。

#### 1. 時間

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `TimelineSeconds` | 秒 | Sequencer が駆動する全編時刻。通常は Sequencer のキーで管理。 | プレビュー。時間キーを編集した場合はカメラ更新 |
| `TotalDuration` | 秒 | 評価上限、地球の経路長、終盤の空の物の到着、ポスターカメラの寄りに使用。 | カメラ更新。SequencerとMRQの尺も調整 |
| `FollowStart` | 秒 | 固定寄りの導入から追従へ切り替わり始める時刻。絞りと一部の芽の配置にも影響。 | カメラ更新 |
| `Cut2Time` | 秒 | 追従への移行終点。経路のS字開始、雨の開始下限、絞りにも影響。 | カメラ更新 |
| `bUsePreviewTime` | オン／オフ | エディタ内で `TimelineSeconds` より `PreviewTime` を優先。 | 静止確認用。通常再生時はオフ |
| `PreviewTime` | 秒 | `Use Preview Time` がオンの時のDirectorの時刻。カメラの再生ヘッドは別途合わせる。 | プレビュー |
| `RandomSeed` | 整数 | 芽・雨・余白などの配置、種類、揺れの乱数。地球の基本軌道は同じ。 | プレビュー |

#### 2. 地球

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `EarthItem` | 物の構造体 | 地球のメッシュ、変換、素材。メッシュの寸法やScaleが転がる地球の半径と構図に影響。転がりの出発位置はポスターの構図と `PosterItems` から求め、構造体の位置は最終画面に使用。 | 寸法・Scale変更はカメラ更新 |
| `EarthSoftMaterial` | マテリアル参照 | 転がる地球の柔らかい変形に使う素材。対応する素材パラメータが必要。 | プレビュー |
| `EarthPopTime` | 秒 | 地球が現れる時刻。登場時の小さな跳ねの基準。 | プレビュー |
| `RollStart` | 秒 | 転がりを始める時刻。距離計算とカメラの導入に使用。 | カメラ更新 |
| `RollSpeed` | cm/s | 加速後に近づく転がり速度。経路の距離、虹、芽や雨の分布、追従カメラが連動。 | カメラ更新 |
| `PathWiggleDeg` | 度 | S字に重ねる小さなくねりの最大角。0では下の2項目の見た目への効果はゼロ。 | カメラ更新 |
| `PathWiggleCm` | cm | 小さなくねりの一周期の長さ。最小100 cmとして評価。 | 条件付き・カメラ更新 |
| `PathZigzag` | 無次元 | くねりの波形。大きいほど直線と曲がり角がはっきりする。 | 条件付き・カメラ更新 |
| `PathSDeg` | 度 | 大きいS字の最大角。負なら反対側に曲がる。`Cut2Time` と `WhiteFadeStart` に対応する距離で展開。 | カメラ更新 |
| `Bounces` | Xは秒、Yはcm | 各バウンド列の開始時刻と初回の高さ。空配列では明示的な跳ねを追加しない。カメラの追従点は跳ねの高さを除いた位置。 | プレビュー |
| `BounceGravity` | cm/s² | 明示的なバウンドの滞空時間と着地時の変形を決める加速度。 | 条件付き・プレビュー |
| `BounceKeep` | 比率 | 次の跳ねに残る高さの割合。0.1〜0.95に制限。 | 条件付き・プレビュー |
| `BounceMin` | cm | バウンドを打ち切る高さ。内部の下限は2 cm。 | 条件付き・プレビュー |
| `SoftSquash` | 無次元 | 地球が着地したときのつぶれ量。柔らかい地球素材に依存。 | プレビュー |
| `SoftStretch` | 無次元 | 地球が空中で縦に伸びる量。柔らかい地球素材に依存。 | プレビュー |
| `GroundZ` | cm | 見えない床の高さ。地球の中心、雨や芽の接地、虹、カメラの基準。 | カメラ更新 |

項目の中で使われる `FSproutRollItem` の内訳は次の通りです。

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `Mesh` | Static Mesh参照 | 形と境界サイズ。地球では半径、芽や雨では候補や寸法にも使う。 | 対象の行に従う |
| `Transform` | Translationはcm、Rotationは度、Scaleは倍率 | 元の配置とサイズ。芽や雨の実際の配置はDirectorが計算。 | 対象の行に従う |
| `Materials` | マテリアル参照配列 | メッシュのスロット順の上書き。動的変形では `JellyMaterialMap` なども参照。 | プレビュー |

#### 3. 虹の帯

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `TrailColors` | リニアRGBA配列 | 帯の線の色と本数。全幅が変わると帯のふちを基準とする床の配置にも影響。 | プレビュー |
| `StripeWidth` | cm | 各色線の幅。全幅と芽の配置の基準にも使用。 | プレビュー |
| `StripeGap` | cm | 色線間のすき間。全幅と芽の配置の基準にも使用。 | プレビュー |
| `TrailMaterial` | マテリアル参照 | 帯の素材。色、明るさ、彩度、フェードに対応する素材パラメータが必要。 | プレビュー |
| `TrailBrightness` | 倍率 | 帯の明るさ。1は素材への標準倍率。 | プレビュー |
| `TrailSaturation` | 倍率 | 帯の色の鮮やかさ。1は素材への標準倍率。 | プレビュー |
| `TrailFadeCm` | cm | 帯の始点側が溶けていく距離。 | プレビュー |

#### 4. 這い出す物

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `PosterItems` | 物の配列 | 芽・余白に置く物の候補と最終画面の床の配置。座標や構成を変えると地球の出発点・最終画面フォーカスの基準にも影響。 | 座標・構成変更はカメラ更新 |
| `SproutSpacing` | cm | 帯に沿って芽を配置する基本間隔。 | プレビュー |
| `SproutSpread` | cm | 帯の周囲で芽を配置する横方向の範囲。 | プレビュー |
| `FillMax` | 個 | 余白を埋める物の生成上限。 | プレビュー |
| `FillMaxSize` | cm | 余白を埋める物の最大寸法。候補の元サイズと倍率を参照。 | プレビュー |
| `FillStart` | 秒 | 余白を埋め始める時刻。白フェードまでの後半に配置。 | プレビュー |
| `FillBandReach` | cm | 余白を埋める物を帯のふちから何cmまでに寄せるか。0以下では帯に寄せる条件を使わない。 | プレビュー |
| `PaleMeshes` | Static Mesh参照配列 | 淡色メッシュの除外リスト。芽、雨、余白の生成候補に使用。最終画面の元配置は別。 | プレビュー |
| `SproutScale` | 倍率 | 這い出す物の基本サイズ。余白側の寸法計算にも使用。 | プレビュー |
| `GrassScale` | 倍率 | 草・茎・蔦の候補に追加で掛けるサイズ倍率。 | プレビュー |
| `GrassShare` | 0〜1 | 草系とその他の両方が候補にある場合の草系の選択確率。 | プレビュー |
| `SproutSpacingRamp` | X、Yとも倍率 | 経路の序盤から終盤に向けて基本間隔に掛ける倍率。Xが序盤、Yが終盤。 | プレビュー |
| `SproutDelay` | 秒 | 地球が通過してから芽が出るまでの基本遅れ。 | プレビュー |
| `EmergeSeconds` | 秒 | 芽がせり上がる時間。つぼみの開き始めにも影響。 | プレビュー |
| `BudOpenSeconds` | 秒 | つぼみが開く時間。対応する素材の `BloomOpen` に使用。 | 条件付き・プレビュー |
| `BudCurl` | 無次元 | 対応する芽の素材に渡す巻き込みの強さ。 | 条件付き・プレビュー |
| `SproutOvershoot` | 比率 | 出現直後に基準サイズを超えて伸びる量。 | プレビュー |
| `SproutSquash` | 比率 | 出現後に弾んで落ち着くときのつぶれ量。 | プレビュー |
| `SproutJelly` | 無次元 | 対応素材でのゼリー揺れの初期振幅。時間とともに減衰。 | 条件付き・プレビュー |
| `WriggleDeg` | 度 | 出現中の傾きの振幅。 | プレビュー |

#### 5. 物の雨

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `SkyItems` | 物の配列 | 雨・手前・レンズ横切りの候補、最終画面で上から戻る物の元位置。 | プレビュー |
| `RainCount` | 個 | 地面に降って弾ける雨の個数。 | プレビュー |
| `NearCount` | 個 | レンズに近く、接地せず落ちる物の個数。Detailsでは「5. 雨」。 | プレビュー |
| `RainPopDelay` | 秒 | 雨の接地から弾け始めるまでの基準時間。各物に乱数倍率。 | プレビュー |
| `RainStart` | 秒 | 雨が始まる基準時刻。地面に降る雨は `Cut2Time` 以降、手前の物もこの値を参照。 | プレビュー |
| `RainSettle` | 秒 | 接地直前に減速する時間。 | プレビュー |
| `SporeSystem` | Niagara System参照 | 雨が弾けたときの粒。候補と対応するシステムが必要。 | 条件付き・プレビュー、出力でも確認 |
| `MainColors` | Static Mesh → リニアRGBA | 雨が弾けた粒の色の割り当て。未登録の色は白。 | 条件付き・プレビュー |
| `RainSpeed` | X、Yともcm/s | 地面に降る雨の速度の下限と上限。高さは着地までの残り時間と減速から求める。 | プレビュー |
| `CrossTime` | 秒 | レンズ前を横切る物の開始時刻。ワイプとピント送りも連動。 | カメラ更新 |
| `CrossSeconds` | 秒 | 横切りにかかる時間。ワイプにも使用。ピント送り幅は別に固定。 | プレビュー |
| `CrossDistance` | cm | 横切る物のレンズ前距離。ワイプの大きさとピントの行き先に使用。 | カメラ更新 |
| `CrossSize` | cm | 横切る物の大きさ。ワイプの仕切り位置にも影響。 | プレビュー |
| `SkyFallSpeed` | cm/s | 本編内の最終画面で空の物が元の位置に戻る速度の基準。実際のエンディングの雨は別の `PosterRainManager`。 | プレビュー |

#### 6. カメラ

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `Cut1YawOffset` | 度 | 導入の左右角度。 `LightYaw` に加算し、地球が転がり始める向きにも使用。 | カメラ更新 |
| `LightYaw` | 度 | ライト方向を表す値。導入と追従の配置、経路、芽の配置に使用。実際のライト回転とは別の値。 | カメラ更新 |
| `Cut1Distance` | cm | 導入の地球との距離。 `Cut2Time` に向け、導入側の距離が50 cm近づく。 | カメラ更新 |
| `Cut1Pitch` | 度 | 導入の見下ろし角。正で下向きになる。 | カメラ更新 |
| `Cut2Distance` | cm | 追従時の地球との基準距離。白フェードに向かって120 cm広がる。 | カメラ更新 |
| `Cut2Pitch` | 度 | 追従時の見下ろし角。 | カメラ更新 |
| `Cut2SideDeg` | 度 | **未使用。** 追従の左右方向は経路の進行方向とライト方向を0.55対0.45で合成。現行コード・セットアップに参照箇所なし。 | 変更しても反映なし |
| `PosterCamLocation` | XYZともcm | 本編内のポスターカメラの基準位置。床の配置から地球の出発点を見積もるときにも使用。 | カメラ更新 |
| `PosterCamRotation` | Pitch・Yaw・Rollは度 | ポスターカメラの向き。 `Yaw` は地球の出発点の計算にも使用。 | カメラ更新 |
| `PosterFocal` | mm | ポスター画面の焦点距離。前半はコードで30 mm。オーバーレイにも使用。 | カメラ更新 |
| `PosterSensorOffset` | mm | ポスター画面のセンサー縦オフセット。オーバーレイの位置にも使用。 | カメラ更新 |

#### 7. 白・ロゴ・タイトル

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `WhiteFadeStart` | 秒 | 白へのフェード開始。経路S字、雨と芽の時間上限、追従距離の変化にも使用。 | カメラ更新 |
| `WhiteFadeEnd` | 秒 | 白フェード完了。ワイプと雨の粒の終了にも使用。 | プレビュー |
| `LogoStartTime` | 秒 | 白画面のロゴを出し始める時刻。 | プレビュー |
| `PosterCutTime` | 秒 | ポスター画面、タイトル、最終レンズへの切替。ロゴのフェードアウトの終点。 | カメラ更新と Camera Cuts・書き出しの継ぎ目確認 |
| `WhiteOutStart` | 秒 | 白から画面を見せ始める時刻。 | プレビュー |
| `WhiteOutSeconds` | 秒 | 白から画面が完全に見えるまでの時間。 | プレビュー |
| `WhiteBrightness` | 無次元 | 白オーバーレイとワイプの発光強度。フェード時のアルファ計算にも使用。 | プレビュー、露出はMRQでも確認 |
| `LogoText` | 文字列 | 画像ロゴが使えない場合の表示文字。Text Renderを使用。 | 条件付き・プレビュー |
| `LogoColor` | リニアRGBA | 代替テキストの色。画像ロゴが有効な場合は使わない。 | 条件付き・プレビュー |
| `LogoTexture` | Texture2D参照 | ロゴ画像。設定済みで画像プレーンが作れる場合に優先。 | プレビュー |
| `LogoWidth` | 画面幅の比率 | ロゴの表示幅。画像の縦横比を保持。 | プレビュー |
| `LogoFadeIn` | 秒 | ロゴが現れる時間。 | プレビュー |
| `LogoFadeOut` | 秒 | ポスター切替の何秒前からロゴを消すか。 | プレビュー |
| `TitleFadeIn` | 秒 | ポスター切替からタイトルが完全に現れるまでの時間。 | プレビュー |
| `TitleTexture` | Texture2D参照 | 最終画面のタイトル画像。 | プレビュー |
| `TitleBrightness` | 倍率 | タイトルと画像ロゴに共通の明るさ。 | プレビュー |
| `TitleWidth` | 画面幅の比率 | タイトルの横幅。画像の縦横比を保持。 | プレビュー |
| `TitleY` | 画面高さの比率 | タイトル中心の縦位置。上端が0、下端が1。 | プレビュー |
| `RainbowFloor` | 物の構造体 | ポスター画面に置く虹の床のメッシュ、配置、素材。前半に生成する帯とは別。 | プレビュー |
| `OverlayCamera` | Cine Camera Actor参照 | 白・ロゴ・タイトルを付けるカメラ。色補正の適用先で、再ベイク時にカメラを識別する参照でもある。 | カメラ交換時はSequencerのバインディングも確認 |
| `TextMaterial` | マテリアル参照 | ロゴ代替文字の素材。 `TextColor` と `TextOpacity` を受ける。 | 条件付き・プレビュー |
| `OverlayMaterial` | マテリアル参照 | 白、ワイプ、画像ロゴ、タイトルの素材。 `Tint`、`LogoOpacity` などに対応が必要。 | プレビュー |

#### 8. 見た目

| 項目 | 単位 | 役割・依存関係 | 変更後 |
|---|---|---|---|
| `JellyMaterialMap` | 元マテリアル → 変形対応マテリアル | 物の素材を動的変形できる素材に置き換える対応表。 | プレビュー |
| `VoidMaterial` | マテリアル参照 | 背景の大きな面に使う素材。 | プレビュー |
| `bColorGrade`（色味をととのえる） | オン／オフ | Director側の彩度、ガンマ、暗部補正、色数の処理を有効化。 `PostProcessSource` がある場合はコピー側を使用。 | プレビュー、色数はMRQ |
| `GradeSaturation`（鮮やかさ） | 倍率 | 彩度。1で標準。 `bColorGrade` が有効なときに適用。 | プレビュー |
| `GradeDensity`（色の濃さ） | 無次元 | 色補正のガンマに逆数を適用。入力は0.5〜1.5に制限。 | プレビュー |
| `ColorUnifyStrength`（色数をまとめる強さ） | 0〜1 | 色をまとめるポストプロセスの強さ。素材、色補正オン、ゲームワールドが条件。 | 条件付き・MRQ |
| `ColorUnifyCount`（まとめる色の数） | 整数 | 色をまとめる素材に渡す数。2〜24に制限。 | 条件付き・MRQ |
| `BlackLift`（黒の浮かせ） | 無次元 | 暗部に色を加えて黒を浮かせる量。0〜0.15に制限。 | プレビュー |
| `BlackTint`（黒の色） | リニアRGBA | `BlackLift` で暗部に加える色。実装はRGBを使用。 | プレビュー |
| `ColorUnifyMaterial` | ポストプロセスマテリアル参照 | 色数をまとめる処理。 `Strength` と `Count` を受ける。 | 条件付き・MRQ |
| `PostProcessSource` | Cine Camera Actor参照 | エンディングで参照カメラのポストプロセス、絞り、フォーカスをコピー。本編では空で運用。 | エンディングはMRQ |

リファレンスの根拠は [Directorの宣言](Source/MyProject4/SproutRoll.h)、[評価処理](Source/MyProject4/SproutRoll.cpp)、[本編セットアップ](Tools/Sprout/setup_sprout_v5.py)、[エンディングセットアップ](Tools/Sprout/setup_sprout_v5_end.py) です。

## Web 版をすぐ見るには

`Web/start_local.bat` をダブルクリックして、ブラウザで http://127.0.0.1:8765/ を開きます（Python が必要です）。
公開用には `Web/` の中の `index.html`、`style.css`、`js/`、`assets_web/` の 4 つをアップロードします。

## 入っていないもの

- `Web/assets/`（Web 用に軽くする前の書き出しデータ）：Unreal から `Web/tools/export_glb.py` で作り直せます。
- 動画のプレビュー連番画像、ポスターの EXR・PSD：書き出し直せるので入れていません。
- `Saved/`、`Intermediate/`、`Binaries/`、`DerivedDataCache/`：Unreal が自動で作るフォルダです。
