// SPROUT v4 (draft): two shots in 22 s (the user dropped the opening sky shot).
//   2 (0-9 s)   Close beside one falling object, following it down: it lands, wobbles softly, swells and pops lightly;
//               small plain balls (Niagara, its main colour) spray out and vanish, as in the Poster Rain pops.
//   3 (9-22 s)  A close-up from above on the first poster ground object opening from a tightly folded bud; the others come
//               out at their poster places one by one at a steady rhythm; the camera rises to look across the field and
//               glides down to the poster's own camera angle. Focus is keyed (far things blur).
//   (Shot 1, looking up at the sky, is still in the code: set Shot2Start > 0 to bring it back.)
//
// Same rule as v1-v3: the Level Sequence keys one float, TimelineSeconds, and every pose is a closed-form function of it
// (plus a plan built once from RandomSeed). The camera path comes from GetCameraPoseAt (keyed by the setup script).
//
// 仕組み（日本語）:
//   シーケンスが「今は何秒目か」(TimelineSeconds) だけを送り、全部の動きはその秒数から計算されます。
//   調整できる値は Details パネルの「SPROUT v4|...」にあります。v1 / v2 / v3 とは別のクラスです。
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SproutBloom.generated.h"

class UStaticMesh;
class USceneComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraSystem;
class UNiagaraComponent;

/** ポスターの地面の物ひとつ（メッシュ・位置・マテリアル） */
USTRUCT(BlueprintType)
struct FSproutBloomItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4")
	TObjectPtr<UStaticMesh> Mesh = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4")
	FTransform Transform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4")
	TArray<TObjectPtr<UMaterialInterface>> Materials;
};

UENUM(BlueprintType)
enum class ESproutBloomRole : uint8
{
	Faller,   // drifts down, lands, wobbles, bursts
	Hero,     // the faller the camera follows in shot 2
	Spore,    // scattered by a burst
	Item      // a poster ground object that blooms in shot 3
};

struct FSproutBloomPiece
{
	ESproutBloomRole Role = ESproutBloomRole::Faller;
	UStaticMesh* Mesh = nullptr;
	TArray<UMaterialInterface*> Materials;
	FVector LocalPivot = FVector::ZeroVector;   // bottom centre (mesh space)
	FVector LocalCenter = FVector::ZeroVector;
	FVector BaseScale = FVector(1.f);
	FQuat BaseRot = FQuat::Identity;
	float Height = 50.f;                          // world height at BaseScale
	float Size = 50.f;
	float Phase = 0.f;

	// falling
	FVector Foot = FVector::ZeroVector;           // where it lands (bottom centre) / where it stands
	float Land = 1e9f;
	float FallSpeed = 100.f;
	FVector2D SwayAmp = FVector2D::ZeroVector;
	float SwayHz = 0.2f;
	FVector SpinAxis = FVector::UpVector;
	float SpinDeg = 0.f;                          // total tumble while falling (unwinds to upright at landing)
	float Burst = 1e9f;
	FLinearColor Color = FLinearColor::White;   // main colour (for its spores)
	int32 Fx = INDEX_NONE;                     // Niagara spore burst

	// spores
	FVector Launch = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Gravity = 200.f;
	float Birth = 0.f;
	float End = 1e9f;

	int32 Comp = INDEX_NONE;
	TArray<int32> Mids;
};

UCLASS(DisplayName = "SPROUT v4 Bloom Director")
class MYPROJECT4_API ASproutBloomDirector : public AActor
{
	GENERATED_BODY()

public:
	ASproutBloomDirector();

	// ---------------------------------------------------------------- 1. 時間
	/** シーケンスが毎フレーム入れる「今は何秒目か」 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category = "SPROUT v4|1. 時間")
	float TimelineSeconds = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間")
	float TotalDuration = 30.f;

	/** ② 横から追うカットの始まり（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間")
	float Shot2Start = 0.f;

	/** ③ 上から撮るカットの始まり（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間")
	float Shot3Start = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間")
	int32 RandomSeed = 11;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間")
	bool bUsePreviewTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|1. 時間", meta = (ClampMin = "0.0"))
	float PreviewTime = 0.f;

	// ---------------------------------------------------------------- 2. 降ってくる物
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	TArray<TObjectPtr<UStaticMesh>> FallMeshes;

	/** ②でカメラが追う物 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	TObjectPtr<UStaticMesh> HeroMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	TArray<TObjectPtr<UStaticMesh>> SporeMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float GroundZ = 290.f;

	/** 降ってくる物の数（追う物を含む） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物", meta = (ClampMin = "1"))
	int32 FallCount = 9;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float FallSizeMinCm = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float FallSizeMaxCm = 105.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float HeroSizeCm = 85.f;

	/** 落ちる速さ（cm/秒）。小さいほどふわっと */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float FallSpeed = 110.f;

	/** 追う物が着地する場所（地面の上の X, Y） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	FVector2D HeroLandXY = FVector2D(150.f, 280.f);

	/** 追う物が着地する時刻（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float HeroLandTime = 7.9f;

	/** 着地してからはじけるまで（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float BurstDelay = 0.02f;

	/** 揺れ（ぶるん）の強さ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	float LandWobble = 0.32f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	int32 HeroSporeCount = 26;

	/** はじけた時の胞子（Niagara のプレーンな丸）。空なら元の小さなアセットを飛ばします */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	TObjectPtr<UNiagaraSystem> SporeSystem;

	/** 物ごとのメインカラー（胞子の色。リニア） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|2. 降ってくる物")
	TMap<TObjectPtr<UStaticMesh>, FLinearColor> MainColors;

	// ---------------------------------------------------------------- 3. ポスターの芽
	/** ポスターの地面の物（セットアップスクリプトが NewMap から読み取って入れます） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	TArray<FSproutBloomItem> PosterItems;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float BloomStartTime = 8.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float BloomEndTime = 21.4f;

	/** 地面から出てくる時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float GrowSeconds = 1.2f;

	/** つぼみが開ききるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float BudOpenSeconds = 1.8f;

	/** つぼみの折りたたみ具合（大きいほど内側にしっかり巻き込む） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽", meta = (ClampMin = "0.0", ClampMax = "4.0"))
	float BudCurl = 3.4f;

	/** ③の最後に着くカメラ（ポスターのカメラ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	FVector PosterCamLocation = FVector(-775.4f, 70.9f, 719.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	FRotator PosterCamRotation = FRotator(-13.f, -5.2f, 0.f);

	/** ③でカメラが順に追う物の間隔（何個目ごとに追うか） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽", meta = (ClampMin = "2"))
	int32 FollowEvery = 8;

	/** 芽生えたときのプルンの大きさ（大きさの行き過ぎ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float SproutOvershoot = 0.18f;

	/** プルンの縦横のつぶれ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float SproutSquash = 0.2f;

	/** プルンのときの表面のゆれ（ゼリーのような揺れ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float SproutJelly = 0.24f;

	/** ③のカメラの角度（-90 = 真下、-45 = 斜め上から） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|3. ポスターの芽")
	float Shot3Pitch = -42.f;

	// ---------------------------------------------------------------- 5. 白・ロゴ・ポスター
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float WhiteFadeStart = 22.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float WhiteFadeEnd = 23.4f;

	/** 真っ白の間にカメラがポスターの構図へ切り替わる時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float PosterCutTime = 24.5f;

	/** 白が消えてポスターの構図が見え始める時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float WhiteOutStart = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float WhiteOutSeconds = 1.3f;

	/** 白の明るさ（大きいほど真っ白） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float WhiteBrightness = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoStartTime = 23.6f;

	/** ロゴが上へ移動し始める時刻 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoMoveTime = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	FString LogoText = TEXT("SPROUT");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	FLinearColor LogoColor = FLinearColor(0.1f, 0.1f, 0.1f, 1.f);   // grey

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoHeroWidth = 0.72f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoFinalWidth = 0.62f;

	/** 最後のロゴの中心の高さ（画面の上から 0〜1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoFinalY = 0.11f;

	/** ポスターの構図のときのレンズ（mm）。縦長の画面でポスターと同じ横幅が写る値 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float PosterFocal = 33.8f;

	/** ポスターの構図のときのセンサーの上ずらし（mm）。ポスターの絵を下に置き、上にロゴ用の空を足します */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float PosterSensorOffset = 4.37f;

	/** ロゴの画像（透明背景の PNG）。あれば文字の代わりにこれを使う */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	TObjectPtr<class UTexture2D> LogoTexture;

	/** ロゴ画像の明るさ（画像の灰色が画面で同じ灰色に見える値） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoImageBrightness = 1.f;

	/** ロゴ画像の板の向きの補正（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float LogoImageSpin = -90.f;

	/** ③の最後に追っている物が、白くなる何秒前にはじけるか */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	float FinalPopLead = 0.35f;

	/** ポスターの構図のときだけ出す虹の道路（ポスターの Plane8） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	FSproutBloomItem RainbowFloor;

	// ---------------------------------------------------------------- 6. 色味（Poster Rain と同じ）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "色味をととのえる"))
	bool bColorGrade = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "鮮やかさ", ClampMin = "0", ClampMax = "2"))
	float GradeSaturation = 0.88f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "色の濃さ", ClampMin = "0.5", ClampMax = "1.5"))
	float GradeDensity = 0.94f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "色数をまとめる強さ", ClampMin = "0", ClampMax = "1"))
	float ColorUnifyStrength = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "まとめる色の数", ClampMin = "2", ClampMax = "24"))
	int32 ColorUnifyCount = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "黒の浮かせ（黒を減らす）", ClampMin = "0", ClampMax = "0.15"))
	float BlackLift = 0.06f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味", meta = (DisplayName = "黒の色"))
	FLinearColor BlackTint = FLinearColor(0.25f, 0.45f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|6. 色味")
	TObjectPtr<UMaterialInterface> ColorUnifyMaterial;

	/** ロゴと白を描くカメラ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	TObjectPtr<class ACineCameraActor> OverlayCamera;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	TObjectPtr<UMaterialInterface> TextMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|5. 白・ロゴ・ポスター")
	TObjectPtr<UMaterialInterface> OverlayMaterial;

	// ---------------------------------------------------------------- 4. 見た目
	/** 元のマテリアル → 揺れ＋つぼみ用のコピー */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|4. 見た目")
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> JellyMaterialMap;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|4. 見た目")
	TObjectPtr<UMaterialInterface> FloorMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|4. 見た目")
	FLinearColor FloorColor = FLinearColor(1.f, 1.f, 1.f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|4. 見た目")
	TObjectPtr<UMaterialInterface> VoidMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SPROUT v4|4. 見た目")
	bool bCastShadows = false;

	// ---------------------------------------------------------------- functions
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "SPROUT v4")
	void RebuildPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	void EvaluateAt(float Seconds);

	/** カメラの位置と向き（その秒の） */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	void GetCameraPoseAt(float Seconds, FVector& OutLocation, FRotator& OutRotation);

	/** ピント（カメラからの距離 cm）と絞り（F 値） */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	void GetFocusAt(float Seconds, float& OutDistance, float& OutAperture);

	/** レンズ（mm）とセンサーの上ずらし（mm） */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	void GetLensAt(float Seconds, float& OutFocal, float& OutSensorOffset);

	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	TMap<FString, float> GetKeyEventTimes();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	FString DumpPlan();

	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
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
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> PieceMids;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNiagaraComponent>> FxComps;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> FloorComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VoidComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> RainbowComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LogoPlaneComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoImageMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ColorUnifyMID;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WhiteComp;

	UPROPERTY(Transient)
	TObjectPtr<class UTextRenderComponent> LogoTextComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WhiteMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> LogoMID;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> OverlayParent;

	TArray<FSproutBloomPiece> Pieces;
	int32 HeroIndex = INDEX_NONE;
	TArray<int32> Featured;                     // shot 3: the pieces the camera visits, in order
	bool bPlanBuilt = false;
	float LastEvaluated = -1.f;

	float EffectiveTime() const;
	void BuildPlan();
	void ClearComponents();
	void CreateComponents();
	void Evaluate(float T);
	void InitPiece(FSproutBloomPiece& P, UStaticMesh* Mesh, const TArray<UMaterialInterface*>* Mats, const FVector& Scale) const;
	void AddSpores(const FSproutBloomPiece& From, int32 Count, FRandomStream& Rng);
	FVector FallerMid(const FSproutBloomPiece& P, float T, bool bWithSway) const;
	void ShotThreeKeys(FVector& CloseTarget, float& CloseSize, FVector2D& Ctr, FVector2D& Ext) const;
	void CameraPose(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const;
	void EvaluateOverlay(float T);
	void ApplyColorGrade();
	bool PiecePose(const FSproutBloomPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp, float& OutBloom) const;
};
