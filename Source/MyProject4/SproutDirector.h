// SPROUT: a 30-second sprouting film, driven entirely by Sequencer time.
//
// ASproutDirector owns every visible piece of the film (sprouts, the rainbow floor, falling objects, the Earth, the
// logo). The Level Sequence keys one float, TimelineSeconds (0 -> 30). Everything on screen is a pure function of that
// number and of a plan built once from RandomSeed, so scrubbing, seeking and Movie Render Queue all show the same frame
// for the same time. Nothing integrates state frame by frame, and there is no physics.
//
// 仕組み（日本語）:
//   シーケンスが「今は何秒目か」(TimelineSeconds) だけを送ります。発芽・虹の線・落下・変化・地球・ロゴは
//   すべて その秒数から計算されるので、どこから再生しても同じ絵になります（MRQ でも同じ）。
//   調整できる値は Details パネルの「SPROUT|...」カテゴリにあります。
//
// Spec name mapping (指示書の仮の名前との対応):
//   BP_SproutDirector       -> ASproutDirector (this actor: timeline, plan, evaluation, debug)
//   BP_SproutObject         -> FSproutPiece + SproutMath::SproutPose (Hidden/Emerging/Overshoot/Settling/Idle/...)
//   BP_RainbowGrowth        -> FSproutRainbowField + the floor material MI_SproutRainbowFloor (reveal along the lines)
//   BP_FallingObject        -> FSproutPiece (Role Faller) + SproutMath::FallPose (Gravity / Bounce / Flutter)
//   BP_ObjectTransformation -> PlanFalls() contact events + TransformOut / Result pieces + colour waves on the lines
//   BP_EarthGrowth          -> EvaluateEarth() + MI_SproutEarth
//   BP_PosterTransition     -> the floater drop-in, Earth settle and logo move in CUT 07
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SproutDirector.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture2D;
class ACineCameraActor;

/** 発芽オブジェクトの状態（デバッグ表示用） */
UENUM(BlueprintType)
enum class ESproutState : uint8
{
	Hidden,
	Emerging,
	Overshoot,
	Settling,
	Idle,
	Falling,
	Transforming,
	Absorbed
};

/** 落下のしかた */
UENUM(BlueprintType)
enum class ESproutFallMode : uint8
{
	Gravity,
	Bounce,
	Flutter
};

/** そのオブジェクトの役割 */
UENUM(BlueprintType)
enum class ESproutRole : uint8
{
	FirstSprout,     // CUT 01 の最初の芽
	PosterGround,    // ポスターの床の上の物（最後まで残る）
	PosterFloater,   // ポスターの空中の物（CUT 07 で落ちてきて止まる）
	Extra,           // 線から発芽する物（あとで地球に吸い込まれる）
	Faller,          // CUT 04 で上から降る物
	Result,          // 接触で生まれた物
	ProtoEarth       // 地球のもとになる球
};

/** One object of the poster composition, recorded from /Game/NewMap by Tools/Sprout/setup_sprout_level.py. */
USTRUCT(BlueprintType)
struct FSproutPosterItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	TObjectPtr<UStaticMesh> Mesh = nullptr;

	/** Per-slot materials (empty slot = the mesh's own). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	TArray<TObjectPtr<UMaterialInterface>> Materials;

	/** World transform in the poster. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	FTransform Transform;

	/** In the air in the poster (drops in during CUT 07). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	bool bFloating = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	FString Label;
};

/** 特定の組み合わせの変化先（A と B が接触すると Result になる。順番は問わない） */
USTRUCT(BlueprintType)
struct FSproutTransformRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	TObjectPtr<UStaticMesh> MeshA = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	TObjectPtr<UStaticMesh> MeshB = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT")
	TObjectPtr<UStaticMesh> Result = nullptr;
};

/** One planned piece. Plain data: its whole life is decided when the plan is built. */
struct FSproutPiece
{
	ESproutRole Role = ESproutRole::Extra;
	UStaticMesh* Mesh = nullptr;
	TArray<UMaterialInterface*> Materials;
	FTransform Home;                 // where it rests (world)
	FVector LocalPivot = FVector::ZeroVector;  // bottom centre in mesh space: sprouts grow and squash about it
	FVector LocalCenter = FVector::ZeroVector; // bounds centre in mesh space
	float Radius = 20.f;             // footprint radius (cm, world)
	float Height = 40.f;             // world height (cm)
	float Birth = 1e9f;              // sprout start, or fall start for fallers
	float Land = 1e9f;               // fallers: the moment of contact (last touch for Bounce)
	float FirstTouch = 1e9f;         // fallers: first touch of the ground
	float End = 1e9f;                // start of the disappearance
	uint8 EndKind = 0;               // 0 stays, 1 transforms away, 2 is absorbed by the Earth
	float EndDuration = 0.5f;
	float Overshoot = 1.2f;          // sprout overshoot
	ESproutFallMode FallMode = ESproutFallMode::Gravity;
	float FallHeight = 900.f;
	FVector FallFrom = FVector::ZeroVector;    // bounce: where the first touch happens (world, on the ground)
	FVector2D SwayDir = FVector2D(1, 0);
	float Phase = 0.f;               // per-piece random phase 0..1
	float Spin = 0.f;                // tumble speed (deg/s)
	bool bWobble = false;            // a small idle wobble (only some pieces)
	int32 Target = INDEX_NONE;       // fallers: the piece they hit
	int32 Generation = 0;            // contact depth (results of results ...), capped
	float AbsorbArrive = 1e9f;
	float DistOnLine = -1.f;         // geodesic distance along the rainbow line at its foot (cm)
	int32 Comp = INDEX_NONE;         // index into PieceComps
};

/** The rainbow distance field (Content/Sprout/Data/RainbowDist.bin): distance along the lines from the seed. */
struct FSproutRainbowField
{
	int32 Res = 0;
	TArray<float> Dist;              // Res*Res, -1 = no line in that cell
	TArray<int32> LineCells;         // cells with a line, sorted by distance
	FVector2D Center = FVector2D(290, -160);
	float YawDeg = 37.f;
	float Size = 900.f;

	bool IsValid() const { return Res > 0 && Dist.Num() == Res * Res; }
	bool WorldToCell(const FVector2D& W, int32& OutX, int32& OutY) const;
	FVector2D CellToWorld(int32 X, int32 Y) const;
	/** Distance (cm) at a world point: the nearest line cell within SearchCells, else -1. */
	float DistanceAt(const FVector2D& W, int32 SearchCells = 24) const;
};

USTRUCT()
struct FSproutWave
{
	GENERATED_BODY()
	float Time = 0.f;
	float CenterCm = 0.f;
	float Strength = 1.f;
};

UCLASS(ClassGroup = (Sprout), meta = (DisplayName = "SPROUT Director"))
class MYPROJECT4_API ASproutDirector : public AActor
{
	GENERATED_BODY()

public:
	ASproutDirector();

	// ------------------------------------------------------------------ time (Sequencer drives this)

	/** 今は何秒目か。Level Sequence がこの値を 0 → 30 にキーで動かします。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT|1. 時間", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float TimelineSeconds = 0.f;

	/** Sequencer calls this setter (Set + property name) whenever it writes TimelineSeconds. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	void SetTimelineSeconds(float NewSeconds);

	/** 映像の長さ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|1. 時間", meta = (ClampMin = "5"))
	float TotalDuration = 30.f;

	/** ランダムの種。同じ数なら毎回同じ映像になります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|1. 時間")
	int32 RandomSeed = 7;

	// ------------------------------------------------------------------ sprouting

	/** 線から発芽する物の候補 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	TArray<TObjectPtr<UStaticMesh>> SproutMeshes;

	/** 最初の 1 個の芽（CUT 01） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	TObjectPtr<UStaticMesh> FirstSproutMesh = nullptr;

	/** 最初の芽が出始める時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	float FirstSproutTime = 0.6f;

	/** 最初の芽の大きさ（いちばん長い辺の cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	float FirstSproutSizeCm = 55.f;

	/** 地面から出てくる時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽", meta = (ClampMin = "0.1"))
	float SproutDuration = 0.45f;

	/** 出てきた瞬間に一時的に大きくなる倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽", meta = (ClampMin = "1"))
	float SproutOvershoot = 1.2f;

	/** 発芽の間隔（秒）。この値まで だんだん短くなります（最初はこの約 2 倍）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽", meta = (ClampMin = "0.03"))
	float SproutInterval = 0.25f;

	/** 発芽する物の基準の大きさ（いちばん長い辺の cm）。これに Min〜Max を掛けます。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	float SproutBaseSizeCm = 42.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	float MinObjectScale = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽")
	float MaxObjectScale = 1.5f;

	/** 線から発芽する物・降る物・変化で生まれる物の 合計の上限（ポスターの物は別） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽", meta = (ClampMin = "0"))
	int32 MaxObjectCount = 100;

	/** 待機中に小さく揺れる物の割合（0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|2. 発芽", meta = (ClampMin = "0", ClampMax = "1"))
	float IdleWobbleShare = 0.3f;

	// ------------------------------------------------------------------ rainbow lines

	/** 虹の線が伸び始める時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowStartTime = 3.0f;

	/** 虹の線が全部つながる時刻（秒）。ポスターの線と同じになります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowCompleteTime = 24.0f;

	/** 線の伸びる速さの倍率（1 = ふつう）。大きいほど早く広がります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線", meta = (ClampMin = "0.1"))
	float RainbowGrowthSpeed = 1.f;

	/** 伸びている先端の光の強さ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowTipGlow = 1.6f;

	/** 先端の光の幅（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowTipWidthCm = 10.f;

	/** 接触したときに線を走る色の波の強さ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowWaveStrength = 1.2f;

	/** 色の波の速さ（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float RainbowWaveSpeedCm = 320.f;

	/** 発芽が線の先端から遅れる時間（秒）。線が通ったあとに芽が出ます。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|3. 虹の線")
	float SproutBehindTipSeconds = 0.12f;

	// ------------------------------------------------------------------ falling and transformation

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	TArray<TObjectPtr<UStaticMesh>> FallingMeshes;

	/** 変化してできる物の候補（下の組み合わせに当てはまらないとき） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	TArray<TObjectPtr<UStaticMesh>> TransformMeshes;

	/** 特定の組み合わせの変化先 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	TArray<FSproutTransformRule> TransformRules;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	float FallStartTime = 13.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	float FallEndTime = 18.0f;

	/** 降ってくる間隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化", meta = (ClampMin = "0.05"))
	float FallInterval = 0.25f;

	/** 降り始める高さ（地面から cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	float FallHeight = 900.f;

	/** ふつうに落ちる / 弾む / ひらひら の割合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化")
	FVector FallModeWeights = FVector(1.f, 1.f, 1.f);

	/** 降った物が地上の物に当たらず そのまま着地する割合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化", meta = (ClampMin = "0", ClampMax = "1"))
	float FallMissShare = 0.25f;

	/** 変化にかける時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化", meta = (ClampMin = "0.1"))
	float TransformDuration = 0.5f;

	/** 変化してできる物は 元の大きい方のこの倍 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化", meta = (ClampMin = "1"))
	float GrowthMultiplier = 1.25f;

	/** 変化の連鎖の最大回数（無限に連鎖しないように） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|4. 落下と変化", meta = (ClampMin = "1"))
	int32 MaxTransformChain = 3;

	// ------------------------------------------------------------------ Earth

	/** 地球のもとになる球の候補（変化を重ねてこの順に大きくなります） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	TArray<TObjectPtr<UStaticMesh>> ProtoEarthMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthStartTime = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthCompleteTime = 22.0f;

	/** 生まれたときの地球の大きさ（ポスターの地球に対する倍率） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthBirthScale = 0.22f;

	/** 吸い込み終わったときの大きさ（同上） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthAbsorbedScale = 0.75f;

	/** いちばん大きくなったときの大きさ（同上）。カメラはこれが画面の約 95% になる位置に置いてあります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthMaxScale = 1.6f;

	/** 巨大化するときに地球が浮き上がる高さ（cm）。周りの物とぶつからないように。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthHeroLiftCm = 140.f;

	/** 自転の速さ（度/秒）。最後のフレーム（30 秒）でポスターと同じ向きになるように回ります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float EarthRotationSpeed = 8.f;

	/** 吸い込まれる物が飛ぶ時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|5. 地球")
	float AbsorbFlightSeconds = 0.75f;

	// ------------------------------------------------------------------ logo and poster

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float LogoStartTime = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float PosterTransitionTime = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float PosterCompleteTime = 27.0f;

	/** 仮のロゴの文字（ロゴ画像を入れると、そちらが使われます） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	FString LogoText = TEXT("SPROUT");

	/** ロゴ画像（背景が透明な PNG を読み込んで ここに入れる）。空なら上の文字を使います。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	TObjectPtr<UTexture2D> LogoTexture = nullptr;

	/** 仮の副題・展示情報（英数字のみ。日本語は画像にして入れてください） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	FString SubtitleText = TEXT("SUBTITLE / EXHIBITION INFO (TBD)");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	FLinearColor LogoColor = FLinearColor(0.02f, 0.18f, 0.85f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	FLinearColor SubtitleColor = FLinearColor(0.02f, 0.18f, 0.85f, 1.f);

	/** CUT 06 のロゴの横幅（画面の横幅に対する割合） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float LogoHeroWidth = 0.78f;

	/** 最後のロゴの横幅（同上） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float LogoFinalWidth = 0.62f;

	/** 最後のロゴの中心の高さ（画面の上から 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float LogoFinalY = 0.11f;

	/** 副題の横幅（画面の横幅に対する割合） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float SubtitleWidth = 0.6f;

	/** 空中の物が上から入ってくる距離（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	float FloaterDropCm = 700.f;

	/** 映像のカメラ（シーケンスで動かすカメラ）。最後はポスターと同じ構図になります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|6. ロゴとポスター")
	TObjectPtr<ACineCameraActor> FinalCamera = nullptr;

	// ------------------------------------------------------------------ scene data (filled by the setup script)

	/** ポスターの物（/Game/NewMap から setup_sprout_level.py が記録） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TArray<FSproutPosterItem> PosterItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	FSproutPosterItem EarthItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	FSproutPosterItem FloorItem;

	/** 伸びる虹の線のマテリアル（MI_SproutRainbowFloor） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TObjectPtr<UMaterialInterface> FloorRevealMaterial = nullptr;

	/** 地球が育つマテリアル（MI_SproutEarth） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TObjectPtr<UMaterialInterface> EarthGrowMaterial = nullptr;

	/** 文字のマテリアル（M_SproutText） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TObjectPtr<UMaterialInterface> TextMaterial = nullptr;

	/** ロゴ画像用のマテリアル（M_SproutLogoImage） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TObjectPtr<UMaterialInterface> LogoImageMaterial = nullptr;

	/** まわり一面の白（大きな球の内側に貼る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	TObjectPtr<UMaterialInterface> VoidMaterial = nullptr;

	/** 地面の高さ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	float GroundZ = 290.f;

	/** 虹の距離データ（Content 下のファイル） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	FString RainbowDataFile = TEXT("Sprout/Data/RainbowDist.bin");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	int32 RainbowDataRes = 512;

	/** 線の始点から いちばん遠い所までの距離（cm）。マテリアルの DistMaxCm と同じ値。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	float RainbowDistMaxCm = 5000.f;

	/** 線の始点（最初の芽が出る所） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|7. 場面データ")
	FVector2D RainbowSeed = FVector2D(398, -83);

	// ------------------------------------------------------------------ debug

	/** エディタで下の「確認用の秒数」を表示する（シーケンスを開いていないとき用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|8. デバッグ")
	bool bUsePreviewTime = false;

	/** 確認用の秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|8. デバッグ", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float PreviewTime = 0.f;

	/** 画面の左上に 今の秒数と CUT 番号を出す（書き出しには写ります。確認用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|8. デバッグ")
	bool bShowDebugText = false;

	/** ゲームで シーケンスなしに 自動で時間を進める（ふつうは オフ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT|8. デバッグ")
	bool bAutoPlayWithoutSequence = false;

	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "最初からリセット"))
	void DebugResetToStart();

	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "全体を再生"))
	void DebugPlayAll();

	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "再生を止める"))
	void DebugStop();

	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT01 最初の発芽"))
	void DebugCut1() { DebugPlayCut(1); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT02 虹の線と連鎖発芽"))
	void DebugCut2() { DebugPlayCut(2); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT03 世界の拡張"))
	void DebugCut3() { DebugPlayCut(3); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT04 落下と変化"))
	void DebugCut4() { DebugPlayCut(4); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT05 地球の誕生"))
	void DebugCut5() { DebugPlayCut(5); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT06 ロゴ"))
	void DebugCut6() { DebugPlayCut(6); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "CUT07 ポスターへ"))
	void DebugCut7() { DebugPlayCut(7); }
	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "最終ポスター構図を確認"))
	void DebugShowFinal();

	UFUNCTION(CallInEditor, Category = "SPROUT|8. デバッグ", meta = (DisplayName = "計画を作り直す"))
	void RebuildPlan();

	/** Plays one cut (1..7) in the editor viewport, or 0 for everything. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	void DebugPlayCut(int32 Cut);

	/** CUT number (1..7) of a time. */
	UFUNCTION(BlueprintPure, Category = "SPROUT")
	int32 GetCutAt(float Seconds) const;

	/** Moves everything to this time now. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	void EvaluateAt(float Seconds);

	/** Event times worth a marker / a sound (name -> seconds), for the setup script and the sound designer. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	TMap<FString, float> GetKeyEventTimes();

	/** Debug: state of piece i at time t. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	ESproutState GetPieceState(int32 Index, float Seconds) const;

	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	int32 GetPieceCount() const { return Pieces.Num(); }

	/** The Earth's world centre and radius at a time (for the camera script). */
	UFUNCTION(BlueprintCallable, Category = "SPROUT")
	void GetEarthSphereAt(float Seconds, FVector& OutCenter, float& OutRadius);

	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Destroyed() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	UPROPERTY(VisibleAnywhere, Category = "SPROUT")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComps;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FloorComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> EarthComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VoidComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LogoPlaneComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> LogoTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> SubtitleComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> DebugTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FloorMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EarthMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SubtitleMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoImageMID;

	TArray<FSproutPiece> Pieces;
	TArray<FSproutWave> Waves;
	TArray<float> AbsorbArrivals;    // sorted arrival times at the Earth
	TArray<float> SpinTable;         // Earth spin angle (deg) per 1/100 s
	FSproutRainbowField Field;
	TArray<FVector2D> RevealKeys;    // (time, fraction of RainbowDistMaxCm)
	int32 ProtoFinal = INDEX_NONE;   // the proto-Earth piece that turns into the Earth
	bool bPlanBuilt = false;
	bool bPreviewPlaying = false;
	float PreviewPlayEnd = 30.f;
	float LastEvaluated = -1.f;
	float GameClock = 0.f;

	void BuildPlan();
	void ClearComponents();
	void LoadRainbowField();
	void PlanPosterPieces(FRandomStream& Rng);
	void PlanExtras(FRandomStream& Rng);
	void PlanProtoEarth(FRandomStream& Rng);
	void PlanFalls(FRandomStream& Rng);
	void PlanAbsorption(FRandomStream& Rng);
	void BuildSpinTable();
	void CreateComponents();

	float RevealFraction(float T) const;
	float RevealCm(float T) const;
	float TimeWhenRevealed(float DistCm) const;
	bool IsFree(const FVector2D& P, float R, float From, float To, int32 Ignore = INDEX_NONE) const;
	bool AliveAt(const FSproutPiece& P, float T) const;
	UStaticMesh* PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng) const;
	UStaticMesh* ResultMeshFor(UStaticMesh* A, UStaticMesh* B, FRandomStream& Rng) const;
	void InitPieceGeometry(FSproutPiece& P, UStaticMesh* Mesh, const FTransform& Home) const;
	float SizeToScale(UStaticMesh* Mesh, float SizeCm) const;
	int32 AddPiece(const FSproutPiece& P);
	void AddWave(float Time, const FVector2D& At, float Strength);

	float EffectiveTime() const;
	void Evaluate(float T);
	void EvaluatePieces(float T);
	void EvaluateFloor(float T);
	void EvaluateEarth(float T);
	void EvaluateTexts(float T);
	bool PiecePose(const FSproutPiece& P, float T, FTransform& Out, ESproutState* OutState = nullptr) const;
	float EarthScaleAt(float T) const;
	float EarthLiftAt(float T) const;
	float EarthSpinAt(float T) const;
	FTransform EarthTransformAt(float T) const;
	FVector EarthCenterAt(float T) const;
};
