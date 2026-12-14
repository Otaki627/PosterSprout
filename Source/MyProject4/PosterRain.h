// Poster Rain: objects fall into the static poster world and come alive.
// APosterRainManager spawns, counts and removes items, replaces the originally placed objects and spins the globe.
// APosterRainItem runs one falling object (Bounce / Walk / Flutter) with clay-like squash & stretch.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "SoftBody.h"
#include "SproutLiquidMotion.h"
#include "PosterRain.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UMeshComponent;
class UPrimitiveComponent;
class UStaticMesh;
class USkeletalMesh;
class UAnimationAsset;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class APosterRainItem;
class APosterRainManager;
class ASoftBodyActor;
class USoftBodyComponent;

/** 落下の挙動 */
UENUM(BlueprintType)
enum class EPosterMotion : uint8
{
	Bounce,
	Walk,
	Flutter
};

UENUM(BlueprintType)
enum class EPosterSpawnMode : uint8
{
	Manual,
	Automatic
};

UENUM(BlueprintType)
enum class EPosterRemoval : uint8
{
	WhiteFade,
	Pop,
	Random
};

/** 歩き方。Auto はメッシュの形（平たい・細長い・背が高い・丸い）から自動で選ぶ */
UENUM(BlueprintType)
enum class EPosterGait : uint8
{
	Auto,
	Hop,
	Waddle,
	Scoot,
	Inch
};

UENUM(BlueprintType)
enum class EPosterItemState : uint8
{
	Falling,
	Bouncing,
	Waking,
	Walking,
	Resting,
	Removing
};

/** 降らせるモデル 1 つ分の設定 */
USTRUCT(BlueprintType)
struct FPosterModel
{
	GENERATED_BODY()

	/** Static Mesh（どちらか片方を入れる。両方あれば Skeletal Mesh を優先） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	TObjectPtr<UStaticMesh> StaticMesh = nullptr;

	/** リグ付きの Skeletal Mesh（任意） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	TObjectPtr<USkeletalMesh> SkeletalMesh = nullptr;

	/** その場歩きのアニメーション（Skeletal Mesh と同じスケルトンのもの。Root Motion なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	TObjectPtr<UAnimationAsset> WalkAnimation = nullptr;

	/** 大きさの倍率。0 のときはマネージャーの AutoSizeRange（cm）に合わせて自動でそろえる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model", meta=(ClampMin="0.0"))
	float Scale = 0.f;

	/** 接地の高さの補正（cm）。足が床に埋まる・浮くときに使う */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	float GroundOffset = 0.f;

	/** モデルの正面の向きの補正（度）。歩くときの前方向 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	float ForwardYawOffset = 0.f;

	/** 歩き方 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	EPosterGait Gait = EPosterGait::Auto;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	bool bAllowBounce = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	bool bAllowWalk = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model")
	bool bAllowFlutter = true;

	/** オンなら下の柔らかさを使う（オフならマネージャーの名前ルールで決まる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model|SoftBody")
	bool bOverrideSoftPreset = false;

	/** このモデルの柔らかさ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Model|SoftBody", meta=(EditCondition="bOverrideSoftPreset"))
	ESoftBodyPreset SoftPreset = ESoftBodyPreset::WaterBalloon;
};

/** 名前で柔らかさを決めるルール（例: SM_Mic_ → Jelly） */
USTRUCT(BlueprintType)
struct FPosterSoftPresetRule
{
	GENERATED_BODY()

	/** メッシュ名がこの文字で始まるもの */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	FString Prefix;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	ESoftBodyPreset Preset = ESoftBodyPreset::WaterBalloon;
};

/** 柔らかさの種類ごとの揺れ方（1 = もとのまま） */
USTRUCT(BlueprintType)
struct FPosterSoftTune
{
	GENERATED_BODY()

	FPosterSoftTune() {}
	explicit FPosterSoftTune(float InStrength) : Strength(InStrength) {}

	/** 揺れの大きさ（0 = 揺れない、1 = もとのまま、2 = 倍） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(DisplayName="揺れの強さ", ClampMin="0", ClampMax="3"))
	float Strength = 1.f;

	/** 揺れる速さ（0.5 = ゆったり、1 = もとのまま、2 = 細かく速い） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(DisplayName="揺れの速さ", ClampMin="0.2", ClampMax="4"))
	float Speed = 1.f;

	/** 揺れが収まるまでの長さ（0.5 = すぐ止まる、1 = もとのまま、2 = 長く揺れ続ける） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(DisplayName="揺れが続く長さ", ClampMin="0.2", ClampMax="5"))
	float Duration = 1.f;
};

/** マネージャーからアイテムへ渡す初期設定（内部用） */
USTRUCT()
struct FPosterItemSetup
{
	GENERATED_BODY()

	UPROPERTY() FPosterModel Model;
	UPROPERTY() EPosterMotion Motion = EPosterMotion::Bounce;
	/** ひらひらの物が空中を舞う時間（動画の秒。0 = 舞わずに落ちる） */
	UPROPERTY() float FeatherSeconds = 0.f;
	UPROPERTY() float FloorZ = 0.f;
	UPROPERTY() FVector2D AutoSizeRange = FVector2D(40.f, 75.f);
	UPROPERTY() FTransform WalkTransform;
	UPROPERTY() FVector2D WalkExtent = FVector2D(300.f, 300.f);
	/** X, Y = center, Z = radius (cm) */
	UPROPERTY() TArray<FVector> Obstacles;
	UPROPERTY() int32 Seed = 1;
	UPROPERTY() float TimeScale = 1.f;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeMaterial = nullptr;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeSourceMaster = nullptr;
	UPROPERTY() TObjectPtr<UStaticMesh> PopParticleMesh = nullptr;
	UPROPERTY() int32 PopParticleCount = 12;
	/** > 0: モデル本来の大きさに対する倍率。0 以下: AutoSizeRange でそろえる */
	UPROPERTY() float SizeScale = 0.f;
	/** Bounce を Chaos 物理 + 柔体で動かす */
	UPROPERTY() bool bPhysicsBounce = false;
	/** 空気の抵抗（1/秒。0 = なし） */
	UPROPERTY() float AirDrag = 0.f;
	UPROPERTY() TSubclassOf<ASoftBodyActor> SoftBodyClass;
	UPROPERTY() ESoftBodyPreset SoftPreset = ESoftBodyPreset::WaterBalloon;
	/** 物理以外（歩く・舞う）にかける柔体の強さ */
	UPROPERTY() float SoftIntensity = 0.45f;
	/** 物理で跳ねる物の柔体の強さ */
	UPROPERTY() float PhysicsSoftIntensity = 1.f;
	/** 柔らかさの種類ごとの揺れの速さ・続く長さ */
	UPROPERTY() float SoftStrength = 1.f;
	UPROPERTY() float SoftSpeed = 1.f;
	UPROPERTY() float SoftDuration = 1.f;
	UPROPERTY() float CollisionFit = 1.f;
	/** 最初の向き（ワールドのヨー、度）を指定する（浮いている物をその場から落とすとき） */
	UPROPERTY() bool bHasInitialYaw = false;
	UPROPERTY() float InitialYaw = 0.f;
	/** 移動しながらゆっくり回る（1 周の秒数は動画の秒、傾きは度） */
	UPROPERTY() bool bTumble = false;
	UPROPERTY() float TumbleSeconds = 30.f;
	UPROPERTY() float TumbleTilt = 15.f;
	/** 舞う物の揺れ幅を地面に近づくほど小さくして、落とした真下にぴったり着地させる */
	UPROPERTY() bool bAimLanding = false;
	/** 生成ブロックから狙った場所（LaunchTarget、床の上の点）へ弧を描いて飛んでいく */
	UPROPERTY() bool bLaunch = false;
	UPROPERTY() FVector LaunchTarget = FVector::ZeroVector;
	/** 飛ぶ途中で避ける球（地球）。半径 0 なら避けない */
	UPROPERTY() FVector LaunchAvoidCenter = FVector::ZeroVector;
	UPROPERTY() float LaunchAvoidRadius = 0.f;
	/** 着地して止まったら歩き出す（跳ねる物・ひらひらの物・物理の物も） */
	UPROPERTY() bool bWalkAfterLanding = false;
	/** 歩き出す物のうち、床の別の場所まで歩いていく物の割合（残りはその周りをうろうろ） */
	UPROPERTY() float TravelShare = 0.f;
	/** うろうろする範囲（着地した場所からの半径、cm） */
	UPROPERTY() float WanderRadius = 80.f;
	/** 別の場所へ移動する物の行き先の候補（画面に映っている床の場所） */
	UPROPERTY() TArray<FVector> TravelSpots;
	/** 物理ボディがレベルの置物（WorldStatic）をすり抜ける */
	UPROPERTY() bool bPhysicsIgnoreWorldStatic = true;
};

/** 消える演出の設定（内部用。生成物と最初から置いてある物の両方で使う） */
USTRUCT()
struct FPosterVanishSetup
{
	GENERATED_BODY()

	UPROPERTY() EPosterRemoval Style = EPosterRemoval::WhiteFade;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeMaterial = nullptr;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeSourceMaster = nullptr;
	UPROPERTY() FName FadeToWhiteParameter = TEXT("FadeToWhite");
	UPROPERTY() FName FadeOpacityParameter = TEXT("FadeOpacity");
	UPROPERTY() TObjectPtr<UStaticMesh> PopParticleMesh = nullptr;
	UPROPERTY() int32 PopParticleCount = 12;
	UPROPERTY() float FloorZ = 0.f;
	UPROPERTY() float TimeScale = 1.f;
	UPROPERTY() float FadeDuration = 0.75f;
	UPROPERTY() float PopDuration = 0.3f;
	UPROPERTY() int32 Seed = 1;
	/** 最後に非表示ではなく削除する（生成物用） */
	UPROPERTY() bool bDestroyTarget = false;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FPosterLanded, APosterRainItem*);

/**
 * 落ちてくるオブジェクト 1 個。実際の物理（衝突）は使わず、重力・反発・揺れ・歩行を手続き型で計算する。
 * Blueprint 子クラス BP_FallingObject で数値を調整できる。
 */
UCLASS(Blueprintable)
class MYPROJECT4_API APosterRainItem : public AActor
{
	GENERATED_BODY()

public:
	APosterRainItem();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** スポーン直後にマネージャーが 1 回だけ呼ぶ。失敗したら false（自分で消える） */
	bool InitializeItem(const FPosterItemSetup& Setup);
	/** Where it walks prefers what looks empty from the camera (asks the manager). */
	void SetSpaceManager(APosterRainManager* InManager) { SpaceManager = InManager; }
	/** Where it is walking over to, while it is on its way there. */
	bool GetTravelDest(FVector2D& Out) const { if (bWalkPlanned && bTravelling) { Out = TravelDest; return true; } return false; }

	/** 消滅演出を始める（2 回目以降は無視） */
	void BeginRemoval(EPosterRemoval Style);

	bool IsRemoving() const { return State == EPosterItemState::Removing; }
	bool HasLanded() const { return bLanded; }

	/** ぶつかったときに「ポーン」と跳ね返る（着地したあとだけ）。Dir = 押される向き（水平）、速さは cm/s */
	void Knock(const FVector2D& Dir, float Speed, float UpSpeed);
	/** 床の上での中心（XY）と足元の半径（cm） */
	FVector GetFootCenter() const;
	float GetFootRadius() const { return HalfFoot; }
	/** 見た目のモデル（Static Mesh か Skeletal Mesh） */
	const UObject* GetVisualAsset() const;
	/** 止まって休んでいる（歩いていない・跳ねていない） */
	bool IsIdle() const;
	/** 止まっているときに軽く震わせる（0〜1） */
	void Poke(float Strength);
	/** 次に消える物に選ばれた: その場で立ち止まって、降ってくる物を待つ */
	void HoldStill() { bHold = true; MoveBlend = 0.f; }   // stop right where the arrival is aimed

	UFUNCTION(BlueprintPure, Category="PosterRain")
	EPosterItemState GetItemState() const { return State; }

	UFUNCTION(BlueprintPure, Category="PosterRain")
	EPosterMotion GetMotion() const { return Motion; }

	FPosterLanded OnLanded;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<USceneComponent> SpinRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<UStaticMeshComponent> StaticVisual;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<USkeletalMeshComponent> SkeletalVisual;

	/** 歩く・舞う物に軽くかける柔体（物理で跳ねる物は別の SoftBodyActor が担当） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<USoftBodyComponent> SoftBody;

	/** 物理で跳ねているときの体（それ以外は空） */
	UFUNCTION(BlueprintPure, Category="PosterRain")
	ASoftBodyActor* GetPhysicsBody() const { return Body; }

	// ---- Speed ----
	/** Bounce だけの速さの倍率（マネージャーの Motion Time Scale にさらに掛かる。0.5 = 半分の速さ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Speed", meta=(ClampMin="0.05", ClampMax="4"))
	float BounceTimeScale = 1.f;

	/** Walk だけの速さの倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Speed", meta=(ClampMin="0.05", ClampMax="4"))
	float WalkTimeScale = 1.f;

	/** Flutter だけの速さの倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Speed", meta=(ClampMin="0.05", ClampMax="4"))
	float FlutterTimeScale = 1.f;

	/** 体の上のほうが遅れてついてくる「ぷるん」とした追従の強さ（0 = なし） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Speed", meta=(ClampMin="0", ClampMax="2"))
	float FollowThrough = 0.8f;

	// ---- Bounce ----
	/** 重力（cm/s²） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="1"))
	float Gravity = 980.f;

	/** 反発係数（0〜0.95）。個体ごとに少しばらつく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0", ClampMax="0.95"))
	float Restitution = 0.58f;

	/** 跳ね返り速度の上限（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0"))
	float MaxBounceSpeed = 750.f;

	/** この速度（cm/s）より遅い跳ね返りは止まる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="10"))
	float RestSpeed = 45.f;

	/** 着地で潰れる量の最大（0.3 = 高さが 30% 縮む） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0", ClampMax="0.6"))
	float MaxSquash = 0.34f;

	/** 空中で縦に伸びる量の最大 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0", ClampMax="0.6"))
	float AirStretch = 0.18f;

	/** 潰れのぷるぷるが収まる速さ（大きいほど早く収まる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0.1"))
	float JiggleDamping = 6.5f;

	/** ぷるぷるの周波数（Hz） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0.1"))
	float JiggleFrequency = 4.2f;

	/** 跳ねるたびに横へずれる速さの最大（cm/s）。0 で真上に跳ねる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0"))
	float BounceDrift = 30.f;

	/** 着地したときにぐらっと揺れる角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Bounce", meta=(ClampMin="0", ClampMax="30"))
	float LandingWobble = 9.f;

	// ---- Walk ----
	/** 歩く速さ（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="0"))
	float WalkSpeed = 35.f;

	/** 1 秒あたりの歩数（個体ごとに少しばらつく） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="0.1"))
	float StepFrequency = 2.2f;

	/** 向きを変える間隔の範囲（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk")
	FVector2D TurnIntervalRange = FVector2D(1.5f, 4.f);

	/** 向きを変えるときの最大回転速度（度/秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="1"))
	float TurnRate = 90.f;

	/** ふらふらと進路がゆらぐ大きさ（ラジアン。0 でまっすぐ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="0", ClampMax="2"))
	float Wander = 0.5f;

	/** 曲がるときに体を内側へ傾ける最大角度（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="0", ClampMax="30"))
	float BankAngle = 8.f;

	/** 立ち止まるまでの歩く時間の範囲（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk")
	FVector2D PauseIntervalRange = FVector2D(3.f, 8.f);

	/** 立ち止まってきょろきょろする時間の範囲（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk")
	FVector2D PauseDurationRange = FVector2D(0.8f, 2.2f);

	/** 着地してから歩き出すまでの「目覚め」の時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Walk", meta=(ClampMin="0"))
	float WakeDuration = 0.75f;

	// ---- Flutter ----
	/** ひらひらの降下速度（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="1"))
	float FlutterSpeed = 85.f;

	/** 左右の揺れ幅（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="0"))
	float FlutterAmplitude = 45.f;

	/** 揺れの周波数（Hz） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="0.01"))
	float FlutterFrequency = 0.65f;

	/** 生成ブロックから飛び出したひらひらの物にかかる重さ（cm/s²）。小さいほどふわっと高く長く飛ぶ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="10"))
	float FlutterLaunchGravity = 450.f;

	/** 羽のように舞っている間、風で流される速さ（cm/s） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="0"))
	float FeatherDrift = 55.f;

	/** 羽のように舞う高さ（床から、cm）の下限・上限 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter")
	FVector2D FeatherHeight = FVector2D(170.f, 560.f);

	/** 回転の揺れの大きさ（度） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="0"))
	float FlutterTilt = 32.f;

	/** 揺れの不規則さ（0 = きれいな振り子、1 = 風に吹かれるように不規則） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Motion|Flutter", meta=(ClampMin="0", ClampMax="1"))
	float FlutterIrregularity = 0.6f;

	// ---- Removal ----
	/** 白くぼやけて消える時間（秒。Motion Time Scale で長くなる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Removal", meta=(ClampMin="0.05"))
	float FadeDuration = 0.75f;

	/** 弾けて消える時間（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Removal", meta=(ClampMin="0.05"))
	float PopDuration = 0.3f;

	/** フェード用マテリアルの白くするパラメータ名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Removal")
	FName FadeToWhiteParameter = TEXT("FadeToWhite");

	/** フェード用マテリアルの不透明度パラメータ名 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Removal")
	FName FadeOpacityParameter = TEXT("FadeOpacity");

	/** 最初に着地したとき（1 回だけ） */
	UFUNCTION(BlueprintImplementableEvent, Category="Effects")
	void OnFirstLanding(EPosterMotion LandedMotion);

	/** 弾けたとき。Niagara を足したいときはここに Spawn System at Location をつなぐ */
	UFUNCTION(BlueprintImplementableEvent, Category="Effects")
	void OnPop();

	/** 白フェードが始まったとき */
	UFUNCTION(BlueprintImplementableEvent, Category="Effects")
	void OnFadeStarted();

private:
	bool InitPhysicsBody(const FPosterItemSetup& Setup);
	void TickPhysicsBody(float FrameDt);
	UFUNCTION()
	void HandleBodyImpact(FVector ImpactPoint, FVector ImpactNormal, float Strength);

	void StepMotion(float Dt);
	void StepWalk(float Dt);
	void TurnToward(float Dt, float ExtraHeading, float RateScale);
	void HandleImpact(float ImpactSpeed);
	void NotifyLanded();
	void StartJiggle(float Amplitude);
	void StartWobble(float AmplitudeDeg);
	void UpdatePose(float Dt);
	void TickRemoval(float Dt);
	bool SetupFadeMaterials();
	void SpawnPopBurst();
	bool ClampToWalkArea(FVector& P, float* InOutHeading) const;
	void PushOutOfObstacles(FVector& P) const;
	float JiggleValue() const;
	float Noise(float T, float Offset) const;
	float FeatherLeft = 0.f;          // item-time seconds left dancing in the air
	bool bFeatherUsed = false;
	bool bFeatherStarted = false;     // latched once (a thrown one waits for the top of its arc)
	FVector2D FeatherHome = FVector2D::ZeroVector;   // where it must still come down (spot below its drop / launch target)
	FVector2D FeatherVel = FVector2D::ZeroVector;
	float FeatherTop = 0.f;
	// Slow tumbling while it moves (yaw turning plus a gentle sway in every direction).
	bool bTumble = false;
	float TumbleSeconds = 30.f;   // video seconds per turn
	float TumbleTilt = 15.f;      // degrees
	float TumbleDir = 1.f;        // +-1 and a little speed variety
	float TumbleYaw = 0.f;        // degrees
	float TumbleClock = 0.f;      // video seconds
	float TumbleOn = 0.f;         // 0..1, eased
	FQuat TumbleQuat() const;
	EPosterGait ResolveGait(EPosterGait Requested, const FVector& Ext) const;

	UMeshComponent* GetActiveMesh() const;

	UPROPERTY() TObjectPtr<UMeshComponent> ActiveMesh;
	UPROPERTY() TObjectPtr<UAnimationAsset> WalkClip;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> FadeMaterials;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeMaterial;
	UPROPERTY() TObjectPtr<UMaterialInterface> FadeSourceMaster;
	UPROPERTY() TObjectPtr<UStaticMesh> PopParticleMesh;
	UPROPERTY() TObjectPtr<ASoftBodyActor> Body;

	EPosterItemState State = EPosterItemState::Falling;
	EPosterMotion Motion = EPosterMotion::Bounce;
	EPosterRemoval Removal = EPosterRemoval::WhiteFade;
	EPosterGait Gait = EPosterGait::Hop;
	FRandomStream Random;

	FTransform WalkTransform;
	FVector2D WalkExtent = FVector2D(300.f, 300.f);
	TArray<FVector> Obstacles;

	FVector Pos = FVector::ZeroVector;   // simulated location (bottom centre)
	float ActorYaw = 0.f;                // degrees
	FVector FlutterOrigin = FVector::ZeroVector;
	FVector2D FlutterDir = FVector2D(1.f, 0.f);

	float TimeScale = 1.f;
	float Floor = 0.f;
	bool bAimLanding = false;
	float BaseScale = 1.f;
	float HalfHeight = 25.f;   // scaled, cm
	float HalfWidth = 25.f;    // scaled, cm
	float HalfFoot = 25.f;     // scaled footprint radius, cm
	float HalfLength = 25.f;   // scaled half extent along actor forward, cm
	float MeshYawCos2 = 1.f;   // cos^2(mesh yaw): maps forward/side squash onto mesh axes
	float Radius = 25.f;       // scaled bounding sphere, cm
	float Age = 0.f;
	float Vz = 0.f;
	float Phase = 0.f;
	float SpeedFactor = 1.f;
	float AmpFactor = 1.f;
	float SpinRate = 0.f;      // deg/s while airborne (Bounce)

	// Per-item variation, so no two items move alike.
	float NoiseSeed = 0.f;
	float AirDrag = 0.f;
	float RestitutionFactor = 1.f;
	float JiggleFreqFactor = 1.f;
	float StepFactor = 1.f;
	float GaitAmp = 1.f;

	float JiggleAmp = 0.f;
	float JiggleAge = 10.f;
	float ContactLeft = 0.f;
	float ContactDuration = 0.1f;
	float ContactAmp = 0.f;
	float PendingVz = 0.f;
	FVector2D DriftVel = FVector2D::ZeroVector;
	// Flight from a spawn block to the aimed spot (see bLaunch).
	bool bLaunch = false;
	bool bFlightGhost = false;
	FVector RightingOffset = FVector::ZeroVector;   // where the resting body's centre was, relative to where the walker stands up
	bool bRightingActive = false;
	float RightingVertBias = 0.f;   // real resting height minus the box estimate at the start of the righting
	float RotatedHalfHeight(const FQuat& Q) const;   // a thrown physics body passes through other bodies in the upper part of its flight
	FVector2D LaunchTarget = FVector2D::ZeroVector;
	FVector LaunchAvoidC = FVector::ZeroVector;
	float LaunchAvoidR = 0.f;
	float LaunchG = 980.f;
	/** Upward launch speed for an arc From -> To (gravity G, falling speed capped at Vt) that clears the avoid sphere. */
	float PlanLaunch(const FVector& From, const FVector& To, float G, float Vt, float& OutTime) const;
	/** Moves an XY point toward LaunchTarget so it arrives just as the item reaches the floor. */
	FVector2D LaunchStep(const FVector2D& From, float Dt, float G, float Vt) const;
	static float LaunchFallTime(float Height, float V, float G, float Vt);
	static float LaunchRise(float T, float V, float G, float Vt);
	// Walking after it lands (see bWalkAfterLanding).
	bool bWalkOnRest = false;
	bool bWalkPlanned = false;
	bool bTravelling = false;
	bool bHold = false;
	float TravelShare = 0.f;
	float WanderRadius = 80.f;
	FVector2D TravelDest = FVector2D::ZeroVector;
	FVector2D WalkHome = FVector2D::ZeroVector;
	TArray<FVector> TravelSpots;
	float TravelAge = 0.f;
	// A physics body that comes to rest becomes a walker; its tumble is turned upright while it wakes.
	FQuat RightingFrom = FQuat::Identity;
	float RightingLeft = 0.f;
	ESoftBodyPreset KeptSoftPreset = ESoftBodyPreset::WaterBalloon;
	float KeptSoftIntensity = 0.f;
	float KeptSoftSpeed = 1.f;
	float KeptSoftStrength = 1.f;   // also scales the hand-made squash and rocking
	float BodyStillTime = 0.f;      // how long the physics body has hardly moved
	float KeptSoftDuration = 1.f;
	int32 KeptSeed = 1;
	/** Lands for good: wake up and start walking (decides once whether it wanders or walks somewhere else). */
	void EnterWaking(float N);
	void EndFlightGhost();
	bool PickTravelDest(FVector2D& Out);
	void ConvertBodyToWalker();
	TWeakObjectPtr<APosterRainManager> SpaceManager;

	float WobbleAmp = 0.f;     // degrees
	float WobbleAge = 10.f;
	float WobbleAxis = 0.f;    // radians

	float Heading = 0.f;        // radians, world
	float TargetHeading = 0.f;  // radians, world
	float TurnVelocity = 0.f;   // rad/s, smoothed (for banking)
	float TurnIn = 2.f;
	float GaitPhase = 0.f;
	float WakeAge = 0.f;
	float WalkAge = 0.f;
	float MoveBlend = 0.f;      // 0 = standing, 1 = walking
	bool bPaused = false;
	float PauseLeft = 0.f;
	float NextPauseIn = 5.f;
	bool bWakeHopLanded = false;

	float FlutterPhase = 0.f;
	float FlutterPhase0 = 0.f;
	float FlutterPerp0 = 0.f;

	// Secondary follow-through spring (degrees).
	float SecPitch = 0.f;
	float SecPitchVel = 0.f;
	float SecRoll = 0.f;
	float SecRollVel = 0.f;
	float PrevTiltPitch = 0.f;
	float PrevTiltRoll = 0.f;
	FRotator AirSpin = FRotator::ZeroRotator;   // smoothed airborne tumble
	float PhysicsAge = 0.f;

	float RemoveAge = 0.f;
	FVector RemoveStartScale = FVector::OneVector;
	bool bBurstSpawned = false;
	bool bFadeFallback = false;

	bool bReady = false;
	bool bLanded = false;
	bool bHasWalkClip = false;
	int32 PopParticleCount = 12;
};

/** 弾けたときに飛び散る小さな粒（Niagara を使わない軽量版） */
UCLASS(NotBlueprintable)
class MYPROJECT4_API APosterRainBurst : public AActor
{
	GENERATED_BODY()

public:
	APosterRainBurst();
	virtual void Tick(float DeltaSeconds) override;
	void InitBurst(UStaticMesh* Mesh, UMaterialInterface* Material, int32 Count, float ItemSize, float FloorZ, float InTimeScale, int32 Seed);

private:
	struct FGrain
	{
		FVector Start = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Life = 0.6f;
		float Size = 0.03f;
	};

	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> GrainComponents;
	TArray<FGrain> Grains;
	float Age = 0.f;
	float MaxLife = 0.f;
	float GrainGravity = 500.f;
	float FloorLocalZ = -100000.f;
	float TimeScale = 1.f;
};

/** 最初からレベルに置いてある物を、白フェード／弾けて消す（Actor は削除せず非表示にするだけ） */
UCLASS(NotBlueprintable)
class MYPROJECT4_API APosterRainVanisher : public AActor
{
	GENERATED_BODY()

public:
	APosterRainVanisher();
	virtual void Tick(float DeltaSeconds) override;
	bool StartVanish(AActor* InTarget, const FPosterVanishSetup& Setup);
	/** 途中で終わらせる。bRestore なら元の形・マテリアル・表示に戻す */
	void Finish(bool bRestore);
	AActor* GetTarget() const { return Target; }

private:
	UPROPERTY() TObjectPtr<AActor> Target;
	UPROPERTY() TObjectPtr<UPrimitiveComponent> TargetComp;
	UPROPERTY() TObjectPtr<UMeshComponent> FadeMesh;
	UPROPERTY() TObjectPtr<UPrimitiveComponent> ScaleComp;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> OriginalMaterials;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> FadeMaterials;
	UPROPERTY() FPosterVanishSetup Params;

	FTransform StartTransform;
	FVector Center = FVector::ZeroVector;
	float Size = 30.f;
	float Age = 0.f;
	bool bFadeFallback = false;
	bool bBurstSpawned = false;
};

/**
 * 上空の出現ブロック（ゲーム中は見えない）。好きな数だけ置いて、ビューポートで動かす。
 * 1 個でもあれば、落ちてくる物はどれか 1 つのブロックから出る（なければマネージャーの SpawnArea）。
 */
UCLASS(Blueprintable)
class MYPROJECT4_API APosterRainSpawnPoint : public AActor
{
	GENERATED_BODY()

public:
	APosterRainSpawnPoint();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<UBoxComponent> Block;

	/** 選ばれやすさ（0 で使わない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PosterRain", meta=(ClampMin="0"))
	float Weight = 1.f;

	/** 出る位置のばらつき（半径 cm）。同じ場所に重ならないように */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PosterRain", meta=(ClampMin="0"))
	float Jitter = 15.f;
};

/**
 * 1 か所で、同じ大きさのまま別のモデルに「ぽよん」と入れ替わり続ける物（SM_Mic_Pluteus の位置）。
 * 元の物は非表示にするだけ（削除しない）。
 */
UCLASS(NotBlueprintable)
class MYPROJECT4_API APosterRainShapeShifter : public AActor
{
	GENERATED_BODY()

public:
	APosterRainShapeShifter();
	virtual void Tick(float DeltaSeconds) override;
	void StartShift(AActor* InOriginal, const TArray<UStaticMesh*>& InPool, float InInterval, int32 Seed, class APosterRainManager* InManager);
	/** 元の物を表示に戻して消える */
	void Finish();
	USoftBodyComponent* GetSoftBody() const { return SoftBody; }
	/** 今見えているモデル */
	const UStaticMesh* GetCurrentMesh() const;
	/** 床の上の足元（XY 中心と半径 cm） */
	FVector GetFootCenter() const { return BottomCenter; }
	float GetFootRadius() const { return 0.35f * TargetLongest; }
	/** 最初の変身までの秒数（いくつもあるとき、いっせいに変わらないようにずらす） */
	void SetTimer(float InTimer) { Timer = InTimer; }

private:
	void ApplyPose(float S);
	void ApplyMesh(UStaticMesh* NewMesh);
	void SetupWobble();

	/** Carries the fitted size and placement; Mesh under it stays at scale 1 so the soft body never fights the fit. */
	UPROPERTY() TObjectPtr<USceneComponent> Pivot;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<USoftBodyComponent> SoftBody;
	UPROPERTY() TObjectPtr<AActor> Original;
	UPROPERTY() TObjectPtr<APosterRainManager> Manager;
	UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Pool;
	UPROPERTY() TObjectPtr<UStaticMesh> Pending;

	FRandomStream R;
	FVector BottomCenter = FVector::ZeroVector;
	FRotator Yaw = FRotator::ZeroRotator;
	float TargetLongest = 100.f;   // the size every model is fitted to (cm, longest side)
	float MeshScale = 1.f;
	float Interval = 5.f;
	float Timer = 0.f;
	float PhaseAge = 0.f;
	int32 Step = 0;                // 0 = showing, 1 = shrinking, 2 = growing
};

/** 消した「最初からある物」の記録（やり直し用） */
USTRUCT()
struct FPosterOriginalRecord
{
	GENERATED_BODY()

	UPROPERTY() TWeakObjectPtr<AActor> Actor;
	UPROPERTY() FTransform RootTransform;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Materials;
};

/** 元の配置の物 1 個ごとの「ランダムな物に入れ替えてよいか」 */
USTRUCT(BlueprintType)
struct FPosterOriginalSwitch
{
	GENERATED_BODY()

	/** 物の名前（アウトライナーの表示名） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="かんたん設定", meta=(DisplayName="名前"))
	FString Name;

	/** オン: 降ってきた物と入れ替わる（はじけて消える）。オフ: ずっと残る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定", meta=(DisplayName="入れ替える"))
	bool bReplace = true;

	/** どの物か（ふつうは触らない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定", meta=(DisplayName="物"))
	TObjectPtr<AActor> Actor;
};

/** ぶつかって押された元の物（ゆっくり元の場所に戻る） */
struct FPosterPushedOriginal
{
	TWeakObjectPtr<AActor> Actor;
	FTransform Home;
	FVector2D HomeXY = FVector2D::ZeroVector;   // footprint centre at home
	FVector2D Offset = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	float Lift = 0.f;
	float LiftVel = 0.f;
	float Radius = 20.f;
	// Wandering about its place (the push offset rides on top of this).
	FQuat HomeRot = FQuat::Identity;
	FVector2D Wander = FVector2D::ZeroVector;
	FVector2D WanderGoal = FVector2D::ZeroVector;
	float WanderWait = 0.f;
	float StepPhase = 0.f;
	float Moving = 0.f;   // 0..1, eased
	// Slow tumbling about the mesh centre.
	FVector CenterOffset = FVector::ZeroVector;   // mesh centre - root at home (world)
	FQuat BoxRot = FQuat::Identity;                // mesh box rotation at home (world)
	FVector BoxExtent = FVector(20.f);
	float TumbleYaw = 0.f;
	float TumbleClock = 0.f;
	float TumbleOn = 0.f;
	float TumbleDir = 1.f;
	float TumbleSeed = 0.f;
	FVector2D RollVec = FVector2D::ZeroVector;   // walking waddle: axis * angle (radians), eased so it never snaps
};

/**
 * 演出全体の管理。Blueprint 子クラス BP_PosterManager をレベルに置いて使う。
 * 生成・入力（Enter / T / 1 / 2 / 3）・地面の個数管理（FIFO）・消滅・最初の物の入れ替え・地球の自転を担当する。
 */
UCLASS(Blueprintable, meta=(PrioritizeCategories="かんたん設定"))
class MYPROJECT4_API APosterRainManager : public AActor
{
	GENERATED_BODY()

public:
	APosterRainManager();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void OnConstruction(const FTransform& Transform) override;

	// ==== かんたん設定（詳細パネルのいちばん上） ====
	// ---- 1. 降らせ方 ----
	/** オン = エンターキーかマウス右ボタンを押すと 1 個ずつ降る（長押しで続けて出る）／オフ = 自動で降る。プレイ中は T キーでも切り替えられる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="手動で降らせる（エンター／マウス右）"))
	bool bManualSpawn = false;

	/** 手動のとき、長押しで続けて出る間隔（秒）。小さいほど速い */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="長押しで出る間隔（秒）", ClampMin="0.03", EditCondition="bManualSpawn"))
	float ManualRepeatInterval = 0.12f;

	/** 手動のとき、長押しとみなして連続で出し始めるまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="長押しと見なすまでの秒数", ClampMin="0.05", EditCondition="bManualSpawn"))
	float ManualHoldDelay = 0.3f;

	/** 新しい物が自動で降ってくる間隔（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="降ってくる間隔（秒） 大きめの物", ClampMin="0.05"))
	float SpawnInterval = 1.f;

	/** 次に出るのが小さい物のときは、この秒数で出る（小さい物ほど早く次々に降る） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="降ってくる間隔（秒） 小さい物", ClampMin="0.05"))
	float SmallSpawnInterval = 1.f;

	/** オン: 画面の中に同じモデルを同時に出さない（消えたらまた出てよい） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="同じ物を同時に出さない"))
	bool bUniqueModels = true;

	/** よく出す物（メッシュ名）。この物は下の割合で優先して降ってくる（画面に同じ物は 1 つまで） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="よく出す物（メッシュ名）"))
	TArray<FString> FavoriteMeshNames = { TEXT("SM_GeidaiKun_Mic") };

	/** よく出す物が出る割合（0.1 = 10 回に 1 回くらい。画面に出ている間は次は出ない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="よく出す物が出る割合", ClampMin="0", ClampMax="1"))
	float FavoriteChance = 0.1f;

	/** よく出す物が大きめ（大きさの範囲の大きいほう半分）になる割合（0.7 = 7 割が大きめ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|1. 降らせ方", meta=(DisplayName="よく出す物が大きめになる割合", ClampMin="0.05", ClampMax="0.95"))
	float FavoriteLargeShare = 0.7f;

	// ---- 2. 大きさ ----
	/** 降ってくる物の大きさの範囲：いちばん小さいとき（モデル本来の大きさ = 1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|2. 大きさ", meta=(DisplayName="大きさ（最小の倍率）", ClampMin="0.05", ClampMax="5"))
	float SizeMin = 0.2f;

	/** 降ってくる物の大きさの範囲：いちばん大きいとき（モデル本来の大きさ = 1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|2. 大きさ", meta=(DisplayName="大きさ（最大の倍率）", ClampMin="0.05", ClampMax="5"))
	float SizeMax = 1.f;

	/** 小さい物の出やすさ：大きさの範囲の小さいほう半分から出る割合（0.5 = 大小同じくらい、0.7 = 7 割が小さめ、0.9 = ほとんど小さい） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|2. 大きさ", meta=(DisplayName="小さい物の出やすさ", ClampMin="0.05", ClampMax="0.95"))
	float SmallShare = 0.7f;

	// ---- 3. 動き方 ----
	/** 動き全体の速さ（1 = 標準、0.33 = 3 倍ゆっくり）。落下・跳ね・歩き・ひらひら・消える演出すべてに掛かる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="動きの速さ", ClampMin="0.05", ClampMax="4"))
	float MotionTimeScale = 1.f;

	/** 大きめの物（と最初に落ちる物）のうち、羽のように空中をひらひら舞ってから降りる物の割合（0.333 = 3 分の 1） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="羽のように舞う物の割合（大きめの物）", ClampMin="0", ClampMax="1"))
	float FeatherShare = 1.f / 3.f;

	/** 小さい物（大きさの範囲の小さいほう半分）のうち、羽のように舞う物の割合（0.667 = 3 分の 2） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="羽のように舞う物の割合（小さい物）", ClampMin="0", ClampMax="1"))
	float FeatherShareSmall = 2.f / 3.f;

	/** 羽のように舞う時間（秒）の最短・最長。この間でランダム */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="空中を舞う時間（秒） 最短・最長"))
	FVector2D FeatherSeconds = FVector2D(4.f, 10.f);

	/** オン: 着地した物（降ってきた物・最初に浮いていて落ちた物）は、止まったらすべて歩き出す */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="着地したら歩く"))
	bool bWalkAfterLanding = true;

	/** 歩き出す物のうち、床の別の場所まで歩いていく物の割合（0〜1）。残りは着地した場所の周りをうろうろする。0.333 = うろうろ 2 : 移動 1 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="別の場所へ移動する割合", ClampMin="0", ClampMax="1", EditCondition="bWalkAfterLanding"))
	float TravelShare = 1.f / 3.f;

	/** うろうろする物が動き回る範囲（着地した場所からの半径、cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="うろうろする範囲（cm）", ClampMin="10", EditCondition="bWalkAfterLanding"))
	float WanderRadius = 80.f;

	/** オン = 最初から床に置いてある物も、自分の場所のまわりをうろうろ歩く（変身する物・草・地球は動かない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="元の物もうろうろする"))
	bool bOriginalsWander = true;

	/** 元の物がうろうろする範囲（置き場所からの半径、cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="元の物がうろうろする範囲（cm）", ClampMin="5", EditCondition="bOriginalsWander"))
	float OriginalWanderRadius = 80.f;

	/** 元の物の歩く速さ（cm/秒。「動きの速さ」でさらにゆっくりになる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="元の物の歩く速さ", ClampMin="1", EditCondition="bOriginalsWander"))
	float OriginalWanderSpeed = 35.f;

	/** 元の物が次に歩き出すまで立ち止まる時間（秒、この範囲でランダム） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="元の物が立ち止まる時間（秒）", EditCondition="bOriginalsWander"))
	FVector2D OriginalWanderPause = FVector2D(1.f, 4.f);

	/** オン = 歩く物（降ってきた物・元の物）が行き先を選ぶとき、今の範囲の中で、カメラから見て空いている（余白がある）方を選びやすくする */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="カメラから見て空いている方へ歩く"))
	bool bSeekOpenSpace = true;

	/** 空いている方を選ぶ確率（0 = 今まで通りランダム、1 = 毎回いちばん空いている方）。歩く範囲は変わらない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="空いている方を選ぶ強さ", ClampMin="0", ClampMax="1", EditCondition="bSeekOpenSpace"))
	float SeekOpenSpaceStrength = 0.7f;

	/** オン = 降ってきて歩く物が、移動しながらゆっくり回る（横に回りつつ、いろんな向きに少し傾く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="回転：降ってきて歩く物"))
	bool bSpinWalkers = true;

	/** オン = ひらひら舞う物が、舞っている間と着地して歩く間にゆっくり回る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="回転：ひらひら舞う物"))
	bool bSpinFlutter = true;

	/** オン = 最初から床に置いてある物が、うろうろしながらゆっくり回る（変身する物・草・地球は回らない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="回転：元から置いてある物"))
	bool bSpinOriginals = true;

	/** 1 周するのにかかる時間（動画の秒）。大きいほどゆっくり。物ごとに少しばらつく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="回転 1 周の秒数", ClampMin="3", ClampMax="600"))
	float SpinSecondsPerTurn = 30.f;

	/** 回りながらゆらゆら傾く大きさ（度）。0 = 横に回るだけ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|3. 動き方", meta=(DisplayName="回転のゆらゆら傾き（度）", ClampMin="0", ClampMax="45"))
	float SpinTiltDegrees = 15.f;

	// ---- 4. 揺れ方 ----
	/** 降ってきた物の揺らめき（ぷるぷる・ぽよん）の強さ。1 = 標準、0 = 揺れない、2 = 2 倍 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="降ってくる物の揺らめき", ClampMin="0", ClampMax="2"))
	float FallingWobble = 1.f;

	/** 元の配置の物がぷるぷる震える強さ。1 = 標準、0 = 震えない、3 = かなり大きく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="元の物の揺らめき", ClampMin="0", ClampMax="3"))
	float OriginalJiggleIntensity = 1.f;

	/** 次に震えるまでの間隔（秒、この範囲でランダム）。止まっている降ってきた物も同じ間隔で震える */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="揺らめきの間隔（秒）"))
	FVector2D OriginalJiggleInterval = FVector2D(0.7f, 1.8f);

	/** 柔らかさが「水風船」になる物の数（「ゼリー」1 に対して）。0.25 = ゼリー 4 個に水風船 1 個。珪藻（ゴム）は変わらない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="水風船タイプの数（ゼリー1に対して）", ClampMin="0", ClampMax="4"))
	float WaterBalloonPerJelly = 0.25f;

	/** ゼリー（ぽよん）の揺れ方。微生物（SM_Mic_）など */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="ゼリー（ぽよん）の揺れ方"))
	FPosterSoftTune JellyTune;

	/** 水風船（ぷるぷる）の揺れ方。夜のキャラ（SM_Ngt_）など */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="水風船（ぷるぷる）の揺れ方"))
	FPosterSoftTune WaterBalloonTune = FPosterSoftTune(1.f / 3.f);

	/** ゴム（かため）の揺れ方。珪藻（SM_Dia_）など */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|4. 揺れ方", meta=(DisplayName="ゴム（かため）の揺れ方"))
	FPosterSoftTune RubberTune;

	// ---- 5. ぶつかったとき ----
	/** 物どうしがぶつかったら「ポーン」と跳ね返る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|5. ぶつかったとき", meta=(DisplayName="ぶつかったら跳ね返る"))
	bool bBounceOnContact = true;

	/** 跳ね返る強さ（cm/秒）。大きいほど遠くへ飛ぶ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|5. ぶつかったとき", meta=(DisplayName="跳ね返る強さ", ClampMin="0", ClampMax="1000", EditCondition="bBounceOnContact"))
	float BounceOnContactSpeed = 160.f;

	/** ぶつかられて動いた元の物が、元の場所に戻るまでの秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|5. ぶつかったとき", meta=(DisplayName="元の物が戻るまでの秒数", ClampMin="0.3", EditCondition="bBounceOnContact"))
	float OriginalReturnSeconds = 3.f;

	// ---- 6. 入れ替え ----
	/** オン: 元の配置の物が、降ってきた物とランダムに入れ替わる（下の一覧で 1 個ずつ決められる）。オフ: どれも入れ替えない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|6. 入れ替え", meta=(DisplayName="元の物を入れ替える（全体）"))
	bool bReplaceOriginalObjects = false;

	/** 元の配置の物 1 個ずつの入れ替えのオン・オフ。一覧にない物はオン扱い。物を足した・消したときは「一覧を作り直す」を押す */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|6. 入れ替え", meta=(DisplayName="1 個ずつの入れ替え", TitleProperty="Name"))
	TArray<FPosterOriginalSwitch> OriginalSwitches;

	// ---- 7. 変身 ----
	/** この Static Mesh の場所の物は、その場で同じ大きさのまま別のランダムなモデルに変身し続ける（降ってきた物とは入れ替わらない）。空にすると変身しない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|7. 変身", meta=(DisplayName="変身する物（メッシュ名）"))
	TArray<FString> ShapeShiftMeshNames = { TEXT("SM_Mic_Pluteus"), TEXT("SM_Ngt_GreenSpiderCrab"), TEXT("SM_Mic_CopepodBlue") };

	/** この中のモデルにだけ変身する（色の鮮やかな物。空にすると全部の中から）。+ で足す、ゴミ箱で外す */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|7. 変身", meta=(DisplayName="変身先の候補（メッシュ名）"))
	TArray<FString> ShapeShiftTargetNames = {
		TEXT("SM_Mic_ArrowWorm"), TEXT("SM_Mic_ChrysanthemumDisc"), TEXT("SM_Mic_CombJelly"), TEXT("SM_Mic_CrabMegalopa"),
		TEXT("SM_Mic_Cypris"), TEXT("SM_Mic_DiatomChain"), TEXT("SM_Mic_DiatomDisc"), TEXT("SM_Mic_DiatomPennate"),
		TEXT("SM_Mic_DiatomStarColony"), TEXT("SM_Mic_Doliolid"), TEXT("SM_Mic_Euglena"), TEXT("SM_Mic_FishEgg"),
		TEXT("SM_Mic_FuzzyCaterpillar"), TEXT("SM_Mic_GreenCrescent"), TEXT("SM_Mic_GreenCrescentGlow"), TEXT("SM_Mic_HydromedusaKnobs"),
		TEXT("SM_Mic_JellyBellBlue"), TEXT("SM_Mic_JellyLantern"), TEXT("SM_Mic_JellyPinkCap"), TEXT("SM_Mic_Larvacean"),
		TEXT("SM_Mic_ObeliaDisc"), TEXT("SM_Mic_OrangeBrain"), TEXT("SM_Mic_Paramecium"), TEXT("SM_Mic_Pluteus"),
		TEXT("SM_Mic_PteropodBlue"), TEXT("SM_Mic_Pyrocystis"), TEXT("SM_Mic_RadiolarianStar"), TEXT("SM_Mic_RedAnemoneCell"),
		TEXT("SM_Mic_Rotifer"), TEXT("SM_Mic_SalpChain"), TEXT("SM_Mic_SeaAngel"), TEXT("SM_Mic_Siphonophore"),
		TEXT("SM_Mic_SpirocheteCoil"), TEXT("SM_Mic_Stentor"), TEXT("SM_Mic_SunOrb"), TEXT("SM_Mic_Tomopteris"),
		TEXT("SM_Mic_Volvox"), TEXT("SM_Mic_Vorticella"), TEXT("SM_Ngt_FallingDrops"), TEXT("SM_Ngt_GlowBowlLamp"),
		TEXT("SM_Ngt_GreenSprouts"), TEXT("SM_Ngt_OrangeBear"), TEXT("SM_Ngt_PlanetGreenOrange"), TEXT("SM_Ngt_RedFlyingDragon"),
		TEXT("SM_Ngt_RedImp") };

	/** 変身の間隔（秒）。いくつもあるときは、いっせいに変わらないように少しずつずらす */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|7. 変身", meta=(DisplayName="変身の間隔（秒）", ClampMin="0.5"))
	float ShapeShiftInterval = 5.f;

	// ---- 8. 草と地球 ----
	/** 草がなびく幅（草の高さに対する割合）。0 = 揺れない、0.3 = 標準、1 = 大きく */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|8. 草と地球", meta=(DisplayName="草の揺れ幅", ClampMin="0", ClampMax="1"))
	float GrassSwayStrength = 0.3f;

	/** 風のひと揺れの秒数。小さいほど速く揺れる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|8. 草と地球", meta=(DisplayName="草のひと揺れの秒数", ClampMin="0.2"))
	float GrassSwayPeriod = 2.6f;

	/** 地球の自転の速さ（度/秒）。0 = 止まる、マイナスで逆回り。2.67 なら 135 秒で 1 周 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|8. 草と地球", meta=(DisplayName="地球の回る速さ（度/秒）"))
	float GlobeDegreesPerSecond = 8.f;

	// ---- 9. ピント（奥のぼかし） ----
	/** オン = 奥のほうを少しぼかす（カメラのピントを手前に合わせる）。オフ = 全部くっきり */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|9. ピント（奥のぼかし）", meta=(DisplayName="奥をぼかす"))
	bool bBackBlur = true;

	/** ピントを合わせる距離（カメラから、cm）。これより奥ほどぼける。小さくすると手前寄りから、大きくすると遠くからぼけ始める */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|9. ピント（奥のぼかし）", meta=(DisplayName="ピントの距離（cm）", ClampMin="100", EditCondition="bBackBlur"))
	float BlurFocusDistance = 1000.f;

	/** 奥のぼけの強さ（0.5 = 弱め、1 = ふつう、2 = 強め） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|9. ピント（奥のぼかし）", meta=(DisplayName="奥のぼけの強さ", ClampMin="0.05", ClampMax="10", EditCondition="bBackBlur"))
	float BlurStrength = 1.f;

	// ---- 10. 色味 ----
	/** オン = 画面の色味をととのえる（鮮やかさ・濃さを少し下げ、色の数を少しまとめる）。オフ = 元の色のまま */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="色味をととのえる"))
	bool bColorGrade = true;

	/** 画面全体の鮮やかさ（1 = 元のまま、0.88 = 少し控えめ、0 = 白黒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="鮮やかさ", ClampMin="0", ClampMax="2", EditCondition="bColorGrade"))
	float GradeSaturation = 0.88f;

	/** 色の濃さ（1 = 元のまま、小さいほど中間の色が明るく淡くなる、大きいほど濃く深く） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="色の濃さ", ClampMin="0.5", ClampMax="1.5", EditCondition="bColorGrade"))
	float GradeDensity = 0.94f;

	/** 色の数をまとめる強さ：近い色どうしを、決まった数の色に少し寄せる（0 = しない、1 = その色数にそろえる）。プレイ中と動画で効く */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="色数をまとめる強さ", ClampMin="0", ClampMax="1", EditCondition="bColorGrade"))
	float ColorUnifyStrength = 0.6f;

	/** まとめるときの色の数（6 = 赤・黄・緑・水色・青・紫のまわりに寄せる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="まとめる色の数", ClampMin="2", ClampMax="24", EditCondition="bColorGrade"))
	int32 ColorUnifyCount = 6;

	/** 黒っぽいところを少し明るく浮かせる量（0 = 元の黒のまま、0.06 = 少し、0.15 = かなり）。下の「黒の色」で色をつける */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="黒の浮かせ（黒を減らす）", ClampMin="0", ClampMax="0.15", EditCondition="bColorGrade"))
	float BlackLift = 0.06f;

	/** 浮かせた黒につける色（青 = 黒が青っぽくなる）。白にすると色をつけずに明るくするだけ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|10. 色味", meta=(DisplayName="黒の色", EditCondition="bColorGrade"))
	FLinearColor BlackTint = FLinearColor(0.25f, 0.45f, 1.f);

	// ---- 11. もや ----
	/** 白いもや（PosterRainFog）の強さ（0 = なし、1 = 今の濃さ、2 = 濃く）。もやの細かい値もここから自動で決まる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|11. もや", meta=(DisplayName="もやの強さ", ClampMin="0", ClampMax="5"))
	float FogStrength = 1.f;

	/** カメラからこの距離（cm）までは、もやがかからない（手前はくっきり） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="かんたん設定|11. もや", meta=(DisplayName="もやが始まる距離（cm）", ClampMin="0"))
	float FogStartDistance = 800.f;

	/** 柔らかさの種類の揺れ方（ゼリー・水風船・ゴム以外は nullptr） */
	const FPosterSoftTune* SoftTuneFor(ESoftBodyPreset Preset) const;
	/** 揺れの強さの倍率 */
	float SoftStrength(ESoftBodyPreset Preset) const;
	/** 揺れの速さ・続く長さを柔体にかける（ApplyPreset のあとに呼ぶ） */
	void TuneSoftBody(class USoftBodyComponent* SB, ESoftBodyPreset Preset) const;

#if WITH_EDITOR
	/** 「1 個ずつの入れ替え」の一覧を、今のレベルの元の物で作り直す（設定済みのオン・オフは残す） */
	UFUNCTION(CallInEditor, Category="かんたん設定|6. 入れ替え", meta=(DisplayName="一覧を作り直す"))
	void RefreshOriginalSwitches();
#endif

	/** この元の物を入れ替えてよいか（全体のスイッチと一覧から） */
	bool IsReplaceable(const AActor* Actor) const;
	/** いま画面にある物のモデル（Ignore の分は数えない） */
	void GatherSceneMeshes(TSet<const UObject*>& Out, const AActor* Ignore = nullptr) const;

	/** 上空の生成範囲。この箱の中からランダムに落とし始める */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<UBoxComponent> SpawnArea;

	/** 歩ける範囲（回転してもよい）。着地点もこの中に限る */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PosterRain")
	TObjectPtr<UBoxComponent> WalkArea;

	// ---- Poster ----
	/** 自転させる地球 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster")
	TObjectPtr<AActor> Globe;

	/** 自転軸（地球アクター自身の向きから見た方向）。初期の傾きは保ったまま回る */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster")
	FVector GlobeSpinAxis = FVector(0.f, 0.f, 1.f);

	/** オンなら見た目の中心のまわりで回す（モデルの原点が底にあってもぶれない） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster")
	bool bSpinGlobeAroundBoundsCenter = true;

	/** 固定カメラ（CineCameraActor） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster")
	TObjectPtr<AActor> FixedCamera;

	/** カメラのふだんの絞り（F 値）。「奥をぼかす」がオフのときはこれに戻す。明るさの基準にもなる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster", meta=(ClampMin="0.5"))
	float CameraNormalAperture = 2.8f;

	/** プレイ開始時にこのカメラの視点に切り替える */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Poster")
	bool bUseFixedCameraView = true;

	// ---- Spawn ----
	/** 降らせるモデルの一覧 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn")
	TArray<FPosterModel> Models;

	/** 「Collect Models From Folder」ボタンで読むフォルダー */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Collect")
	FString ModelFolder = TEXT("/Game/ClayAssets/Meshes");

	/** この文字で始まるメッシュだけ集める（空なら全部） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Collect")
	TArray<FString> ModelNamePrefixes = { TEXT("SM_Mic_"), TEXT("SM_Dia_"), TEXT("SM_Ngt_"), TEXT("SM_GeidaiKun_") };

	/** 名前にこの文字を含むメッシュは除く */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Collect")
	TArray<FString> ModelNameExcludes;

	/** 生成するアクターのクラス（BP_FallingObject） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn")
	TSubclassOf<APosterRainItem> ItemClass;

	/** 今の降らせ方（かんたん設定の「手動で降らせる」で決まる。プレイ中は T キーで切り替え） */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Spawn")
	EPosterSpawnMode SpawnMode = EPosterSpawnMode::Automatic;

	/** 1 回の生成数（個） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="1"))
	int32 CountPerSpawn = 1;

	/** プレイ開始から最初の自動生成までの待ち時間（秒）。Movie Render Queue のウォームアップ分を入れる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="0"))
	float StartDelay = 0.f;

	/** 挙動の抽選比率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="0"))
	float BounceWeight = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="0"))
	float WalkWeight = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="0"))
	float FlutterWeight = 1.f;

	/** Scale = 0 のモデルを自動でそろえるときの、いちばん長い辺の長さの範囲（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn")
	FVector2D AutoSizeRange = FVector2D(40.f, 75.f);

	/** オンなら毎回同じ演出になる（収録・検証用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn")
	bool bUseFixedSeed = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(EditCondition="bUseFixedSeed"))
	int32 RandomSeed = 42;

	// ---- Size ----
	/** オン: 大きさは下の倍率 × モデル本来の大きさ（FBX のまま）。オフ: AutoSizeRange でそろえる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Size")
	bool bUseSizeSteps = true;

	/** 大きさの段階（モデル本来の大きさ = 1）。自動のときはこの中からランダム */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Size", meta=(EditCondition="bUseSizeSteps"))
	TArray<float> SizeSteps = { 0.2f, 0.3f, 0.5f, 1.f };

	/** 手動のとき Enter を押している長さ（秒）でどの段階になるか。i 番目の秒数以上押すと SizeSteps[i] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Size", meta=(EditCondition="bUseSizeSteps"))
	TArray<float> HoldSecondsForStep = { 0.f, 0.4f, 0.9f, 1.5f };

	// ---- Spawn points ----
	/** 出現ブロックを使う（レベルに置いた PosterRainSpawnPoint を自動で探す） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Points")
	bool bUseSpawnPoints = true;

	/** 使うブロックを限定したいときだけ入れる（空ならレベルの全部） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn|Points")
	TArray<TObjectPtr<APosterRainSpawnPoint>> SpawnPoints;

	// ---- Physics / Soft body ----
	/** オン: 跳ねる物は Chaos 物理 + 水風船のような柔体で動く（物どうし・地球にぶつかる） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	bool bPhysicsBounce = true;

	/** 物理で跳ねる物のクラス */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	TSubclassOf<ASoftBodyActor> SoftBodyClass;

	/** 名前ごとの柔らかさ（上から順に最初に合ったもの） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	TArray<FPosterSoftPresetRule> SoftPresetRules;

	/** どのルールにも合わないときの柔らかさ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	ESoftBodyPreset DefaultSoftPreset = ESoftBodyPreset::WaterBalloon;

	/** 歩く物・舞う物にかける柔体の強さ（0 = なし、1 = 跳ねる物と同じ） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="1"))
	float SoftIntensityForOthers = 0.45f;

	/** 物理の当たり判定の大きさ（見た目に対する倍率）。1 = 見た目どおり。小さいと床にめり込んで見える */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0.5", ClampMax="1.2"))
	float PhysicsCollisionFit = 1.f;

	/** 透明な床（WalkArea の広さ）を置く */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	bool bInvisibleFloor = true;

	/** 透明な壁（WalkArea のふち）を置く。物が床から転がり落ちない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	bool bInvisibleWalls = true;

	/** 透明な壁の高さ（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="10"))
	float InvisibleWallHeight = 500.f;

	/** 地球に透明な球の当たり判定を付ける */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody")
	bool bGlobeCollider = true;

	/** 空中も含めた最大数（個） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="1"))
	int32 MaxActiveItems = 120;

	/** 着地点が固定カメラに映る位置だけを選ぶ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn")
	bool bSpawnOnlyInCameraView = true;

	/** 画面の端からの余白（0〜0.5、画面の割合） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Spawn", meta=(ClampMin="0", ClampMax="0.5"))
	float CameraViewMargin = 0.08f;

	// ---- Ground ----
	/** 床の高さ（ワールド Z、cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground")
	float GroundZ = 0.f;

	/** 地面に残せる数（個）。超えたら古い順に消える */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground", meta=(ClampMin="0"))
	int32 MaxGroundItems = 40;

	/** 消え方 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground")
	EPosterRemoval RemovalStyle = EPosterRemoval::Pop;

	/** 歩くときに避けるアクター（地球は自動で避ける） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground")
	TArray<TObjectPtr<AActor>> WalkObstacles;

	/** 障害物のまわりの余白（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ground", meta=(ClampMin="0"))
	float ObstaclePadding = 15.f;

	// ---- Originals ----
	/** 消してよい「最初から置いてある物」（Static Mesh の名前がこの文字で始まるもの） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Originals")
	TArray<FString> OriginalNamePrefixes = { TEXT("SM_Mic_"), TEXT("SM_Dia_"), TEXT("SM_Ngt_"), TEXT("SM_GeidaiKun_") };

	/** 1 個着地するたびに消える数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Originals", meta=(ClampMin="0", ClampMax="10"))
	int32 OriginalRemovalsPerLanding = 1;

	// ---- Floor (床の上の物) ----
	/** オン: 床の上の物の総数を最初の数に保つ。新しく着地して超えたら、いちばん古い物（最初からある物 → 古く落ちた物）から消える。
	 *  オンのときは上の「1 個着地するたびに消える」と Max Ground Items は使わない */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	bool bKeepFloorCount = true;

	/** 名前にこの文字を含む物は数えない・消さない・揺らさない・落とさない（草など） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	TArray<FString> FloorExcludes = { TEXT("Grass"), TEXT("RedWeed"), TEXT("StemLeafy") };

	/** 床（WalkArea）の真上に浮いている最初からある物を、始まりと同時に 3 種類の動きで落とす */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	bool bDropFloatingOriginals = true;

	/** 浮いている物を落とし始めるまでの待ち時間（秒）。0 = 始まりと同時（今まで通り）。SPROUT v5 の最後の場面で、ポスターの配置を少し見せてから落とすのに使う */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin="0"))
	float FloatingDropDelay = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Drift", meta=(DisplayName="ポスターの沈む動きを使う"))
	bool bDriftPosterDrops = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Drift", meta=(DisplayName="ポスターの落下物", EditCondition="bDriftPosterDrops", EditConditionHides))
	FSproutLiquidMotion DriftPosterMotion;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Drift", meta=(DisplayName="落下の脈動周期（秒）", ClampMin="0.3", EditCondition="bDriftPosterDrops", EditConditionHides))
	float DriftPosterPulsePeriod = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Drift", meta=(DisplayName="落下の脈動の強さ", ClampMin="0", ClampMax="1", EditCondition="bDriftPosterDrops", EditConditionHides))
	float DriftPosterPulseStrength = 0.75f;

	/** 落ちる物にかかる空気の抵抗（1/秒）。0 = なし（今まで通り）。大きいほどふわっと、加速しすぎずに落ちて跳ねも小さくなる。SPROUT v5 の最後の場面で使う */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin="0"))
	float AirDrag = 0.f;

	/** 床からこれ以上（cm）浮いている物を「浮いている」とみなす */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin="1"))
	float FloatingMinHeight = 30.f;

	/** 床の端からこの距離（cm）までの外側に浮いている物も落とす（床の内側に寄せて落とす）。0 で床の上だけ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin="0"))
	float FloatingEdgeMargin = 120.f;

	/** 床の上の最初からある物（草以外）をぷるぷる震わせる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	bool bJiggleFloorOriginals = true;

	/** 近くに物が着地したとき震える範囲（cm） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor", meta=(ClampMin="0"))
	float LandingShakeRadius = 300.f;

	/** 新しく降ってくる物は、次に消える物（いちばん古い物）の場所をめがけて落ち、着地するとその物がはじけて入れ替わる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	bool bAimAtVanishingSpots = true;

	/** 草（Floor Excludes に当たる物）を風になびかせる */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	bool bGrassSway = true;

	/** 風の吹いていく向き（度、ワールドのヨー） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Floor")
	float GrassWindYaw = 20.f;

	// ---- Effects ----
	/** 白フェード用マテリアル（M_Clay_Master_Fade）。空なら縮んで消える */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects")
	TObjectPtr<UMaterialInterface> FadeMaterial;

	/** フェード用マテリアルの元（M_Clay_Master）。この親を持つマテリアルだけ白フェードにする */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects")
	TObjectPtr<UMaterialInterface> FadeSourceMaster;

	/** 弾けたときの粒のメッシュ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects")
	TObjectPtr<UStaticMesh> PopParticleMesh;

	/** 弾けたときの粒の数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Effects", meta=(ClampMin="0", ClampMax="64"))
	int32 PopParticleCount = 12;

	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void SetSpawnMode(EPosterSpawnMode NewMode);

	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void ToggleSpawnMode();

	/** CountPerSpawn 個を今すぐ落とす */
	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void SpawnBatch();

	/** 動きを指定して 1 個落とす（調整用。プレイ中は 1 / 2 / 3 キー） */
	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void SpawnWithMotion(EPosterMotion Motion);

	/** 最初から置いてある物を 1 個消す */
	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void RemoveNextOriginal();

	/** このシステムが生成したものだけを全部消す（最初から置いてある物は消さない） */
	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void ClearSpawnedItems();

	/** 生成物を消し、乱数・地球の角度・生成タイマーを最初からやり直す（シーケンスの頭で呼ぶと毎回同じ映像になる） */
	UFUNCTION(BlueprintCallable, Category="PosterRain")
	void RestartRain();

	UFUNCTION(BlueprintPure, Category="PosterRain")
	int32 GetGroundItemCount() const { return LandedQueue.Num(); }

	UFUNCTION(BlueprintPure, Category="PosterRain")
	int32 GetActiveItemCount() const { return ActiveItems.Num(); }

	UFUNCTION(BlueprintPure, Category="PosterRain")
	int32 GetRemainingOriginalCount() const { return OriginalQueue.Num(); }

#if WITH_EDITOR
	/** ModelFolder の中のメッシュを Models に入れ直す（エディタ専用ボタン） */
	UFUNCTION(CallInEditor, Category="Spawn|Collect")
	void CollectModelsFromFolder();
#endif

private:
	void OnEnterPressed();
	void OnEnterReleased();
	void OnManualPressed();
	void OnManualReleased();
	void ManualSpawnOne();
	int32 ManualKeysHeld = 0;
	FTimerHandle ManualRepeatTimer;
	int32 PickSizeStep(float HoldSeconds) const;
	float ResolveSizeScale(int32 ForcedStep, float SmallShareOverride = -1.f);
	bool IsFavoriteModel(const FPosterModel& Model) const;
	ESoftBodyPreset ResolveSoftPreset(const FPosterModel& Model) const;
public:
	ESoftBodyPreset ResolveSoftPresetByName(const FString& MeshName) const;
private:
	bool IsFloorExcluded(const FString& MeshName) const;
	bool IsShapeShiftMesh(const FString& MeshName) const;
	/** ゼリーと水風船の数を WaterBalloonPerJelly の割合にそろえる（それ以外の柔らかさはそのまま） */
	ESoftBodyPreset BalanceSoftPreset(ESoftBodyPreset Preset);
	int32 BalancedJelly = 0;
	int32 BalancedBalloon = 0;
	int32 MotionPicks = 0;
	int32 FeatherPicks = 0;
	int32 SmallMotionPicks = 0;
	int32 SmallFeatherPicks = 0;
	float PendingSizeScale = -1.f;   // the next automatic spawn's size, rolled ahead so its wait can depend on it
	bool bInAutoSpawn = false;       // only the automatic timer's own spawn takes PendingSizeScale
	/** 大きさの範囲の小さいほう半分か */
	bool IsSmallSize(float SizeScale) const;
	void AutoSpawnTick();
	void ScheduleNextAutoSpawn();
	void ReleaseFloorEffects();
	void AttachJiggle(AActor* Actor, UStaticMeshComponent* Comp);
	bool DropFloatingOriginal(AActor* Actor, UStaticMeshComponent* Comp, bool bReplaceable);
	void TickIdleItems(float DeltaSeconds);
	void TickContacts(float DeltaSeconds);
	void PushOriginal(FPosterPushedOriginal& P, const FVector2D& Dir, float Speed);
	void TickPushedOriginals(float DeltaSeconds);
	/** 元の物の次の行き先（置き場所からのずれ）を選ぶ */
	FVector2D PickOriginalWanderGoal(const FPosterPushedOriginal& P, int32 Self);
public:
	/**
	 * Of these floor points (candidates for where to walk), the one that looks emptiest from the camera — or, with
	 * the chance left over by 「空いている方を選ぶ強さ」, the first one (the plain random choice). Returns its index.
	 */
	int32 PickRoomiest(const TArray<FVector2D>& Candidates, float SelfRadius, const AActor* Self);
	/** How much room a body of this size would have around it on screen at this floor point (screen half-widths; < 0 = crowded / off screen). */
	float ScreenRoom(const FVector2D& P, float SelfRadius, const AActor* Self);
private:
	struct FRoomOccupant { FVector2D XY; float Radius; TWeakObjectPtr<const AActor> Owner; };
	TArray<FRoomOccupant> RoomOccupants;
	uint64 RoomOccupantsFrame = MAX_uint64;
	void GatherRoomOccupants();
	/** Landing spots of things still falling (XY + radius to keep clear), except the one aimed at Except. */
	void GatherPendingLandings(TArray<FVector>& Out, const AActor* Except) const;
	FPosterPushedOriginal* FindPushed(const AActor* Actor);
	void TickJiggle(float DeltaSeconds);
	void ShakeNear(const FVector& Point, float Strength);
	APosterRainItem* SpawnItem(const FPosterModel& Model, EPosterMotion Motion, const FVector& Point, float SizeScale, const float* InitialYaw, bool bAimLanding = false, const FVector* LaunchTarget = nullptr);
	bool RemoveOriginal(AActor* Target);
	void RemoveOccupant(AActor* Occupant);
	bool PickAimSpot(TWeakObjectPtr<AActor>& OutVictim, FVector& OutSpot);
	TSet<AActor*> PurgeClaims();
	bool FreeOneModel();
	void AttachGrassSway(AActor* Actor, UStaticMeshComponent* Comp);
	void TickGrass(float DeltaSeconds);
	void BuildColliders();
	void CollectSpawnPoints();
	void OnTogglePressed();
	void OnSpawnBouncePressed();
	void OnSpawnWalkPressed();
	void OnSpawnFlutterPressed();
	APosterRainItem* SpawnOne(const EPosterMotion* ForcedMotion, int32 ForcedSizeStep = -1);
	void HandleLanding(APosterRainItem* Item);
	void EnforceGroundLimit();
	void RefreshObstacles();
	void CollectOriginals();
	EPosterRemoval ResolveRemovalStyle();

	UFUNCTION()
	void ApplyFixedCameraView();
	/** かんたん設定の「奥をぼかす」を固定カメラのピントにかける */
	void ApplyCameraFocus();
	/** かんたん設定の「色味をととのえる」を固定カメラにかける */
	void ApplyColorGrade();
	/** 色数をまとめる後処理マテリアル（M_PosterColorUnify） */
	UPROPERTY(EditAnywhere, Category="Poster")
	TObjectPtr<UMaterialInterface> ColorUnifyMaterial;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> ColorUnifyMID;
	/** 色味をかけたカメラ（カメラを替えたら前のカメラを元に戻すため） */
	TWeakObjectPtr<class UCineCameraComponent> GradedCamera;
	/** そのカメラの色味を元に戻す */
	void ClearColorGrade(class UCineCameraComponent* Cine);
	/** かんたん設定の「もや」を白いもや（PosterRainFog）にかける */
	void ApplyFog();
	/** 白いもや（ExponentialHeightFog）。空なら、レベルの中のもやを自動で使う */
	UPROPERTY(EditAnywhere, Category="Poster|Fog")
	TObjectPtr<AActor> RainFog;
	/** 「もやの強さ」1 のときの濃さ（Fog Density） */
	UPROPERTY(EditAnywhere, Category="Poster|Fog", meta=(ClampMin="0"))
	float FogBaseDensity = 0.9f;
	/** 「もやの強さ」1 のときの白さの上限（Fog Max Opacity） */
	UPROPERTY(EditAnywhere, Category="Poster|Fog", meta=(ClampMin="0", ClampMax="1"))
	float FogBaseMaxOpacity = 0.75f;
	void CacheCameraProjection();
	void TickGlobe(float DeltaSeconds);
	bool IsVisibleFromCamera(const FVector& WorldPoint) const;
	bool IsInsideWalkArea(const FVector& WorldPoint, float Inset) const;
	bool PickSpawnPoint(float ItemRadius, FVector& OutPoint);
	EPosterMotion ChooseMotion(const FPosterModel& Model, bool bSmall = false);

	FTimerHandle SpawnTimer;
	FRandomStream Random;
	float PlayStartTime = 0.f;

	bool bGlobeReady = false;
	FTransform GlobeStartTransform;
	FVector GlobePivotWorld = FVector::ZeroVector;
	FVector GlobeAxisWorld = FVector::UpVector;
	double GlobeAngleDeg = 0.0;

	TArray<FVector> ObstacleCircles;

	bool bHasCameraView = false;
	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	float CameraTanHalfH = 1.f;
	float CameraTanHalfV = 1.f;

	UPROPERTY() TArray<TObjectPtr<APosterRainItem>> ActiveItems;
	UPROPERTY() TArray<TObjectPtr<APosterRainItem>> LandedQueue;
	UPROPERTY() TArray<TObjectPtr<AActor>> OriginalQueue;
	UPROPERTY() TArray<FPosterOriginalRecord> RemovedOriginals;
	UPROPERTY() TArray<TObjectPtr<APosterRainSpawnPoint>> ActiveSpawnPoints;
	UPROPERTY() TArray<TObjectPtr<UPrimitiveComponent>> Colliders;
	UPROPERTY() TArray<TObjectPtr<USoftBodyComponent>> JiggleComps;
	UPROPERTY() TArray<TObjectPtr<AActor>> DroppedOriginals;
	/** floaters waiting for FloatingDropDelay (actor, its mesh component) */
	UPROPERTY() TArray<TObjectPtr<AActor>> PendingDropActors;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> PendingDropComps;
	void TickPendingDrops();
	struct FDriftPosterDrop
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		FTransform Start;
		float Depth = 0.f;
		float Time = 0.f;
		float Duration = 1.f;
		float Width = 0.f;
		float TurnRate = 0.f;
		float Phase = 0.f;
		bool bFinished = false;
	};
	TArray<FDriftPosterDrop> DriftPosterDrops;
	void TickDriftPosterDrops(float Now);
	UPROPERTY() TArray<TObjectPtr<APosterRainShapeShifter>> ShapeShifters;
	TArray<float> JiggleTimers;
	FRandomStream JiggleRandom;
	int32 FloorTarget = 0;
	/** 草のなびき */
	UPROPERTY() TArray<TObjectPtr<USoftBodyComponent>> GrassComps;
	TArray<FVector> GrassBase;
	TArray<float> GrassHeight;
	TArray<float> GrassPhase;
	float GrassTime = 0.f;
	/** 床の上の物それぞれの「配置の座標」（元の物は置き場所、降ってきた物はめがけた場所） */
	TMap<TWeakObjectPtr<AActor>, FVector> Spots;
	/** 降ってくる物 → 着地したときに入れ替わる物 */
	TMap<TWeakObjectPtr<APosterRainItem>, TWeakObjectPtr<AActor>> Claims;
	TArray<FVector> DefaultSpots;
	/** ぶつかられると動く元の物（入れ替えない物も含む） */
	TArray<FPosterPushedOriginal> Pushed;
	/** 前のフレームで重なっていた組（ぶつかった瞬間だけ跳ね返すため） */
	TSet<uint64> TouchingPairs;
	TMap<uint64, float> PairCooldown;   // pair -> world time it may go "pon" again
	/** 入れ替えない浮いていた物から落とした物（着地しても数えない・消さない） */
	TSet<TWeakObjectPtr<APosterRainItem>> KeptItems;
	/** 止まっている降ってきた物の、次に震えるまでの時間 */
	TMap<TWeakObjectPtr<APosterRainItem>, float> IdleTimers;

	bool bEnterHeld = false;
	float EnterPressTime = 0.f;
};
