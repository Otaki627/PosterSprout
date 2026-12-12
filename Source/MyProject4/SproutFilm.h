// SPROUT v2: the two-cut film.
//   Cut 1 (0-24 s): a jelly pop at the centre, objects sprouting around it, a rain of objects; whenever objects touch
//   they merge into a new, bigger object (like a merge puzzle), flowing naturally toward the centre until the last
//   merge at the centre becomes the Earth, which grows to fill the frame; fade to white; the logo.
//   Cut 2 (24-30 s): out of white into the finished poster composition, moving quietly.
//
// Same rule as v1 (ASproutDirector): the Level Sequence keys one float, TimelineSeconds. Every pose is a closed-form
// function of that time and of a plan built once from RandomSeed, so scrubbing, seeking and Movie Render Queue agree.
// The merges are planned up front by a small deterministic simulation (BuildPlan), never integrated per frame.
//
// 仕組み（日本語）:
//   シーケンスが「今は何秒目か」(TimelineSeconds) だけを送り、全部の動きはその秒数から計算されます。
//   くっつく順番は 最初に一度だけ（ランダムの種から）計算しておくので、どこから再生しても同じ絵になります。
//   調整できる値は Details パネルの「SPROUT v2|...」にあります。v1（ASproutDirector）とは別のクラスです。
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SproutDirector.h"
#include "SproutFilm.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class ACineCameraActor;
class UCineCameraComponent;

/** v2 の物の役割 */
UENUM(BlueprintType)
enum class ESproutFilmRole : uint8
{
	Hero,        // 最初にプルンと出る中央の物
	Sprout,      // 周りから生える物
	Faller,      // 雨のように降る物
	Merged,      // くっついてできた物
	Earth,       // 最後に中央でできる地球（カット1）
};

struct FSproutFilmPiece
{
	ESproutFilmRole Role = ESproutFilmRole::Sprout;
	UStaticMesh* Mesh = nullptr;
	TArray<UMaterialInterface*> Materials;
	FTransform Home;                   // resting transform (world), bottom on the ground
	FVector LocalPivot = FVector::ZeroVector;
	FVector LocalCenter = FVector::ZeroVector;
	float Radius = 20.f;               // footprint radius (world cm)
	float Height = 40.f;
	float SizeCm = 40.f;               // longest side (world cm)
	float Birth = 1e9f;                // pop start (fallers: release)
	float Land = 1e9f;                 // fallers: touch-down on the ground
	float Ready = 1e9f;                // planning: from when it may merge
	// Merging: slides from Home toward MoveTo between MoveStart and End, then squashes into the new object.
	float MoveStart = 1e9f;
	float End = 1e9f;
	FVector MoveTo = FVector::ZeroVector;      // where its pivot goes (world, on the ground)
	int32 MergedInto = INDEX_NONE;
	float PopFrom = 0.f;               // size the pop starts from (0 = out of the ground, ~0.6 = a merge)
	float PopDuration = 0.5f;
	float PopDecay = 4.f;
	float Overshoot = 1.25f;
	float JellyAmp = 0.35f;
	ESproutFallMode FallMode = ESproutFallMode::Gravity;
	float FallHeight = 700.f;
	FVector2D SwayDir = FVector2D(1, 0);
	float Phase = 0.f;
	float Spin = 0.f;
	float HopTime = 0.f;               // bounce fallers: time spent hopping after the first touch
	bool bNear = false;                // fallers: lands on top of an object and merges with it
	bool bCenter = false;              // the object at the centre (the one that becomes the Earth)
	bool bPlaced = false;              // Home is final (fallers get their landing spot during planning)
	int32 Depth = 0;                   // how many merges made it
	int32 Comp = INDEX_NONE;
	TArray<int32> Mids;                // PieceMids indices, one per jelly slot
};

UCLASS(ClassGroup = (Sprout), meta = (DisplayName = "SPROUT v2 Film Director"))
class MYPROJECT4_API ASproutFilmDirector : public AActor
{
	GENERATED_BODY()

public:
	ASproutFilmDirector();

	// ------------------------------------------------------------------ time
	/** 今は何秒目か。Level Sequence がこの値を 0 → 30 にキーで動かします。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v2|1. 時間", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float TimelineSeconds = 0.f;

	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	void SetTimelineSeconds(float NewSeconds);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|1. 時間")
	float TotalDuration = 30.f;

	/** カット1 → カット2 に切り替わる時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|1. 時間")
	float CutTime = 24.f;

	/** ランダムの種。同じ数なら毎回同じ映像になります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|1. 時間")
	int32 RandomSeed = 11;

	// ------------------------------------------------------------------ the first pop
	/** 最初にプルンと出る物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン")
	TObjectPtr<UStaticMesh> HeroMesh = nullptr;

	/** 中央の場所（地面の上） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン")
	FVector CenterLocation = FVector(290.f, -160.f, 290.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン")
	float HeroStartTime = 0.15f;

	/** 最初の物のプルンの長さ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン", meta = (ClampMin = "0.3"))
	float HeroPopSeconds = 2.0f;

	/** 最初の物の大きさ（いちばん長い辺の cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン")
	float HeroSizeCm = 70.f;

	/** プルンの揺れの強さ（頂点が揺れる量 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|2. 最初のプルン", meta = (ClampMin = "0", ClampMax = "1"))
	float JellyStrength = 0.45f;

	// ------------------------------------------------------------------ sprouting around
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	TArray<TObjectPtr<UStaticMesh>> SproutMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float SproutStartTime = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float SproutEndTime = 7.0f;

	/** 生える数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える", meta = (ClampMin = "0"))
	int32 SproutCount = 30;

	/** 中央からの距離（cm）：近い所から遠い所へ広がります */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float SproutRingMinCm = 80.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float SproutRingMaxCm = 300.f;

	/** 生える物の大きさ（いちばん長い辺の cm）と、それに掛けるランダムの幅 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float SproutSizeCm = 52.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float MinObjectScale = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える")
	float MaxObjectScale = 1.4f;

	/** 生える物・くっついてできた物のプルンの長さ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える", meta = (ClampMin = "0.2"))
	float SproutPopSeconds = 1.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|3. 周りから生える", meta = (ClampMin = "1"))
	float SproutOvershoot = 1.25f;

	// ------------------------------------------------------------------ rain
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	TArray<TObjectPtr<UStaticMesh>> FallingMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float FallStartTime = 7.0f;

	/** 最後の物が降り始める時刻（秒）。このあとは くっつくだけ。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float FallEndTime = 14.5f;

	/** 降る間隔（秒）。最初はこの約 2 倍で、だんだん この値まで短くなります。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨", meta = (ClampMin = "0.03"))
	float FallInterval = 0.13f;

	/** 降る物の大きさ（スケール値） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float FallScaleMin = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float FallScaleMax = 0.5f;

	/** 降り始める高さ（地面から cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float FallHeight = 650.f;

	/** ふつうに落ちる / 弾む / ひらひら の割合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	FVector FallModeWeights = FVector(1.f, 0.7f, 0.6f);

	/** 降る範囲（中央からの半径 cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨")
	float RainRadiusCm = 320.f;

	/** 降った物が 既にある物のすぐ隣に落ちる割合（隣に落ちると すぐくっつきます） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|4. 雨", meta = (ClampMin = "0", ClampMax = "1"))
	float RainNearShare = 0.6f;

	// ------------------------------------------------------------------ merging
	/** くっついてできる物の候補 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	TArray<TObjectPtr<UStaticMesh>> MergeMeshes;

	/** 大きくなってきた物の候補（星や惑星っぽい物。最後は地球へ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	TArray<TObjectPtr<UStaticMesh>> LargeMergeMeshes;

	/** この大きさ（cm）を超えたら 上の「大きくなってきた物」から選びます */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	float LargeSizeCm = 140.f;

	/** 特定の組み合わせの変化先（A と B がくっつくと Result になる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	TArray<FSproutTransformRule> TransformRules;

	/** くっつき始める時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	float MergeStartTime = 7.4f;

	/** くっついてできた物の大きさ：体積を足した大きさに さらにこの倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく", meta = (ClampMin = "1"))
	float MergeGrowth = 1.06f;

	/** くっつく場所が 中央に引き寄せられる強さ（0〜1。最後に近いほど強くなります） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく", meta = (ClampMin = "0", ClampMax = "1"))
	float CenterPull = 0.55f;

	/** くっつく相手のほうへ滑っていく速さ（cm/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく")
	float SlideSpeedCm = 420.f;

	/** くっついて消える（相手に吸い込まれる）時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく", meta = (ClampMin = "0.05"))
	float MergeSquashSeconds = 0.22f;

	/** くっつきの進み方（大きいほど 最初はゆっくり、最後に一気に） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく", meta = (ClampMin = "0.3"))
	float MergePace = 1.4f;

	/** 物の数の上限（生える物＋降る物） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|5. くっつく", meta = (ClampMin = "2"))
	int32 MaxObjectCount = 110;

	// ------------------------------------------------------------------ Earth, white, logo
	/** 最後のくっつきで地球ができる時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float EarthBirthTime = 18.0f;

	/** 地球が画面いっぱいになる時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float EarthFillTime = 20.8f;

	/** 地球が画面いっぱいのときの直径（cm）。カメラはこれに合わせて置きます。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float EarthFillSizeCm = 640.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float EarthRotationSpeed = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float WhiteFadeStart = 21.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float WhiteFadeEnd = 22.0f;

	/** カット2 で白が消える長さ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float WhiteOutSeconds = 1.3f;

	/** 白の明るさ（大きいほど真っ白） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float WhiteBrightness = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float LogoStartTime = 22.2f;

	/** ロゴが上に移動し始める時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float LogoMoveTime = 23.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	FString LogoText = TEXT("SPROUT");

	/** ロゴ画像（背景が透明な PNG）。空なら上の文字を使います。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	TObjectPtr<UTexture2D> LogoTexture = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	FString SubtitleText = TEXT("SUBTITLE / EXHIBITION INFO (TBD)");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	FLinearColor LogoColor = FLinearColor(0.02f, 0.18f, 0.85f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	FLinearColor SubtitleColor = FLinearColor(0.02f, 0.18f, 0.85f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float LogoHeroWidth = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float LogoFinalWidth = 0.62f;

	/** 最後のロゴの中心の高さ（画面の上から 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float LogoFinalY = 0.11f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ")
	float SubtitleWidth = 0.6f;

	/** カット2 で小さく揺れる物の割合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|6. 地球・白・ロゴ", meta = (ClampMin = "0", ClampMax = "1"))
	float PosterWobbleShare = 0.3f;

	// ------------------------------------------------------------------ cameras and scene data
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<ACineCameraActor> Cut1Camera = nullptr;

	/** カット2 のカメラ（ポスターの構図） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<ACineCameraActor> Cut2Camera = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TArray<FSproutPosterItem> PosterItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	FSproutPosterItem EarthItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	FSproutPosterItem FloorItem;

	/** 地球が育つマテリアル（MI_SproutEarth：白い粘土 → 青い海 → 緑の大陸） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<UMaterialInterface> EarthGrowMaterial = nullptr;

	/** 元のマテリアル → プルンと揺れる版（M_SproutJelly の子） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> JellyMaterialMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<UMaterialInterface> TextMaterial = nullptr;

	/** 白い板とロゴ画像のマテリアル（M_SproutLogoImage） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<UMaterialInterface> OverlayMaterial = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<UMaterialInterface> VoidMaterial = nullptr;

	/** カット1 の床のマテリアル（虹の線なし：MI_SproutRainbowFloor を線 0 で使います） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	TObjectPtr<UMaterialInterface> FloorCut1Material = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|7. カメラと場面データ")
	float GroundZ = 290.f;

	// ------------------------------------------------------------------ debug
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|8. デバッグ")
	bool bUsePreviewTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|8. デバッグ", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float PreviewTime = 0.f;

	/** 画面の左上に 今の秒数と場面を出す（書き出しにも写ります。確認用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|8. デバッグ")
	bool bShowDebugText = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v2|8. デバッグ")
	bool bAutoPlayWithoutSequence = false;

	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "最初からリセット"))
	void DebugResetToStart();
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "全体を再生"))
	void DebugPlayAll() { DebugPlayRange(0.f, TotalDuration); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "再生を止める"))
	void DebugStop() { bPreviewPlaying = false; }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "カット1-1 プルン"))
	void DebugPop() { DebugPlayRange(0.f, SproutStartTime); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "カット1-2 周りから生える"))
	void DebugSprout() { DebugPlayRange(SproutStartTime, FallStartTime); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "カット1-3 雨とくっつき"))
	void DebugRain() { DebugPlayRange(FallStartTime, EarthBirthTime); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "カット1-4 地球・白・ロゴ"))
	void DebugEarth() { DebugPlayRange(EarthBirthTime, CutTime); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "カット2 ポスター"))
	void DebugCut2() { DebugPlayRange(CutTime, TotalDuration); }
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "最終フレームを確認"))
	void DebugShowFinal();
	UFUNCTION(CallInEditor, Category = "SPROUT v2|8. デバッグ", meta = (DisplayName = "計画を作り直す"))
	void RebuildPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	void DebugPlayRange(float From, float To);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	void EvaluateAt(float Seconds);

	/** Event times for markers / sound (label -> seconds). */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	TMap<FString, float> GetKeyEventTimes();

	/** The Earth's world centre and radius at a time (for the camera script; radius 0 before it exists). */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	void GetEarthSphereAt(float Seconds, FVector& OutCenter, float& OutRadius);

	/** Centre (xy, ground) and radius (cm) of everything on the ground at a time (for the camera script). */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	void GetSpreadAt(float Seconds, FVector& OutCenter, float& OutRadius);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	int32 GetPieceCount() const { return Pieces.Num(); }

	/** Number of merges in the plan. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	int32 GetMergeCount() const { return MergeTimes.Num(); }

	UFUNCTION(BlueprintPure, Category = "SPROUT v2")
	FString GetSceneNameAt(float Seconds) const;

	/** One line per object of the plan (role, times, size, mesh), for checking. */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v2")
	FString DumpPlan();

	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Destroyed() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	UPROPERTY(VisibleAnywhere, Category = "SPROUT v2")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PieceMids;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PosterComps;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FloorComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Floor1Comp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> Floor1MID;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> PosterEarthComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VoidComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WhiteComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LogoPlaneComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> LogoTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> SubtitleComp;

	UPROPERTY(Transient)
	TObjectPtr<UTextRenderComponent> DebugTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WhiteMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SubtitleMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoImageMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EarthMID;

	TArray<FSproutFilmPiece> Pieces;
	TArray<float> MergeTimes;
	TArray<float> CenterMergeTimes;
	TArray<uint8> PosterWobble;
	TArray<float> PosterPhase;
	int32 EarthPiece = INDEX_NONE;
	float EarthBaseSizeCm = 300.f;
	bool bPlanBuilt = false;
	bool bPreviewPlaying = false;
	float PreviewPlayEnd = 30.f;
	float LastEvaluated = -1.f;
	float GameClock = 0.f;
	USceneComponent* OverlayParent = nullptr;

	void BuildPlan();
	void ClearComponents();
	void CreateComponents();
	void PlanHero(FRandomStream& Rng);
	void PlanSprouts(FRandomStream& Rng);
	void PlanRain(FRandomStream& Rng);
	void PlanMerges(FRandomStream& Rng);

	UStaticMesh* PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng, UStaticMesh* AvoidA = nullptr, UStaticMesh* AvoidB = nullptr) const;
	UStaticMesh* MergeMeshFor(UStaticMesh* A, UStaticMesh* B, float SizeCm, FRandomStream& Rng) const;
	void InitGeometry(FSproutFilmPiece& P, UStaticMesh* Mesh, float Scale, float YawDeg, const FVector& Foot) const;
	float ScaleForSize(UStaticMesh* Mesh, float SizeCm) const;
	bool IsFreeAt(const FVector2D& Pt, float R, float T) const;
	bool AliveAt(const FSproutFilmPiece& P, float T) const;
	FVector FootOf(const FSproutFilmPiece& P) const;
	int32 AddMerge(const TArray<int32>& Parts, float Start, float End, const FVector& Foot, bool bEarth, FRandomStream& Rng);

	float EffectiveTime() const;
	void Evaluate(float T);
	void EvaluatePieces(float T);
	void EvaluatePoster(float T);
	void EvaluateOverlay(float T);
	bool PiecePose(const FSproutFilmPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const;
	float EarthGrowAt(float T) const;
	UCineCameraComponent* ActiveCamera(float T) const;
};
