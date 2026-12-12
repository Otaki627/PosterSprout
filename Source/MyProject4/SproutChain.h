// SPROUT v3 (rough draft): the chain.
//   An object pops up at the centre, seen from the side. Then, one by one, objects sprout to its left in a chain and
//   the camera follows the newest one to the left. From a few seconds in, some of them puff out spores (tiny objects)
//   that fly in arcs; where they land, new objects or grass grow (and some of those puff spores again). The objects
//   keep getting bigger, and at the end they rise into one big wave made of objects, which curls over.
//
// Same rule as v1/v2: the Level Sequence keys one float, TimelineSeconds. Every pose is a closed-form function of that
// time and of a plan built once from RandomSeed, so scrubbing, seeking and Movie Render Queue agree.
// The camera path is also part of the plan (GetCameraPoseAt); the setup script keys it into the sequence every frame.
//
// 仕組み（日本語）:
//   シーケンスが「今は何秒目か」(TimelineSeconds) だけを送り、全部の動きはその秒数から計算されます。
//   生える順番・胞子の飛び方・波の形は最初に一度だけ（ランダムの種から）決めるので、どこから再生しても同じ絵になります。
//   調整できる値は Details パネルの「SPROUT v3|...」にあります。v1 / v2 とは別のクラスです。
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SproutChain.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/** v3 の物の役割 */
UENUM(BlueprintType)
enum class ESproutChainRole : uint8
{
	Hero,    // 最初に中央でポンと出る物
	Chain,   // 左へ連鎖して生える物
	Spore,   // 胞子（まき散らされる小さな物）
	Spawn,   // 胞子が落ちた所から生える物・草
	Wave,    // 最後になだれ込む波（ポンと生えて跳ねながら押し寄せる物）
	Spray,   // 波の先から飛ぶしぶき
	Float,   // 羽のように空へ浮いていく物
};

/** One planned object (plan data, not edited by hand). */
struct FSproutChainPiece
{
	ESproutChainRole Role = ESproutChainRole::Chain;
	UStaticMesh* Mesh = nullptr;
	TArray<UMaterialInterface*> Materials;
	FVector LocalPivot = FVector::ZeroVector;    // bottom centre of the mesh bounds
	FVector LocalCenter = FVector::ZeroVector;
	float Longest = 1.f;                         // longest side of the mesh bounds (cm, unscaled)
	float SizeCm = 50.f;
	float Radius = 25.f;                         // footprint radius at full size
	float Height = 50.f;
	float Yaw = 0.f;
	FVector Foot = FVector::ZeroVector;          // ground objects: where they stand

	float Birth = 0.f;
	float End = 1e9f;                            // starts to disappear (melted into the ground or swallowed by the wave)
	float EndSeconds = 0.35f;
	float PopDuration = 0.3f;
	float Overshoot = 1.25f;
	float PopDecay = 3.f;
	float Phase = 0.f;
	float JellyAmp = 0.2f;

	// Emitters: when they puff (a squash each time).
	TArray<float> Puffs;
	int32 Generation = 0;
	bool bGrass = false;

	// Spores and spray: a ballistic flight from Launch (at Birth) to LandPos (at Land).
	FVector Launch = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Gravity = 700.f;
	float Land = 0.f;
	FVector LandPos = FVector::ZeroVector;
	FVector SpinAxis = FVector::UpVector;
	float SpinRate = 0.f;
	FVector2D Sway = FVector2D::ZeroVector;

	// The surge at the end: the result of the collision simulation (60 samples a second from SimStart):
	// the middle of the object, its rotation (on top of Yaw) and its squash.
	float SimStart = -1.f;
	TArray<FVector> SimPos;
	TArray<FQuat> SimRot;
	TArray<float> SimQ;

	int32 Comp = INDEX_NONE;
	TArray<int32> Mids;
};

UCLASS(ClassGroup = (Sprout), meta = (DisplayName = "SPROUT v3 Chain Director"))
class MYPROJECT4_API ASproutChainDirector : public AActor
{
	GENERATED_BODY()

public:
	ASproutChainDirector();

	// ------------------------------------------------------------------ 1. 時間
	/** The Level Sequence keys this (seconds from 0 to TotalDuration). / シーケンスが動かす「今の秒数」 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v3|1. 時間", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float TimelineSeconds = 0.f;

	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	void SetTimelineSeconds(float NewSeconds);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|1. 時間")
	float TotalDuration = 45.f;

	/** 変えると生え方・胞子の飛び方が全部変わります */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|1. 時間")
	int32 RandomSeed = 7;

	/** エディタで止めたまま好きな秒数を見る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|1. 時間")
	bool bUsePreviewTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|1. 時間", meta = (ClampMin = "0", UIMin = "0", UIMax = "30"))
	float PreviewTime = 0.f;

	// ------------------------------------------------------------------ 2. 最初のポン
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|2. 最初のポン")
	TObjectPtr<UStaticMesh> HeroMesh = nullptr;

	/** 地面の高さ (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|2. 最初のポン")
	float GroundZ = 290.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|2. 最初のポン")
	float HeroTime = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|2. 最初のポン")
	float HeroSizeCm = 70.f;

	/** ゼリーの揺れの強さ（最初の物） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|2. 最初のポン", meta = (ClampMin = "0", ClampMax = "1"))
	float JellyStrength = 0.1f;

	// ------------------------------------------------------------------ 3. 左へ連鎖
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	TArray<TObjectPtr<UStaticMesh>> ChainMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainStartTime = 3.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainEndTime = 28.5f;

	/** 1 個目と最後の間隔（秒）。だんだん速くなります */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainIntervalStart = 1.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainIntervalEnd = 1.0f;

	/** 1 個目と最後の大きさ (cm)。間はだんだん大きくなります */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainSizeStartCm = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainSizeEndCm = 320.f;

	/** 隣どうしの間隔（1 = ちょうど触れる、小さいほど重なる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|3. 左へ連鎖")
	float ChainSpacing = 1.05f;

	// ------------------------------------------------------------------ 4. 胞子
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	TArray<TObjectPtr<UStaticMesh>> SporeMeshes;

	/** 胞子が落ちた所から生える物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	TArray<TObjectPtr<UStaticMesh>> SpawnMeshes;

	/** 胞子が落ちた所から生える草 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	TArray<TObjectPtr<UStaticMesh>> GrassMeshes;

	/** この秒数から胞子をまく物が現れます */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	float SporeStartTime = 9.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	float SporeEndTime = 28.0f;

	/** 連鎖の物が胞子をまく確率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子", meta = (ClampMin = "0", ClampMax = "1"))
	float SporeChance = 0.35f;

	/** 1 回にまく胞子の数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	int32 SporesPerPuff = 9;

	/** 胞子が飛ぶ距離（まいた物の大きさの何倍まで） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	float SporeRange = 4.0f;

	/** 生えてきた物がまた胞子をまく確率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子", meta = (ClampMin = "0", ClampMax = "1"))
	float SecondSporeChance = 0.12f;

	/** 草になる割合 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子", meta = (ClampMin = "0", ClampMax = "1"))
	float GrassShare = 0.45f;

	/** 全部の物の数の上限（重さ対策） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	int32 MaxPieces = 1700;

	/** 空へ羽のように浮いていく物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	TArray<TObjectPtr<UStaticMesh>> FloatMeshes;

	/** 1 回に浮いていく物の数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	int32 FloatsPerPuff = 3;

	/** 浮いていく速さ（まいた物の大きさの何倍／秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|4. 胞子")
	float FloatRiseSpeed = 0.15f;

	// ------------------------------------------------------------------ 5. なだれ込む波
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	TArray<TObjectPtr<UStaticMesh>> WaveMeshes;

	/** この秒数から、生えた物がポンと跳ねて左へなだれ込みます */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	float WaveStartTime = 28.5f;

	/** 新しく生えて跳ねる物の数（小さい物がたくさん） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	int32 SurgeCount = 130;

	/** 最後に物の大きさが何倍になるか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	float SurgeSizeGrowth = 2.0f;

	/** 波の先が進む速さ（物の大きさ／秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	float SurgeSpeed = 0.6f;

	/** 跳ねる高さ（物の大きさの何倍） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	float SurgeHopHeight = 0.9f;

	/** 連鎖の最後の物から何個分うしろまでが一緒に跳ね出すか（物の大きさ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|5. なだれ込む波")
	float SurgeJoinBack = 5.f;

	// ------------------------------------------------------------------ 6. カメラ
	/** レンズの横の広さ: tan(横の画角/2)。setup スクリプトがカメラに合わせて入れます */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ")
	float CameraTanHalfWidth = 0.4f;

	/** 連鎖の先頭の物の大きさの何倍の距離から撮るか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ")
	float CameraDistancePerSize = 1.8f;

	/** 最初の物を撮る距離 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ")
	float CameraHeroDistance = 165.f;

	/** 先頭の物を画面の左から何割の所に置くか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ", meta = (ClampMin = "0.1", ClampMax = "0.9"))
	float CameraFrontAt = 0.36f;

	/** 見下ろす角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ")
	float CameraPitch = -9.f;

	/** カメラの動きのなめらかさ（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|6. カメラ")
	float CameraSmoothSeconds = 1.4f;

	// ------------------------------------------------------------------ 7. 見た目
	/** Jelly copy of each clay material (setup script fills it). / 揺れる版のマテリアル */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> JellyMaterialMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	TObjectPtr<UMaterialInterface> FloorMaterial = nullptr;

	/** 地面の色（マテリアルの "Color" に入ります） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	FLinearColor FloorColor = FLinearColor(1.f, 1.f, 1.f, 1.f);

	/** 影を出す（オフ = 真っ白な空間に浮かぶ見た目） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	bool bCastShadows = false;

	/** 芽が開く：生えるとき、内側に丸まったつぼみから花のように開く（BloomMaterialMap のマテリアルが必要） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	bool bBudBloom = true;

	/** つぼみが開ききるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目", meta = (ClampMin = "0.2"))
	float BudOpenSeconds = 2.4f;

	/** つぼみの丸まり具合（0 = 丸まらない、2〜3 = しっかり内側に巻く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float BudCurl = 3.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v3|7. 見た目")
	TObjectPtr<UMaterialInterface> VoidMaterial = nullptr;

	// ------------------------------------------------------------------ functions
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "SPROUT v3")
	void RebuildPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	void EvaluateAt(float Seconds);

	/** The camera for a time (the setup script keys it every frame). Angle: 0 side (follows to the left), 1 from above,
	 *  2 high diagonal, 3 low looking up. / カメラの位置。Angle 0 横から、1 真上から、2 斜め上から、3 下から見上げる */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	void GetCameraPoseAt(float Seconds, int32 Angle, FVector& OutLocation, FRotator& OutRotation);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	TMap<FString, float> GetKeyEventTimes();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	FString DumpPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v3")
	int32 GetPieceCount() const { return Pieces.Num(); }

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Destroyed() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	UPROPERTY(VisibleAnywhere, Category = "SPROUT v3")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PieceMids;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FloorComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VoidComp;

	TArray<FSproutChainPiece> Pieces;
	TArray<int32> ChainOrder;              // hero + chain pieces, in birth order
	int32 SporeCount = 0;
	int32 SpawnCount = 0;
	int32 EmitterCount = 0;
	int32 WaveCount = 0;
	int32 FloatCount = 0;
	float SurgeStartY = 0.f;
	float SurgeBaseCm = 400.f;

	// Camera table (1/60 s).
	TArray<FVector> CamTarget;
	TArray<float> CamDist;
	TArray<float> CamPitch;

	bool bPlanBuilt = false;
	float LastEvaluated = -1.f;

	float EffectiveTime() const;
	void Evaluate(float T);
	void BuildPlan();
	void ClearComponents();
	void CreateComponents();

	// plan
	void InitGeometry(FSproutChainPiece& P, UStaticMesh* Mesh, float SizeCm, float Yaw) const;
	UStaticMesh* PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng, const UStaticMesh* AvoidA = nullptr, const UStaticMesh* AvoidB = nullptr) const;
	void PlanHero(FRandomStream& Rng);
	void PlanChain(FRandomStream& Rng);
	void PlanSpores(FRandomStream& Rng);
	void PlanWave(FRandomStream& Rng);
	void PlanCamera();
	bool SpawnFits(const FVector& Foot, float Radius, bool bGrass, float T) const;

	// the surge
	float SurgeBaseAt(float T) const;     // typical object size at a time
	float SurgeFrontYAt(float T) const;   // where the front of the surge is (from the simulation)
	float SurgePaceYAt(float T) const;    // where the front is meant to be (what pushes the objects along)
	bool SimPose(const FSproutChainPiece& P, float T, FVector& OutMid, FQuat& OutRot, float& OutQ) const;
	TArray<float> SurgeFront;              // where the front of the surge really is (60 a second, from the simulation)

	// evaluation
	bool PiecePose(const FSproutChainPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const;
	void RawCamera(float T, FVector& Target, float& Dist, float& Pitch) const;
};
