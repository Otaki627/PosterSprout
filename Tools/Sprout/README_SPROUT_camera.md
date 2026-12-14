# SPROUT v5 カメラワーク（2026-12-13 追加）

SPROUT の 30 秒映像（`/Game/Sprout/V5`）のうち、地球が転がって虹の道と物が生えていく部分（0〜約 21.4 秒）のカメラワークを、11 種類のモードと 4 種類の複合シーケンスから選べるようにしました。

元のカメラ（`LS_Sprout_v5`）はそのまま残っています。何も選ばなければ、今までとまったく同じ映像になります。

**2026-12-13 追加**：すれ違って振り返るカメラ「13 Arc Pass-Through」（プリセット A〜D）と、羽や花びらのように舞い降りる落ち方「FeatherFlutter」。9 章を見てください。

## 1. 何が変わったか

| 場所 | 内容 |
|---|---|
| `Source/MyProject4/SproutRollCamera.cpp`（新規） | カメラワークの計算、切り替えのつなぎ、プレイ中のキー操作、画面の表示 |
| `Source/MyProject4/SproutRoll.h` / `.cpp` | Details に「SPROUT v5\|9. カメラワーク」を追加。元のカメラの計算は `CameraPoseOriginal` という名前で残し、物の置き場所はいつもこの元のカメラで決めます |
| `Tools/Sprout/setup_sprout_v5_cameras.py`（新規） | パターンごとのシーケンスと確認用の書き出し設定を作るスクリプト |
| `/Game/Sprout/V5/Camera/`（新規） | `LS_Sprout_v5_Cam00_Original` 〜 `Cam10_VerticalWave`、`LS_Sprout_v5_SeqA_Cinematic` 〜 `SeqD_Dynamic`、`MRQ_Sprout_v5_CamDraft` |

変えていないもの：
- 地球のモデル・転がり方・道
- 虹の帯
- 生える物・降る物（置き場所も時刻も同じ）
- ライト・背景・色味
- 白への切り替え（20.3 秒にレンズの前を落ちる物 → 21.35 秒で真っ白）
- ロゴ・タイトル・最後のポスター（終わりの場面のレベル `L_Sprout_v5_End` はさわっていません）
- 30 秒の長さ

## 2. 仕組み

- カメラは今までと同じく、地球の位置・進む向き・速さ・道の曲がり・地球の大きさ・時刻・モードから毎フレーム計算します。それをシーケンスに書き込みます。
  - エディタで見る絵と Movie Render Queue で書き出す絵は同じになります。フレームレートにも左右されません。
- 地球のメッシュの回転にはついていきません。向きは「道の進む向き」から決めます。止まっている時は、最後に進んでいた向きを使います。
- カメラの場所と見る点は別々に計算します。
- モードからモードへは、地球のまわりを回るように滑らかにつなぎます（`TransitionDuration` 秒、区間の境目の前後に半分ずつ）。瞬間移動や急な反転はしません。
- カメラが地球・生えた物・降ってくる物・床にめり込みそうな時は、そっと外へ押し出します（`EnableCameraCollision`）。
- 物の置き場所は元のカメラで決めたままです。どのカメラワークでも、出てくる物・場所・時刻は同じです。
  - ただし「画面の白い余白を埋める物」は元のカメラの画面に合わせて置いてあります。なので、00 Original 以外のカメラワークでは出さないようにしました（`bHideFillWithCameraWork`、「4. 這い出す物」。オフにすると出ます）。
- レンズのすぐ前を落ちる物（ボケた物と、白に切り替える物）は、使っているカメラについていきます。
- 元からある白いもや（9 m 先から濃くなる）は変えていません。遠くから撮ると全体が白っぽくなるので、どのモードも見る物から約 10.5 m 以内にして、広く見せたい時は焦点距離を短く（24〜28 mm）しています。

## 3. カメラワークの種類

「1 つだけ」のシーケンスは、0〜3 秒が元のカメラ、3〜19 秒がそのモード、19 秒から元のカメラ（白への切り替え）です。07 Front Approach だけは白になるまで続きます。秒数は `SingleModeStart` / `SingleModeEnd` で変えられます。

| 番号 | 名前 | 動き |
|---|---|---|
| 00 | Original | 今のカメラ。変更なし |
| 01 | Rear Follow | 斜め後ろから追従。地球は画面の中央より少し上、手前に虹の道が広がる。向きは少し遅れて曲がる |
| 02 | Side Tracking | 横から低く並走。進む先に余白を空ける（地球は来た側に寄る） |
| 03 | Fixed Observation | カメラは止まったまま、地球が画面を横切って道を残していく。約 4.5 秒ごとに次の場所へすべるように移る。地球が画面の外へ出てもよい |
| 04 | Orbit | 横から背中側へ回り込む（`OrbitAngle` 度）。加速・減速あり。道が曲がるとカメラの基準の向きも一緒に回る |
| 05 | World Reveal | 上がりながら真下に近い向きへ。それまでの虹の道全体と物を見せる |
| 06 | Foreground Flythrough | 低く、物のすぐそばを通りながら追従。少し左右にゆれる。手前の物が横切る |
| 07 | Front Approach | 地球の先回りをして後ろに下がる。下がる速さがだんだん落ち、地球が近づいて大きくなる。画面いっぱいにはせず、白への切り替えは今の落ちる物で行う |
| 08 | Delayed Follow | わざと遅れて、地球が画面の端へ離れていく。その後、加速して追いつき、滑らかに止まる |
| 09 | Trail Focus | 見る点が虹の道を戻ってＳ字の曲がりを見せ、また地球へ戻る。カメラも道に沿って動く |
| 10 | Vertical Wave | ワンカットで、高い俯瞰 → 近づきながら下がる → 低く並走 → 上がって広く → また近づく |
| 11 | High Follow | 高い位置から追従（Sequence B 用） |
| 12 | Approach | 地球へゆっくり再接近して、元のカメラにつながる（Sequence B・C 用） |

## 4. 複合シーケンス

秒数は仮です。Details の「複合シーケンス」で区間の開始秒とモードを変えられます。

| シーケンス | 区間 |
|---|---|
| A Cinematic | 0 元 → 3 Rear Follow → 6 Side Tracking → 10 Orbit → 13 World Reveal → 16 Foreground Flythrough → 19 Front Approach（そのまま白へ） |
| B Graphic | 0 元 → 3 High Follow → 7 Fixed Observation → 10 Trail Focus → 14 World Reveal → 17 Approach → 19 元 |
| C Organic | 0 元 → 3 Delayed Follow → 8 Vertical Wave → 13 Orbit → 16 Approach → 19 元 |
| D Dynamic | 0 元 → 3 Rear Follow → 6 Side Tracking → 9 Delayed Follow（12 秒ごろから加速して追いつく）→ 15 Foreground Flythrough → 19 Front Approach |

指示書では「22〜30 秒：タイトル・ポスター」となっていました。実際の映像では 20.3 秒に物がレンズの前を落ち、21.35 秒で真っ白になり、その後ロゴとポスターに移ります。なので、どのシーケンスも 19 秒からは白への切り替えにつなぐ動きにしてあります。

## 5. 値の変え方

レベル `L_Sprout_v5` の `SPROUT_v5_Director` を選び、Details の「SPROUT v5|9. カメラワーク」を開きます。

| 値 | 内容 |
|---|---|
| Camera Mode / Camera Sequence | プレイ中に R キーで最初から再生する時のカメラワーク（シーケンスが「なし」の時は Camera Mode の 1 つだけ）。元の `LS_Sprout_v5` やエディタの表示には効きません（いつも元のカメラ） |
| Single Mode Start / End | 1 つだけの時に、そのモードを使う時間 |
| Transition Duration | 切り替えにかける秒数 |
| Position Smooth Speed / Rotation Smooth Speed | 地球の位置・向きへの追いつき方（大きいほどすぐ追いつく） |
| Enable Camera Collision | めり込み防止 |
| Enable Depth Of Field | ぼけ。最初はオフ（00 Original はいつも今まで通りのぼけ） |
| Enable Camera Shake / Shake Amount | 手持ちのようなゆれ。最初はオフ |
| b Distances In Earth Radii | 距離・高さを「地球の半径の何倍か」で数える |
| 各モードの調整（Cam01〜Cam12） | モードごとの距離・高さ・見下ろす角度・水平の角度・傾き・焦点距離・遅れ・先読み・見る点のずらし・回り込み角度と秒数・地球の画面内の位置と大きさ・画面外を許すか など |

各モードの値の意味：
- **CameraDistance**：地球（見る点）からの距離
- **CameraHeight**：カメラの高さに足す量
- **CameraPitch**：見下ろす角度（-90 = 真上から、0 = 水平）
- **CameraYawOffset**：進行方向に対する水平の角度（0 = 真後ろ、90 = 真横、180 = 正面）。ライトの当たる明るい側へ自動で向けます
- **CameraRoll**：カメラの傾き
- **FocalLength**：焦点距離（mm）
- **FollowLag**：追従の遅れ（秒）
- **LookAheadDistance**：進行方向へ先を見る距離
- **LookAtOffset**：見る点のずらし
- **OrbitAngle / OrbitDuration**：回り込む角度と秒数
- **CycleSeconds**：1 回の動きの秒数（固定する秒数、遅れて追いつくまで、波 1 回など。0 = その区間ぜんぶ）
- **EndDistance / EndPitch**：動きの終わりの距離と角度（World Reveal・Front Approach・Approach。Vertical Wave では一番低い時の角度）
- **TrailDistance**：Trail Focus で道をどこまで戻って見るか
- **WeaveDeg**：Foreground Flythrough の左右のゆれ
- **TargetScreenPosition**：地球を画面のどこに置くか（-1〜1）
- **TargetScreenSize**：地球の大きさ（画面の高さに対する直径の割合。0 なら距離で決める）
- **AllowOffscreen**：地球が画面の外へ出てもよいか

### 変えた値をシーケンスに入れる

**プレイ中のキー**（次の 6 章）では、変えた値がすぐに使われます。

シーケンスと書き出しに入れるには、エディタを閉じてから、PowerShell でこのコマンドを動かします（1〜2 分）。

```powershell
& "C:\Program Files\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Users\Otaki445\Documents\Unreal Projects\MyProject4\PosterSprout.uproject" -run=pythonscript -script="C:\Users\Otaki445\Documents\Unreal Projects\MyProject4\Tools\Sprout\setup_sprout_v5_cameras.py" -unattended -nullrhi
```

`/Game/Sprout/V5/Camera` の 27 本のシーケンス（9 章の 9 本と 10 章の 3 本を含む）が作り直されます。

Details で変えた値は、レベルを保存しておかないとこのスクリプトに伝わりません。

## 6. プレイ中に見比べる（キー操作）

`L_Sprout_v5` を開いて「プレイ」（PIE）を押し、ゲーム画面をクリックしてから次のキーを押します。

| キー | 内容 |
|---|---|
| 0〜9 | 00 Original 〜 09 Trail Focus を最初から再生 |
| V | 10 Vertical Wave |
| A〜D | 複合シーケンス A〜D（F1〜F4 は Unreal が表示の切り替えに使っているので避けました） |
| Y・U・I・O | 13 Arc Pass-Through のプリセット A・B・C・D |
| J・K・L | 14 Reference Flight の Soft・Dynamic・Organic |
| F | 落ち方を切り替えて（元の落ち方 → FeatherFlutter → なし → 元の落ち方）最初から |
| G | 13 Arc の時の地球の進み方を切り替えて（緩急あり ⇔ 緩急なし）最初から |
| R | 今の設定で最初から |
| P | 一時停止・再開（最初に押した時は、その場面・そのカメラのまま止まります） |
| H | 画面の文字の表示・非表示 |

画面の左上に、次の情報が出ます。
- 時刻
- 今のモード
- シーケンス
- カメラの高さ
- 地球までの距離
- 焦点距離
- Pitch / Yaw / Roll
- 見ている物
- 切り替え中かどうか

この表示は、書き出した映像には映りません。キーを押すまでは何も変わりません。Movie Render Queue で書き出している間は、キーを押しても何も起きません（書き出しに影響しません）。

キーは Details の `bPreviewKeys` で止められます。

## 7. 書き出し（Movie Render Queue）

- **確認用の動画**：`Desktop\Poster\Video\SPROUT\v5\Camera\SPROUT_v5_camera_<名前>.mp4`
  - `MRQ_Sprout_v5_CamDraft` で書き出すと、`Camera\_render` に `SPROUT_v5_<シーケンス名>.0000.jpeg` 〜 `.0710.jpeg` ができます。コマンドラインから書き出すとシーケンス名が空になり、次の書き出しで上書きされるので、1 本ずつ書き出して取り出してください
  - 540×960、30 fps、900 コマ
  - 0〜23.7 秒はそのカメラワーク、その後は確認用その10と同じ終わりの場面
- **本番の画質で書き出す**：
  1. Movie Render Queue に `/Game/Sprout/V5/Camera/LS_Sprout_v5_<名前>` を入れます。
  2. 設定は `/Game/Sprout/V5/MRQ_Sprout_v5_Frames` を使います。レベルは `L_Sprout_v5` です。
  3. 23.7 秒から後は、今まで通り終わりの場面のレベル（`LS_Sprout_v5_End`）をつなぎます。

## 8. 気をつけること・まだのこと

- 白い余白を埋める物は、元のカメラの画面に合わせて置かれているので、00 Original 以外のカメラワークでは出しません（2026-12-13 から）。
  - それより前に書き出した 01〜10・A〜D の確認用動画には、まだ映っています。書き出し直すと消えます。
  - カメラを 1 つに決めた後で、そのカメラに合わせて置き直すことはできます。物の置き場所が変わるので、決まってから行うのが安全です。
- 白いもやがあるので、World Reveal でも 30 秒ぶんの道を全部くっきり一度に見せることはできません（遠くは白く溶けます）。もっと広く見せたい場合は、もやを弱める（ライティング・背景の変更になる）かどうかを決める必要があります。
- 被写界深度は最初オフです。00 Original だけは今まで通りぼけます。オンにすると、ほかのモードも同じぼけ方になります。
- 区間の秒数は仮です。音楽に合わせて Details で変えられます。
- 05 World Reveal は真上近くから見下ろすので、元のカメラに戻る時（17.75〜20.25 秒）に画面が 90 度ほどゆっくり回ります（2.5 秒かけて回すので、急には回りません）。
- プレイ中のキー操作は、ゲーム画面（-game）で 1・A・P・H を押して、モードの切り替え・一時停止・表示の非表示が動くことを確かめました。エディタの「プレイ」ボタン（PIE）でも同じ仕組みですが、そちらでは押していません。

## 9. 13 Arc Pass-Through と FeatherFlutter（2026-12-13 追加）

### 9-1. 13 Arc Pass-Through（すれ違って振り返り、見送る）

最初から白になるまで、1 カットで撮ります。

2026-12-13 の 2 回目の変更で、**13 Arc の時だけ地球を速く**し、指示書の秒数（1.8 秒ですれ違い）に合わせました。そのぶん、芽や虹の道が出るタイミングも早くなります。00 Original と、ほかのカメラワークの地球はいつもの速さのままです（音楽が合わせてあるため）。

| だいたいの時刻 | 動き |
|---|---|
| 0〜0.4 秒 | 低い位置（地面から 1.7 m）で、ほとんど止まったまま待つ。地球が 0.4 秒に転がり始める |
| 0.4〜1.8 秒 | 地球が画面の中央から左下手前へ勢いよく近づく |
| 約 1.8〜2 秒 | 地球がカメラの左のすぐ横を通る。画面の左の端まで来ると、カメラが首を振って地球を画面に残す（端が少し切れることはある） |
| ＋0.1〜0.25 秒 | 少しのタメ（遅れて気づく） |
| 約 2〜3.5 秒 | 左へ大きく振り返る。ゆっくり動き出し → 速く → ゆっくり止まる。上下の向きは少し遅れてついてくる |
| その後 | 追いかけずに見送る。勢いで少しだけ流れて止まり、ゆっくり上がって斜め上から見下ろす形へ。見る向きは地球に少し遅れてついていく |
| 約 8 秒〜 | 地球が画面の左上（横 0.28・縦 0.22 あたり）へ。焦点距離が少しずつ長くなる |

**地球の進み方（2 種類）**

| 進み方 | 動き | 白になる前（21 秒）の地球 |
|---|---|---|
| 緩急なし（Steady） | 最初は遠く（約 10 m 先）に小さく出て、すぐ速く（3.3 m/秒）なり、ずっと同じ速さ。カメラの横を通るのは 3.5 秒（`ArcSteadyPassTime`） | 約 47 m 先。小さく、もやで薄い |
| 緩急あり（Varied） | 勢いよく近づく（4.7 m/秒）→ カメラの横でぐっと遅く（約 1 m/秒）→ 振り返った後にまた速く → 奥でゆっくり止まりかける | 約 20 m 先 |

- 上の時刻の表は緩急ありのものです。緩急なしは、すれ違いから後がすべて約 1.7 秒遅くなります（すれ違い 3.5 秒、振り返り 3.6〜5 秒ごろ）。
- Details の `Arc Earth Pace` で選びます（プレイ中は G キー）。シーケンスでは `Earth Pace Key`（-1 = 上の設定、0 = 緩急なし、1 = 緩急あり）で決めます。
- 速さは `Earth Pace Steady` / `Earth Pace Varied` の点（X = 秒、Y = 速さ cm/秒）で変えられます。点と点の間はなめらかにつながります。すれ違いの時刻（ApproachDuration + PassDuration）を変えた時は、点も合わせてください。
- 見送るカメラの流れる速さは、地球のすれ違い後の平均の速さに合わせて自動で変わります（緩急なしの方が速く流れます）。

**地球が必ず映る**

- `bArcKeepEarthInFrame`（最初はオン）で、地球の中心がいつも画面の内側（`ArcEarthFrameLimit` = 端から 18% 内側まで）に来るようにしています。地球が端に近づくと、カメラがやわらかく首を振って追います。
- 端が少し切れるのはそのままです（すれ違いの時は地球がとても近いので、画面の半分以上を占めます）。
- 8 本すべて、0.3 秒から白になるまで 1 コマずつ（120 コマ/秒で）調べて、地球の中心が画面から出たコマは 0 でした。

画面の中の地球の通り道（左上が 0,0、右下が 1,1）：(0.65, 0.80) → (0.68, 0.55) → (0.48, 0.35) → (0.28, 0.22)。

プリセット：

| プリセット | キー | 感じ |
|---|---|---|
| A Soft Organic | Y | タメと余韻が長く、柔らかい（振り返り 1.4 秒） |
| B Rhythmic | U | タメが短く、振り返りがきびきび（0.75 秒）。早めに上がる |
| C Dreamy | I | 少し離れて広角。ゆっくり高く（7.5 m）上がる |
| D Playful | O | 弧が大きく、高さが波打ち、途中でもう一度ふわっと流れる |

値は Details の「SPROUT v5|9. カメラワーク|13 Arc Pass-Through」にあります。`Arc Preset` でエディタ・プレイ中に使うプリセットを選び、`Arc_A_SoftOrganic` 〜 `Arc_D_Playful` の中を開いて値を変えます。

| まとまり | おもな値 |
|---|---|
| 1 近づく・すれ違う | ApproachDuration / PassDuration（地球が真横に来る時刻 = この 2 つの合計。緩急なしの時は使わず、`ArcSteadyPassTime` の秒になります）、PassSideDistance（真横の時の離れ方。生えた物にぶつかる時は自動で少し離します）、ApproachCreep、ArcDirection（左・右） |
| 2 振り返り | ReactionDelay（地球が画面から出てから振り返るまで）、TurnDuration、TurnAngle（0 = 自動）、TurnEaseSkew（大きいほど動き出しがゆっくり）、TurnSpeedCurve（カーブで細かく決める）、PitchDelay、TurnArc |
| 3 見送り | FollowStartDelay、FollowAccelerationDuration、FollowSpeedMultiplier、FollowDriftSeconds（流れて止まるまで）、DriftPulseDelay / DriftPulseAmount、FollowSpeedCurve、ArcStrength。ChaseAmount を 0 より大きくすると、指示書の「後ろから追いかける」動きを混ぜられます（FollowDistance・FollowHeight・FollowSideOffset・FollowLag・DirectionLag） |
| 4 高さ | StartHeight、EndHeight、HeightStartDelay、HeightDuration、HeightCurve、HeightWaveAmount / HeightWaveSeconds |
| 5 見る点・構図 | LookAtLag、PitchLag、MaxPitchUp、ScreenPathStart / Mid / Curve、TargetScreenPosition、ScreenPathSeconds |
| 6 レンズ・慣性 | FocalStart、FocalLength、FocalEnd、FocalEndDelay、FocalEndSeconds、CameraInertia、AllowOffscreen |

位置・左右の向き・上下の向き・高さ・見る点・焦点距離は、それぞれ別の開始時刻と別のカーブで動きます（同時には動き出しません）。

### 9-2. FeatherFlutter（羽・花びらのように舞い降りる）

Details の「SPROUT v5|10. 落ち方」で `Fall Mode` を FeatherFlutter にします（プレイ中は F キー）。シーケンスでは `Fall Mode Key`（-1 = 元のまま、0 = 元の落ち方、1 = FeatherFlutter、2 = なし）で決めます。

「なし」にすると、空から降る物を出しません。白へ切り替わる時にレンズの前を落ちる 1 つだけは残ります。

- 0.6 秒から少しずつ降り始め、だんだん多くなります（元の落ち方は 15 秒から）。
- いつも真下（世界の上下）へ落ちます。カメラが振り返っても変わりません。
- ゆっくり動き出して、空気で一定の速さに落ち着きます。時々ふわっと遅くなります。
- いくつかの波を重ねた S 字の揺れで、物ごとに速さも向きもずれています。揺れる向きへ少し傾き、ゆっくり回ります。薄い物は時々くるっと裏返り、丸い・厚い物はあまり揺れません。
- 地面の近くで揺れと回転が静まり、そっと着地して少し揺れ、今まで通りぽんと消えます。床にはめり込みません。
- カメラの手前・中間・奥に分けて降らせ、レンズにはぶつかりません。地球の前を横切るのは短い間だけです（`MaxCoverSeconds`）。
- 置き場所は使っているカメラに合わせて決めるので、カメラを変えると降る場所も変わります。同じカメラなら何度書き出しても同じです（`RandomSeed`）。

| まとまり | おもな値 |
|---|---|
| 1 落ちる速さ | FallSpeedMin / Max、TerminalVelocity、AirResistance、NoiseStrength |
| 2 揺れ | FlutterAmplitude、FlutterFrequency、DriftStrength |
| 3 回転 | RotationSpeedMin / Max、RotationDamping（大きいほど着地前に早く静まる）、TiltAmplitude |
| 4 着地 | LandingDamping、BounceStrength、PopDelay |
| 5 出る数・場所 | StartTime、EndTime、SpawnInterval、SpawnIntervalRandomness、DensityRamp（最初と最後の間隔の倍率）、FallSeconds、NearShare / FarShare、Near / Mid / FarDistance、Near / Mid / FarSize、MaxCoverSeconds、RandomSeed |
| 6 物ごと | MeshScale（メッシュごとに X = 落ちる速さ、Y = 揺れ、Z = 回転の倍率） |

### 9-3. シーケンスと書き出し

`setup_sprout_v5_cameras.py` で、次のシーケンスも作るようにしました（落ち方は FeatherFlutter）。

- `LS_Sprout_v5_Arc_A_SoftOrganic_Steady` 〜 `LS_Sprout_v5_Arc_D_Playful_Steady`（緩急なし。降る物なし）
- `LS_Sprout_v5_Arc_A_SoftOrganic_Varied` 〜 `LS_Sprout_v5_Arc_D_Playful_Varied`（緩急あり。落ち方は FeatherFlutter）
- （前に作った `LS_Sprout_v5_Arc_A_SoftOrganic` など 4 本は、作り直す時に消します）
- `LS_Sprout_v5_Fall_FeatherFlutter_Cam00`（今のカメラのまま、落ち方だけ FeatherFlutter）

確認用の動画は `Desktop\Poster\Video\SPROUT\v5\Camera\SPROUT_v5_camera_<名前>.mp4` です。緩急なしを作り直した版（地球を遠くから出し、降る物なし）は名前の最後が `_Steady_v2` です（前の `_Steady` も残してあります）。

### 9-4. 気をつけること

- 振り返った後は見送るので、地球はだんだん遠くなり、白いもやで薄くなっていきます。特に緩急なしは 21 秒で約 50 m 先まで行きます。もっとはっきり見せたい時は、FollowSpeedMultiplier を大きくするか、ChaseAmount で少し追いかけてください。
- 地球を画面に残すため、すれ違いの時はカメラが地球に引っぱられるように首を振ります。緩急なしの B・D は振り返りがいちばん速く（1 秒に約 160〜200 度）、さっと振り向く感じになります。
- TurnAngle を自動（約 110〜120 度）より大きくすると、その角度まで振り返りすぎてから、ゆっくり戻ります（その間も地球は画面に残ります）。
- 13 Arc Pass-Through は 0 秒からの 1 カット専用です。複合シーケンス A〜D の区間には使えません（入れると 00 Original になります）。
- ArcDirection を「右」にすると、地球は右側を通り、右へ振り返ります（画面の通り道はそのまま左上へ向かいます）。
- 秒数は仮です。音楽に合わせて Details で変えられます。

## 10. 14 Reference Flight（参考映像を踏まえたカメラワーク。2026-12-13 追加）

参考映像（Bitworld 2013–2015 OP）の「空間を飛ぶようなカメラの動き」だけを取り入れたモードです。色は今の SPROUT のままです。今のカメラ（00 Original など）は何も変えていません。

### 10-1. 流れ（30 秒の中）

地球は「緩急なし v2」と同じ進み方です（遠くから小さく現れ、3.5 秒で真横を通る）。そのため、参考の時間割より全体が約 2 秒あとにずれています。

| 時刻（Organic） | 段階 | 内容 |
|---|---|---|
| 0〜3.6 秒 | 溜め（Anticipation） | カメラはほぼ止まったまま、近づく地球を見る |
| 3.5 秒前後 | すれ違い（Close Pass） | 地球がカメラのすぐ横（約 2.7 m）を通る |
| 3.6〜4.6 秒 | 振り返り（Sweeping Turn） | 小さな弧を描きながら振り返り、カーブの内側へ最大 5 度傾く。最初はゆっくり、中ほどで速く、最後はなめらかに止まらず追いかけへ |
| 4.8〜6.5 秒 | 弧を描いて追う（Curved Chase） | 地球の道のカーブの内側から、少し遅れて追いかける。手前を地面の芽が横切る（視差） |
| 6.5〜7.5 秒 | 浮かぶ（Floating Flythrough） | ゆっくり上がり、地球と虹の道を見下ろす |
| 7.5〜8.5 秒 | 落ち着く（Settle） | 少し引いて構図を整える |
| 8.5〜14.5 秒 | 今のカメラへ | 6 秒かけて、ゆっくり地球の前側へ回り込みながら 00 Original のカメラへつなぐ。その後は今の映像と同じ（白への切り替え・ポスターも同じ） |

振り返り・追いかけ・上昇・見る向き・傾きは、それぞれ別の曲線で、始まる時刻を少しずつずらしています。

### 10-2. 3 つのプリセット

| プリセット | キー | 傾き | 振り返り | レンズ | 感じ |
|---|---|---|---|---|---|
| Reference Soft | J | 3 度 | 1.3 秒 | 35mm | 穏やか。溜めと余韻が長い。今のカメラへは 7 秒かけて移る |
| Reference Dynamic | K | 7 度 | 0.8 秒 | 24mm | 大胆。溜めが短く、一気に振り返る。手前の芽が多い。今のカメラへは 5 秒 |
| Reference Organic | L | 5 度 | 1.0 秒 | 28mm | 生命感と浮遊感。上昇が少し遅れて始まり、弧が強め |

### 10-3. 値の変え方

Details の「SPROUT v5|9. カメラワーク|14 Reference Flight」に `Ref Preset`（Camera Mode を 14 にした時に使う）と、`Ref Soft`・`Ref Dynamic`・`Ref Organic` があります。中身は 13 Arc と同じ項目に、「7 Reference」の項目が加わっています。

| 指示書の名前 | この中の項目 |
|---|---|
| AnticipationDuration | ReactionDelay（すれ違ってから振り返り始めるまで） |
| TurnDuration・TurnAngle | TurnDuration・TurnAngle（0 = 自動） |
| TurnProgressCurve | TurnProgressKeys（X = 時間 0〜1、Y = 回った割合 0〜1。点の間はなめらかに、行き過ぎなしでつなぐ） |
| CameraArcStrength | TurnArc（振り返る時の弧）・ArcStrength（追いかける時の弧） |
| EarthArcStrength | 地球の道そのもの（今のまま） |
| CameraRollMax・RollDelay・RollRecoveryDuration | RollMax・RollDelay・RollRecoveryDuration |
| FollowStartDelay・FollowAccelerationDuration・FollowLag | 同じ名前 |
| FollowSpeedCurve | FollowSpeedCurve（13 Arc と同じ） |
| HeightStartDelay・HeightProgressCurve | HeightStartDelay・HeightCurve |
| LookAtLag | LookAtLag・PitchLag |
| FocalLength | FocalStart・FocalLength・FocalEnd |
| （追加） | bChaseInsideCurve（カーブの内側から追う）、bChaseRises（追いながら上がる）、SettleDistanceScale（落ち着く時に引く倍率）、HandoffAfterPass・HandoffSeconds（すれ違いから何秒後に、何秒かけて今のカメラへ移るか。0 = 移らない）、ForegroundCount・ForegroundRange（手前を横切る芽の数・距離・大きさ） |

Filmback は今のまま（24 × 42.67 mm の縦長）です。レンズは 24 / 28 / 35mm を 3 つのプリセットで比べられます。

### 10-4. シーケンスと書き出し

- `LS_Sprout_v5_Ref_Organic`・`LS_Sprout_v5_Ref_Soft`・`LS_Sprout_v5_Ref_Dynamic`（地球は緩急なし、降る物なし。白へ切り替わる 1 つだけは残す）
- カメラはコマごとにシーケンスへ焼き込んであるので、Movie Render Queue で何度書き出しても同じ絵になります。どのコマから見ても同じ（時刻だけで決まる）です。
- 確認用の動画は `Desktop\Poster\Video\SPROUT\v5\Camera\SPROUT_v5_camera_Ref_<名前>.mp4` です。
- 手前を横切る芽は、このモードの時だけ足されます（他のカメラでは出ません）。

### 10-5. 気をつけること

- 地球の中心はいつも画面の中に残ります（端が少し切れるのは OK）。傾いている間も、傾きの分だけ余白を広げて計算するので、中心は 13 Arc と同じ範囲（画面の真ん中から 82% まで）に入ります。
- TurnProgressKeys は、最初と最後の点が 0 と 1 でなくても、0 から 1 へ進むように自動で合わせます。最初と最後はなめらかに動き出し、なめらかに止まります。
- 降る物を出す設定（Fall Mode）で J・K・L を押した時も、手前の芽は降ってくる物と重ならない所に置きます。
- 今のカメラへ移る時は、地球の後ろから前へ約 180 度回り込みます。速すぎると感じたら HandoffSeconds を長くしてください。
- 手前の芽は、カメラの通り道・地球の通り道・他の芽と重ならず、地球の真ん中を隠さない所にだけ置きます。置ける場所が少ないと、ForegroundCount より少なくなります。

### 10-6. 芽と地球の出方・最後のアップ（2026-12-13 追加。14 Reference の時だけ）

00 Original（draft 10）と他のカメラは今までどおりです。Details の「SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球」で変えられます。

| 項目 | 今の値 | 意味 |
|---|---|---|
| RefPopStrength | 1 | 地球と芽が出る時に「ポンっ」と弾む強さ（0 = 今までの出方） |
| RefSproutPopSeconds | 0.28 秒 | 芽が地面から飛び出すまでの時間 |
| RefSproutSize | 0.5 | 芽の大きさ（今までの何倍か） |
| RefSproutSpacing | 0.35 | 芽の間隔（今までの何倍か。小さいほど多い。今は約 3 倍の数） |
| RefSproutReach | 0（= 帯の幅） | 芽が生える幅（帯のふちから片側何 cm まで） |
| RefSproutCrowd | 2.2 | 帯の近くほど密にする強さ（1 = 均一） |
| RefSproutLag | 0 秒 | 地球の横に並んでから何秒あとに出すか（地球にぶつかる所は、地球がよけるまで自動で待つ） |
| RefCloseUpLead・RefCloseUpSeconds | 3 秒・2.4 秒 | 緑の物が降る（CrossTime）何秒前から地球へ寄り始め、何秒で寄り終わるか（0 = 寄らない） |
| RefCloseUpWidth | 0.6 | 寄った時の地球の大きさ（画面の横幅の何割） |

- 芽は地球が通り過ぎた所から順に、地球のすぐ横でポンっと出ます。地球の中に入り込まないよう、地球の丸みを計算して出る時刻を決めています。
- 寄る時はレンズを変えず、カメラが地球へ近づきます（ズームではありません）。

## 11. 15 Flythrough（疾走感のあるカメラワーク。2026-12-13 追加）

参考映像の「カメラの動き」だけを取り入れた、空間を駆け抜けるカメラです（色や世界観はそのまま）。14 Reference Flight の流れ（タメ → すれ違い → 傾きながら振り返る → カーブの内側から追う）に、**一気に前へ駆け抜ける区間**を足しました。地球と芽の出方（ポンっと出る・小さく多い芽）、緑の物が降る前のアップ、今のカメラ（00 Original）へのつなぎは 14 Reference と同じです。

### 11-1. 流れ（地球は「緩急なし v2」と同じ速さ。指示書の時間割より約 2.7 秒あと）

| 指示書 | この映像 | 内容 |
|---|---|---|
| 01 Approach（0〜0.8 秒） | 0〜3.4 秒 | 遠くに小さく現れた地球が、画面の真ん中から左下手前へ転がってくる。カメラはほぼ止まって待つ |
| 02 Close Pass（0.8〜1.5 秒） | 3.4〜3.8 秒 | 地球がカメラの左のすぐ横をかすめる（一瞬画面から出てもよい）。すぐには追わず、短いタメ |
| 03 Sweeping Turn（1.5〜2.4 秒） | 約 3.8〜4.7 秒 | タメを解くように左へ振り返る。小さな弧を描いて場所も動き、カーブの内側へ傾く |
| 04 Curved Chase（2.4〜3.6 秒） | 約 4.9〜6 秒 | 少し遅れて追いかけ始め、だんだん速く。地球を真ん中に固定せず、左上の奥へ進む地球をカーブの内側から追う |
| 05 Dynamic Flythrough（3.6〜4.8 秒） | 約 6〜7.2 秒 | 一気に前へ。地球より速く、低く、芽の間を駆け抜ける。レンズのすぐ横を地面の物と舞い降りる物が通り過ぎる。少し遅れて上がり始める |
| 06 Settle & Reveal（4.8〜6.0 秒） | 約 7.2〜9 秒 | 長くゆっくり減速し、傾きも水平へ戻る。上から虹の道と周りの物を広く見る |
| （その後） | 約 9 秒〜 | 今のカメラ（00 Original）へなめらかにつなぐ。緑の物が降る 3 秒前から地球へ寄る |

### 11-2. 3 つのプリセット

| プリセット | 傾き | 振り返り | レンズ | 駆け抜け | レンズの横を通る物 |
|---|---|---|---|---|---|
| C Rhythmic（最初に作ったもの） | 5 度 | 0.9 秒（タメの後に一気に） | 28mm | 1.1 秒で地球の 3 倍の距離まで | 地面 6・舞い降りる物 3 |
| A Dynamic | 7 度 | 0.75 秒 | 24mm | 0.95 秒で 2.6 倍まで（いちばん低く速い） | 地面 9・舞い降りる物 4 |
| B Organic | 4 度 | 1.1 秒 | 32mm | 1.5 秒で 3.4 倍まで、2.4 秒かけて減速 | 地面 5・舞い降りる物 2 |

C は、振り返りの速さのピーク（約 4.3 秒）と前へ出る速さのピーク（約 6.5 秒）をはっきり分けています。

### 11-3. 値の変え方

Details の「SPROUT v5|9. カメラワーク|15 Flythrough」の `Fly_A_Dynamic`・`Fly_B_Organic`・`Fly_C_Rhythmic` を開きます。1〜7 の項目は 13・14 と同じ意味です。駆け抜けは「8 Flythrough」です。

| 指示書の名前 | Details の項目 |
|---|---|
| AnticipationDuration | ReactionDelay（地球が画面から出てから振り返り始めるまで） |
| TurnDuration・TurnAngle・TurnProgressCurve | TurnDuration・TurnAngle（0 = 地球の方へ向くまで自然に回る）・TurnProgressKeys |
| CameraTravelCurve | CameraTravelKeys（前へ出る進み方。X = 時間、Y = 進んだ割合） |
| CameraArcStrength | ArcStrength・TurnArc |
| CameraRollMax・RollRecoveryDuration | RollMax・RollRecoveryDuration |
| FollowStartDelay・FollowSpeedMultiplier | FollowStartDelay・SurgeDistance（小さいほど地球より速く前へ出る） |
| FollowDistance | FollowDistance（地球の半径の何倍。5） |
| LookAtLag | LookAtLag・PitchLag |
| HeightStartDelay・HeightProgressCurve | HeightStartDelay・HeightCurve（上がり始めは追いかけ始めから数える） |
| FocalLength | FocalStart・FocalLength・FocalEnd |
| FlutterAmplitude・FlutterFrequency・TerminalVelocity | 「SPROUT v5\|10. 落ち方」の Flutter（FeatherFlutter と同じ） |
| RandomSeed | RandomSeed（物の置き場所）・Flutter の RandomSeed（舞い降りる物） |
| （追加） | SurgeDelay・SurgeDuration・SurgeHeight・SurgeHold・SurgeRelease（駆け抜けの始まり・長さ・低さ・ため・減速）、PassByCount・PassByLateral・PassBySize（レンズの横を通る地面の物）、NearFallCount・NearFallLateral（レンズの横をかすめる舞い降りる物） |

### 11-4. シーケンスと書き出し

- `LS_Sprout_v5_Fly_C_Rhythmic`・`_Fly_A_Dynamic`・`_Fly_B_Organic`（地球は緩急なし、落ち方は FeatherFlutter）
- 確認用の動画は `Desktop\Poster\Video\SPROUT\v5\Camera\SPROUT_v5_camera_Fly_<名前>.mp4` です。
- プレイ中は Z（A Dynamic）・X（B Organic）・N（C Rhythmic）で切り替えます（この 3 つの間だけ落ち方が FeatherFlutter になり、他のカメラのキーを押すと元の落ち方に戻ります）。

### 11-5. 気をつけること

- 地球の中心はいつも画面の中に残ります（端が切れるのは OK）。
- レンズの横を通る物は、カメラ・地球の通り道・他の物と重ならず、地球の真ん中を隠さない所にだけ置きます。置ける場所が少ないと、決めた数より少なくなります。
