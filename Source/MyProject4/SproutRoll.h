// SPROUT v5 (draft 2, 30 s): a soft Earth rolls and bounces; a rainbow band and the poster's things grow from its trail.
//   cut 1 (0 - Cut2Time)  In the white space the Earth pops in at the centre of the frame, then rolls off toward the lower
//                         left of the screen, bouncing like a soft body. Behind it a rainbow band (the poster floor's
//                         colours) is laid on the invisible floor like footprints (broken where it was in the air), and
//                         objects and grass squeeze up beside it ("ムニュムニュ").
//   cut 2 (Cut2Time - white) The camera follows the Earth from ahead; a soft rain of objects drifts down and lands
//                         around it. At the end one object falls right past the lens, top to bottom.
//   white                 Fade to white; a logo pops (placeholder text until the user sends the image).
//   main visual           The poster composition with the title block at the bottom (as on the poster); the poster's
//                         floating objects come down slowly from above into their places.
//
// Same rule as v1-v4: the Level Sequence keys one float, TimelineSeconds, and every pose is a closed-form function of it
// (plus a plan built once from RandomSeed). The camera path comes from GetCameraPoseAt (keyed by the setup script).
//
// 仕組み（日本語）:
//   シーケンスが「今は何秒目か」(TimelineSeconds) だけを送り、全部の動きはその秒数から計算されます。
//   調整できる値は Details パネルの「SPROUT v5|...」にあります。v1〜v4 とは別のクラスです。
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SproutRoll.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class UTexture2D;
class ACineCameraActor;
class UNiagaraSystem;
class UNiagaraComponent;
class UCurveFloat;
struct FKey;

/** ポスターの物ひとつ（メッシュ・位置・マテリアル） */
USTRUCT(BlueprintType)
struct FSproutRollItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5")
	TObjectPtr<UStaticMesh> Mesh = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5")
	FTransform Transform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5")
	TArray<TObjectPtr<UMaterialInterface>> Materials;
};

/** カメラワークの種類（00 = 今のカメラ。11・12 は複合シーケンスの中で使う追加の動き） */
UENUM(BlueprintType)
enum class ESproutCamMode : uint8
{
	Original              UMETA(DisplayName = "00 Original（今のカメラ）"),
	RearFollow            UMETA(DisplayName = "01 Rear Follow（背後から追従）"),
	SideTracking          UMETA(DisplayName = "02 Side Tracking（横から並走）"),
	FixedObservation      UMETA(DisplayName = "03 Fixed Observation（固定観測）"),
	Orbit                 UMETA(DisplayName = "04 Orbit（回り込み）"),
	WorldReveal           UMETA(DisplayName = "05 World Reveal（世界の全貌）"),
	ForegroundFlythrough  UMETA(DisplayName = "06 Foreground Flythrough（物の間を通る）"),
	FrontApproach         UMETA(DisplayName = "07 Front Approach（正面から接近）"),
	DelayedFollow         UMETA(DisplayName = "08 Delayed Follow（遅れて追従）"),
	TrailFocus            UMETA(DisplayName = "09 Trail Focus（虹の道が主役）"),
	VerticalWave          UMETA(DisplayName = "10 Vertical Wave（高さの波）"),
	HighFollow            UMETA(DisplayName = "11 High Follow（高い位置から追従）"),
	Approach              UMETA(DisplayName = "12 Approach（地球へ再接近）"),
	ArcPassThroughRearFollow UMETA(DisplayName = "13 Arc Pass-Through（すれ違って振り返り、見送る）"),
	ReferenceFlight       UMETA(DisplayName = "14 Reference Flight（参考映像：傾きながら振り返り、弧を描いて追い、今のカメラへつなぐ）"),
	Flythrough            UMETA(DisplayName = "15 Flythrough（疾走感：振り返り、低く一気に駆け抜け、落ち着いて今のカメラへつなぐ）"),
};

/** 15 Flythrough の比較用プリセット（2026-12-13） */
UENUM(BlueprintType)
enum class ESproutFlyPreset : uint8
{
	A_Dynamic   UMETA(DisplayName = "A Dynamic Flythrough（疾走感と大胆な視点移動。24mm、短いタメ、速い旋回）"),
	B_Organic   UMETA(DisplayName = "B Organic Chase（柔らかさと緩急。長めの減速、なめらかな弧）"),
	C_Rhythmic  UMETA(DisplayName = "C Rhythmic Flythrough（タメから一気に加速。旋回と前進の速さのピークをずらす）"),
};

/** 14 Reference Flight の比較用プリセット（2026-12-13） */
UENUM(BlueprintType)
enum class ESproutRefPreset : uint8
{
	Soft     UMETA(DisplayName = "Reference Soft（穏やか。傾き 3 度、振り返り 1.3 秒、35mm）"),
	Dynamic  UMETA(DisplayName = "Reference Dynamic（大胆。傾き 7 度、振り返り 0.8 秒、24mm、手前の物が多い）"),
	Organic  UMETA(DisplayName = "Reference Organic（生命感と浮遊感。傾き 5 度、振り返り 1.0 秒、28mm）"),
};

/** 13 Arc Pass-Through の比較用プリセット */
UENUM(BlueprintType)
enum class ESproutArcPreset : uint8
{
	A_SoftOrganic  UMETA(DisplayName = "A Soft Organic（タメと余韻が長く、柔らかい）"),
	B_Rhythmic     UMETA(DisplayName = "B Rhythmic（短いタメの後、勢いよく振り返る）"),
	C_Dreamy       UMETA(DisplayName = "C Dreamy（ゆっくり上昇、道と落ちる物を広く）"),
	D_Playful      UMETA(DisplayName = "D Playful（速さと高さにメリハリ）"),
};

/** 地球がカメラのどちら側を通るか（振り返る向きも同じ） */
UENUM(BlueprintType)
enum class ESproutArcDirection : uint8
{
	Left   UMETA(DisplayName = "Left（左を通り、左へ振り返る）"),
	Right  UMETA(DisplayName = "Right（右を通り、右へ振り返る）"),
};

/** 13 Arc Pass-Through の時の地球の進み方（2026-12-13。Arc の時だけ。00 Original の地球はいつもの速さ） */
UENUM(BlueprintType)
enum class ESproutEarthPace : uint8
{
	Steady  UMETA(DisplayName = "緩急なし（すぐ速くなり、ずっと同じ速さ）"),
	Varied  UMETA(DisplayName = "緩急あり（勢いよく近づき、横でぐっと遅く、また加速して、奥でゆっくり）"),
};

/** 空から降る物の落ち方 */
UENUM(BlueprintType)
enum class ESproutRollFallMode : uint8
{
	Original        UMETA(DisplayName = "Original（今の落ち方）"),
	FeatherFlutter  UMETA(DisplayName = "FeatherFlutter（羽・花びらのように舞い降りる）"),
	None            UMETA(DisplayName = "なし（空から降る物を出さない。白へ切り替わる時の 1 つだけは残す）"),
};

/** 複合カメラシーケンス（なし = Camera Mode の 1 つだけを試す） */
UENUM(BlueprintType)
enum class ESproutCamSequence : uint8
{
	None          UMETA(DisplayName = "なし（Camera Mode 1 つだけ）"),
	A_Cinematic   UMETA(DisplayName = "A Cinematic（立体感・映像的）"),
	B_Graphic     UMETA(DisplayName = "B Graphic（俯瞰・グラフィック）"),
	C_Organic     UMETA(DisplayName = "C Organic（柔らかく連続）"),
	D_Dynamic     UMETA(DisplayName = "D Dynamic（速度感・加速）"),
};

/** カメラワーク 1 種類ぶんの調整値。距離・高さは cm（「距離を地球の半径で数える」をオンにすると半径の何倍か） */
USTRUCT(BlueprintType)
struct FSproutCamModeSettings
{
	GENERATED_BODY()

	/** 地球（見る点）からの距離 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CameraDistance = 900.f;

	/** カメラの高さに足す量（上がプラス） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CameraHeight = 0.f;

	/** 見下ろす角度（度。-90 = 真上から、0 = 水平） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CameraPitch = -30.f;

	/** 進行方向に対する水平の角度（度。0 = 真後ろ、90 = 真横、180 = 正面）。明るい側へ自動で向ける */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CameraYawOffset = 0.f;

	/** カメラの傾き（度。基本 0） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CameraRoll = 0.f;

	/** 焦点距離（mm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float FocalLength = 35.f;

	/** 追従の遅れ（秒）。Delayed Follow では一番遅れた時の秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float FollowLag = 0.5f;

	/** 進行方向へ先を見る距離 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float LookAheadDistance = 0.f;

	/** 見る点のずらし（X = 進行方向、Y = 右、Z = 上、cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FVector LookAtOffset = FVector::ZeroVector;

	/** 回り込む角度（度、Orbit） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float OrbitAngle = 135.f;

	/** 回り込みにかける秒数（0 = その区間ぜんぶ、Orbit） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float OrbitDuration = 0.f;

	/** 1 回の動きの秒数（固定する秒数・遅れて追いつくまで・波 1 回など。0 = その区間ぜんぶ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float CycleSeconds = 0.f;

	/** 動きの終わりの距離（World Reveal・Front Approach・Approach。0 = 変えない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float EndDistance = 0.f;

	/** 動きの終わり（Vertical Wave では一番低い時）の見下ろす角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float EndPitch = -30.f;

	/** Trail Focus：虹の道をどこまで戻って見るか（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float TrailDistance = 0.f;

	/** Foreground Flythrough：左右にゆれる角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float WeaveDeg = 0.f;

	/** 地球を画面のどこに置くか（-1〜1。X = 右、Y = 上。Side Tracking の X は進行方向と反対へずらす量） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	FVector2D TargetScreenPosition = FVector2D::ZeroVector;

	/** 地球の大きさ（画面の高さに対する直径の割合。0 = 距離で決める） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float TargetScreenSize = 0.f;

	/** 地球が画面の外へ出てもよいか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	bool AllowOffscreen = false;
};

/** 13 Arc Pass-Through の調整値。秒はすべて「どの時点から数えるか」が決まっています（下の各説明）。地球の動きは変えません */
USTRUCT(BlueprintType)
struct FSproutArcCamSettings
{
	GENERATED_BODY()

	/** ① 近づく：0 秒から、地球が近づいてくる間（カメラはほぼ止まったまま） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 近づく・すれ違う")
	float ApproachDuration = 1.f;

	/** ② すれ違う：①の後、地球がカメラの横に来るまで（①＋②の時刻に地球がちょうど真横） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 近づく・すれ違う")
	float PassDuration = 0.8f;

	/** 真横のとき、地球の通り道の中心からカメラまで（cm。物にぶつからない所へ自動で少し離すことがある） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 近づく・すれ違う")
	float PassSideDistance = 270.f;

	/** 近づく間にカメラがわずかに下がる量（cm。止まって見えないように） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 近づく・すれ違う")
	float ApproachCreep = 20.f;

	/** 地球が通る側と、振り返る向き */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 近づく・すれ違う")
	ESproutArcDirection ArcDirection = ESproutArcDirection::Left;

	/** ③ タメ：地球が画面の端から外へ出てから、振り返り始めるまで（秒。出た時刻はカメラから自動で求めます） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float ReactionDelay = 0.15f;

	/** ④ 振り返り：かける秒数（③の後から） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float TurnDuration = 1.f;

	/** 振り返る角度（度）。0 = 地球の進む向きから自動（目安 120〜180 度になる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float TurnAngle = 0.f;

	/** 振り返りの緩急（横 = 0〜1 の時間、縦 = 0〜1 の進み。空なら下の「ため具合」で作る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	TObjectPtr<UCurveFloat> TurnSpeedCurve;

	/** 曲線が空の時：大きいほど出だしがゆっくりで、後半に一気に回る（1 = 対称） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float TurnEaseSkew = 1.3f;

	/** 上下の向きが横の向きより遅れて変わり始める秒数（振り返りの始まりから） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float PitchDelay = 0.15f;

	/** 振り返る間の小さな弧の動き（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 振り返り")
	float TurnArc = 35.f;

	/** ⑤ 見送り：振り返り終わってから、カメラが惰性で動き出すまで（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowStartDelay = 0.2f;

	/** 動き出してから一番速くなるまで（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowAccelerationDuration = 0.8f;

	/** 一番速い時の速さ（地球の転がる速さの何倍か） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowSpeedMultiplier = 0.4f;

	/** 一番速くなった後、止まっていく長さ（秒。大きいほど長く進む） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowDriftSeconds = 2.5f;

	/** 2 回目のひと押し：動き出してからの秒数と、その速さ（地球の速さの何倍か。0 = なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float DriftPulseDelay = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float DriftPulseAmount = 0.f;

	/** 前へ進む速さの曲線（横 = 動き出してからの秒、縦 = 地球の速さの何倍か。空なら上の値で作る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	TObjectPtr<UCurveFloat> FollowSpeedCurve;

	/** カメラ自身の弧（cm。進みながら横へふくらむ量） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float ArcStrength = 80.f;

	/** 追いかける割合（0 = 見送るだけ、1 = 指示書の式で後ろについて追いかける） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float ChaseAmount = 0.f;

	/** 追いかける時の位置（地球の半径の何倍か）：後ろへの距離・高さ・右へのずれ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowDistance = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowHeight = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowSideOffset = 0.5f;

	/** 追いかける時、地球の位置にどれだけ遅れてつくか（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float FollowLag = 0.4f;

	/** 地球の進む向きのなめらかさ（秒。追いかける時の向き） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 見送り")
	float DirectionLag = 0.3f;

	/** 高さ：始め（低い）と最後の高さ（床から cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float StartHeight = 170.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float EndHeight = 600.f;

	/** ⑥ 上昇：⑤で動き出してから上がり始めるまで（秒）と、上がりきるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float HeightStartDelay = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float HeightDuration = 9.f;

	/** 上昇の緩急（横 = 0〜1 の時間、縦 = 0〜1 の高さ。空ならなめらかな S 字） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	TObjectPtr<UCurveFloat> HeightCurve;

	/** 高さのゆるい波（cm と 1 回の秒数。0 = なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float HeightWaveAmount = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 高さ")
	float HeightWaveSeconds = 5.f;

	/** 見る点が地球に遅れてつく秒数（横の向き） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	float LookAtLag = 0.25f;

	/** 上下の向きがさらに遅れてつく秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	float PitchLag = 0.45f;

	/** 上を見上げすぎない限度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	float MaxPitchUp = 3.f;

	/** 振り返った後の地球の画面上の道すじ（左上 = 0,0、右下 = 1,1）：始め・中間・カーブ・終わり */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	FVector2D ScreenPathStart = FVector2D(0.65f, 0.80f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	FVector2D ScreenPathMid = FVector2D(0.68f, 0.55f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	FVector2D ScreenPathCurve = FVector2D(0.48f, 0.35f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	FVector2D TargetScreenPosition = FVector2D(0.28f, 0.22f);

	/** 振り返り終わってから、道すじの終わりに着くまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 見る点・構図")
	float ScreenPathSeconds = 6.f;

	/** 焦点距離（mm）：始め → 振り返った後 → 最後 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float FocalStart = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float FocalLength = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float FocalEnd = 42.f;

	/** 最後の焦点距離へ変わり始める時刻（⑤で動き出してからの秒）と、かける秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float FocalEndDelay = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float FocalEndSeconds = 8.f;

	/** カメラの重さ（秒。大きいほど位置の変化がゆったり遅れてつく） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	float CameraInertia = 0.3f;

	/** 地球が画面の外へ出てもよいか（オフ = 画面の中に引き戻す） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 レンズ・慣性")
	bool AllowOffscreen = true;

	// ---- 7 Reference（2026-12-13。14 Reference Flight 用。13 Arc では最初は使わない値）
	/** 振り返りの進み方：X = 振り返りの時間（0〜1）、Y = 回った割合（0〜1）。点の間はなめらかにつなぐ。空なら TurnEaseSkew の S 字 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	TArray<FVector2D> TurnProgressKeys;

	/** 振り返る時にカーブの内側へ傾く最大の角度（度。0 = 傾けない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float RollMax = 0.f;

	/** 傾きが振り返りより遅れて始まる秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float RollDelay = 0.08f;

	/** 振り返り終わってから傾きが 0 度へ戻るまでのおよその秒数（慣性） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float RollRecoveryDuration = 0.8f;

	/** 追いかける時、地球の道のカーブの内側へ入り込む（FollowSideOffset の側をカーブに合わせる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	bool bChaseInsideCurve = false;

	/** 追いかける時もカメラが上がる（4 高さの StartHeight → EndHeight の差だけ、地球の上の高さに足す） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	bool bChaseRises = false;

	/** 落ち着く時（今のカメラへ移る前の 1.5 秒）に地球との距離を何倍まで広げるか（1 = 広げない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float SettleDistanceScale = 1.f;

	/** 地球が真横に来てから、今のカメラ（00 Original）へ移り始めるまでの秒数（0 = 移らない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float HandoffAfterPass = 0.f;

	/** 今のカメラへ移るのにかける秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	float HandoffSeconds = 3.f;

	/** 振り返り・追いかけの間にカメラのすぐ横を通り過ぎる、地面から生えた物の数（視差。0 = なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	int32 ForegroundCount = 0;

	/** その物のカメラからの距離（cm。X〜Y。地面の上で）と大きさ（cm。Z〜W） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "7 Reference")
	FVector4 ForegroundRange = FVector4(250.f, 550.f, 55.f, 120.f);

	// ---- 8 Flythrough（2026-12-13。15 Flythrough 用：追いかけの途中で一気に前へ駆け抜ける。0 = なし）
	/** 追いかけ始めてから、駆け抜けが始まるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeDelay = 1.f;

	/** 一気に前へ出るのにかける秒数（0 = 駆け抜けない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeDuration = 0.f;

	/** 前へ出る進み方（CameraTravelCurve）：X = 時間（0〜1）、Y = 進んだ割合（0〜1）。点の間はなめらかにつなぐ。空ならなめらかな S 字 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	TArray<FVector2D> CameraTravelKeys;

	/** 一番前へ出た時の地球との距離（地球の半径の何倍。FollowDistance より小さいほど、地球より速く前へ出る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeDistance = 3.f;

	/** 一番前へ出た時の高さ（地球の中心から上へ、地球の半径の何倍。低いほど物の間をかすめて飛ぶ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeHeight = 0.5f;

	/** 前へ出きってから、ゆるめ始めるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeHold = 0.1f;

	/** ゆるめて元の距離へ戻るまでの秒数（長いほど、ゆっくり減速して余韻が残る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	float SurgeRelease = 1.6f;

	/** 駆け抜ける間にレンズのすぐ横を通り過ぎる、地面の物の数・横の距離（cm）・大きさ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	int32 PassByCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	FVector2D PassByLateral = FVector2D(60.f, 150.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	FVector2D PassBySize = FVector2D(35.f, 70.f);

	/** 駆け抜ける間にレンズのすぐ横をかすめる、舞い降りる物の数と横の距離（cm）。落ち方が FeatherFlutter の時だけ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	int32 NearFallCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "8 Flythrough")
	FVector2D NearFallLateral = FVector2D(105.f, 165.f);
};

/** FeatherFlutter（羽・花びらのように舞い降りる）の調整値。落ちる向きはいつも真下（世界の上下。カメラの向きとは関係なし） */
USTRUCT(BlueprintType)
struct FSproutFlutterSettings
{
	GENERATED_BODY()

	/** 物ごとの落ちる速さ（cm/秒。空気の抵抗でこの速さに落ち着く。この幅でばらつく） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 落ちる速さ")
	float FallSpeedMin = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 落ちる速さ")
	float FallSpeedMax = 80.f;

	/** これより速くは落ちない（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 落ちる速さ")
	float TerminalVelocity = 110.f;

	/** 空気の抵抗（大きいほど早く一定の速さになる。1/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 落ちる速さ")
	float AirResistance = 1.4f;

	/** 時々空気に押されて落ちるのが緩む強さ（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "1 落ちる速さ")
	float NoiseStrength = 0.4f;

	/** 空中の揺れ幅（cm）と、揺れの速さ（1 秒に何回） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 揺れ")
	float FlutterAmplitude = 24.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 揺れ")
	float FlutterFrequency = 0.42f;

	/** 横へゆっくり流される速さ（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "2 揺れ")
	float DriftStrength = 5.f;

	/** 回る速さ（度/秒、最小・最大） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 回転")
	float RotationSpeedMin = 15.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 回転")
	float RotationSpeedMax = 60.f;

	/** 回転の減衰（大きいほど、着く前に早めに回転と揺れが収まる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 回転")
	float RotationDamping = 0.6f;

	/** 傾きの大きさ（度。薄い物ほど大きく傾き、時々ひらりと裏返る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "3 回転")
	float TiltAmplitude = 30.f;

	/** 着く直前にどれだけ速さが抜けるか（0〜1。1 に近いほどそっと着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 着地")
	float LandingDamping = 0.85f;

	/** 着いた時の小さな弾み・ゆらぎ（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 着地")
	float BounceStrength = 0.3f;

	/** 着いてから、はじけて消えるまで（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "4 着地")
	float PopDelay = 0.45f;

	/** 降り始め・最後に降り出す時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float StartTime = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float EndTime = 18.5f;

	/** 出る間隔（秒）と、そのばらつき（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float SpawnInterval = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float SpawnIntervalRandomness = 0.5f;

	/** 間隔の倍率：最初（まばら）→ 最後（多め） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D DensityRamp = FVector2D(2.2f, 0.75f);

	/** 空中にいる秒数（最小・最大） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D FallSeconds = FVector2D(5.f, 8.5f);

	/** 手前・奥に出る割合（残りは中間） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float NearShare = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float FarShare = 0.35f;

	/** カメラからの距離（cm、最小・最大）：手前・中間・奥 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D NearDistance = FVector2D(150.f, 320.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D MidDistance = FVector2D(380.f, 800.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D FarDistance = FVector2D(850.f, 1300.f);

	/** 大きさ（cm、最小・最大）：手前・中間・奥 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D NearSize = FVector2D(26.f, 48.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D MidSize = FVector2D(40.f, 85.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	FVector2D FarSize = FVector2D(70.f, 125.f);

	/** 地球の前にかぶってよい長さ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	float MaxCoverSeconds = 0.35f;

	/** ランダムの種（同じ数なら毎回同じ降り方） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "5 出る数・場所")
	int32 RandomSeed = 11;

	/** 物ごとの倍率（X = 落ちる速さ、Y = 揺れ、Z = 回転）。形や重さに合わせて個別に変えたい物だけ入れる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "6 物ごと")
	TMap<TObjectPtr<UStaticMesh>, FVector> MeshScale;
};

/** 複合シーケンスの 1 区間：この秒数からこの動き（次の区間の始まりまで） */
USTRUCT(BlueprintType)
struct FSproutCamShot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	ESproutCamMode Mode = ESproutCamMode::Original;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float StartTime = 0.f;
};

/** one camera state (where it is, what it looks at, lens) */
struct FSproutCamPose
{
	FVector Loc = FVector::ZeroVector;
	FVector Aim = FVector::ForwardVector;
	FVector Focus = FVector::ForwardVector;
	float Roll = 0.f;
	float Focal = 30.f;
	float Aperture = 4.f;
	float YawHint = 0.f;      // which way the frame's top points when it looks straight down
	float Clamp = 0.f;        // 1 = keep the Earth in the frame
	// set by Blend: the frame's top mixed between the two shots (Up, zero = not blending), how much of it is used (UpWeight:
	// 1 when a shot looks steeply down), and how far each shot's shown top was from its plain top (UpDev)
	FVector Up = FVector::ZeroVector;
	FVector UpDev = FVector::ZeroVector;
	float UpWeight = 0.f;
	// set just before a blend (CamPrepUp): the top this shot shows, and the plain top of its view
	FVector ShownUp = FVector::ZeroVector;
	FVector OwnUp = FVector::ZeroVector;
};

/** one camera shot active now: its mode, its window and its weight */
struct FSproutCamSpan
{
	ESproutCamMode Mode = ESproutCamMode::Original;
	float T0 = 0.f;
	float T1 = 0.f;
	float W = 0.f;
};

enum class ESproutRollRole : uint8
{
	Earth,        // the rolling soft Earth (cuts 1-2)
	Sprout,       // squeezes up beside the trail
	Rain,         // drifts down and lands (cut 2)
	Cross,        // falls right past the lens before the white
	Near,         // drifts down close in front of the lens (out of focus), never lands
	PosterItem,   // the poster's ground objects (main visual)
	PosterEarth,  // the poster's Earth (main visual)
	Sky           // the poster's floating objects, coming down into place (main visual)
};

/** FeatherFlutter: one falling piece's own motion (worked out once in the plan) */
struct FSproutFlutterMotion
{
	TArray<float> Drop;            // height of its bottom above the floor at Dur * K / (Num - 1) after its birth (cm)
	float Dur = 1.f;               // seconds in the air
	float Flat = 0.f;              // 1 = a thin plate (petal), 0 = round or thick
	FVector2D AxisA = FVector2D(1.f, 0.f), AxisB = FVector2D(0.f, 1.f);
	float AmpA = 0.f, AmpB = 0.f;  // sway (cm)
	FVector4f W = FVector4f(1.f, 2.f, 0.8f, 1.7f), Ph = FVector4f(0.f, 0.f, 0.f, 0.f);    // sway frequencies (rad/s) and phases
	FVector2D Drift = FVector2D::ZeroVector;     // cm/s
	float Spin = 0.f, SpinW = 1.f, SpinPh = 0.f; // turn round the vertical (deg/s), and how its speed varies
	float TiltK = 0.f;             // lean into the sway (radians per cm/s)
	float Flip1 = -1.f, Flip2 = -1.f;            // a full slow turnover at these seconds after birth (thin ones only)
	FVector FlipAxis = FVector::ForwardVector;
	FVector RockAxis = FVector::RightVector;
	float Calm = 1.f;              // seconds over which the sway and spin settle before it touches down
	float Rock = 0.f;              // degrees of the little rock when it lands
	float Hop = 0.f;               // cm of the tiny bounce
	FVector BoxMin = FVector::ZeroVector, BoxMax = FVector::ZeroVector;      // mesh space
};

struct FSproutRollPiece
{
	ESproutRollRole Role = ESproutRollRole::Sprout;
	UStaticMesh* Mesh = nullptr;
	TArray<UMaterialInterface*> Materials;
	FVector LocalCenter = FVector::ZeroVector;
	FVector LocalBottom = FVector::ZeroVector;     // bottom centre (mesh space)
	FVector BaseScale = FVector(1.f);
	FQuat BaseRot = FQuat::Identity;
	FVector Foot = FVector::ZeroVector;            // pivot place (sprouts, poster) / landing point, bottom centre (rain)
	float Height = 50.f;
	float Size = 50.f;
	float Phase = 0.f;
	float Birth = 0.f;
	float Land = 1e9f;
	float FallSpeed = 100.f;
	FVector2D SwayAmp = FVector2D::ZeroVector;
	FVector SpinAxis = FVector::UpVector;
	float SpinDeg = 0.f;
	FVector TiltAxis = FVector::ForwardVector;
	float Depth = 0.f;                             // Near: distance in front of the lens
	float Lateral = 0.f;                           // Near: sideways from the frame centre
	float Burst = 1e9f;                            // Rain: pops (and is gone) at this time, just after landing
	FLinearColor Color = FLinearColor::White;      // Rain: main colour, for the pop's little balls
	int32 Fx = INDEX_NONE;
	int32 Comp = INDEX_NONE;
	TArray<int32> Mids;
	bool bFill = false;                            // grown to fill the white (hidden with the camera work)
	bool bFlutter = false;                         // Rain: falls as FeatherFlutter (Flutter below)
	bool bForeground = false;                      // Sprout: placed beside the 14 Reference camera's way (parallax)
	FSproutFlutterMotion Flutter;
};

struct FSproutRollHop
{
	float Start = 0.f;
	float Duration = 1.f;
	float Height = 0.f;
	float Strength = 0.f;   // how hard it lands at the end (0-1)
};

UCLASS(DisplayName = "SPROUT v5 Roll Director")
class MYPROJECT4_API ASproutRollDirector : public AActor
{
	GENERATED_BODY()

public:
	ASproutRollDirector();

	// ---------------------------------------------------------------- 1. 時間
	/** シーケンスが毎フレーム入れる「今は何秒目か」 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v5|1. 時間")
	float TimelineSeconds = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間")
	float TotalDuration = 30.f;

	/** 1 カット：カメラが地球の前へ回り込み始める時刻と、追いかけ終わる（回り込み終わる）時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間")
	float FollowStart = 2.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間")
	float Cut2Time = 6.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間")
	bool bUsePreviewTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (EditCondition = "bUsePreviewTime"))
	float PreviewTime = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間")
	int32 RandomSeed = 5;

	// ---------------------------------------------------------------- 2. 地球
	/** ポスターの地球（メッシュと大きさ。最後のメインビジュアルではこの位置に置く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	FSproutRollItem EarthItem;

	/** 転がる地球のマテリアル（柔らかく潰れる仕掛け入り） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	TObjectPtr<UMaterialInterface> EarthSoftMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float EarthPopTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float RollStart = 0.95f;

	/** 転がる速さ（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float RollSpeed = 150.f;

	/** 道のくねり（度）と、その間隔（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float PathWiggleDeg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float PathWiggleCm = 1450.f;

	/** くねりのジグザグ感（0 = なめらかな波、大きいほど直線と曲がり角がはっきり） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float PathZigzag = 2.2f;

	/** 大きな S 字：1 つ目の曲がりで向きが変わる角度（度。マイナスで逆向きの S）。曲がって、また元の向きへ戻る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float PathSDeg = 85.f;

	/** バウンドの始まり（X = 秒）と最初の高さ（Y = cm）。それぞれ小さくなりながら何回か跳ねる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	TArray<FVector2D> Bounces;     // none: the Earth just rolls (user, 2026-12-12; was {(2.15,120),(11,90)})

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float BounceGravity = 260.f;     // light and floaty: long, gentle arcs

	/** 1 回跳ねるごとに残る高さ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float BounceKeep = 0.4f;

	/** これより低い跳ねはしない（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float BounceMin = 20.f;

	/** 着地で潰れる強さ・空中で伸びる強さ（柔らかさ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float SoftSquash = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float SoftStretch = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球")
	float GroundZ = 290.f;

	// ---------------------------------------------------------------- 3. 虹の帯
	/** 帯の線の色（指定のカラーコード #B8E800 #00BDAA #5379E9 #EA46BA #FF7040 の順） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	TArray<FLinearColor> TrailColors = {
		FLinearColor(FColor(0xB8, 0xE8, 0x00)), FLinearColor(FColor(0x00, 0xBD, 0xAA)), FLinearColor(FColor(0x53, 0x79, 0xE9)),
		FLinearColor(FColor(0xEA, 0x46, 0xBA)), FLinearColor(FColor(0xFF, 0x70, 0x40)) };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	float StripeWidth = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	float StripeGap = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	TObjectPtr<UMaterialInterface> TrailMaterial;

	/** 帯の明るさ（蛍光っぽさ。1 = 指定の色そのまま） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	float TrailBrightness = 1.15f;

	/** 帯の色の濃さ（蛍光っぽさ。1 = 指定の色そのまま、大きいほど鮮やか） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	float TrailSaturation = 1.6f;

	/** 帯の始まりの端が白く溶けていく長さ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯")
	float TrailFadeCm = 170.f;

	// ---------------------------------------------------------------- 4. 這い出す物
	/** ポスターの地面の物（這い出す物の見本。最後のメインビジュアルではこの位置に置く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	TArray<FSproutRollItem> PosterItems;

	/** 跡に沿って何 cm ごとに出すか・帯からどこまで離れるか（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutSpacing = 52.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutSpread = 190.f;

	/** 画面の白い余白を埋める物の最大数（余白に見える床に生やす） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	int32 FillMax = 70;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float FillMaxSize = 170.f;

	/** 余白を埋める物が生え始める時刻（転がりの終盤だけ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float FillStart = 15.f;

	/** 余白を埋める物を虹の帯から何 cm までに寄せるか（帯のふちから。0 以下で寄せない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float FillBandReach = 230.f;

	/** カメラワークの映像（00 Original 以外）では、余白を埋める物を出さない（2026-12-13 ユーザー指定） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	bool bHideFillWithCameraWork = true;

	/** 使わない物（白・パステルの部分が 7 割を超える物。セットアップが入れる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	TArray<TObjectPtr<UStaticMesh>> PaleMeshes;

	/** 這い出す物の大きさ（ポスターの何倍か） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutScale = 1.7f;

	/** 草・茎・芽・蔦の物だけさらに何倍にするか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float GrassScale = 2.0f;

	/** 草・蔦の物が選ばれる割合（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float GrassShare = 0.55f;

	/** 生える間隔の倍率：転がり始め（まばら）→ 終わり（密）。段々と増えていく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	FVector2D SproutSpacingRamp = FVector2D(2.6f, 0.65f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutDelay = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float EmergeSeconds = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float BudOpenSeconds = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float BudCurl = 3.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutOvershoot = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutSquash = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float SproutJelly = 0.24f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物")
	float WriggleDeg = 16.f;

	// ---------------------------------------------------------------- 5. 物の雨
	/** ポスターの空に浮かぶ物（雨の見本。最後のメインビジュアルでは上から降りてきてこの位置に着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	TArray<FSproutRollItem> SkyItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	int32 RainCount = 22;

	/** レンズのすぐ前をふんわり落ちていく物の数（ボケて手前に見える） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 雨")
	int32 NearCount = 5;

	/** 床に着いてから、はじけて消えるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float RainPopDelay = 0.15f;

	/** 雨が降り始める時刻（秒）。転がりの終盤だけ降る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float RainStart = 15.f;

	/** 床の手前でふわっと速さが落ちる時間（秒。空気の抵抗。大きいほどゆっくり着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float RainSettle = 0.9f;

	/** はじけた時に飛び散る丸（v4 と同じ Niagara）と、物ごとのメインカラー */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	TObjectPtr<UNiagaraSystem> SporeSystem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	TMap<TObjectPtr<UStaticMesh>, FLinearColor> MainColors;

	/** 落ちる速さ（cm/秒、最小・最大） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	FVector2D RainSpeed = FVector2D(55.f, 95.f);

	/** カメラのすぐ前を縦に横切る物：始まり・かかる秒数・カメラからの距離・大きさ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float CrossTime = 20.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float CrossSeconds = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float CrossDistance = 115.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float CrossSize = 80.f;

	/** メインビジュアルで空の物が降りてくる速さ（cm/秒。30 秒でポスターの位置に着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨")
	float SkyFallSpeed = 60.f;

	// ---------------------------------------------------------------- 6. カメラ
	/** カット 1：カメラの向き（ポスターのカメラの向きに足す、度）・距離・見下ろす角度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut1YawOffset = 25.f;

	/** メインのライトが照らす向き（度）。カメラはいつも地球の明るい側から撮る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float LightYaw = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut1Distance = 1050.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut1Pitch = 26.f;

	/** カット 2：地球からの距離・見下ろす角度・正面からずらす角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut2Distance = 820.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut2Pitch = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float Cut2SideDeg = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	FVector PosterCamLocation = FVector(-775.4f, 70.9f, 719.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	FRotator PosterCamRotation = FRotator(-13.f, -5.2f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float PosterFocal = 33.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ")
	float PosterSensorOffset = 4.37f;

	// ---------------------------------------------------------------- 7. 白・ロゴ・タイトル
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float WhiteFadeStart = 21.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float WhiteFadeEnd = 21.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float LogoStartTime = 21.7f;

	/** 真っ白の間にロゴが消え、カメラがポスターの構図に切り替わる時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float PosterCutTime = 23.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float WhiteOutStart = 24.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float WhiteOutSeconds = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float WhiteBrightness = 20.f;

	/** ⑤のロゴ（画像が届くまでの仮の文字） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	FString LogoText = TEXT("SPROUT");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	FLinearColor LogoColor = FLinearColor(0.16f, 0.16f, 0.16f, 1.f);

	/** ⑤のロゴ画像（届いたらここに入れる。あれば文字の代わりに使う） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	TObjectPtr<UTexture2D> LogoTexture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float LogoWidth = 0.76f;

	/** ロゴが白からふわっと出る秒数・白に溶けて消える秒数、タイトルが白から出る秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float LogoFadeIn = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float LogoFadeOut = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float TitleFadeIn = 0.6f;

	/** ⑥のタイトル（ポスターの SPROUT と展示の文字。ポスターと同じく下に置く。出るときの動きはなし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	TObjectPtr<UTexture2D> TitleTexture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float TitleBrightness = 1.9f;

	/** タイトルの幅（画面の幅に対して）と中心の高さ（画面の上から 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float TitleWidth = 0.927f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	float TitleY = 0.893f;

	/** ポスターの虹の床（メインビジュアルだけ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	FSproutRollItem RainbowFloor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	TObjectPtr<ACineCameraActor> OverlayCamera;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	TObjectPtr<UMaterialInterface> TextMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル")
	TObjectPtr<UMaterialInterface> OverlayMaterial;

	// ---------------------------------------------------------------- 8. 見た目・色味
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目")
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> JellyMaterialMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目")
	TObjectPtr<UMaterialInterface> VoidMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "色味をととのえる"))
	bool bColorGrade = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "鮮やかさ"))
	float GradeSaturation = 1.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "色の濃さ"))
	float GradeDensity = 0.94f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "色数をまとめる強さ"))
	float ColorUnifyStrength = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "まとめる色の数"))
	int32 ColorUnifyCount = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "黒の浮かせ（黒を減らす）"))
	float BlackLift = 0.06f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "黒の色"))
	FLinearColor BlackTint = FLinearColor(0.25f, 0.45f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目")
	TObjectPtr<UMaterialInterface> ColorUnifyMaterial;

	/** 最後の場面用のマップで使う：このカメラの見た目（色・ぼけ・明るさ）を毎フレーム写す */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目")
	TObjectPtr<ACineCameraActor> PostProcessSource;

	// ---------------------------------------------------------------- 9. カメラワーク（2026-12-13 追加。00 Original のままなら今までと同じ）
	/** カメラワークの種類（複合シーケンスが「なし」の時に使う）。プレイ中のキー操作と、作り直すシーケンスの値の調整に使います。元の LS_Sprout_v5 には効きません */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	ESproutCamMode CameraMode = ESproutCamMode::Original;

	/** 複合カメラシーケンス（「なし」以外を選ぶと Camera Mode より優先） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	ESproutCamSequence CameraSequence = ESproutCamSequence::None;

	/** シーケンスが入れる番号（0〜13 = その Camera Mode、20〜23 = 複合 A〜D、30〜33 = 13 Arc のプリセット A〜D、-1 = 今のカメラ）。カメラのシーケンスが入れるので、手で変えなくてよい */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v5|9. カメラワーク")
	float CameraPresetKey = -1.f;

	/** Camera Mode 1 つだけの時：その動きをする時間（前後は今のカメラ。07 Front Approach は最後まで） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float SingleModeStart = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float SingleModeEnd = 19.f;

	/** 動きから動きへ移る時間（秒。区間の境目の前後に半分ずつ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float TransitionDuration = 2.5f;

	/** 地球の位置・向きへの追いつき方（大きいほどすぐ追いつく。1/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float PositionSmoothSpeed = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float RotationSmoothSpeed = 2.5f;

	/** カメラが物・地球・床にめり込まないようにする */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	bool EnableCameraCollision = true;

	/** 被写界深度（ぼけ）。オフだと奥まではっきり写る（00 Original はいつも今まで通り） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	bool EnableDepthOfField = false;

	/** 手持ちのようなゆれ（ShakeAmount = 強さ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	bool EnableCameraShake = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	float ShakeAmount = 1.f;

	/** 距離・高さ・先読み・Trail Distance を地球の半径の何倍かで数える（オフ = cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	bool bDistancesInEarthRadii = false;

	/** プレイ（PIE）中のキー操作（0〜9・V・A〜D・Y U I O・F・R・P・H）と画面の表示 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク")
	bool bPreviewKeys = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam01_RearFollow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam02_SideTracking;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam03_FixedObservation;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam04_Orbit;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam05_WorldReveal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam06_ForegroundFlythrough;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam07_FrontApproach;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam08_DelayedFollow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam09_TrailFocus;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam10_VerticalWave;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam11_HighFollow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|各モードの調整")
	FSproutCamModeSettings Cam12_Approach;

	/** 13 Arc Pass-Through で使うプリセット（Camera Mode が 13 の時。シーケンス 30〜33 はそれぞれ A〜D） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	ESproutArcPreset ArcPreset = ESproutArcPreset::A_SoftOrganic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	FSproutArcCamSettings Arc_A_SoftOrganic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	FSproutArcCamSettings Arc_B_Rhythmic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	FSproutArcCamSettings Arc_C_Dreamy;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	FSproutArcCamSettings Arc_D_Playful;

	/** 14 Reference Flight で使うプリセット（Camera Mode が 14 の時。シーケンス 40〜42 はそれぞれ Soft・Dynamic・Organic） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight")
	ESproutRefPreset RefPreset = ESproutRefPreset::Organic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight")
	FSproutArcCamSettings Ref_Soft;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight")
	FSproutArcCamSettings Ref_Dynamic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight")
	FSproutArcCamSettings Ref_Organic;

	/** 15 Flythrough で使うプリセット（Camera Mode が 15 の時。シーケンス 50〜52 はそれぞれ A・B・C）。
	 *  地球の出方・芽・最後のアップ・今のカメラへのつなぎは 14 Reference と同じ（「14 Reference Flight|芽と地球」の値） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|15 Flythrough")
	ESproutFlyPreset FlyPreset = ESproutFlyPreset::C_Rhythmic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|15 Flythrough")
	FSproutArcCamSettings Fly_A_Dynamic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|15 Flythrough")
	FSproutArcCamSettings Fly_B_Organic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|15 Flythrough")
	FSproutArcCamSettings Fly_C_Rhythmic;

	// ---- 14 Reference Flight の時だけ：芽と地球の出方・最後のアップ（2026-12-13 ユーザー指定。00 Original などは今までどおり）
	/** 地球と芽が出る時に「ポンっ」と弾む強さ（0 = 今までどおり、1 = ふつう、大きいほど強く弾む） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefPopStrength = 1.f;

	/** 芽が地面から飛び出すまでの秒数（短いほどポンっと速い） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutPopSeconds = 0.28f;

	/** 芽の大きさ（今までの何倍か） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutSize = 0.5f;

	/** 芽の間隔（今までの何倍か。小さいほど数が増える） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutSpacing = 0.35f;

	/** 芽が生える幅：帯のふちから片側何 cm まで（0 以下 = 虹の帯の幅と同じ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutReach = 0.f;

	/** 帯の近くほど密にする強さ（1 = 均一、大きいほど帯のそばに集まり、外ほどまばら） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutCrowd = 2.2f;

	/** 芽が出る時刻：地球の横に並んだ時から何秒あとか（地球にぶつかる所は、地球がよけるまで自動で待つ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefSproutLag = 0.f;

	/** 緑の物が降る（Cross）何秒前から地球へ寄り始めるか（0 で寄らない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefCloseUpLead = 3.f;

	/** 地球へ寄り終わるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefCloseUpSeconds = 2.4f;

	/** 寄った時の地球の大きさ（画面の横幅の何割） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|14 Reference Flight|芽と地球")
	float RefCloseUpWidth = 0.6f;

	/** Arc の時の地球の進み方（プレイ中のキー操作と、作り直すシーケンスの値の調整に使う。14 Reference Flight はいつも緩急なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	ESproutEarthPace ArcEarthPace = ESproutEarthPace::Varied;

	/** シーケンスが入れる番号（0 = 緩急なし、1 = 緩急あり、-1 = 上の設定）。手で変えなくてよい */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	float EarthPaceKey = -1.f;

	/** 緩急なしの地球の速さ：X = 秒、Y = 速さ（cm/秒）。点と点の間はなめらかにつなぐ。最初の点の秒に転がり始め、最後の点の後はその速さのまま */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	TArray<FVector2D> EarthPaceSteady;

	/** 緩急ありの地球の速さ（見方は上と同じ）。すれ違い（各プリセットの ①＋② 秒）の前後で遅く、振り返った後にまた速く、奥でゆっくり */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	TArray<FVector2D> EarthPaceVaried;

	/** 緩急なしの時、地球がカメラの真横に来る時刻（秒）。0 にするとプリセットの ①＋② の秒（2026-12-13：最初は地球を小さく遠くに出し、3.5 秒ですれ違う） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	float ArcSteadyPassTime = 3.5f;

	/** 地球が必ず画面に映るようにする（地球の中心を画面の内側に保つ。端が少し切れるのはよい）。オフにすると今までどおり、すれ違いと振り返りで画面から出ることがある */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	bool bArcKeepEarthInFrame = true;

	/** 地球の中心が近づいてよい画面の端（1 = 端ちょうど、0.85 = 端から 15% 内側）。ここに近づくとカメラがやわらかく首を振って追う */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|13 Arc Pass-Through")
	float ArcEarthFrameLimit = 0.82f;

	/** 複合シーケンスの区間（秒は仮。白に変わる 21.35 秒・落ちる物 20.3 秒は変えない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|複合シーケンス")
	TArray<FSproutCamShot> SequenceA;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|複合シーケンス")
	TArray<FSproutCamShot> SequenceB;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|複合シーケンス")
	TArray<FSproutCamShot> SequenceC;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|9. カメラワーク|複合シーケンス")
	TArray<FSproutCamShot> SequenceD;

	// ---------------------------------------------------------------- 10. 落ち方（2026-12-13 追加。Original のままなら今までと同じ）
	/** 空から降る物の落ち方（プレイ中のキー操作と、作り直すシーケンスの値の調整に使う。元の LS_Sprout_v5 には効きません） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|10. 落ち方")
	ESproutRollFallMode FallMode = ESproutRollFallMode::Original;

	/** シーケンスが入れる番号（0 = Original、1 = FeatherFlutter、2 = なし、-1 = 今の落ち方）。手で変えなくてよい */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v5|10. 落ち方")
	float FallModeKey = -1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|10. 落ち方")
	FSproutFlutterSettings Flutter;

	// ---------------------------------------------------------------- functions
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetCameraPoseAt(float Seconds, FVector& OutLocation, FRotator& OutRotation);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetFocusAt(float Seconds, float& OutDistance, float& OutAperture);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetLensAt(float Seconds, float& OutFocal, float& OutSensorOffset);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	TMap<FString, float> GetKeyEventTimes();

	/** the camera shots in use now (mode name and start time), for the setup script's marks */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	TMap<FString, float> GetCameraShotTimes();

	/** where the Earth's centre is at this time (for checks: e.g. where it shows on screen) */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	FVector GetEarthCenterAtTime(float Seconds);

	/** one line about the camera at this time (mode, height, distance, lens, angles) */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	FString DescribeCameraAt(float Seconds);

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SPROUT v5")
	FString DumpPlan();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SPROUT v5")
	void RebuildPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void EvaluateAt(float Seconds);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void SetTimelineSeconds(float NewSeconds);

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostLoad() override;
	virtual void BeginPlay() override;
	virtual void Destroyed() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	/** how high a rain piece still is, Left seconds before it lands: steady speed, easing off near the floor (air drag) */
	float RainHeight(float FallSpeed, float Left) const;
	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PieceMids;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> TrailComps;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EarthMID;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VoidComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> RainbowComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WhiteComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WhiteMID;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> LogoTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoMID;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LogoPlaneComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WipeComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WipeMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoImageMID;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> TitlePlaneComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TitleMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ColorUnifyMID;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> OverlayParent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> FxComps;

	TArray<FSproutRollPiece> Pieces;
	int32 EarthIndex = INDEX_NONE;
	bool bPlanBuilt = false;
	float LastEvaluated = -1.f;
	float LastTrailS = -1.f;
	int32 FillCount = 0;

	// The Earth's path, sampled every PathStep cm of arc length.
	static constexpr float PathStep = 2.f;
	TArray<FVector2D> PathXY;
	TArray<float> PathYaw;          // heading (degrees)
	TArray<FQuat> PathRot;          // the Earth's orientation (rolling without slipping)
	TArray<FSproutRollHop> Hops;
	TArray<uint8> SegContact;       // trail segments laid (on the floor) or skipped (in the air)
	float EarthRadius = 120.f;
	FVector2D EarthStart = FVector2D::ZeroVector;
	FVector2D FieldCenter = FVector2D::ZeroVector;

	float EffectiveTime() const;
	void BuildPlan();
	void ClearComponents();
	void CreateComponents();
	void Evaluate(float T);
	void EvaluateTrail(float T);
	float TrailHeightAt(float S, float SNow) const;
	void EvaluateOverlay(float T);
	void ApplyColorGrade();

	float RollDistance(float T) const;
	/** the Earth's pace in use: -1 = the usual roll, 0 = steady, 1 = varied (only with the 13 Arc camera) */
	int32 EarthPaceIndex() const;
	/** when the Earth starts rolling (the pace's first point with an Arc pace) */
	float RollStartInUse() const;
	/** the Earth's mean speed after the pass (the Arc camera's drift is measured against it; RollSpeed for the usual roll) */
	float ArcDriftRefSpeed() const;
	float TimeAtDistance(float S) const;
	void PathAt(float S, FVector2D& OutXY, float& OutYaw, FQuat& OutRot) const;
	float HopHeight(float T, float* OutVz = nullptr, float* OutSinceImpact = nullptr, float* OutStrength = nullptr) const;
	FVector EarthCenterAt(float T, bool bWithHop) const;
	bool PiecePose(const FSproutRollPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp, float& OutBloom) const;
	void EarthSoft(float T, FVector& OutPivot, FVector& OutScale, float& OutJellyTime, float& OutJellyAmp) const;
	/** the camera in use (Camera Mode / Sequence / the key the sequence sets) */
	void CameraPose(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const;
	/** the original camera (00): the plan (what grows where) is always laid out for this one */
	void CameraPoseOriginal(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const;

	// ---- camera work (SproutRollCamera.cpp)
	void CamShots(TArray<FSproutCamShot>& Out) const;
	void CamSpans(float T, TArray<FSproutCamSpan>& Out) const;
	FSproutCamPose CamFinal(float T, float* OutNonOriginal = nullptr) const;
	FSproutCamPose CamOriginal(float T) const;
	FSproutCamPose CamModePose(ESproutCamMode Mode, float T, float T0, float T1) const;
	const FSproutCamModeSettings& CamSettings(ESproutCamMode Mode) const;
	FVector CamEarth(float T, float Lag) const;
	float CamHeading(float T, float Lag) const;
	float CamLitSign(float T) const;
	float CamUnit() const { return bDistancesInEarthRadii ? EarthRadius : 1.f; }
	float CamOriginalAperture(float T) const;
	FQuat CamRotation(const FSproutCamPose& P, bool bPlainTop = false) const;
	void CamPrepUp(FSproutCamPose& P) const;
	float ActiveFocal(float T) const;
	FString CamModeName(ESproutCamMode Mode) const;
	void SetupCameraDefaults();

	// ---- preview keys while playing (PIE)
	void CamPreviewBind();
	void CamPreviewKey(int32 Preset);
	void CamPreviewTick(float DeltaSeconds);
	void CamPreviewOnKey(FKey Key);
	// ---- 13 Arc Pass-Through, FeatherFlutter (SproutRollCamera.cpp, SproutRollFlutter.cpp)
	FSproutCamPose CamArcPose(float T) const;
	const FSproutArcCamSettings& ArcSettings() const;
	int32 ArcPresetIndex() const;
	/** 14 Reference Flight in use (it shares the Arc camera's code, with its own presets) */
	bool IsRefCam() const;
	/** 15 Flythrough（14 Reference の仲間：IsRefCam も true） */
	bool IsFlyCam() const;
	/** CamArcPose が使うキャッシュの鍵（プリセットごと） */
	int32 ArcCacheKey() const;
	/** 15 Flythrough：駆け抜けの始まりと終わり（秒） */
	void FlySurgeWindow(float& OutStart, float& OutEnd) const;
	/** 14 Reference：緑の物が降る前に地球へ寄る割合（0〜1） */
	float RefCloseUpWeight(float T) const;
	/** 14 Reference: when the hand-over to the original camera starts (a large number = never) */
	float RefHandoffTime() const;
	/** 14 Reference: the Earth beside the lens (as CamArcPose's Tab) */
	float ArcPassTime() const;
	void BuildRefForeground();
	/** the camera in use as one number (-1 = the original, as CameraPresetKey) */
	int32 CamPresetId() const;
	bool CamHidesFill() const;
	ESproutRollFallMode EffectiveFallMode() const;
	/** what the plan depends on besides the settings (the fall mode, and for FeatherFlutter the camera) */
	int32 PlanSignature() const;
	void EnsurePlan();
	void BuildFlutterRain(const TArray<int32>& SkyPool);
	bool FlutterPose(const FSproutRollPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const;
	FVector RainCenterAt(const FSproutRollPiece& P, float T) const;
	int32 BuiltSignature = 0;
	float LastEvalPresetKey = -2.f;
	/** 13 Arc: how far beside the Earth's way the camera stands at the pass (per preset; cleared with the plan) */
	mutable TMap<int32, float> ArcSideCache;
	/** when the Earth leaves the waiting frame (per Arc preset; the turn is timed from it) */
	mutable TMap<int32, float> ArcExitCache;
	/** the Arc paces' rolled distance, every 1/240 s from 0 (built when first asked; cleared with the plan) */
	mutable TArray<float> PaceDist[2];
	bool bKeysBound = false;
	/** while the plan is built, every camera question is answered with the original camera (the plan never depends on the camera work) */
	bool bPlanningCamera = false;
	bool bLiveCam = false;
	bool bLivePaused = false;
	bool bLiveOriginal = false;     // live, but still the original camera (the first P only pauses)
	bool bLiveHud = true;
	float LiveTime = 0.f;
	/** the camera's own exposure and aperture as saved in the level (read when the level loads, before any sequence moves them) */
	UPROPERTY()
	float CamSavedExposureBias = 0.f;
	UPROPERTY()
	float CamSavedAperture = 0.f;
	float LiveBias0 = 0.f;
	float LiveAperture0 = 4.f;
};
