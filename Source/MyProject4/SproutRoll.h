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
#include "SproutLiquidMotion.h"
#include "SproutRoll.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTextRenderComponent;
class UTexture2D;
class UTextureRenderTarget2D;
class UFont;
class USoundBase;
class USoundAttenuation;
class ACineCameraActor;
class UCineCameraComponent;
class UNiagaraSystem;
class UNiagaraComponent;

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

USTRUCT(BlueprintType)
struct FSproutTransitionCard
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="差し替えを有効にする"))
	bool bEnabled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="表示する文章", MultiLine=true))
	FText Text;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="文字のフォント（オフライン）"))
	TObjectPtr<UFont> Font = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="カード画像（設定時は画像を優先）"))
	TObjectPtr<UTexture2D> Image = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="文字色"))
	FLinearColor TextColor = FLinearColor(0.16f, 0.16f, 0.16f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="背景色"))
	FLinearColor Background = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="表示幅（画面幅の比率）", ClampMin="0", ClampMax="1"))
	float Width = 0.76f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="横位置（左端が0）", ClampMin="0", ClampMax="1"))
	float X = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="縦位置（上端が0）", ClampMin="0", ClampMax="1"))
	float Y = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="表示開始（秒）", ClampMin="0"))
	float Start = 21.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="表示時間（フェード込み・秒）", ClampMin="0"))
	float Duration = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="フェードイン（秒）", ClampMin="0"))
	float FadeIn = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="フェードアウト（秒）", ClampMin="0"))
	float FadeOut = 0.5f;

	// The card's background can come first (e.g. the picture melts to white) and the artwork a little later.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="絵が出始めるまで（表示開始からの秒・0で同時）", ClampMin="0"))
	float ArtworkDelay = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="絵のフェードイン（秒）", ClampMin="0"))
	float ArtworkFadeIn = 0.f;
};

USTRUCT(BlueprintType)
struct FSproutGrowthSound
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="サウンド"))
	TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="音量", ClampMin="0"))
	float Volume = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="ピッチ範囲"))
	FVector2D PitchRange = FVector2D(0.9f, 1.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="発音確率", ClampMin="0", ClampMax="1"))
	float PlaybackProbability = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="距離減衰"))
	TObjectPtr<USoundAttenuation> Attenuation;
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
	float Depth = 0.f;                             // Near: distance from lens. Sky: height above landing pose.
	float FallDelay = 0.f;                         // Sky: time held at the starting height.
	float Lateral = 0.f;                           // Near: sideways from the frame centre
	float Burst = 1e9f;                            // Rain: pops (and is gone) at this time, just after landing
	FLinearColor Color = FLinearColor::White;      // Rain: main colour, for the pop's little balls
	int32 Fx = INDEX_NONE;
	int32 Comp = INDEX_NONE;
	TArray<int32> Mids;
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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="Driftの動きを使う"))
	bool bDriftMotion = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="生える物の候補（空なら全候補）", EditCondition="bDriftMotion", EditConditionHides))
	TArray<TObjectPtr<UStaticMesh>> DriftSproutMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="カメラがそばを通る物", EditCondition="bDriftMotion", EditConditionHides))
	TObjectPtr<UStaticMesh> DriftFeatureMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="そばを通る時刻（秒）", EditCondition="bDriftMotion", EditConditionHides, ClampMin="1"))
	float DriftFeatureTime = 13.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="地球のゴロンの間隔（秒）", EditCondition="bDriftMotion", EditConditionHides, ClampMin="0.3"))
	float DriftRollPeriod = 1.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="ゴロンの強弱", EditCondition="bDriftMotion", EditConditionHides, ClampMin="0", ClampMax="0.85"))
	float DriftRollAccent = 0.6f;

	// Flyby v2: piece index -> how far its landing spot is moved (cm), so nothing falls right in front of the lens.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="カメラ手前の落下物を奥へずらす量（番号→cm）", EditCondition="bDriftMotion", EditConditionHides))
	TMap<int32, FVector> RainNudges;

	// Flyby v2: extra grass that is still coming up in front of the Earth (X, Y = where, Z = when it starts in seconds, W = size).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="地球の手前に足す草（X・Y・生え始め秒・大きさ／大きさがマイナスなら草以外の物も）", EditCondition="bDriftMotion", EditConditionHides))
	TArray<FVector4> FrontGrass;

	// The poster ending: where each falling object starts (k-th sky object -> height above its poster place, cm), so it comes in from above the frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|6. 最後の構図", meta=(DisplayName="降ってくる物の出発の高さ（番号→cm）"))
	TMap<int32, float> EndingSkyHeights;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift", meta=(DisplayName="本編の落下物", EditCondition="bDriftMotion", EditConditionHides))
	FSproutLiquidMotion DriftRain;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift|泳ぐ物体", meta=(DisplayName="空間への広がり（cm・XY）"))
    FVector2D SwimSpreadPadding = FVector2D(800.f, 800.f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift|泳ぐ物体", meta=(DisplayName="出現する高さ（cm・最小最大）"))
    FVector2D SwimHeightRange = FVector2D(260.f, 520.f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift|泳ぐ物体", meta=(DisplayName="終盤への出現密度の集中度", ClampMin="1", ClampMax="5"))
    float SwimDensity = 2.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift|泳ぐ物体", meta=(DisplayName="泳ぐ周期（秒）", ClampMin="0.3"))
    float SwimPulsePeriod = 1.2f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|Drift|泳ぐ物体", meta=(DisplayName="泳ぎの強さ", ClampMin="0", ClampMax="1"))
    float SwimPulseStrength = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|エンディングの落下物", meta=(DisplayName="下降速度・横揺れ・回転"))
	FSproutLiquidMotion EndingFallMotion;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|エンディングの落下物", meta=(DisplayName="出現高度（cm）", ToolTip="着地位置からの高さ"))
	FSproutLiquidRange EndingFallHeight = {231.9435f, 362.4117f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|エンディングの落下物", meta=(DisplayName="落下開始時刻のばらつき（秒）", ClampMin="0", ToolTip="ポスター画面の開始から落下を待つ最大秒数。映像の尺内で着地します。"))
	float EndingFallStartSpread = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|エンディングの落下物", meta=(DisplayName="脈動周期（秒）", ClampMin="0.3"))
	float EndingFallPulsePeriod = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|エンディングの落下物", meta=(DisplayName="脈動の強さ", ClampMin="0", ClampMax="1"))
	float EndingFallPulseStrength = 0.999101f;

	bool IsFlybyLevel() const;

	// ---------------------------------------------------------------- 1. 時間
	/** シーケンスが毎フレーム入れる「今は何秒目か」 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "再生時刻（秒）"))
	float TimelineSeconds = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "全体の長さ（秒）"))
	float TotalDuration = 30.f;

	/** 1 カット：カメラが地球の前へ回り込み始める時刻と、追いかけ終わる（回り込み終わる）時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "追従を始める時刻（秒）"))
	float FollowStart = 2.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "追従へ切り替わる時刻（秒）"))
	float Cut2Time = 6.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "静止確認用の時刻を使う"))
	bool bUsePreviewTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "静止確認用の時刻（秒）", EditCondition = "bUsePreviewTime"))
	float PreviewTime = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|1. 時間", meta = (DisplayName = "乱数シード"))
	int32 RandomSeed = 5;

	// ---------------------------------------------------------------- 2. 地球
	/** ポスターの地球（メッシュと大きさ。最後のメインビジュアルではこの位置に置く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "地球のメッシュと配置"))
	FSproutRollItem EarthItem;

	/** 転がる地球のマテリアル（柔らかく潰れる仕掛け入り） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "転がる地球のマテリアル"))
	TObjectPtr<UMaterialInterface> EarthSoftMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "地球が現れる時刻（秒）"))
	float EarthPopTime = 0.25f;

	// Flyby v2 (2026-12-14): the Earth appears squashed like compressed rubber, springs open with a small hop and lands. 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "ゴムのように弾けて出る強さ（0で使わない）", ClampMin = "0", ClampMax = "1.5"))
	float EarthRubberPop = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "弾けて跳ぶ高さ（地球の半径に対する比）", ClampMin = "0", ClampMax = "2"))
	float EarthRubberHop = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "跳んでいる秒数", ClampMin = "0.2", ClampMax = "2"))
	float EarthRubberAirSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "弾ける速さ（倍）", ClampMin = "0.25", ClampMax = "4"))
	float EarthRubberSpeed = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "転がり始める時刻（秒）"))
	float RollStart = 0.95f;

	/** 転がる速さ（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "転がる速さ（cm/秒）"))
	float RollSpeed = 150.f;

	/** 道のくねり（度）と、その間隔（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "小さなくねりの振れ幅（度）"))
	float PathWiggleDeg = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "小さなくねりの間隔（cm）"))
	float PathWiggleCm = 1450.f;

	/** くねりのジグザグ感（0 = なめらかな波、大きいほど直線と曲がり角がはっきり） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "くねりのジグザグ感"))
	float PathZigzag = 2.2f;

	/** 大きな S 字：1 つ目の曲がりで向きが変わる角度（度。マイナスで逆向きの S）。曲がって、また元の向きへ戻る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "大きなS字の曲がり角（度）"))
	float PathSDeg = 85.f;

	/** バウンドの始まり（X = 秒）と最初の高さ（Y = cm）。それぞれ小さくなりながら何回か跳ねる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "跳ねる設定（X: 時刻、Y: 高さ）"))
	TArray<FVector2D> Bounces;     // none: the Earth just rolls (user, 2026-12-12; was {(2.15,120),(11,90)})

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "跳ねるときの重力（cm/秒²）"))
	float BounceGravity = 260.f;     // light and floaty: long, gentle arcs

	/** 1 回跳ねるごとに残る高さ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "次に残る跳ねの高さの割合"))
	float BounceKeep = 0.4f;

	/** これより低い跳ねはしない（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "跳ねる高さの下限（cm）"))
	float BounceMin = 20.f;

	/** 着地で潰れる強さ・空中で伸びる強さ（柔らかさ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "着地でつぶれる強さ"))
	float SoftSquash = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "空中で伸びる強さ"))
	float SoftStretch = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|2. 地球", meta = (DisplayName = "床の高さ（cm）"))
	float GroundZ = 290.f;

	// ---------------------------------------------------------------- 3. 虹の帯
	/** 帯の線の色（指定のカラーコード #B8E800 #00BDAA #5379E9 #EA46BA #FF7040 の順） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の帯の色"))
	TArray<FLinearColor> TrailColors = {
		FLinearColor(FColor(0xB8, 0xE8, 0x00)), FLinearColor(FColor(0x00, 0xBD, 0xAA)), FLinearColor(FColor(0x53, 0x79, 0xE9)),
		FLinearColor(FColor(0xEA, 0x46, 0xBA)), FLinearColor(FColor(0xFF, 0x70, 0x40)) };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の線の幅（cm）"))
	float StripeWidth = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の線のすき間（cm）"))
	float StripeGap = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の帯のマテリアル"))
	TObjectPtr<UMaterialInterface> TrailMaterial;

	/** 帯の明るさ（蛍光っぽさ。1 = 指定の色そのまま） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の帯の明るさ"))
	float TrailBrightness = 1.15f;

	/** 帯の色の濃さ（蛍光っぽさ。1 = 指定の色そのまま、大きいほど鮮やか） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の帯の鮮やかさ"))
	float TrailSaturation = 1.6f;

	/** 帯の始まりの端が白く溶けていく長さ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|3. 虹の帯", meta = (DisplayName = "虹の帯の始点が白に溶ける距離（cm）"))
	float TrailFadeCm = 170.f;

	// ---------------------------------------------------------------- 4. 這い出す物
	/** ポスターの地面の物（這い出す物の見本。最後のメインビジュアルではこの位置に置く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "ポスターの床にある物"))
	TArray<FSproutRollItem> PosterItems;

	/** 跡に沿って何 cm ごとに出すか・帯からどこまで離れるか（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生える間隔（cm）"))
	float SproutSpacing = 52.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生える範囲の横幅（cm）"))
	float SproutSpread = 190.f;

	/** 画面の白い余白を埋める物の最大数（余白に見える床に生やす） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "余白を埋める物の上限数"))
	int32 FillMax = 70;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "余白を埋める物の最大寸法（cm）"))
	float FillMaxSize = 170.f;

	/** 余白を埋める物が生え始める時刻（転がりの終盤だけ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "余白を埋め始める時刻（秒）"))
	float FillStart = 15.f;

	/** 余白を埋める物を虹の帯から何 cm までに寄せるか（帯のふちから。0 以下で寄せない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "余白を埋める物を帯に寄せる範囲（cm）"))
	float FillBandReach = 230.f;

	/** 使わない物（白・パステルの部分が 7 割を超える物。セットアップが入れる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "淡色のため候補から外すメッシュ"))
	TArray<TObjectPtr<UStaticMesh>> PaleMeshes;

	/** 這い出す物の大きさ（ポスターの何倍か） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生える物の大きさの倍率"))
	float SproutScale = 1.7f;

	/** 草・茎・芽・蔦の物だけさらに何倍にするか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "草や茎の大きさの追加倍率"))
	float GrassScale = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|4. 這い出す物", meta=(DisplayName="草のサイズのばらつき（倍率）", EditCondition="bDriftMotion", EditConditionHides))
	FSproutLiquidRange GrassSizeVariation = {0.8f, 1.2f};

	/** 草・蔦の物が選ばれる割合（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "草や茎が選ばれる割合"))
	float GrassShare = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|4. 這い出す物", meta=(DisplayName="草の成長音"))
	FSproutGrowthSound GrassGrowthSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|4. 這い出す物", meta=(DisplayName="茎の成長音"))
	FSproutGrowthSound StemGrowthSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> GrassRenderAttenuation;

	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> StemRenderAttenuation;

	/** 生える間隔の倍率：転がり始め（まばら）→ 終わり（密）。段々と増えていく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生える間隔の倍率（X: 序盤、Y: 終盤）"))
	FVector2D SproutSpacingRamp = FVector2D(2.6f, 0.65f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "地球が通ってから生えるまでの遅れ（秒）"))
	float SproutDelay = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "せり上がる時間（秒）"))
	float EmergeSeconds = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "つぼみが開く時間（秒）"))
	float BudOpenSeconds = 1.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "つぼみの巻き込みの強さ"))
	float BudCurl = 3.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "出現直後に伸びる強さ"))
	float SproutOvershoot = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "出現後につぶれる強さ"))
	float SproutSquash = 0.22f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生える物の弾む揺れの強さ"))
	float SproutJelly = 0.24f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|4. 這い出す物", meta = (DisplayName = "生えるときの傾きの幅（度）"))
	float WriggleDeg = 16.f;

	// ---------------------------------------------------------------- 5. 物の雨
	/** ポスターの空に浮かぶ物（雨の見本。最後のメインビジュアルでは上から降りてきてこの位置に着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "ポスターの空に浮かぶ物"))
	TArray<FSproutRollItem> SkyItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "地面に降る物の数"))
	int32 RainCount = 22;

	/** レンズのすぐ前をふんわり落ちていく物の数（ボケて手前に見える） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 雨", meta = (DisplayName = "レンズの手前を降りる物の数"))
	int32 NearCount = 5;

	/** 床に着いてから、はじけて消えるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "着地からはじけるまでの時間（秒）"))
	float RainPopDelay = 0.15f;

	/** 雨が降り始める時刻（秒）。転がりの終盤だけ降る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "降り始める時刻（秒）"))
	float RainStart = 15.f;

	/** 床の手前でふわっと速さが落ちる時間（秒。空気の抵抗。大きいほどゆっくり着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "着地手前で減速する時間（秒）"))
	float RainSettle = 0.9f;

	/** はじけた時に飛び散る丸（v4 と同じ Niagara）と、物ごとのメインカラー */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "はじける粒のエフェクト"))
	TObjectPtr<UNiagaraSystem> SporeSystem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "はじける粒の色（メッシュごと）"))
	TMap<TObjectPtr<UStaticMesh>, FLinearColor> MainColors;

	/** 落ちる速さ（cm/秒、最小・最大） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "落下速度の範囲（cm/秒）"))
	FVector2D RainSpeed = FVector2D(55.f, 95.f);

	/** カメラのすぐ前を縦に横切る物：始まり・かかる秒数・カメラからの距離・大きさ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "レンズの前を横切り始める時刻（秒）"))
	float CrossTime = 20.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "レンズの前を横切る時間（秒）"))
	float CrossSeconds = 1.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "横切る物とレンズの距離（cm）"))
	float CrossDistance = 115.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "横切る物の大きさ（cm）"))
	float CrossSize = 80.f;

	/** メインビジュアルで空の物が降りてくる速さ（cm/秒。30 秒でポスターの位置に着く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|5. 物の雨", meta = (DisplayName = "本編のポスター画面で沈む速さ（cm/秒）"))
	float SkyFallSpeed = 60.f;

	// ---------------------------------------------------------------- 6. カメラ
	/** カット 1：カメラの向き（ポスターのカメラの向きに足す、度）・距離・見下ろす角度 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "導入カメラの左右角度（度）"))
	float Cut1YawOffset = 25.f;

	/** メインのライトが照らす向き（度）。カメラはいつも地球の明るい側から撮る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "光が当たる向きの基準（度）"))
	float LightYaw = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "導入カメラと地球の距離（cm）"))
	float Cut1Distance = 1050.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "導入カメラの見下ろし角（度）"))
	float Cut1Pitch = 26.f;

	/** カット 2：地球からの距離・見下ろす角度・正面からずらす角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "追従カメラと地球の距離（cm）"))
	float Cut2Distance = 820.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "追従カメラの見下ろし角（度）"))
	float Cut2Pitch = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "追従カメラの左右角度（未使用）"))
	float Cut2SideDeg = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "ポスター画面のカメラ位置（cm）"))
	FVector PosterCamLocation = FVector(-775.4f, 70.9f, 719.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "ポスター画面のカメラの向き（度）"))
	FRotator PosterCamRotation = FRotator(-13.f, -5.2f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "ポスター画面の焦点距離（mm）"))
	float PosterFocal = 33.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|6. カメラ", meta = (DisplayName = "ポスター画面のセンサー縦ずれ（mm）"))
	float PosterSensorOffset = 4.37f;

	// ---------------------------------------------------------------- 7. 白・ロゴ・タイトル
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白へのフェード開始（秒）"))
	float WhiteFadeStart = 21.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白へのフェード完了（秒）"))
	float WhiteFadeEnd = 21.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ロゴが現れる時刻（秒）"))
	float LogoStartTime = 21.7f;

	/** 真っ白の間にロゴが消え、カメラがポスターの構図に切り替わる時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ポスター画面への切り替え時刻（秒）"))
	float PosterCutTime = 23.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白から映像が見え始める時刻（秒）"))
	float WhiteOutStart = 24.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白から映像が見えるまでの時間（秒）"))
	float WhiteOutSeconds = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白の明るさ"))
	float WhiteBrightness = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SPROUT v5|7. 白・ロゴ・タイトル", meta=(DisplayName="つなぎカード"))
	FSproutTransitionCard TransitionCard;

	/** ⑤のロゴ（画像が届くまでの仮の文字） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "代替ロゴの文字"))
	FString LogoText = TEXT("SPROUT");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "代替ロゴの文字色"))
	FLinearColor LogoColor = FLinearColor(0.16f, 0.16f, 0.16f, 1.f);

	/** ⑤のロゴ画像（届いたらここに入れる。あれば文字の代わりに使う） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ロゴ画像"))
	TObjectPtr<UTexture2D> LogoTexture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ロゴの横幅（画面に対する比率）"))
	float LogoWidth = 0.76f;

	/** ロゴが白からふわっと出る秒数・白に溶けて消える秒数、タイトルが白から出る秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ロゴが現れる時間（秒）"))
	float LogoFadeIn = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ロゴが消える時間（秒）"))
	float LogoFadeOut = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルが現れる時間（秒）"))
	float TitleFadeIn = 0.6f;

	/** ⑥のタイトル（ポスターの SPROUT と展示の文字。ポスターと同じく下に置く。出るときの動きはなし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトル画像"))
	TObjectPtr<UTexture2D> TitleTexture;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルと画像ロゴの明るさ"))
	float TitleBrightness = 1.9f;

	/** タイトルの幅（画面の幅に対して）と中心の高さ（画面の上から 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルの横幅（画面に対する比率）"))
	float TitleWidth = 0.927f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルの縦位置（上端が0）"))
	float TitleY = 0.893f;

	/** タイトルが出始めるのを、ポスター画面への切り替えからずらす秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルが出始めるまでの遅れ（秒）", ClampMin = "0"))
	float TitleDelay = 0.f;

	/** タイトルを床の上の物（地球や生き物）の後ろに置く。物が重なった所はタイトルが隠れる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "タイトルを物の後ろに置く"))
	bool bTitleBehindObjects = false;

	/** 床（床の高さ）からこの高さより上にある物の後ろにタイトルが隠れる（cm）。虹の床がタイトルを隠すときは大きくする */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "物とみなす床からの高さ（cm）", EditCondition = "bTitleBehindObjects"))
	float TitleBehindHeight = 8.f;

	/** ポスターの虹の床（メインビジュアルだけ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "ポスター画面の虹の床"))
	FSproutRollItem RainbowFloor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白・ロゴ・タイトルを表示するカメラ"))
	TObjectPtr<ACineCameraActor> OverlayCamera;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "代替ロゴ文字のマテリアル"))
	TObjectPtr<UMaterialInterface> TextMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|7. 白・ロゴ・タイトル", meta = (DisplayName = "白・ロゴ・タイトルのマテリアル"))
	TObjectPtr<UMaterialInterface> OverlayMaterial;

	// ---------------------------------------------------------------- 8. 見た目・色味
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "柔らかい変形用のマテリアル対応表"))
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> JellyMaterialMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "背景のマテリアル"))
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

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "色数をまとめるマテリアル"))
	TObjectPtr<UMaterialInterface> ColorUnifyMaterial;

	/** 最後の場面用のマップで使う：このカメラの見た目（色・ぼけ・明るさ）を毎フレーム写す */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v5|8. 見た目", meta = (DisplayName = "見た目をコピーする参照カメラ"))
	TObjectPtr<ACineCameraActor> PostProcessSource;

	// ---------------------------------------------------------------- functions
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetCameraPoseAt(float Seconds, FVector& OutLocation, FRotator& OutRotation);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetFocusAt(float Seconds, float& OutDistance, float& OutAperture);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void GetLensAt(float Seconds, float& OutFocal, float& OutSensorOffset);

	UFUNCTION(BlueprintCallable, Category="SPROUT v5")
	bool GetDriftFeatureAt(float Seconds, FVector& OutCenter);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	TMap<FString, float> GetKeyEventTimes();

	// Flyby v2: lets a script find falling objects that pass right in front of the camera.
	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	int32 GetPieceCount();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	bool GetPieceInfoAt(int32 Index, float Seconds, FVector& OutCenter, float& OutSize, int32& OutRole, FString& OutMesh);

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SPROUT v5")
	FString DumpPlan();

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "SPROUT v5")
	void RebuildPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void EvaluateAt(float Seconds);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v5")
	void SetTimelineSeconds(float NewSeconds);

	virtual void OnConstruction(const FTransform& Transform) override;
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

	UPROPERTY()
	TObjectPtr<UMaterialInterface> TransitionCardMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TransitionCardMID;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> TransitionCardText;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ColorUnifyMID;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> OverlayParent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> FxComps;

	TArray<FSproutRollPiece> Pieces;
	int32 EarthIndex = INDEX_NONE;
	int32 DriftFeatureIndex = INDEX_NONE;
	bool bPlanBuilt = false;
	bool bTransitionCardHasArtwork = false;
	bool bUseFlybyEndingFall = false;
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
	bool UsesTransitionCard() const;
	void EvaluateTransitionCard(UCineCameraComponent* Camera, float T);
	void CreateTransitionCardText();
	void ApplyColorGrade();

	float RollDistance(float T) const;
	float TimeAtDistance(float S) const;
	void PathAt(float S, FVector2D& OutXY, float& OutYaw, FQuat& OutRot) const;
	float HopHeight(float T, float* OutVz = nullptr, float* OutSinceImpact = nullptr, float* OutStrength = nullptr) const;
	FVector EarthCenterAt(float T, bool bWithHop) const;
	bool PiecePose(const FSproutRollPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp, float& OutBloom) const;
	void EarthSoft(float T, FVector& OutPivot, FVector& OutScale, float& OutJellyTime, float& OutJellyAmp) const;
	void CameraPose(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const;
};
