// 水風船・ゼリーのような疑似柔体（Pseudo Soft Body）
//
// 仕組み（3 層）
//  A. 物理: Chaos の剛体（単純形状のコリジョン）が落下・衝突・転がりを担当。表示用メッシュとは別物。
//  B. Squash & Stretch: 衝突面の法線方向に体積を保って潰す / 伸ばす 3x3 の変形行列を CPU で作る。
//  C. Wobble / Jiggle: 表面の膨張収縮・衝突点から広がる波・中の水が遅れて動く揺れ（バネ・ダンパー）。
//  B と C の結果は Custom Primitive Data（CPD 0〜27）でマテリアル関数 MF_SoftBodyDeformation に渡し、
//  World Position Offset で頂点を動かす。毎フレームのメッシュ生成や CPU での頂点更新はしない。
//
// 単位
//  衝突強度 = 衝突面に垂直な速度 (cm/s)。TimeScale で遅くしている場合は「通常速度に直した値」。
//  正規化強度 N = clamp((衝突強度 - ImpactThreshold) / (ReferenceImpactSpeed - ImpactThreshold), 0, 1)
//  変形量 = 形の倍率（1 = 元の形）。圧縮は 1 - MaxCompression まで、伸びは MaxStretch まで。
//  表面の揺れ（WobbleAmplitude）= 物の半径に対する割合（0.1 = 半径の 10%）。

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "GameFramework/Actor.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SoftBody.generated.h"

class UMeshComponent;
class UPhysicalMaterial;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UCameraComponent;
class ASoftBodyActor;

/** 柔らかさのプリセット。Custom = すべて手動。 */
UENUM(BlueprintType)
enum class ESoftBodyPreset : uint8
{
	WaterBalloon UMETA(DisplayName="WaterBalloon（水風船）"),
	Jelly        UMETA(DisplayName="Jelly（ゼリー）"),
	Slime        UMETA(DisplayName="Slime（スライム）"),
	Rubber       UMETA(DisplayName="Rubber（ゴム）"),
	Marshmallow  UMETA(DisplayName="Marshmallow（マシュマロ）"),
	Pudding      UMETA(DisplayName="Pudding（プリン）"),
	Custom       UMETA(DisplayName="Custom（手動）"),
};

/** 動きの入力元。 */
UENUM(BlueprintType)
enum class ESoftBodyDriveMode : uint8
{
	/** 物理で動いていれば Physics、そうでなければ Kinematic。 */
	Auto,
	/** Chaos 物理の速度とヒットイベントから変形する。 */
	Physics,
	/** 物理なし。位置の変化から慣性を計算し、衝突は AddImpact で知らせる（手作りの動き向け）。 */
	Kinematic,
};

/** 物理用コリジョンの形。 */
UENUM(BlueprintType)
enum class ESoftBodyCollisionShape : uint8
{
	/** 形から自動（丸い→球、平たい・細長い→箱）。 */
	Auto,
	Sphere,
	Box,
	Cylinder,
};

/** 柔体パラメータ一式（プリセット・スポーン時の指定に使う）。 */
USTRUCT(BlueprintType)
struct FSoftBodySettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool EnableSoftBody = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool EnableBounce = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool EnableSquash = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool EnableWobble = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool EnableInertia = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="1")) float Softness = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0.01", ClampMax="1000")) float Mass = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="1")) float Restitution = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="4")) float Friction = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="2")) float SquashStrength = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="2")) float StretchStrength = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="0.9")) float MaxCompression = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="1", ClampMax="3")) float MaxStretch = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="0.5")) float WobbleAmplitude = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0.1", ClampMax="20")) float WobbleFrequency = 4.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="30")) float WobbleDamping = 5.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="1")) float InertiaStrength = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="1", ClampMax="1000")) float SpringStiffness = 40.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="100")) float SpringDamping = 8.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="1")) float VolumePreservation = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0", ClampMax="5000")) float ImpactThreshold = 50.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody", meta=(ClampMin="0.1", ClampMax="20")) float SurfaceWaveSpeed = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody") bool RandomPhase = true;
};

/** プリセットの値を返す。Custom は WaterBalloon と同じ値。 */
UCLASS()
class MYPROJECT4_API USoftBodyPresetLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="SoftBody")
	static FSoftBodySettings GetSoftBodyPreset(ESoftBodyPreset Preset);
};

/**
 * 元のマテリアル → 柔体変形入りマテリアル の対応表。
 * セットアップスクリプトが M_Clay_Master の子マテリアルインスタンスを全部複製して作る（元は変更しない）。
 * 表にないマテリアルは、SourceMaster の子なら実行時に SoftMaster の Dynamic Material Instance を作って代用する。
 */
UCLASS(BlueprintType)
class MYPROJECT4_API USoftBodyMaterialLibrary : public UDataAsset
{
	GENERATED_BODY()
public:
	/** 元のマテリアル → 柔体用マテリアル（共有される。個体ごとの揺れは Custom Primitive Data で変わる）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="SoftBody")
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> Variants;

	/** 実行時に代用を作るときの親（MF_SoftBodyDeformation 入りのマスター）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="SoftBody")
	TObjectPtr<UMaterialInterface> SoftMaster;

	/** SoftMaster の元になったマスター。これの子だけ実行時の代用ができる。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="SoftBody")
	TObjectPtr<UMaterialInterface> SourceMaster;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSoftBodyImpactSignature, FVector, ImpactPoint, FVector, ImpactNormal, float, Strength);

/**
 * 柔体挙動のコンポーネント。どの Actor にも追加できる。
 * 物理ボディ（PhysicsComponent）と表示メッシュ（VisualComponents）を指定しなければ自動で探す。
 */
UCLASS(ClassGroup=(Physics), meta=(BlueprintSpawnableComponent, DisplayName="Soft Body"))
class MYPROJECT4_API USoftBodyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USoftBodyComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

	// ------------------------------------------------------------------ プリセット・入力
	/** プリセット。選ぶと下の値が入れ替わる。値を手で変えると Custom になる。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="SoftBody|Preset")
	ESoftBodyPreset Preset = ESoftBodyPreset::WaterBalloon;

	/** 動きの入力元。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup")
	ESoftBodyDriveMode DriveMode = ESoftBodyDriveMode::Auto;

	/** 物理ボディ。空ならルートの PrimitiveComponent。 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="SoftBody|Setup")
	TObjectPtr<UPrimitiveComponent> PhysicsComponent;

	/** 変形させる表示メッシュ。空なら物理ボディ以外の見えているメッシュ全部。 */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category="SoftBody|Setup")
	TArray<TObjectPtr<UMeshComponent>> VisualComponents;

	/** 柔体用マテリアルの対応表。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup")
	TSoftObjectPtr<USoftBodyMaterialLibrary> MaterialLibrary;

	/** 開始時に表示メッシュのマテリアルを柔体用に差し替える（元のアセットは変更しない）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup")
	bool bSwapToSoftMaterials = true;

	/** 時間の速さ（1 = 通常、0.333 = 3 倍ゆっくり）。物理の重力（TimeScale²）と揺れの速さの両方にかかる。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup", meta=(ClampMin="0.01", ClampMax="4"))
	float TimeScale = 1.f;

	/** 変形全体の強さ（0 = 変形なし、1 = 通常）。歩く物などに「軽く」かけるとき 0.3〜0.5。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup", meta=(ClampMin="0", ClampMax="2"))
	float Intensity = 1.f;

	/** 正規化強度 N が 1 になる衝突速度 (cm/s)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Setup", meta=(ClampMin="10", ClampMax="10000"))
	float ReferenceImpactSpeed = 800.f;

	/** デバッグ表示（衝突位置・法線・強度・速度・変形量・コリジョン）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Debug")
	bool bShowDebug = false;

	// ------------------------------------------------------------------ パラメータ（仕様の 23 項目）
	/** 柔体表現の有効化。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Switches") bool EnableSoftBody = true;
	/** バウンド（物理の反発）を有効化。オフだと反発係数 0。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Switches") bool EnableBounce = true;
	/** 衝突方向の圧縮・進行方向の伸長。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Switches") bool EnableSquash = true;
	/** 表面の振動（膨張収縮・波）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Switches") bool EnableWobble = true;
	/** 中の水が遅れて動く慣性変形。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Switches") bool EnableInertia = true;

	/** 柔らかさ 0〜1。大きいほど同じ衝突で大きく変形する（圧縮・揺れ・慣性に掛かる）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Physics", meta=(ClampMin="0", ClampMax="1")) float Softness = 0.6f;
	/** 質量 (kg)。物同士がぶつかったときの押し合いに効く。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Physics", meta=(ClampMin="0.01", ClampMax="1000")) float Mass = 1.0f;
	/** 反発係数 0〜1（1 = 同じ高さまで跳ねる）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Physics", meta=(ClampMin="0", ClampMax="1")) float Restitution = 0.45f;
	/** 摩擦。大きいほど滑らず転がる。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Physics", meta=(ClampMin="0", ClampMax="4")) float Friction = 0.4f;

	/** 衝突時の圧縮の強さ（N=1 のとき潰れる割合の目安）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="0", ClampMax="2")) float SquashStrength = 0.35f;
	/** 落下・移動の速さによる伸び（N=1 の速さで伸びる割合）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="0", ClampMax="2")) float StretchStrength = 0.25f;
	/** 最大圧縮率（0.5 = 元の 50% の厚さまで）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="0", ClampMax="0.9")) float MaxCompression = 0.5f;
	/** 最大伸長倍率（1.5 = 元の 1.5 倍の長さまで）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="1", ClampMax="3")) float MaxStretch = 1.5f;
	/** 潰れ方のバネの硬さ。固有振動数 = √剛性 / 2π Hz（40 で約 1 Hz）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="1", ClampMax="1000")) float SpringStiffness = 40.0f;
	/** 潰れ方のバネの減衰。2√剛性 で揺り返しなし（40 なら 12.6）。小さいほどボヨンボヨン。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="0", ClampMax="100")) float SpringDamping = 8.0f;
	/** 体積維持の強さ（1 = 潰れた分だけ横に膨らむ、0 = 膨らまない）。横の倍率 = (1/√S)^値。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Squash", meta=(ClampMin="0", ClampMax="1")) float VolumePreservation = 1.0f;

	/** 表面振動の強さ（半径に対する割合）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble", meta=(ClampMin="0", ClampMax="0.5")) float WobbleAmplitude = 0.1f;
	/** 表面振動の周波数 (Hz)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble", meta=(ClampMin="0.1", ClampMax="20")) float WobbleFrequency = 4.0f;
	/** 表面振動の減衰率 (1/秒)。振幅 = exp(-減衰 × 時間)。小さいほど長く揺れる。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble", meta=(ClampMin="0", ClampMax="30")) float WobbleDamping = 5.0f;
	/** 表面を伝わる波の速さ（半径 / 秒）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble", meta=(ClampMin="0.1", ClampMax="20")) float SurfaceWaveSpeed = 2.0f;
	/** 個体ごとに振動の位相をずらす（全員が同じ動きにならない）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble") bool RandomPhase = true;
	/** 位相の種（0 = アクター名から）。スポーンする側が入れると、固定シードの録画が毎回同じになる。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Wobble") int32 PhaseSeed = 0;
	/** 風: 上の方をこの量（ワールド cm）だけ押し流す。根元は動かない（草のなびき）。0 で無効 */
	UPROPERTY(Transient, BlueprintReadWrite, Category="SoftBody|Wobble") FVector WindOffset = FVector::ZeroVector;

	/** 慣性変形の強さ（急停止・方向転換・衝突で上部が遅れる量。半径に対する割合）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Inertia", meta=(ClampMin="0", ClampMax="1")) float InertiaStrength = 0.15f;

	/** 振動が起きる衝突速度の閾値 (cm/s、通常速度換算)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Impact", meta=(ClampMin="0", ClampMax="5000")) float ImpactThreshold = 50.0f;

	/** 衝突したとき（閾値を超えたもの）。Strength = 正規化強度 0〜1。 */
	UPROPERTY(BlueprintAssignable, Category="SoftBody")
	FSoftBodyImpactSignature OnSoftBodyImpact;

	// ------------------------------------------------------------------ Blueprint から使う関数
	/** 物理ボディ・表示メッシュ・マテリアルを探し直して準備する（BeginPlay で自動。後から形を変えたら呼ぶ）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void SetupSoftBody();

	/** プリセットを適用する（物理設定も更新）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void ApplyPreset(ESoftBodyPreset NewPreset);

	/** パラメータ一式を適用する（Preset は Custom になる）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void ApplySettings(const FSoftBodySettings& Settings, bool bMarkCustom = true);

	/** 今のパラメータ一式。 */
	UFUNCTION(BlueprintPure, Category="SoftBody")
	FSoftBodySettings GetSettings() const;

	/** 質量・反発・摩擦・重力を物理ボディに反映する（実行中に値を変えたら呼ぶ。Set 系は自動で呼ぶ）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void RefreshPhysicsSettings();

	/** 衝突を手で知らせる（Kinematic 用）。Speed = 面に垂直な速度 cm/s（通常速度換算）、Normal = 面から物へ向かう向き。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void AddImpact(FVector WorldPoint, FVector WorldNormal, float Speed);

	/** 揺れだけを足す（演出用）。Strength 0〜1。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void AddWobble(float Strength);

	/** 変形を即座に元に戻す。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void ResetDeformation();

	/** 有効 / 無効（無効にすると元の形に戻る）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void SetSoftBodyEnabled(bool bEnabled);

	/** 差し替えたマテリアルを元に戻す（消える演出の前などに）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void RestoreOriginalMaterials();

	/** 今の変形量（0 = 元の形。おおよそ最大の倍率のずれ）。 */
	UFUNCTION(BlueprintPure, Category="SoftBody")
	float GetDeformationAmount() const { return LastDeformation; }

	/** 揺れが収まって止まっているか（止まっている間は Tick しない）。 */
	UFUNCTION(BlueprintPure, Category="SoftBody")
	bool IsResting() const { return bResting; }

	/** 物理ボディが実際に使われているか。 */
	UFUNCTION(BlueprintPure, Category="SoftBody")
	bool IsPhysicsDriven() const { return bPhysicsDriven; }

	/** 起こす（止まっていたら Tick を再開）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void WakeSoftBody();

	/** 中心の世界座標（表示メッシュの中心）。 */
	FVector GetVisualCenter() const;

	/** 何個の柔体が今 Tick しているか（テスト表示用）。 */
	static int32 GetAwakeCount();
	static int32 GetTotalCount();

private:
	FQuat GetBodyQuat() const;
	void ResolveComponents();
	void SwapMaterials();
	void WriteDeformation(bool bZero);
	void StepSprings(float Dt);
	void ProcessImpact(const FVector& Point, const FVector& Normal, float NormalizedSpeed);
	void GoToRest();
	void DrawDebug(float RealDt) const;
	bool IsSpeedTrackingOnly() const;

	UFUNCTION()
	void HandleHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);
	UFUNCTION()
	void HandleWake(UPrimitiveComponent* WakingComponent, FName BoneName);

	struct FVisualInfo
	{
		TWeakObjectPtr<UMeshComponent> Comp;
		FVector LocalCenter = FVector::ZeroVector;   // component space, unscaled
		FVector LocalExtent = FVector(10.f);         // component space, unscaled
		FVector OriginalRelScale = FVector::OneVector;
		float OriginalBoundsScale = 1.f;
		bool bHasSoftMaterial = false;
		TArray<TObjectPtr<UMaterialInterface>> OriginalMaterials;
	};
	TArray<FVisualInfo> Visuals;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> KeepAlive;   // MIDs and the library
	UPROPERTY(Transient)
	TObjectPtr<UPhysicalMaterial> RuntimePhysMat;

	bool bPhysicsDriven = false;
	bool bResting = false;
	bool bMaterialsSwapped = false;
	bool bCustomGravity = false;
	bool bHasPrevVelocity = false;
	float RestTimer = 0.f;
	float LastDeformation = 0.f;
	float Radius = 25.f;
	float PhaseOffset = 0.f;
	float WaveTime = 0.f;
	float ContactAge = 100.f;
	float StretchAmount = 0.f;
	FVector StretchDir = FVector::UpVector;
	FVector PrevVelocity = FVector::ZeroVector;
	FVector PrevPosition = FVector::ZeroVector;
	FVector AccelLowPass = FVector::ZeroVector;

	// Squash spring (compression fraction along a world axis that turns with the body while airborne;
	// negative = stretch along it). In contact it settles at a small sag along the contact normal.
	float SquashQ = 0.f;
	float SquashV = 0.f;
	FVector SquashAxis = FVector::UpVector;
	FVector ContactNormal = FVector::UpVector;
	FQuat PrevBodyQuat = FQuat::Identity;
	bool bSetupDone = false;
	// Breathing (radial expansion fraction).
	float BreathQ = 0.f;
	float BreathV = 0.f;
	// Sloshing liquid: top displacement (world cm).
	FVector SwayQ = FVector::ZeroVector;
	FVector SwayV = FVector::ZeroVector;
	// Ripple from the last impact point (fraction of radius).
	float RippleAmp = 0.f;
	FVector RippleOriginLocal = FVector::ZeroVector;

	// Pending impact (largest of the frame).
	bool bPendingImpact = false;
	FVector PendingPoint = FVector::ZeroVector;
	FVector PendingNormal = FVector::UpVector;
	float PendingSpeed = 0.f;

	// Debug
	FVector DebugImpactPoint = FVector::ZeroVector;
	FVector DebugImpactNormal = FVector::UpVector;
	float DebugImpactStrength = 0.f;
	float DebugImpactAge = 100.f;

	static int32 AwakeCount;
	static int32 TotalCount;
	bool bCountedAwake = false;
	void SetAwake(bool bAwake);
};

/**
 * 柔体オブジェクト。Static Mesh を選ぶだけで使える。
 *  PhysicsBody : 物理・当たり判定（単純形状。見えない）
 *  VisualMesh  : 表示と変形（当たり判定なし）
 *  SoftBody    : 柔体挙動
 */
UCLASS(Blueprintable)
class MYPROJECT4_API ASoftBodyActor : public AActor
{
	GENERATED_BODY()

public:
	ASoftBodyActor();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="SoftBody")
	TObjectPtr<UStaticMeshComponent> PhysicsBody;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="SoftBody")
	TObjectPtr<UStaticMeshComponent> VisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="SoftBody")
	TObjectPtr<USoftBodyComponent> SoftBody;

	/** 見た目のモデル（FBX から読み込んだ Static Mesh）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model")
	TObjectPtr<UStaticMesh> Mesh;

	/** いちばん長い辺の長さ (cm)。0 = MeshScale をそのまま使う。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model", meta=(ClampMin="0"))
	float TargetSize = 0.f;

	/** モデルの大きさ（TargetSize が 0 のとき）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model", meta=(ClampMin="0.001"))
	float MeshScale = 1.f;

	/** 物理用コリジョンの形。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model")
	ESoftBodyCollisionShape CollisionShape = ESoftBodyCollisionShape::Auto;

	/** コリジョンの大きさ（見た目に対する割合）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model", meta=(ClampMin="0.3", ClampMax="1.5"))
	float CollisionFit = 0.92f;

	/** 開始時の速度 (cm/s) と回転 (deg/s)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model")
	FVector InitialVelocity = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model")
	FVector InitialAngularVelocity = FVector::ZeroVector;

	/** 転がりにくさ（角速度の減衰）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SoftBody|Model", meta=(ClampMin="0", ClampMax="20"))
	float AngularDamping = 0.6f;

	/** スポーンしてから中身を決めるとき用（BeginPlay 前でも後でもよい）。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void InitSoftBody(UStaticMesh* InMesh, float InTargetSize, ESoftBodyPreset InPreset, float InTimeScale);

	/** 見た目とコリジョンを作り直す。 */
	UFUNCTION(BlueprintCallable, Category="SoftBody")
	void RebuildBody();

	/** コリジョンの形（Auto を解決したもの）。 */
	ESoftBodyCollisionShape GetResolvedShape() const { return ResolvedShape; }

private:
	UPROPERTY()
	TObjectPtr<UStaticMesh> ProxySphere;
	UPROPERTY()
	TObjectPtr<UStaticMesh> ProxyCube;
	UPROPERTY()
	TObjectPtr<UStaticMesh> ProxyCylinder;

	ESoftBodyCollisionShape ResolvedShape = ESoftBodyCollisionShape::Sphere;
};

/**
 * 動作確認用。テストマップ SoftBodyTest に置いてある。
 * キー: 1 プリセット比較 / 2 50 個 / 3 100 個 / 4 200 個 / 5 壁に投げる / 6 坂を転がす / 7 物同士の衝突
 *       8 高さ違い / P 全員のプリセットを順に変更 / ↑↓ 柔らかさ変更 / F デバッグ表示 / R 消す
 */
UCLASS(Blueprintable)
class MYPROJECT4_API ASoftBodyTestSpawner : public AActor
{
	GENERATED_BODY()

public:
	ASoftBodyTestSpawner();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Test")
	TObjectPtr<UCameraComponent> Camera;

	/** 試すモデル。空なら球・立方体・円柱。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	TArray<TObjectPtr<UStaticMesh>> Meshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	TSubclassOf<ASoftBodyActor> SoftBodyClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	float ObjectSize = 60.f;

	/** 大量テストで落とす範囲（半径 cm）と高さ。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	float StressRadius = 700.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	float StressHeight = 600.f;

	/** テスト用の時間の速さ。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test", meta=(ClampMin="0.05", ClampMax="2"))
	float TestTimeScale = 1.f;

	/** 壁・坂の位置（テストマップのもの）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	FVector WallTestOrigin = FVector(0.f, -900.f, 150.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	FVector RampTop = FVector(900.f, 0.f, 520.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Test")
	bool bShowHelp = true;

	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void SpawnPresetComparison();
	UFUNCTION(BlueprintCallable, Category="Test") void SpawnStress(int32 Count);
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void SpawnWallTest();
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void SpawnRampTest();
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void SpawnPairCollision();
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void SpawnHeightTest();
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Test") void ClearAll();
	UFUNCTION(BlueprintCallable, Category="Test") void CyclePresetForAll();
	UFUNCTION(BlueprintCallable, Category="Test") void ChangeSoftnessForAll(float Delta);
	UFUNCTION(BlueprintCallable, Category="Test") void ToggleDebug();

private:
	ASoftBodyActor* SpawnOne(const FVector& Location, ESoftBodyPreset Preset, UStaticMesh* InMesh, const FVector& Velocity = FVector::ZeroVector);
	UStaticMesh* PickMesh(int32 Index) const;
	void SelfTestStep();
	void Spawn50() { SpawnStress(50); }
	void Spawn100() { SpawnStress(100); }
	void Spawn200() { SpawnStress(200); }
	void SoftnessUp() { ChangeSoftnessForAll(0.1f); }
	void SoftnessDown() { ChangeSoftnessForAll(-0.1f); }

	UPROPERTY(Transient)
	TArray<TObjectPtr<ASoftBodyActor>> Spawned;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> FallbackMeshes;

	FRandomStream Random;
	bool bDebug = false;
	ESoftBodyPreset CyclePreset = ESoftBodyPreset::WaterBalloon;
	bool bSelfTest = false;
	int32 SelfTestStage = 0;
	float SelfTestClock = 0.f;
	float FrameTimeAvg = 0.f;
};
