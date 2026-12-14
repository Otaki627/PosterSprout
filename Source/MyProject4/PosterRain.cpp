#include "PosterRain.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraTypes.h"
#include "CineCameraComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/BoxComponent.h"
#include "Components/InputComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogPosterRain, Log, All);

static void PosterApplySoftTune(USoftBodyComponent* SB, float Speed, float Duration);

namespace PosterRainPrivate
{
	constexpr float SubStep = 1.f / 120.f;
	constexpr float MaxFrameStep = 0.25f;

	static void SetupVisualComponent(UPrimitiveComponent* Comp)
	{
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetVisibility(false);
	}

	/** Swap every slot of Mesh to a fade MID that copies the original instance's parameters. */
	static bool MakeFadeMaterials(UMeshComponent* Mesh, UMaterialInterface* FadeMaterial, UMaterialInterface* FadeSourceMaster,
		UObject* Outer, FName WhiteParam, FName OpacityParam, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Out)
	{
		Out.Reset();
		if (!Mesh || !FadeMaterial)
		{
			return false;
		}
		const int32 Num = Mesh->GetNumMaterials();
		if (Num <= 0)
		{
			return false;
		}
		const UMaterial* SourceBase = FadeSourceMaster ? FadeSourceMaster->GetBaseMaterial() : nullptr;
		TArray<UMaterialInstanceDynamic*> NewMaterials;
		for (int32 i = 0; i < Num; ++i)
		{
			UMaterialInstance* Original = Cast<UMaterialInstance>(Mesh->GetMaterial(i));
			if (!Original)
			{
				return false;
			}
			// Only instances of the clay master share the fade material's parameters.
			if (SourceBase && Original->GetBaseMaterial() != SourceBase)
			{
				return false;
			}
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FadeMaterial, Outer);
			if (!MID)
			{
				return false;
			}
			MID->CopyParameterOverrides(Original);
			MID->SetScalarParameterValue(WhiteParam, 0.f);
			MID->SetScalarParameterValue(OpacityParam, 1.f);
			NewMaterials.Add(MID);
		}
		for (int32 i = 0; i < NewMaterials.Num(); ++i)
		{
			Mesh->SetMaterial(i, NewMaterials[i]);
			Out.Add(NewMaterials[i]);
		}
		return true;
	}

	/** Scale curve shared by items and originals. T = 0..1. */
	static float VanishScale(bool bPop, bool bFadeFallback, float T)
	{
		if (bPop)
		{
			if (T < 0.55f)
			{
				return 1.f + 0.3f * FMath::Sin(T / 0.55f * HALF_PI);   // swell
			}
			const float K = (T - 0.55f) / 0.45f;
			return 1.3f * FMath::Square(1.f - K);                       // burst
		}
		if (!bFadeFallback)
		{
			return 1.f + 0.07f * T;                                     // soft swell while it dissolves
		}
		return 1.f - T * T;                                              // no fade material: shrink away
	}

	static void ApplyFade(const TArray<TObjectPtr<UMaterialInstanceDynamic>>& MIDs, FName WhiteParam, FName OpacityParam, float T)
	{
		const float White = FMath::SmoothStep(0.f, 0.55f, T);
		const float Opacity = 1.f - FMath::SmoothStep(0.2f, 1.f, T);
		for (UMaterialInstanceDynamic* MID : MIDs)
		{
			if (MID)
			{
				MID->SetScalarParameterValue(WhiteParam, White);
				MID->SetScalarParameterValue(OpacityParam, Opacity);
			}
		}
	}

	static void SpawnBurst(UWorld* World, const FVector& Center, UStaticMesh* Mesh, UMaterialInterface* Material, int32 Count,
		float Size, float FloorZ, float TimeScale, int32 Seed)
	{
		if (!World || !Mesh || Count <= 0)
		{
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (APosterRainBurst* Burst = World->SpawnActor<APosterRainBurst>(APosterRainBurst::StaticClass(), Center, FRotator::ZeroRotator, Params))
		{
			Burst->InitBurst(Mesh, Material, Count, Size, FloorZ, TimeScale, Seed);
		}
	}

	/** Slow tumble: a yaw turn with a gentle sway in every direction (world/actor frame, applied on top). */
	static FQuat TumbleRotation(float YawDeg, float Clock, float TiltDeg, float On, float Seed)
	{
		const float P = TiltDeg * On * FMath::Clamp(1.6f * FMath::PerlinNoise1D(Clock * 0.21f + Seed), -1.f, 1.f);
		const float R = TiltDeg * On * FMath::Clamp(1.6f * FMath::PerlinNoise1D(Clock * 0.17f + Seed + 37.7f), -1.f, 1.f);
		return FRotator(P, 0.f, R).Quaternion() * FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
	}

	/** Half the height of a box (extent E, turned by Q). */
	static float BoxHalfZ(const FQuat& Q, const FVector& E)
	{
		return FMath::Abs((float)Q.RotateVector(FVector(E.X, 0.f, 0.f)).Z)
			+ FMath::Abs((float)Q.RotateVector(FVector(0.f, E.Y, 0.f)).Z)
			+ FMath::Abs((float)Q.RotateVector(FVector(0.f, 0.f, E.Z)).Z);
	}

	/** Critically-ish damped spring step. */
	static void SpringStep(float& X, float& V, float Drive, float Dt)
	{
		constexpr float Stiffness = 246.f;   // ~2.5 Hz
		constexpr float Damping = 11.f;
		V += (-Stiffness * X - Damping * V - Drive) * Dt;
		V = FMath::Clamp(V, -2000.f, 2000.f);
		X += V * Dt;
		if (FMath::Abs(X) > 15.f)
		{
			X = FMath::Clamp(X, -15.f, 15.f);
			if (X * V > 0.f)
			{
				V = 0.f;   // do not keep pushing against the limit
			}
		}
	}
}

// =====================================================================================
// APosterRainItem
// =====================================================================================

APosterRainItem::APosterRainItem()
{
	PrimaryActorTick.bCanEverTick = true;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);

	// Root (bottom centre, yaw = heading)
	//  └ VisualRoot (squash & stretch, tilt and lift; pivots at the bottom so nothing sinks into the floor)
	//     └ SpinRoot (at the visual centre; flutter tumbling and follow-through)
	//        └ StaticVisual / SkeletalVisual (offset so the mesh bounds centre sits on SpinRoot)
	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(Root);

	SpinRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SpinRoot"));
	SpinRoot->SetupAttachment(VisualRoot);

	StaticVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StaticVisual"));
	StaticVisual->SetupAttachment(SpinRoot);
	PosterRainPrivate::SetupVisualComponent(StaticVisual);

	SkeletalVisual = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkeletalVisual"));
	SkeletalVisual->SetupAttachment(SpinRoot);
	SkeletalVisual->PrimaryComponentTick.bStartWithTickEnabled = false;
	PosterRainPrivate::SetupVisualComponent(SkeletalVisual);

	SoftBody = CreateDefaultSubobject<USoftBodyComponent>(TEXT("SoftBody"));
	SoftBody->DriveMode = ESoftBodyDriveMode::Kinematic;
	SoftBody->PrimaryComponentTick.bStartWithTickEnabled = false;
}

void APosterRainItem::EndPlay(const EEndPlayReason::Type Reason)
{
	if (IsValid(Body))
	{
		Body->Destroy();
	}
	Body = nullptr;
	Super::EndPlay(Reason);
}

bool APosterRainItem::InitPhysicsBody(const FPosterItemSetup& Setup)
{
	UWorld* World = GetWorld();
	if (!World || !Setup.Model.StaticMesh)
	{
		return false;
	}
	UClass* Cls = Setup.SoftBodyClass ? Setup.SoftBodyClass.Get() : ASoftBodyActor::StaticClass();
	const FTransform T(FRotator(0.f, Setup.bHasInitialYaw ? Setup.InitialYaw : ActorYaw, 0.f), Pos + FVector(0.f, 0.f, HalfHeight));
	ASoftBodyActor* B = World->SpawnActorDeferred<ASoftBodyActor>(Cls, T, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!B)
	{
		return false;
	}
	B->Mesh = Setup.Model.StaticMesh;
	B->TargetSize = 0.f;
	B->MeshScale = BaseScale;
	B->CollisionFit = Setup.CollisionFit;
	B->InitialAngularVelocity = FVector(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f)) * 70.f;
	if (bLaunch)
	{
		// Thrown from the spawn block in an arc onto the aimed spot (speeds in normal time; the body scales them by its TimeScale).
		const float G = FMath::Max(1.f, FMath::Abs(World->GetGravityZ()));
		const FVector From = T.GetLocation();
		const FVector To(LaunchTarget.X, LaunchTarget.Y, Floor + HalfHeight);
		float FlightTime = 1.f;
		const float Up = PlanLaunch(From, To, G, 1.0e5f, FlightTime);
		// The body has a little linear damping (0.05 /s of real time); start slightly faster sideways to make up for it.
		const float RealTime = FlightTime / FMath::Max(0.01f, TimeScale);
		const float Damp = 0.05f * RealTime;
		const float Make = Damp > 1.e-3f ? Damp / (1.f - FMath::Exp(-Damp)) : 1.f;
		const FVector2D Side = (FVector2D(To.X, To.Y) - FVector2D(From.X, From.Y)) / FMath::Max(0.05f, FlightTime) * Make;
		B->InitialVelocity = FVector(Side.X, Side.Y, Up);
	}
	B->SoftBody->ApplyPreset(Setup.SoftPreset);
	PosterApplySoftTune(B->SoftBody, Setup.SoftSpeed, Setup.SoftDuration);
	B->SoftBody->Intensity = Setup.PhysicsSoftIntensity;
	B->SoftBody->TimeScale = TimeScale;
	B->SoftBody->PhaseSeed = (int32)(HashCombine((uint32)Setup.Seed, 0x9E3779B9u) | 1u);   // from the item seed; Random is not consumed
	B->FinishSpawning(T);
	if (Setup.bPhysicsIgnoreWorldStatic)
	{
		// Pass through the poster's own objects; the manager's invisible floor, walls and globe are WorldDynamic.
		B->PhysicsBody->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
	}
	B->SoftBody->OnSoftBodyImpact.AddDynamic(this, &APosterRainItem::HandleBodyImpact);
	if (bLaunch)
	{
		// Several leave the one block close together: they must not knock into each other on the way up.
		B->PhysicsBody->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
		bFlightGhost = true;
	}
	Body = B;
	StaticVisual->SetVisibility(false);
	SkeletalVisual->SetVisibility(false);
	return true;
}

void APosterRainItem::EndFlightGhost()
{
	bFlightGhost = false;
	if (IsValid(Body) && Body->PhysicsBody)
	{
		Body->PhysicsBody->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	}
}

// The speed and length of a wobble on top of its softness preset: frequencies and spring stiffness follow the speed,
// damping follows speed / length (so a "longer" wobble settles more slowly).
static void PosterApplySoftTune(USoftBodyComponent* SB, float Speed, float Duration)
{
	if (!SB || (FMath::IsNearlyEqual(Speed, 1.f) && FMath::IsNearlyEqual(Duration, 1.f)))
	{
		return;
	}
	const float Sp = FMath::Clamp(Speed, 0.1f, 10.f);
	const float Du = FMath::Clamp(Duration, 0.1f, 10.f);
	FSoftBodySettings S = SB->GetSettings();
	// The speed actually reached after the component's limits (stiffness <= 1000, frequency <= 20).
	const float K0 = FMath::Max(1.f, S.SpringStiffness);
	const float F0 = FMath::Max(0.1f, S.WobbleFrequency);
	const float K = FMath::Clamp(K0 * Sp * Sp, 1.f, 1000.f);
	const float F = FMath::Clamp(F0 * Sp, 0.1f, 20.f);
	const float SpK = FMath::Sqrt(K / K0);
	const float SpF = F / F0;
	S.SpringStiffness = K;
	S.WobbleFrequency = F;
	S.SurfaceWaveSpeed *= SpF;
	// Shorter = settles sooner, but never past "critically damped" (beyond it the spring would creep back more slowly).
	const float SpringCap = FMath::Max(0.9f * 2.f * FMath::Sqrt(K), S.SpringDamping * SpK);
	const float WobbleCap = FMath::Max(0.9f * (0.45f / 0.6f) * 2.f * PI * F, S.WobbleDamping * SpF);
	S.SpringDamping = FMath::Min(S.SpringDamping * SpK / Du, SpringCap);
	S.WobbleDamping = FMath::Min(S.WobbleDamping * SpF / Du, WobbleCap);
	const ESoftBodyPreset Keep = SB->Preset;
	SB->ApplySettings(S, false);
	SB->Preset = Keep;
}

void APosterRainItem::HandleBodyImpact(FVector ImpactPoint, FVector ImpactNormal, float Strength)
{
	if (bLaunch && IsValid(Body))
	{
		const FVector P = Body->GetActorLocation();
		const float Off = FVector2D::Distance(FVector2D(P.X, P.Y), LaunchTarget);
		const float Up = (float)(P.Z - Floor - HalfHeight);
		if (ImpactNormal.Z < 0.6f || (Up > 40.f + 0.5f * HalfHeight && Off > 80.f))
		{
			return;   // grazed something on the way (the globe, a neighbour): not the landing yet
		}
		bLaunch = false;
		UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s first hit %.0f cm from its spot (height %.0f above the floor)"),
			*GetName(), Off, Up);
		// Came down on its spot: stop the sideways throw so it stays there instead of rolling off.
		UStaticMeshComponent* PB = Body->PhysicsBody;
		if (PB && PB->IsSimulatingPhysics())
		{
			const FVector V = PB->GetPhysicsLinearVelocity();
			PB->SetPhysicsLinearVelocity(FVector(V.X * 0.12f, V.Y * 0.12f, V.Z));
			PB->SetPhysicsAngularVelocityInDegrees(PB->GetPhysicsAngularVelocityInDegrees() * 0.3f);
		}
		EndFlightGhost();
	}
	if (!bLanded && State != EPosterItemState::Removing)
	{
		NotifyLanded();
	}
}

void APosterRainItem::Knock(const FVector2D& Dir, float Speed, float UpSpeed)
{
	if (!bReady || !bLanded || State == EPosterItemState::Removing)
	{
		return;
	}
	if (bHold)
	{
		// Waiting for the arrival aimed at it: only a shiver, it stays on its spot.
		StartJiggle(-MaxSquash * 0.3f);
		StartWobble(LandingWobble * 0.6f);
		return;
	}
	const FVector2D D = Dir.GetSafeNormal();
	if (bTravelling && FVector2D::Distance(FVector2D(Pos.X, Pos.Y), TravelDest) < 150.f + HalfFoot)
	{
		bTravelling = false;   // bumped into its neighbours there: close enough, this is its place now
		WalkHome = FVector2D(Pos.X, Pos.Y);
	}
	if (Body)
	{
		// The world runs slowed down (gravity is scaled by TimeScale^2), so speeds scale by TimeScale.
		if (IsValid(Body) && Body->PhysicsBody && Body->PhysicsBody->IsSimulatingPhysics())
		{
			if (Body->SoftBody)
			{
				Body->SoftBody->WakeSoftBody();
				Body->SoftBody->AddWobble(0.8f);
			}
			Body->PhysicsBody->AddImpulse(FVector(D.X * Speed, D.Y * Speed, UpSpeed) * TimeScale, NAME_None, true);
		}
		return;
	}
	// Hand-made motion: a hop away. Walkers wake up and walk on after it, the others settle again.
	State = EPosterItemState::Bouncing;
	ContactLeft = 0.f;
	Vz = UpSpeed;
	DriftVel = D * Speed;
	StartJiggle(-MaxSquash * 0.4f);
	StartWobble(LandingWobble);
	if (SoftBody && SoftBody->VisualComponents.Num() > 0)
	{
		SoftBody->AddWobble(0.8f);
	}
}

FVector APosterRainItem::GetFootCenter() const
{
	return IsValid(Body) ? Body->GetActorLocation() : Pos;
}

const UObject* APosterRainItem::GetVisualAsset() const
{
	if (IsValid(Body) && Body->Mesh)
	{
		return Body->Mesh.Get();
	}
	if (SkeletalVisual && SkeletalVisual->GetSkeletalMeshAsset())
	{
		return SkeletalVisual->GetSkeletalMeshAsset();
	}
	return StaticVisual ? StaticVisual->GetStaticMesh() : nullptr;
}

bool APosterRainItem::IsIdle() const
{
	if (Body)
	{
		return IsValid(Body) && Body->SoftBody && Body->SoftBody->IsResting();
	}
	return State == EPosterItemState::Resting;
}

void APosterRainItem::Poke(float Strength)
{
	if (!bReady || State == EPosterItemState::Removing || Strength <= 0.f)
	{
		return;
	}
	if (Body)
	{
		if (IsValid(Body) && Body->SoftBody)
		{
			Body->SoftBody->AddWobble(Strength);
		}
		return;
	}
	StartJiggle(MaxSquash * 0.3f * Strength);
	if (SoftBody && SoftBody->VisualComponents.Num() > 0)
	{
		SoftBody->AddWobble(Strength);
	}
}

void APosterRainItem::TickPhysicsBody(float FrameDt)
{
	PhysicsAge += FrameDt;
	if (!IsValid(Body))
	{
		Destroy();
		return;
	}
	Pos = Body->GetActorLocation();
	SetActorLocation(Pos);
	if (bFlightGhost && (!bLaunch || Pos.Z < Floor + HalfHeight + 150.f || PhysicsAge > 8.f))
	{
		EndFlightGhost();   // near the ground it bumps into things again
	}
	if (Pos.Z < Floor - 600.f)
	{
		Destroy();   // fell off the world (EndPlay removes the body)
		return;
	}
	// Air drag (off unless the manager sets it): it drifts down instead of speeding up like a dropped stone, and bounces lower.
	// A thrown one keeps its arc on the way up so it still reaches its spot.
	if (AirDrag > 0.f && Body->PhysicsBody && Body->PhysicsBody->IsSimulatingPhysics())
	{
		UStaticMeshComponent* PB = Body->PhysicsBody;
		const FVector V = PB->GetPhysicsLinearVelocity();
		const float K = FMath::Exp(-AirDrag * FrameDt);
		if (!bLaunch)
		{
			PB->SetPhysicsLinearVelocity(FVector(V.X * K, V.Y * K, V.Z * K));
		}
		else if (V.Z < 0.f)
		{
			// Coming down slower than planned: re-aim the sideways speed at the spot for the fall time that is left
			// (all in normal time: the body's velocities are TimeScale times faster than normal-time speeds).
			const float Ts = FMath::Max(0.01f, TimeScale);
			const float G = FMath::Max(1.f, FMath::Abs(GetWorld()->GetGravityZ()));
			float Z = (float)(Pos.Z - Floor - HalfHeight), FallV = (float)V.Z * K / Ts, Left = 0.f;
			const float H = 1.f / 120.f, KH = FMath::Exp(-AirDrag * H);
			while (Z > 0.f && Left < 10.f) { FallV = (FallV - G * H) * KH; Z += FallV * H; Left += H; }
			const FVector2D Side = (LaunchTarget - FVector2D(Pos.X, Pos.Y)) / FMath::Max(Left, 0.05f) * Ts;
			PB->SetPhysicsLinearVelocity(FVector(Side.X, Side.Y, V.Z * K));
		}
	}
	// Has the body stopped moving? (Its soft wobble may still be dying out: a long 揺れが続く長さ must not keep it lying there.)
	bool bStill = false;
	if (UStaticMeshComponent* PB = Body->PhysicsBody)
	{
		const bool bSlow = !PB->IsSimulatingPhysics() || !PB->IsAnyRigidBodyAwake()
			|| (PB->GetPhysicsLinearVelocity().Size() < 6.f * TimeScale && PB->GetPhysicsAngularVelocityInDegrees().Size() < 25.f * TimeScale);   // (the world runs slowed by TimeScale)
		BodyStillTime = bSlow ? BodyStillTime + FrameDt : 0.f;
		bStill = BodyStillTime > 0.8f;
	}
	const bool bAtRest = PhysicsAge > 1.f && (Body->SoftBody->IsResting() || bStill);
	// Landed softly without a hit above the threshold.
	if (!bLanded && bAtRest)
	{
		bLaunch = false;
		NotifyLanded();
	}
	// Get up once the body lies still and its squash has (nearly) settled, so the shape does not snap;
	// a very long wobble does not keep it lying there for good.
	const bool bSettled = Body->SoftBody->IsResting() || Body->SoftBody->GetDeformationAmount() < 0.03f || BodyStillTime > 3.f;
	if (bLanded && bWalkOnRest && State != EPosterItemState::Removing && bAtRest && bSettled)
	{
		const bool bWobbling = !Body->SoftBody->IsResting();
		ConvertBodyToWalker();   // from the next frame on it walks
		if (bWobbling && !IsValid(Body) && SoftBody && SoftBody->VisualComponents.Num() > 0)
		{
			SoftBody->AddWobble(0.4f);   // it was still wobbling a little: keep some of that going
		}
	}
}

float APosterRainItem::LaunchRise(float T, float V, float G, float Vt)
{
	// Height gained after T seconds when thrown up at V, under gravity G, falling no faster than Vt.
	const float Ta = (V + Vt) / G;
	if (T <= Ta)
	{
		return V * T - 0.5f * G * T * T;
	}
	return V * Ta - 0.5f * G * Ta * Ta - Vt * (T - Ta);
}

float APosterRainItem::LaunchFallTime(float Height, float V, float G, float Vt)
{
	// Seconds until something Height above the floor, moving up at V, reaches the floor.
	const float H = FMath::Max(0.f, Height);
	G = FMath::Max(1.f, G);
	Vt = FMath::Max(1.f, Vt);
	if (V <= -Vt)
	{
		return H / Vt;
	}
	const float Ta = (V + Vt) / G;
	const float Za = V * Ta - 0.5f * G * Ta * Ta;   // where it is when it reaches its top falling speed
	if (H + Za <= 0.f)
	{
		return (V + FMath::Sqrt(FMath::Max(0.f, V * V + 2.f * G * H))) / G;
	}
	return Ta + (H + Za) / Vt;
}

float APosterRainItem::PlanLaunch(const FVector& From, const FVector& To, float G, float Vt, float& OutTime) const
{
	// A small hump above the start (the block sits near the top of the frame); raise it only as far as the globe needs.
	const float Dist = (float)FVector2D::Distance(FVector2D(From.X, From.Y), FVector2D(To.X, To.Y));
	const float Base = FMath::Clamp(0.1f * Dist, 20.f, 70.f);
	float V = 0.f;
	for (int32 k = 0; k < 12; ++k)
	{
		const float Apex = (float)FMath::Max(From.Z, To.Z) + Base + 40.f * k;
		V = FMath::Sqrt(2.f * G * FMath::Max(0.f, Apex - (float)From.Z));
		OutTime = FMath::Max(0.05f, LaunchFallTime((float)(From.Z - To.Z), V, G, Vt));
		if (LaunchAvoidR <= 0.f)
		{
			break;
		}
		bool bHit = false;
		for (int32 i = 1; i <= 20 && !bHit; ++i)   // the last stretch is the landing spot itself
		{
			const float U = i / 24.f;
			FVector P = FMath::Lerp(From, To, (double)U);
			P.Z = From.Z + LaunchRise(OutTime * U, V, G, Vt);
			bHit = FVector::DistSquared(P, LaunchAvoidC) < FMath::Square(LaunchAvoidR + Radius);
		}
		if (!bHit)
		{
			break;
		}
	}
	return V;
}

FVector2D APosterRainItem::LaunchStep(const FVector2D& From, float Dt, float G, float Vt) const
{
	const float Left = LaunchFallTime((float)(Pos.Z - Floor), Vz, G, Vt);
	if (Left <= Dt)
	{
		return LaunchTarget;
	}
	return From + (LaunchTarget - From) * (Dt / Left);
}

bool APosterRainItem::InitializeItem(const FPosterItemSetup& Setup)
{
	Random.Initialize(Setup.Seed);
	Motion = Setup.Motion;

	const FPosterModel& Model = Setup.Model;
	Floor = Setup.FloorZ + Model.GroundOffset;
	WalkTransform = FTransform(Setup.WalkTransform.GetRotation(), Setup.WalkTransform.GetLocation());
	WalkExtent = FVector2D(FMath::Max(1.f, (float)Setup.WalkExtent.X), FMath::Max(1.f, (float)Setup.WalkExtent.Y));
	Obstacles = Setup.Obstacles;
	FadeMaterial = Setup.FadeMaterial;
	FadeSourceMaster = Setup.FadeSourceMaster;
	PopParticleMesh = Setup.PopParticleMesh;
	PopParticleCount = Setup.PopParticleCount;

	float MotionScale = 1.f;
	switch (Motion)
	{
	case EPosterMotion::Bounce:  MotionScale = BounceTimeScale; break;
	case EPosterMotion::Walk:    MotionScale = WalkTimeScale; break;
	case EPosterMotion::Flutter: MotionScale = FlutterTimeScale; break;
	}
	TimeScale = FMath::Clamp(Setup.TimeScale * MotionScale, 0.01f, 10.f);
	AirDrag = FMath::Max(0.f, Setup.AirDrag);
	bTumble = Setup.bTumble;
	TumbleSeconds = FMath::Max(1.f, Setup.TumbleSeconds);
	TumbleTilt = FMath::Max(0.f, Setup.TumbleTilt);
	TumbleYaw = 0.f;
	TumbleClock = 0.f;
	TumbleOn = 0.f;
	{
		FRandomStream TR(Setup.Seed ^ 0x5A17);
		TumbleDir = (TR.FRand() < 0.5f ? -1.f : 1.f) * TR.FRandRange(0.8f, 1.25f);   // each turns its own way, at its own pace
	}

	FBoxSphereBounds Bounds(FVector::ZeroVector, FVector(25.f), 25.f);
	ActiveMesh = nullptr;

	if (Model.SkeletalMesh)
	{
		SkeletalVisual->SetSkeletalMeshAsset(Model.SkeletalMesh);
		SkeletalVisual->SetVisibility(true);
		SkeletalVisual->SetComponentTickEnabled(true);
		Bounds = Model.SkeletalMesh->GetBounds();
		ActiveMesh = SkeletalVisual;

		if (const UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(Model.WalkAnimation.Get()))
		{
			if (Seq->GetSkeleton() == Model.SkeletalMesh->GetSkeleton())
			{
				WalkClip = Model.WalkAnimation;
				if (const UAnimSequence* AnimSeq = Cast<UAnimSequence>(Seq))
				{
					if (AnimSeq->bEnableRootMotion)
					{
						UE_LOG(LogPosterRain, Warning, TEXT("%s: WalkAnimation %s has Root Motion enabled. Use an in-place walk; the item moves itself."),
							*GetName(), *AnimSeq->GetName());
					}
				}
			}
			else
			{
				UE_LOG(LogPosterRain, Warning, TEXT("%s: WalkAnimation %s uses a different skeleton; using the procedural walk instead."),
					*GetName(), *Seq->GetName());
			}
		}
	}
	else if (Model.StaticMesh)
	{
		StaticVisual->SetStaticMesh(Model.StaticMesh);
		StaticVisual->SetVisibility(true);
		Bounds = Model.StaticMesh->GetBounds();
		ActiveMesh = StaticVisual;
	}

	if (!ActiveMesh)
	{
		Destroy();
		return false;
	}

	const FVector Ext = Bounds.BoxExtent;
	const float Longest = 2.f * (float)Ext.GetMax();
	if (Setup.SizeScale > 0.f)
	{
		BaseScale = Setup.SizeScale * (Model.Scale > 0.f ? Model.Scale : 1.f);   // a step of the model's own size
	}
	else if (Model.Scale > 0.f)
	{
		BaseScale = Model.Scale;
	}
	else
	{
		const float MinSize = FMath::Max(1.f, (float)FMath::Min(Setup.AutoSizeRange.X, Setup.AutoSizeRange.Y));
		const float MaxSize = FMath::Max(MinSize, (float)FMath::Max(Setup.AutoSizeRange.X, Setup.AutoSizeRange.Y));
		BaseScale = Random.FRandRange(MinSize, MaxSize) / FMath::Max(1.f, Longest);
	}
	BaseScale = FMath::Clamp(BaseScale, 0.01f, 100.f);

	Gait = ResolveGait(Model.Gait, Ext);

	// Long worm-like meshes walk along their long axis.
	float MeshYaw = Model.ForwardYawOffset;
	if (Model.Gait == EPosterGait::Auto && Gait == EPosterGait::Inch && FMath::IsNearlyZero(Model.ForwardYawOffset) && Ext.Y > Ext.X)
	{
		MeshYaw = 90.f;
	}

	const FRotator MeshRot(0.f, MeshYaw, 0.f);
	ActiveMesh->SetRelativeRotation(MeshRot);
	ActiveMesh->SetRelativeScale3D(FVector(BaseScale));
	ActiveMesh->SetRelativeLocation(-MeshRot.RotateVector(Bounds.Origin * BaseScale));

	const float YawRad = FMath::DegreesToRadians(MeshYaw);
	const float C = FMath::Abs(FMath::Cos(YawRad));
	const float S = FMath::Abs(FMath::Sin(YawRad));
	HalfHeight = (float)Ext.Z * BaseScale;
	HalfWidth = ((float)Ext.X * S + (float)Ext.Y * C) * BaseScale;
	HalfLength = ((float)Ext.X * C + (float)Ext.Y * S) * BaseScale;
	MeshYawCos2 = C * C;
	HalfFoot = (float)FMath::Max(Ext.X, Ext.Y) * BaseScale;
	Radius = (float)Ext.Size() * BaseScale;
	SpinRoot->SetRelativeLocation(FVector(0.f, 0.f, HalfHeight));

	Phase = Random.FRandRange(0.f, 2.f * PI);
	SpeedFactor = Random.FRandRange(0.75f, 1.25f);
	AmpFactor = Random.FRandRange(0.7f, 1.3f);
	const float DirAngle = Random.FRandRange(-PI, PI);
	FlutterDir = FVector2D(FMath::Cos(DirAngle), FMath::Sin(DirAngle));
	SpinRate = Random.FRandRange(-70.f, 70.f);
	const float TurnMin = FMath::Max(0.1f, (float)FMath::Min(TurnIntervalRange.X, TurnIntervalRange.Y));
	const float TurnMax = FMath::Max(TurnMin, (float)FMath::Max(TurnIntervalRange.X, TurnIntervalRange.Y));
	TurnIn = Random.FRandRange(TurnMin, TurnMax);
	Heading = Random.FRandRange(-PI, PI);
	TargetHeading = Heading;

	NoiseSeed = Random.FRandRange(0.f, 1000.f);
	RestitutionFactor = Random.FRandRange(0.88f, 1.08f);
	JiggleFreqFactor = Random.FRandRange(0.85f, 1.18f);
	StepFactor = Random.FRandRange(0.8f, 1.25f);
	GaitAmp = Random.FRandRange(0.75f, 1.25f);
	NextPauseIn = Random.FRandRange(FMath::Max(0.5f, (float)PauseIntervalRange.X), FMath::Max(0.5f, (float)PauseIntervalRange.Y));
	FlutterPhase = Random.FRandRange(0.f, 2.f * PI);
	FlutterPhase0 = FlutterPhase;
	FlutterPerp0 = Noise(0.f, 23.f);

	Pos = GetActorLocation();
	Pos.Z = FMath::Max(Pos.Z, (double)Floor + 1.0);
	if (!Setup.bLaunch)
	{
		ClampToWalkArea(Pos, nullptr);
		PushOutOfObstacles(Pos);   // a thrown one starts right at the block (above the globe) and plans its path over it
	}
	FlutterOrigin = Pos;
	// Dancing in the air like a feather (video seconds -> the item's own slowed time).
	FeatherLeft = Setup.Motion == EPosterMotion::Flutter ? FMath::Max(0.f, Setup.FeatherSeconds) * TimeScale : 0.f;
	bFeatherUsed = FeatherLeft > 0.f;
	bFeatherStarted = false;
	FeatherHome = FVector2D(Pos.X, Pos.Y);
	FeatherVel = FVector2D::ZeroVector;
	FeatherTop = FMath::Clamp((float)(Pos.Z - Floor), (float)FeatherHeight.X + 50.f, FMath::Max((float)FeatherHeight.Y, (float)FeatherHeight.X + 50.f));
	// A flutter item faces along its swing, so the swing tilts read as a gliding leaf.
	ActorYaw = Motion == EPosterMotion::Flutter ? FMath::RadiansToDegrees(DirAngle) : FMath::RadiansToDegrees(Heading);
	bAimLanding = Setup.bAimLanding;
	bLaunch = Setup.bLaunch;
	bWalkOnRest = Setup.bWalkAfterLanding;
	TravelShare = Setup.TravelShare;
	WanderRadius = FMath::Max(10.f, Setup.WanderRadius);
	TravelSpots = Setup.TravelSpots;
	KeptSoftPreset = Setup.SoftPreset;
	KeptSoftIntensity = Setup.SoftIntensity;
	KeptSoftSpeed = Setup.SoftSpeed;
	KeptSoftStrength = FMath::Max(0.f, Setup.SoftStrength);
	KeptSoftDuration = Setup.SoftDuration;
	KeptSeed = Setup.Seed != 0 ? Setup.Seed : 1;
	LaunchTarget = FVector2D(Setup.LaunchTarget.X, Setup.LaunchTarget.Y);
	LaunchAvoidC = Setup.LaunchAvoidCenter;
	LaunchAvoidR = Setup.LaunchAvoidRadius;
	if (Setup.bHasInitialYaw)
	{
		// Start exactly as the placed object was turned (it falls from where it floated).
		ActorYaw = FRotator::NormalizeAxis(Setup.InitialYaw - MeshYaw);
		Heading = FMath::DegreesToRadians(ActorYaw);
		TargetHeading = Heading;
		if (Motion == EPosterMotion::Flutter)
		{
			FlutterDir = FVector2D(FMath::Cos(Heading), FMath::Sin(Heading));
		}
	}
	SetActorLocationAndRotation(Pos, FRotator(0.f, ActorYaw, 0.f));

	State = EPosterItemState::Falling;
	Vz = 0.f;
	bReady = true;
	if (bLaunch && !(Motion == EPosterMotion::Bounce && Setup.bPhysicsBounce && !Model.SkeletalMesh))
	{
		// Hand-made motion: jump up out of the block; LaunchStep steers it onto the spot on the way down.
		const bool bLeaf = Motion == EPosterMotion::Flutter;
		LaunchG = bLeaf ? FlutterLaunchGravity : Gravity;
		const float Vt = bLeaf ? FMath::Max(8.f, FlutterSpeed * SpeedFactor * 0.95f) : 1.0e5f;
		float FlightTime = 1.f;
		Vz = PlanLaunch(Pos, FVector(LaunchTarget.X, LaunchTarget.Y, Floor), LaunchG, Vt, FlightTime);
	}

	// Bounce: real physics and a soft body. Everything else: the hand-made motion with a light soft body on top.
	if (Motion == EPosterMotion::Bounce && Setup.bPhysicsBounce && !Model.SkeletalMesh && InitPhysicsBody(Setup))
	{
		return true;
	}
	if (Setup.SoftIntensity > 0.f && ActiveMesh)
	{
		SoftBody->VisualComponents = { ActiveMesh };
		SoftBody->ApplyPreset(Setup.SoftPreset);
		PosterApplySoftTune(SoftBody, Setup.SoftSpeed, Setup.SoftDuration);
		SoftBody->Intensity = Setup.SoftIntensity;
		SoftBody->TimeScale = TimeScale;
		SoftBody->PhaseSeed = Setup.Seed != 0 ? Setup.Seed : 1;
		SoftBody->SetupSoftBody();
	}
	UpdatePose(0.f);
	return true;
}

EPosterGait APosterRainItem::ResolveGait(EPosterGait Requested, const FVector& Ext) const
{
	if (Requested != EPosterGait::Auto)
	{
		return Requested;
	}
	const float XYMax = (float)FMath::Max(Ext.X, Ext.Y);
	const float XYMin = (float)FMath::Min(Ext.X, Ext.Y);
	const float Z = (float)Ext.Z;
	if (Z < 0.38f * XYMax)
	{
		return EPosterGait::Scoot;   // flat (discs, plates)
	}
	if (XYMax > 2.2f * FMath::Max(XYMin, Z))
	{
		return EPosterGait::Inch;    // long (worms, chains)
	}
	if (Z > 1.35f * XYMax)
	{
		return EPosterGait::Waddle;  // tall (characters, stalks)
	}
	return EPosterGait::Hop;         // round blobs
}

UMeshComponent* APosterRainItem::GetActiveMesh() const
{
	return ActiveMesh;
}

float APosterRainItem::Noise(float T, float Offset) const
{
	return FMath::PerlinNoise1D(T + NoiseSeed + Offset);
}

bool APosterRainItem::ClampToWalkArea(FVector& P, float* InOutHeading) const
{
	FVector Local = WalkTransform.InverseTransformPosition(P);
	const float Inset = FMath::Min(HalfFoot, 0.45f * (float)FMath::Min(WalkExtent.X, WalkExtent.Y));
	const float EX = FMath::Max(1.f, (float)WalkExtent.X - Inset);
	const float EY = FMath::Max(1.f, (float)WalkExtent.Y - Inset);

	int32 HitX = 0;
	int32 HitY = 0;
	if (Local.X > EX) { Local.X = EX; HitX = 1; }
	else if (Local.X < -EX) { Local.X = -EX; HitX = -1; }
	if (Local.Y > EY) { Local.Y = EY; HitY = 1; }
	else if (Local.Y < -EY) { Local.Y = -EY; HitY = -1; }

	if (HitX == 0 && HitY == 0)
	{
		return false;
	}

	const double KeepZ = P.Z;
	P = WalkTransform.TransformPosition(Local);
	P.Z = KeepZ;

	if (InOutHeading)
	{
		FVector Dir = WalkTransform.InverseTransformVectorNoScale(FVector(FMath::Cos(*InOutHeading), FMath::Sin(*InOutHeading), 0.f));
		if (HitX > 0) { Dir.X = -FMath::Abs(Dir.X); }
		if (HitX < 0) { Dir.X = FMath::Abs(Dir.X); }
		if (HitY > 0) { Dir.Y = -FMath::Abs(Dir.Y); }
		if (HitY < 0) { Dir.Y = FMath::Abs(Dir.Y); }
		const FVector World = WalkTransform.TransformVectorNoScale(Dir);
		*InOutHeading = FMath::Atan2((float)World.Y, (float)World.X);
	}
	return true;
}

void APosterRainItem::PushOutOfObstacles(FVector& P) const
{
	for (const FVector& O : Obstacles)
	{
		const FVector2D D((float)(P.X - O.X), (float)(P.Y - O.Y));
		const float Dist = D.Size();
		const float Safe = (float)O.Z + HalfFoot;
		if (Dist < Safe)
		{
			const FVector2D Nrm = Dist > 1.f ? D / Dist : FVector2D(1.f, 0.f);
			P.X = O.X + Nrm.X * Safe;
			P.Y = O.Y + Nrm.Y * Safe;
		}
	}
}

void APosterRainItem::StartJiggle(float Amplitude)
{
	JiggleAmp = FMath::Clamp(Amplitude * KeptSoftStrength, -0.5f, 0.5f);   // its softness type's 揺れの強さ (kept out of the squash limits)
	JiggleAge = 0.f;
}

void APosterRainItem::StartWobble(float AmplitudeDeg)
{
	WobbleAmp = FMath::Clamp(AmplitudeDeg * KeptSoftStrength, -35.f, 35.f);
	WobbleAge = 0.f;
	WobbleAxis = Random.FRandRange(-PI, PI);
}

float APosterRainItem::JiggleValue() const
{
	if (FMath::IsNearlyZero(JiggleAmp))
	{
		return 0.f;
	}
	// A short attack so a new jiggle never jumps to full size in one frame.
	// 揺れの速さ / 揺れが続く長さ of its softness type.
	const float Sp = FMath::Clamp(KeptSoftSpeed, 0.1f, 10.f);
	const float Du = FMath::Clamp(KeptSoftDuration, 0.1f, 10.f);
	return JiggleAmp * (1.f - FMath::Exp(-JiggleAge * 60.f)) * FMath::Exp(-JiggleAge * JiggleDamping * Sp / Du)
		* FMath::Cos(JiggleAge * 2.f * PI * JiggleFrequency * JiggleFreqFactor * Sp);
}

void APosterRainItem::NotifyLanded()
{
	if (bLanded)
	{
		return;
	}
	bLanded = true;
	OnFirstLanding(Motion);
	OnLanded.Broadcast(this);
}

void APosterRainItem::HandleImpact(float ImpactSpeed)
{
	Pos.Z = Floor;
	PushOutOfObstacles(Pos);
	const float N = FMath::Clamp(ImpactSpeed / FMath::Max(1.f, MaxBounceSpeed), 0.f, 1.f);
	DriftVel = FVector2D::ZeroVector;

	switch (Motion)
	{
	case EPosterMotion::Bounce:
	{
		const float Rest = FMath::Clamp(Restitution * RestitutionFactor, 0.f, 0.95f);
		const float Next = FMath::Min(ImpactSpeed * Rest, FMath::Max(0.f, MaxBounceSpeed));
		Vz = 0.f;
		StartWobble(LandingWobble * FMath::Max(0.25f, N));
		if (Next < RestSpeed)
		{
			if (bWalkOnRest)
			{
				EnterWaking(N);   // done bouncing: get up and walk
			}
			else
			{
				State = EPosterItemState::Resting;
				StartJiggle(MaxSquash * FMath::Max(0.25f, N));
			}
		}
		else
		{
			// Stay on the floor for a moment while squashing, then launch (cartoon contact).
			State = EPosterItemState::Bouncing;
			ContactDuration = FMath::Lerp(0.05f, 0.11f, N);
			ContactLeft = ContactDuration;
			ContactAmp = MaxSquash * FMath::Max(0.3f, N) * FMath::Min(KeptSoftStrength, 1.5f);   // its softness type's 揺れの強さ
			PendingVz = Next;
			JiggleAmp = 0.f;
			// Clay never bounces perfectly straight: drift a little sideways and change the spin.
			const float DriftAngle = Random.FRandRange(-PI, PI);
			const float DriftSpeed = BounceDrift * Random.FRandRange(0.3f, 1.f) * N;
			DriftVel = FVector2D(FMath::Cos(DriftAngle), FMath::Sin(DriftAngle)) * DriftSpeed;
			SpinRate *= Random.FRandRange(0.4f, 0.8f) * (Random.FRand() < 0.5f ? -1.f : 1.f);
		}
		break;
	}
	case EPosterMotion::Walk:
		EnterWaking(N);
		break;
	case EPosterMotion::Flutter:
	default:
		if (bWalkOnRest)
		{
			EnterWaking(FMath::Max(N, 0.35f));
			StartWobble(LandingWobble * 0.8f);
			break;
		}
		Vz = 0.f;
		State = EPosterItemState::Resting;
		StartJiggle(0.12f);
		StartWobble(LandingWobble * 0.8f);   // settles with a gentle rocking
		break;
	}

	if (SoftBody && SoftBody->VisualComponents.Num() > 0)
	{
		// Flutterers land slowly; give them a visible but gentle squish anyway.
		const float SoftSpeed = Motion == EPosterMotion::Flutter ? FMath::Max(ImpactSpeed, 350.f) : ImpactSpeed;
		SoftBody->AddImpact(Pos, FVector::UpVector, SoftSpeed);   // Pos is this sub-step's contact; the actor is synced after the loop
	}

	// Last, because the manager may start removing items (even this one) from inside the broadcast.
	NotifyLanded();
}

void APosterRainItem::EnterWaking(float N)
{
	Vz = 0.f;
	State = EPosterItemState::Waking;
	WakeAge = 0.f;
	bWakeHopLanded = false;
	Heading = FMath::UnwindRadians(FMath::DegreesToRadians(ActorYaw));  // continue from the yaw it had in the air
	TargetHeading = Heading + Random.FRandRange(-1.2f, 1.2f);
	StartJiggle(MaxSquash * FMath::Max(0.35f, N));
	StartWobble(LandingWobble * 0.7f);
	if (bWalkOnRest && !bWalkPlanned)
	{
		// Decided once, on the first landing: wander around here, or walk over to another place first.
		bWalkPlanned = true;
		WalkHome = FVector2D(Pos.X, Pos.Y);
		bTravelling = TravelShare > 0.f && Random.FRand() < TravelShare && PickTravelDest(TravelDest);
		TravelAge = 0.f;
		UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s walk plan: %s"), *GetName(),
			bTravelling ? *FString::Printf(TEXT("travel %.0f cm"), FVector2D::Distance(TravelDest, WalkHome)) : TEXT("wander"));
	}
}

bool APosterRainItem::PickTravelDest(FVector2D& Out)
{
	// Another place on the poster's floor (a spot where things stand, so it is in the shot), not right here.
	if (TravelSpots.Num() == 0)
	{
		return false;
	}
	const FVector2D Here(Pos.X, Pos.Y);
	bool bHaveFar = false;
	FVector2D Far = FVector2D::ZeroVector;
	TArray<FVector2D> Good;   // places at a fitting distance (the first found is the plain random choice)
	for (int32 Try = 0; Try < 24 && Good.Num() < 6; ++Try)
	{
		const FVector& S = TravelSpots[Random.RandRange(0, TravelSpots.Num() - 1)];
		const float A = Random.FRandRange(0.f, 2.f * PI);
		const float R = HalfFoot + Random.FRandRange(35.f, 65.f);   // beside the thing standing there
		FVector P(S.X + FMath::Cos(A) * R, S.Y + FMath::Sin(A) * R, Floor);
		ClampToWalkArea(P, nullptr);
		PushOutOfObstacles(P);
		const FVector2D D(P.X, P.Y);
		const float Dist = FVector2D::Distance(D, Here);
		if (Dist >= 150.f && Dist <= 350.f)
		{
			Good.Add(D);
			continue;
		}
		if (Dist >= 150.f && (!bHaveFar || Dist < FVector2D::Distance(Far, Here)))
		{
			bHaveFar = true;   // fallback: the nearest one that is still somewhere else
			Far = D;
		}
	}
	if (Good.Num() > 0)
	{
		APosterRainManager* M = SpaceManager.Get();
		Out = Good[M ? M->PickRoomiest(Good, HalfFoot, this) : 0];   // prefers the one that looks emptiest from the camera
		return true;
	}
	if (bHaveFar)
	{
		Out = Far;
	}
	return bHaveFar;
}

float APosterRainItem::RotatedHalfHeight(const FQuat& Q) const
{
	// Half the height of the item's box when turned by Q (about its centre).
	return FMath::Abs((float)Q.RotateVector(FVector(HalfLength, 0.f, 0.f)).Z)
		+ FMath::Abs((float)Q.RotateVector(FVector(0.f, HalfWidth, 0.f)).Z)
		+ FMath::Abs((float)Q.RotateVector(FVector(0.f, 0.f, HalfHeight)).Z);
}

void APosterRainItem::ConvertBodyToWalker()
{
	// The physics body has come to rest: the item takes over with its own (hand-made) walk, right where the body lies.
	if (!IsValid(Body))
	{
		return;
	}
	const FTransform BT = Body->GetActorTransform();
	const FQuat MeshQ = ActiveMesh ? ActiveMesh->GetRelativeRotation().Quaternion() : FQuat::Identity;
	const FQuat Want = BT.GetRotation() * MeshQ.Inverse();   // the item's frame that puts its mesh where the body's mesh is
	const float NewYaw = (float)Want.Rotator().Yaw;
	const FQuat ActorQ = FRotator(0.f, NewYaw, 0.f).Quaternion();
	const FQuat From = ActorQ.Inverse() * Want;              // left-over tumble, eased away while it gets up
	if ((float)(BT.GetLocation().Z - Floor) > RotatedHalfHeight(From) + 15.f)
	{
		return;   // resting on top of something, not on the floor: stay a physics body until it comes down
	}
	ActorYaw = NewYaw;
	RightingFrom = From;
	RightingLeft = FMath::Max(0.2f, WakeDuration);
	Pos = FVector(BT.GetLocation().X, BT.GetLocation().Y, Floor);
	ClampToWalkArea(Pos, nullptr);
	PushOutOfObstacles(Pos);
	// The mesh starts exactly where the body lay (height and any push-out included) and eases over while it stands up.
	RightingOffset = BT.GetLocation() - (Pos + FVector(0.f, 0.f, HalfHeight));
	RightingVertBias = (float)(BT.GetLocation().Z - Floor) - RotatedHalfHeight(RightingFrom);
	bRightingActive = true;
	UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s body rests, starts walking (offset %.0f, %.0f, %.0f; tilt %.0f deg)"), *GetName(),
		RightingOffset.X, RightingOffset.Y, RightingOffset.Z, FMath::RadiansToDegrees(RightingFrom.GetAngle()));
	Body->Destroy();
	Body = nullptr;
	if (StaticVisual && StaticVisual->GetStaticMesh())
	{
		StaticVisual->SetVisibility(true);
	}
	if (KeptSoftIntensity > 0.f && ActiveMesh)
	{
		SoftBody->VisualComponents = { ActiveMesh };
		SoftBody->ApplyPreset(KeptSoftPreset);
		PosterApplySoftTune(SoftBody, KeptSoftSpeed, KeptSoftDuration);
		SoftBody->Intensity = KeptSoftIntensity;
		SoftBody->TimeScale = TimeScale;
		SoftBody->PhaseSeed = KeptSeed;
		SoftBody->SetupSoftBody();
	}
	SetActorLocationAndRotation(Pos, FRotator(0.f, ActorYaw, 0.f));
	EnterWaking(0.35f);
	UpdatePose(0.f);
}

void APosterRainItem::TurnToward(float Dt, float ExtraHeading, float RateScale)
{
	const float Before = Heading;
	const float Goal = TargetHeading + ExtraHeading;
	const float Delta = FMath::FindDeltaAngleRadians(Heading, Goal);
	const float MaxTurn = FMath::DegreesToRadians(TurnRate) * RateScale * Dt;
	Heading = FMath::UnwindRadians(Heading + FMath::Clamp(Delta, -MaxTurn, MaxTurn));
	TargetHeading = Heading + FMath::FindDeltaAngleRadians(Heading, TargetHeading);
	ActorYaw = FMath::RadiansToDegrees(Heading);
	if (Dt > KINDA_SMALL_NUMBER)
	{
		const float Rate = FMath::FindDeltaAngleRadians(Before, Heading) / Dt;
		TurnVelocity = FMath::FInterpTo(TurnVelocity, Rate, Dt, 4.f);
	}
}

void APosterRainItem::StepWalk(float Dt)
{
	WalkAge += Dt;

	if (bHold)
	{
		// Chosen to make room for the next arrival: stand and wait for it.
		bPaused = true;
		PauseLeft = 1.f;
	}
	// Walk a while, stop and look around, walk again.
	if (bPaused)
	{
		PauseLeft -= Dt;
		if (PauseLeft <= 0.f)
		{
			bPaused = false;
			NextPauseIn = Random.FRandRange(FMath::Max(0.5f, (float)PauseIntervalRange.X), FMath::Max(0.5f, (float)PauseIntervalRange.Y));
			TargetHeading = Heading + Random.FRandRange(-1.4f, 1.4f);
		}
	}
	else
	{
		NextPauseIn -= Dt;
		if (NextPauseIn <= 0.f)
		{
			bPaused = true;
			PauseLeft = Random.FRandRange(FMath::Max(0.1f, (float)PauseDurationRange.X), FMath::Max(0.1f, (float)PauseDurationRange.Y));
		}
		TurnIn -= Dt;
		if (TurnIn <= 0.f)
		{
			TargetHeading = Heading + Random.FRandRange(-1.2f, 1.2f);
			if (APosterRainManager* M = SpaceManager.Get())
			{
				// A few ways it could turn (the plain random one first): prefer the one heading into empty space on
				// screen, keeping inside its wandering circle.
				const FVector2D Here(Pos.X, Pos.Y);
				const float Look = FMath::Clamp(0.6f * WanderRadius, 30.f, 80.f);
				TArray<float> Ways;
				TArray<FVector2D> Points;
				for (int32 k = 0; k < 6; ++k)
				{
					const float H = k == 0 ? TargetHeading : Heading + Random.FRandRange(-1.2f, 1.2f);
					const FVector2D Pt = Here + FVector2D(FMath::Cos(H), FMath::Sin(H)) * Look;
					if (k > 0 && bWalkPlanned && FVector2D::Distance(Pt, WalkHome) > WanderRadius)
					{
						continue;
					}
					Ways.Add(H);
					Points.Add(Pt);
				}
				TargetHeading = Ways[M->PickRoomiest(Points, HalfFoot, this)];
			}
			const float TurnMin = FMath::Max(0.1f, (float)FMath::Min(TurnIntervalRange.X, TurnIntervalRange.Y));
			const float TurnMax = FMath::Max(TurnMin, (float)FMath::Max(TurnIntervalRange.X, TurnIntervalRange.Y));
			TurnIn = Random.FRandRange(TurnMin, TurnMax);
		}
	}
	// Where to: over to another place first, or stay around where it came down.
	if (bWalkPlanned && !bHold)
	{
		const FVector2D Here(Pos.X, Pos.Y);
		if (bTravelling)
		{
			TravelAge += Dt;
			const FVector2D To = TravelDest - Here;
			if (To.Size() < FMath::Max(25.f, HalfFoot) + 20.f || TravelAge > 30.f)
			{
				bTravelling = false;   // arrived: this is its place now
				WalkHome = Here;
				UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s arrived (%.0f cm short, %.1f s)"), *GetName(), To.Size(), TravelAge);
			}
			else
			{
				TargetHeading = Heading + FMath::FindDeltaAngleRadians(Heading, FMath::Atan2(To.Y, To.X));
				if (bPaused && PauseLeft > 0.6f)
				{
					PauseLeft = 0.6f;   // only short looks around on the way
				}
			}
		}
		else if (FVector2D::Distance(Here, WalkHome) > WanderRadius)
		{
			const FVector2D Back = WalkHome - Here;
			TargetHeading = Heading + FMath::FindDeltaAngleRadians(Heading, FMath::Atan2(Back.Y, Back.X));
		}
	}
	// Ease in and out of walking instead of starting and stopping at full speed.
	MoveBlend = FMath::FInterpTo(MoveBlend, bPaused ? 0.f : 1.f, Dt, bPaused ? 3.5f : 1.8f);

	// Steer around obstacles (the globe) before touching them.
	const FVector2D Fwd(FMath::Cos(Heading), FMath::Sin(Heading));
	for (const FVector& O : Obstacles)
	{
		const FVector2D D((float)(Pos.X - O.X), (float)(Pos.Y - O.Y));
		const float Dist = D.Size();
		const float Safe = (float)O.Z + HalfFoot;
		if (Dist < Safe + 45.f && FVector2D::DotProduct(Fwd, D) < 0.f)
		{
			FVector2D Tangent(-D.Y, D.X);
			if (FVector2D::DotProduct(Tangent, Fwd) < 0.f)
			{
				Tangent = -Tangent;
			}
			TargetHeading = FMath::Atan2(Tangent.Y, Tangent.X);
		}
	}

	// Meander: a slow, smooth wobble of the path on top of the chosen direction.
	const float WanderOffset = Noise(WalkAge * 0.22f, 17.f) * Wander;
	TurnToward(Dt, WanderOffset, 0.3f + 0.7f * MoveBlend);

	GaitPhase += Dt * 2.f * PI * StepFrequency * StepFactor * SpeedFactor * (0.35f + 0.65f * MoveBlend);
	const float S = FMath::Sin(GaitPhase);
	float Mod = 1.f;
	if (!bHasWalkClip)
	{
		switch (Gait)
		{
		case EPosterGait::Hop:    Mod = 0.2f + 1.25f * FMath::Abs(S); break;      // moves while in the air
		case EPosterGait::Scoot:
		case EPosterGait::Inch:   Mod = 0.3f + 2.2f * FMath::Max(0.f, S); break;  // surges forward on each stretch
		case EPosterGait::Waddle:
		default:                  Mod = 1.f; break;
		}
	}

	const float Gust = 1.f + 0.25f * Noise(WalkAge * 0.5f, 3.f);
	const float Speed = WalkSpeed * SpeedFactor * Mod * MoveBlend * Gust;
	Pos.X += FMath::Cos(Heading) * Speed * Dt;
	Pos.Y += FMath::Sin(Heading) * Speed * Dt;

	// Reflect the goal (not the half-turned heading) once at the edge, and look ahead so it turns away before touching.
	float Reflected = TargetHeading;
	if (ClampToWalkArea(Pos, &Reflected))
	{
		TargetHeading = Reflected;
	}
	FVector Probe = Pos + FVector(FMath::Cos(TargetHeading), FMath::Sin(TargetHeading), 0.f) * 40.f;
	float ProbeHeading = TargetHeading;
	if (ClampToWalkArea(Probe, &ProbeHeading))
	{
		TargetHeading = ProbeHeading;
	}
	PushOutOfObstacles(Pos);
	Pos.Z = Floor;
}

void APosterRainItem::StepMotion(float Dt)
{
	Age += Dt;
	JiggleAge += Dt;
	WobbleAge += Dt;

	switch (State)
	{
	case EPosterItemState::Falling:
	{
		if (Motion == EPosterMotion::Flutter)
		{
			// A leaf: a pendulum swing whose pace and width wander with the "wind", plus a slow sideways drift.
			const float Irr = FlutterIrregularity;
			const float W = 2.f * PI * FlutterFrequency * (0.5f + 0.5f * SpeedFactor);
			FlutterPhase += W * (1.f + 0.35f * Irr * Noise(Age * 0.45f, 7.f)) * Dt;
			const float Amp = FlutterAmplitude * AmpFactor;
			const float Swing = Amp * (1.f + 0.3f * Irr * Noise(Age * 0.3f, 11.f)) * (FMath::Sin(FlutterPhase) - FMath::Sin(FlutterPhase0));
			const float Side = Amp * 0.6f * Irr * (Noise(Age * 0.22f, 23.f) - FlutterPerp0);
			const FVector2D Perp(-FlutterDir.Y, FlutterDir.X);
			FVector2D Off = FlutterDir * Swing + Perp * Side;
			// Sinks fastest through the middle of a swing and glides at the ends.
			const float C = FMath::Cos(FlutterPhase);
			const float Sink = FMath::Max(8.f, FlutterSpeed * SpeedFactor * (0.5f + 0.9f * C * C) * (1.f + 0.2f * Irr * Noise(Age * 0.6f, 31.f)));
			if (FeatherLeft > 0.f && !bFeatherStarted && (!bLaunch || Vz <= 0.f))
			{
				bFeatherStarted = true;   // (a thrown one starts after the top of its arc)
			}
			const bool bFeather = FeatherLeft > 0.f && bFeatherStarted;
			if (bFeather)
			{
				// Like a feather: carried about by a soft, changing wind, rising and sinking a little, for a while.
				FeatherLeft -= Dt;
				const FVector2D Wind(Noise(Age * 0.11f, 101.f), Noise(Age * 0.11f, 131.f));
				// It wanders around the place it must come down on rather than away from it, and in its last
				// moments the wind calms and it drifts back over that place, so the landing stays on the spot.
				const FVector2D Home = bLaunch ? LaunchTarget : FeatherHome;
				const float Calm = FMath::Clamp(FeatherLeft / 1.2f, 0.f, 1.f);
				const FVector2D WantVel = Wind * 1.6f * FeatherDrift * SpeedFactor * Calm
					+ (Home - FVector2D(FlutterOrigin.X, FlutterOrigin.Y)) * (0.15f + 0.85f * (1.f - Calm));
				FeatherVel = FMath::Vector2DInterpTo(FeatherVel, WantVel, Dt, 0.8f + 1.2f * (1.f - Calm));
				FVector O(FlutterOrigin.X + FeatherVel.X * Dt, FlutterOrigin.Y + FeatherVel.Y * Dt, Pos.Z);
				const float Up = (float)(Pos.Z - Floor);
				float Want = 20.f * FMath::Sin(Age * 1.1f + Phase) + 45.f * Noise(Age * 0.23f, 151.f) - 4.f;
				if (Up > FeatherTop)
				{
					Want = FMath::Min(Want, -20.f);
				}
				else if (Up < FeatherHeight.X)
				{
					Want = FMath::Max(Want, 28.f);   // an updraft lifts it again
				}
				Vz = FMath::FInterpTo(Vz, Want * SpeedFactor, Dt, 1.5f);
				// Keep its path over the floor and clear of the globe (moved gently, a little each step).
				if (!bLaunch || LaunchAvoidR <= 0.f || O.Z < LaunchAvoidC.Z)
				{
					ClampToWalkArea(O, nullptr);   // (above the globe a thrown one may still be outside the floor box, as on its arc)
				}
				if (bLaunch && LaunchAvoidR > 0.f)
				{
					const float Rs = LaunchAvoidR + Radius;
					const FVector D = O - LaunchAvoidC;
					if (D.SizeSquared() < Rs * Rs)
					{
						O = LaunchAvoidC + D.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) * Rs;
					}
				}
				else
				{
					PushOutOfObstacles(O);
				}
				FlutterOrigin.X = O.X;
				FlutterOrigin.Y = O.Y;
				Pos.Z = O.Z;
			}
			else if (bLaunch)
			{
				// Thrown out of the spawn block: float up and over, then sink like a leaf onto the aimed spot.
				const FVector2D O = LaunchStep(FVector2D(FlutterOrigin.X, FlutterOrigin.Y), Dt, LaunchG, Sink);
				FlutterOrigin.X = O.X;
				FlutterOrigin.Y = O.Y;
				Vz = FMath::Max(Vz - LaunchG * Dt, -Sink);
			}
			else
			{
				Vz = bFeatherUsed ? FMath::FInterpTo(Vz, -Sink, Dt, 3.f) : -Sink;   // after dancing, ease into the sink
			}
			if (bAimLanding)
			{
				// Settle the swing near the ground so it lands right below where it was dropped.
				const float Hh = FMath::Clamp((float)(Pos.Z - Floor) / 300.f, 0.f, 1.f);
				Off *= Hh * Hh * (3.f - 2.f * Hh);
			}
			Pos.X = FlutterOrigin.X + Off.X;
			Pos.Y = FlutterOrigin.Y + Off.Y;
			Pos.Z += Vz * Dt;
			if (bLaunch && LaunchAvoidR > 0.f)
			{
				// Its swing must not cut into the globe: keep it outside the same sphere its arc was planned around.
				const float Rs = LaunchAvoidR + Radius;
				const FVector D = Pos - LaunchAvoidC;
				if (D.SizeSquared() < Rs * Rs)
				{
					// Out along the sphere's surface normal: over the top it is lifted, at the sides moved outward (no sudden side jumps).
					Pos = LaunchAvoidC + D.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) * Rs;
				}
			}
			if (!bLaunch || LaunchAvoidR <= 0.f || Pos.Z < LaunchAvoidC.Z)
			{
				// Below the globe's middle the usual floor limits and obstacle circles apply again.
				ClampToWalkArea(Pos, nullptr);
				PushOutOfObstacles(Pos);
			}
		}
		else
		{
			if (bLaunch)
			{
				const FVector2D O = LaunchStep(FVector2D(Pos.X, Pos.Y), Dt, LaunchG, 1.0e5f);
				Pos.X = O.X;
				Pos.Y = O.Y;
			}
			Vz -= (bLaunch ? LaunchG : Gravity) * Dt;
			if (AirDrag > 0.f && (!bLaunch || Vz < 0.f)) Vz *= FMath::Exp(-AirDrag * Dt);   // air drag: no runaway speed-up
			Pos.Z += Vz * Dt;
			ActorYaw += SpinRate * Dt;
		}
		if (Pos.Z <= Floor)
		{
			if (bLaunch)
			{
				UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s landed %.0f cm from its spot"), *GetName(),
					FVector2D::Distance(FVector2D(Motion == EPosterMotion::Flutter ? FlutterOrigin : Pos), LaunchTarget));
			}
			bLaunch = false;   // arrived
			HandleImpact(-Vz);
		}
		break;
	}
	case EPosterItemState::Bouncing:
	{
		if (ContactLeft > 0.f)
		{
			Pos.Z = Floor;
			ContactLeft -= Dt;
			if (ContactLeft <= 0.f)
			{
				ContactLeft = 0.f;
				Vz = PendingVz;
				StartJiggle(-ContactAmp * 0.5f);   // overshoot into a stretch as it leaves the floor
			}
		}
		else
		{
			Vz -= Gravity * Dt;
			if (AirDrag > 0.f) Vz *= FMath::Exp(-AirDrag * Dt);
			Pos.Z += Vz * Dt;
			Pos.X += DriftVel.X * Dt;
			Pos.Y += DriftVel.Y * Dt;
			DriftVel *= FMath::Exp(-0.8f * Dt);
			ClampToWalkArea(Pos, nullptr);
			PushOutOfObstacles(Pos);
			ActorYaw += SpinRate * Dt * 0.5f;
			if (Pos.Z <= Floor)
			{
				HandleImpact(-Vz);
			}
		}
		break;
	}
	case EPosterItemState::Waking:
	{
		WakeAge += Dt;
		TurnToward(Dt, 0.f, 1.f);
		const float U = WakeAge / FMath::Max(0.01f, WakeDuration);
		if (!bWakeHopLanded && U >= 0.65f)
		{
			bWakeHopLanded = true;
			StartJiggle(0.16f);
		}
		if (WakeAge >= WakeDuration)
		{
			State = EPosterItemState::Walking;
			if (WalkClip && SkeletalVisual->GetSkeletalMeshAsset())
			{
				SkeletalVisual->PlayAnimation(WalkClip, true);
				SkeletalVisual->SetPlayRate(TimeScale * SpeedFactor * StepFactor * 0.35f);
				bHasWalkClip = true;
			}
		}
		break;
	}
	case EPosterItemState::Walking:
		StepWalk(Dt);
		break;
	case EPosterItemState::Resting:
	case EPosterItemState::Removing:
	default:
		break;
	}
}

FQuat APosterRainItem::TumbleQuat() const
{
	return PosterRainPrivate::TumbleRotation(TumbleYaw, TumbleClock, TumbleTilt, TumbleOn, NoiseSeed + 211.f);
}

void APosterRainItem::UpdatePose(float Dt)
{
	float Sz = 1.f;    // vertical scale
	float Sx = 1.f;    // forward / side ratio (Inch, Scoot)
	float Lift = 0.f;  // cm
	FRotator Tilt = FRotator::ZeroRotator;  // about the bottom
	FRotator Spin = FRotator::ZeroRotator;  // about the centre

	Sz -= JiggleValue();
	// How far the (slowly tumbled) body reaches along the actor's forward / side axes: used for lifts that keep
	// its corners out of the floor when it leans.
	float ReachX = HalfLength, ReachY = HalfWidth;
	if (bTumble)
	{
		const FQuat TQ = TumbleQuat();
		const FVector L = TQ.RotateVector(FVector(HalfLength, 0.f, 0.f));
		const FVector W = TQ.RotateVector(FVector(0.f, HalfWidth, 0.f));
		const FVector H = TQ.RotateVector(FVector(0.f, 0.f, HalfHeight));
		ReachX = FMath::Abs((float)L.X) + FMath::Abs((float)W.X) + FMath::Abs((float)H.X);
		ReachY = FMath::Abs((float)L.Y) + FMath::Abs((float)W.Y) + FMath::Abs((float)H.Y);
	}
	FRotator AirTarget = FRotator::ZeroRotator;   // airborne tumble, smoothed so it never snaps on contact
	const float AirN = FMath::Clamp(FMath::Abs(Vz) / FMath::Max(1.f, MaxBounceSpeed), 0.f, 1.f);

	// Landing wobble: a damped rocking about a random horizontal axis.
	if (WobbleAmp > KINDA_SMALL_NUMBER)
	{
		const float WSp = FMath::Clamp(KeptSoftSpeed, 0.1f, 10.f);
		const float WDu = FMath::Clamp(KeptSoftDuration, 0.1f, 10.f);
		const float W = WobbleAmp * FMath::Exp(-WobbleAge * 2.8f * WSp / WDu) * FMath::Sin(WobbleAge * 2.f * PI * 1.6f * JiggleFreqFactor * WSp);
		Tilt.Pitch += W * FMath::Cos(WobbleAxis);
		Tilt.Roll += W * FMath::Sin(WobbleAxis);
	}

	switch (State)
	{
	case EPosterItemState::Falling:
		if (Motion == EPosterMotion::Flutter)
		{
			// Bank into the swing like a gliding leaf, with a slow wind-driven roll and yaw; upright near the floor.
			const float Blend = FMath::Clamp((float)(Pos.Z - Floor) / FMath::Max(40.f, 2.f * Radius), 0.f, 1.f);
			const float Irr = FlutterIrregularity;
			Spin = FRotator(
				-FMath::Cos(FlutterPhase) * FlutterTilt,
				Noise(Age * 0.15f, 61.f) * 45.f * (0.3f + Irr),
				FMath::Sin(FlutterPhase) * FlutterTilt * 0.35f + Noise(Age * 0.5f, 41.f) * FlutterTilt * 0.6f * Irr) * Blend;
			Sz += 0.05f * FMath::Sin(Age * 4.1f + Phase);
		}
		else
		{
			Sz += AirStretch * AirN;
			AirTarget = FRotator(FMath::Sin(Age * 2.1f + Phase) * 6.f * AirN, 0.f, FMath::Cos(Age * 1.7f + Phase) * 6.f * AirN);
		}
		break;

	case EPosterItemState::Bouncing:
		if (ContactLeft > 0.f)
		{
			const float U = 1.f - ContactLeft / FMath::Max(0.001f, ContactDuration);
			Sz -= ContactAmp * FMath::Sin(PI * U);
		}
		else
		{
			Sz += AirStretch * AirN;
			AirTarget = FRotator(FMath::Sin(Age * 2.1f + Phase) * 6.f * AirN, 0.f, FMath::Cos(Age * 1.7f + Phase) * 6.f * AirN);
		}
		break;

	case EPosterItemState::Waking:
	{
		// Shiver, then a small "I'm alive!" hop.
		const float U = FMath::Clamp(WakeAge / FMath::Max(0.01f, WakeDuration), 0.f, 1.f);
		Tilt.Roll += FMath::Sin(WakeAge * 38.f) * 5.f * (1.f - U);
		if (U > 0.3f && U < 0.65f)
		{
			const float H = FMath::Sin(PI * (U - 0.3f) / 0.35f);
			Lift = H * HalfHeight * 0.35f;
			Sz += 0.14f * H;
		}
		break;
	}

	case EPosterItemState::Walking:
		if (!bHasWalkClip)
		{
			// Ease the gait in after waking and fade it out while standing still.
			const float GaitIn = FMath::SmoothStep(0.f, 0.35f, WalkAge) * MoveBlend * GaitAmp;
			const float S = FMath::Sin(GaitPhase) * GaitIn;
			const float A = FMath::Abs(S);
			switch (Gait)
			{
			case EPosterGait::Hop:
				Lift = (1.f - FMath::Square(1.f - A)) * FMath::Min(HalfHeight * 0.22f, 9.f);   // rounder arc
				Sz += 0.10f * A - 0.16f * FMath::Pow(1.f - A, 6.f) * GaitIn;
				Tilt.Pitch += -6.f * A;
				break;
			case EPosterGait::Waddle:
				Tilt.Roll += S * 10.f;
				Tilt.Yaw += S * 5.f;
				Lift = ReachY * FMath::Sin(FMath::DegreesToRadians(10.f * A));  // rock on the outer edge
				Sz += 0.04f * FMath::Sin(2.f * GaitPhase) * GaitIn;
				break;
			case EPosterGait::Scoot:
				Sz += 0.12f * S;
				Sx = 1.f - 0.10f * S;
				Tilt.Pitch += 4.f * FMath::Cos(GaitPhase) * GaitIn;
				Lift = FMath::Max(0.f, S) * FMath::Min(HalfHeight, 3.f);
				break;
			case EPosterGait::Inch:
				Sx = 1.f + 0.20f * S;
				Sz -= 0.16f * S;
				break;
			default:
				break;
			}
		}
		{
			// Standing still: breathe and look around. Walking: lean into turns.
			const float Still = (1.f - MoveBlend) * FMath::SmoothStep(0.f, 0.6f, WalkAge);
			Sz += 0.035f * FMath::Sin(Age * 1.9f + Phase) * Still;
			Tilt.Yaw += Noise(Age * 0.35f, 51.f) * 28.f * Still;
			Tilt.Roll += FMath::Clamp(FMath::RadiansToDegrees(TurnVelocity) * 0.15f, -BankAngle, BankAngle) * MoveBlend;
		}
		break;

	case EPosterItemState::Resting:
		Sz += 0.012f * FMath::Sin(Age * 1.3f + Phase);   // barely alive
		break;

	default:
		break;
	}

	AirSpin = Dt > 0.f ? FMath::RInterpTo(AirSpin, AirTarget, Dt, 10.f) : AirTarget;
	Spin += AirSpin;

	// Slow tumbling while it moves (walking, or dancing in the air for a fluttering one). The turn is kept when it stops.
	if (bTumble && Dt > 0.f)
	{
		const bool bActive = State == EPosterItemState::Walking
			|| (State == EPosterItemState::Falling && Motion == EPosterMotion::Flutter);
		const float VDt = Dt / FMath::Max(0.01f, TimeScale);   // video seconds
		TumbleOn = FMath::FInterpConstantTo(TumbleOn, bActive ? 1.f : 0.f, VDt, 0.5f);
		TumbleClock += VDt * TumbleOn;
		TumbleYaw = FMath::Fmod(TumbleYaw + TumbleDir * 360.f / TumbleSeconds * VDt * TumbleOn, 360.f);
	}

	// Follow-through: the upper body lags behind quick tilts and settles with a soft overshoot.
	if (Dt > KINDA_SMALL_NUMBER && FollowThrough > 0.f)
	{
		// Sub-stepped so it stays stable and looks the same at any frame rate.
		const float DPitch = (Tilt.Pitch - PrevTiltPitch) / Dt;
		const float DRoll = (Tilt.Roll - PrevTiltRoll) / Dt;
		const int32 N = FMath::Clamp(FMath::CeilToInt(Dt / PosterRainPrivate::SubStep), 1, 400);
		const float H = Dt / N;
		for (int32 i = 0; i < N; ++i)
		{
			PosterRainPrivate::SpringStep(SecPitch, SecPitchVel, DPitch * 6.f * FollowThrough, H);
			PosterRainPrivate::SpringStep(SecRoll, SecRollVel, DRoll * 6.f * FollowThrough, H);
		}
	}
	PrevTiltPitch = Tilt.Pitch;
	PrevTiltRoll = Tilt.Roll;
	Spin.Pitch += SecPitch;
	Spin.Roll += SecRoll;

	Sz = FMath::Clamp(Sz, 0.45f, 1.6f);
	Sx = FMath::Clamp(Sx, 0.6f, 1.5f);
	// Keep the volume: Fx * Fy * Fz = 1, Fx / Fy = Sx.
	const float Fy = 1.f / FMath::Sqrt(Sz * Sx);
	const float Fx = Sx * Fy;

	// Tilting about the bottom centre would push one edge under the floor; lift by that edge's drop.
	const float EdgeDrop = ReachX * Fx * FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Tilt.Pitch)))
		+ ReachY * Fy * FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Tilt.Roll)));
	Lift = FMath::Max(Lift, EdgeDrop);

	// Forward/side squash is defined along the walking direction; map it onto the (possibly yawed) mesh.
	const float C2 = MeshYawCos2;
	const float S2 = 1.f - MeshYawCos2;
	const FVector LocalScale(Fx * C2 + Fy * S2, Fx * S2 + Fy * C2, Sz);
	VisualRoot->SetRelativeTransform(FTransform(Tilt, FVector(0.f, 0.f, Lift), LocalScale));
	if (RightingLeft > 0.f)
	{
		// A body that came to rest on its side stands up while it wakes.
		RightingLeft = FMath::Max(0.f, RightingLeft - Dt);
		const float U = FMath::Clamp(RightingLeft / FMath::Max(0.2f, WakeDuration), 0.f, 1.f);
		const float A = U * U * (3.f - 2.f * U);
		const FQuat Q = FQuat::Slerp(FQuat::Identity, RightingFrom, A) * TumbleQuat() * Spin.Quaternion();
		SpinRoot->SetRelativeRotation(Q);
		// Half its height as it is turned right now: the centre is kept at least that high so it never dips into the floor.
		// (The box estimate is corrected to the real resting height at the start, and the correction eases out.)
		const float Vert = RotatedHalfHeight(Q) + RightingVertBias * A;
		const FVector Off = RightingOffset * A;
		const FVector Side = GetActorQuat().UnrotateVector(FVector(Off.X, Off.Y, 0.f));
		SpinRoot->SetRelativeLocation(FVector(Side.X, Side.Y, FMath::Max(HalfHeight + (float)Off.Z, Vert)));
	}
	else
	{
		if (bTumble)
		{
			// Turned about its centre: keep the lowest corner off the floor.
			const FQuat Q = TumbleQuat() * Spin.Quaternion();
			SpinRoot->SetRelativeRotation(Q);
			SpinRoot->SetRelativeLocation(FVector(0.f, 0.f, FMath::Max(HalfHeight, RotatedHalfHeight(TumbleQuat()))));
			bRightingActive = false;
		}
		else
		{
			SpinRoot->SetRelativeRotation(Spin);
			if (bRightingActive)
			{
				bRightingActive = false;
				SpinRoot->SetRelativeLocation(FVector(0.f, 0.f, HalfHeight));
			}
		}
	}
}

void APosterRainItem::BeginRemoval(EPosterRemoval Style)
{
	if (!bReady)
	{
		Destroy();
		return;
	}
	if (State == EPosterItemState::Removing)
	{
		return;
	}

	State = EPosterItemState::Removing;
	RemoveAge = 0.f;
	bBurstSpawned = false;
	Removal = Style == EPosterRemoval::Random ? (Random.RandRange(0, 1) == 0 ? EPosterRemoval::WhiteFade : EPosterRemoval::Pop) : Style;

	if (IsValid(Body))
	{
		// Physics item: the body vanishes in place (wherever it rolled to), then this proxy goes.
		FPosterVanishSetup V;
		V.Style = Removal;
		V.FadeMaterial = FadeMaterial;
		V.FadeSourceMaster = FadeSourceMaster;
		V.FadeToWhiteParameter = FadeToWhiteParameter;
		V.FadeOpacityParameter = FadeOpacityParameter;
		V.PopParticleMesh = PopParticleMesh;
		V.PopParticleCount = PopParticleCount;
		V.FloorZ = Floor;
		V.TimeScale = TimeScale;
		V.FadeDuration = FadeDuration;
		V.PopDuration = PopDuration;
		V.Seed = Random.RandRange(1, MAX_int32 - 1);
		V.bDestroyTarget = true;
		ASoftBodyActor* B = Body;
		Body = nullptr;
		if (UWorld* World = GetWorld())
		{
			APosterRainVanisher* Van = World->SpawnActor<APosterRainVanisher>(APosterRainVanisher::StaticClass(), B->GetActorTransform());
			if (!Van || !Van->StartVanish(B, V))
			{
				B->Destroy();
			}
		}
		else
		{
			B->Destroy();
		}
		Destroy();
		return;
	}
	if (SoftBody && SoftBody->VisualComponents.Num() > 0)
	{
		SoftBody->RestoreOriginalMaterials();
		SoftBody->SetSoftBodyEnabled(false);
	}
	// Start from a neutral pose so nothing stays frozen mid-hop, mid-lean or mid-squash.
	VisualRoot->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	// (keeps the slow tumble it had, so it doesn't snap back to facing forward)
	const FQuat KeepTumble = bTumble ? TumbleQuat() : FQuat::Identity;
	SpinRoot->SetRelativeRotation(KeepTumble);
	SpinRoot->SetRelativeLocation(FVector(0.f, 0.f, bTumble ? FMath::Max(HalfHeight, RotatedHalfHeight(KeepTumble)) : HalfHeight));   // (it may have been standing up from its side)
	RightingLeft = 0.f;
	bRightingActive = false;
	RemoveStartScale = FVector::OneVector;
	ContactLeft = 0.f;
	if (bHasWalkClip)
	{
		SkeletalVisual->Stop();
	}

	if (Removal == EPosterRemoval::WhiteFade)
	{
		bFadeFallback = !SetupFadeMaterials();
		OnFadeStarted();
	}
	else
	{
		OnPop();
	}
}

bool APosterRainItem::SetupFadeMaterials()
{
	return PosterRainPrivate::MakeFadeMaterials(GetActiveMesh(), FadeMaterial, FadeSourceMaster, this,
		FadeToWhiteParameter, FadeOpacityParameter, FadeMaterials);
}

void APosterRainItem::SpawnPopBurst()
{
	UMeshComponent* Mesh = GetActiveMesh();
	UMaterialInterface* Mat = Mesh ? Mesh->GetMaterial(0) : nullptr;
	PosterRainPrivate::SpawnBurst(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, HalfHeight), PopParticleMesh, Mat,
		PopParticleCount, HalfFoot, Floor, TimeScale, Random.RandRange(1, MAX_int32 - 1));
}

void APosterRainItem::TickRemoval(float Dt)
{
	RemoveAge += Dt;
	if (Pos.Z > Floor)
	{
		// Removed while in the air: drop straight down instead of hanging there.
		Vz = FMath::Min(Vz, 0.f) - Gravity * Dt;
		Pos.Z = FMath::Max((double)Floor, Pos.Z + Vz * Dt);
		SetActorLocation(Pos);
	}

	const bool bPop = Removal == EPosterRemoval::Pop;
	const float Duration = FMath::Max(0.05f, bPop ? PopDuration : FadeDuration);
	const float T = FMath::Clamp(RemoveAge / Duration, 0.f, 1.f);

	if (bPop && T >= 0.55f && !bBurstSpawned)
	{
		bBurstSpawned = true;
		SpawnPopBurst();
	}
	if (!bPop && !bFadeFallback)
	{
		PosterRainPrivate::ApplyFade(FadeMaterials, FadeToWhiteParameter, FadeOpacityParameter, T);
	}
	const float S = PosterRainPrivate::VanishScale(bPop, bFadeFallback, T);
	VisualRoot->SetRelativeScale3D(RemoveStartScale * FMath::Max(0.001f, S));

	if (T >= 1.f)
	{
		SetActorHiddenInGame(true);
		Destroy();
	}
}

void APosterRainItem::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady)
	{
		return;
	}

	const float FrameDt = FMath::Min(DeltaSeconds, PosterRainPrivate::MaxFrameStep) * TimeScale;
	if (Body)
	{
		TickPhysicsBody(FrameDt);
		return;
	}
	if (State == EPosterItemState::Removing)
	{
		TickRemoval(FrameDt);
		return;
	}
	if (bHasWalkClip && State == EPosterItemState::Walking)
	{
		SkeletalVisual->SetPlayRate(TimeScale * SpeedFactor * StepFactor * FMath::Max(0.05f, MoveBlend));
	}

	// Sub-steps keep bounces and contacts stable on slow frames.
	float Remaining = FrameDt;
	while (Remaining > KINDA_SMALL_NUMBER && State != EPosterItemState::Removing)
	{
		const float Step = FMath::Min(Remaining, PosterRainPrivate::SubStep);
		StepMotion(Step);
		Remaining -= Step;
	}

	if (IsValid(this) && !IsActorBeingDestroyed())
	{
		SetActorLocationAndRotation(Pos, FRotator(0.f, ActorYaw, 0.f));
		if (State != EPosterItemState::Removing)
		{
			UpdatePose(FrameDt);
		}
	}
}

// =====================================================================================
// APosterRainBurst
// =====================================================================================

APosterRainBurst::APosterRainBurst()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	SetRootComponent(Root);
}

void APosterRainBurst::InitBurst(UStaticMesh* Mesh, UMaterialInterface* Material, int32 Count, float ItemSize, float FloorZ, float InTimeScale, int32 Seed)
{
	if (!Mesh || Count <= 0)
	{
		Destroy();
		return;
	}

	FloorLocalZ = FloorZ - (float)GetActorLocation().Z;
	TimeScale = FMath::Clamp(InTimeScale, 0.01f, 10.f);
	FRandomStream R(Seed);
	const float SizeK = FMath::Clamp(ItemSize / 30.f, 0.5f, 2.f);
	const float MeshDiameter = FMath::Max(1.f, 2.f * (float)Mesh->GetBounds().BoxExtent.GetMax());

	for (int32 i = 0; i < Count; ++i)
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetupAttachment(GetRootComponent());
		Comp->SetStaticMesh(Mesh);
		if (Material)
		{
			Comp->SetMaterial(0, Material);
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetCastShadow(false);
		Comp->RegisterComponent();

		FGrain G;
		FVector Dir = R.VRand();
		Dir.Z = FMath::Abs(Dir.Z) * 0.8f + 0.2f;
		Dir.Normalize();
		G.Start = Dir * ItemSize * 0.35f;
		G.Velocity = Dir * R.FRandRange(140.f, 300.f) * SizeK + FVector(0.f, 0.f, R.FRandRange(60.f, 160.f));
		G.Life = R.FRandRange(0.35f, 0.7f);
		G.Size = R.FRandRange(1.8f, 4.5f) * SizeK / MeshDiameter;  // 1.8-4.5 cm grains

		Comp->SetRelativeLocation(G.Start);
		Comp->SetRelativeScale3D(FVector(G.Size));
		GrainComponents.Add(Comp);
		Grains.Add(G);
		MaxLife = FMath::Max(MaxLife, G.Life);
	}
}

void APosterRainBurst::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += FMath::Min(DeltaSeconds, PosterRainPrivate::MaxFrameStep) * TimeScale;

	for (int32 i = 0; i < Grains.Num() && i < GrainComponents.Num(); ++i)
	{
		UStaticMeshComponent* Comp = GrainComponents[i];
		if (!Comp)
		{
			continue;
		}
		const FGrain& G = Grains[i];
		const float K = FMath::Clamp(1.f - Age / G.Life, 0.f, 1.f);
		if (K <= 0.f)
		{
			Comp->SetVisibility(false);
			continue;
		}
		FVector P = G.Start + G.Velocity * Age + FVector(0.f, 0.f, -0.5f * GrainGravity * Age * Age);
		P.Z = FMath::Max(P.Z, (double)FloorLocalZ);   // grains settle on the floor instead of sinking through it
		Comp->SetRelativeLocation(P);
		Comp->SetRelativeScale3D(FVector(G.Size * FMath::Sqrt(K)));
	}

	if (Age >= MaxLife)
	{
		Destroy();
	}
}

// =====================================================================================
// APosterRainVanisher
// =====================================================================================

APosterRainVanisher::APosterRainVanisher()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

bool APosterRainVanisher::StartVanish(AActor* InTarget, const FPosterVanishSetup& Setup)
{
	Target = InTarget;
	Params = Setup;
	TargetComp = IsValid(InTarget) ? Cast<UPrimitiveComponent>(InTarget->GetRootComponent()) : nullptr;
	if (!TargetComp)
	{
		Destroy();
		return false;
	}
	if (TargetComp->Mobility != EComponentMobility::Movable)
	{
		TargetComp->SetMobility(EComponentMobility::Movable);
	}
	if (TargetComp->IsSimulatingPhysics())
	{
		// A physics body freezes where it is while it vanishes.
		TargetComp->SetSimulatePhysics(false);
		TargetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	// Back to the undeformed pose and the original materials (the soft ones lack the fade parameters) BEFORE
	// taking the snapshot, and stop the component so it never writes its scale over the vanish again.
	if (USoftBodyComponent* SB = InTarget->FindComponentByClass<USoftBodyComponent>())
	{
		SB->RestoreOriginalMaterials();
		SB->SetSoftBodyEnabled(false);
		SB->SetComponentTickEnabled(false);
	}

	// The visible mesh: the root, or (for a soft body whose root is an invisible proxy) the first visible mesh.
	FadeMesh = TargetComp->IsVisible() ? Cast<UMeshComponent>(TargetComp) : nullptr;
	if (!FadeMesh)
	{
		TArray<UMeshComponent*> Meshes;
		InTarget->GetComponents<UMeshComponent>(Meshes);
		for (UMeshComponent* M : Meshes)
		{
			if (M && M->IsVisible())
			{
				FadeMesh = M;
				break;
			}
		}
	}
	UPrimitiveComponent* Shown = FadeMesh ? static_cast<UPrimitiveComponent*>(FadeMesh) : TargetComp.Get();
	ScaleComp = Shown;
	Shown->UpdateBounds();   // the soft body may have just reset the scale
	Center = Shown->Bounds.Origin;
	Size = FMath::Max(5.f, (float)Shown->Bounds.BoxExtent.GetMax() / FMath::Max(1.f, Shown->BoundsScale));
	StartTransform = Shown->GetComponentTransform();

	// Bodies that were resting on this one have to fall when it goes.
	if (UWorld* World = GetWorld())
	{
		const float WakeRadius = Size * 3.f + 100.f;
		for (TActorIterator<ASoftBodyActor> It(World); It; ++It)
		{
			// Only live bodies: ones already vanishing have physics off and must stay frozen.
			if (*It != InTarget && It->SoftBody && It->PhysicsBody && It->PhysicsBody->IsSimulatingPhysics()
				&& FVector::DistSquared(It->GetActorLocation(), Center) < FMath::Square(WakeRadius))
			{
				It->SoftBody->WakeSoftBody();
			}
		}
	}
	if (FadeMesh)
	{
		OriginalMaterials.Reset();
		for (int32 i = 0; i < FadeMesh->GetNumMaterials(); ++i)
		{
			OriginalMaterials.Add(FadeMesh->GetMaterial(i));
		}
	}
	if (Params.Style == EPosterRemoval::WhiteFade)
	{
		bFadeFallback = !PosterRainPrivate::MakeFadeMaterials(FadeMesh, Params.FadeMaterial, Params.FadeSourceMaster,
			this, Params.FadeToWhiteParameter, Params.FadeOpacityParameter, FadeMaterials);
	}
	return true;
}

void APosterRainVanisher::Finish(bool bRestore)
{
	if (IsValid(Target))
	{
		if (Params.bDestroyTarget)
		{
			Target->Destroy();
		}
		else if (bRestore && IsValid(ScaleComp))
		{
			ScaleComp->SetWorldTransform(StartTransform);
			if (FadeMesh)
			{
				for (int32 i = 0; i < OriginalMaterials.Num(); ++i)
				{
					FadeMesh->SetMaterial(i, OriginalMaterials[i]);
				}
			}
			Target->SetActorHiddenInGame(false);
			Target->SetActorEnableCollision(true);
		}
		else
		{
			Target->SetActorHiddenInGame(true);
			Target->SetActorEnableCollision(false);
		}
	}
	Target = nullptr;
	Destroy();
}

void APosterRainVanisher::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!IsValid(Target) || !IsValid(TargetComp))
	{
		Destroy();
		return;
	}

	Age += FMath::Min(DeltaSeconds, PosterRainPrivate::MaxFrameStep) * Params.TimeScale;
	const bool bPop = Params.Style == EPosterRemoval::Pop;
	const float Duration = FMath::Max(0.05f, bPop ? Params.PopDuration : Params.FadeDuration);
	const float T = FMath::Clamp(Age / Duration, 0.f, 1.f);

	if (bPop && T >= 0.55f && !bBurstSpawned)
	{
		bBurstSpawned = true;
		UMaterialInterface* Mat = FadeMesh ? FadeMesh->GetMaterial(0) : TargetComp->GetMaterial(0);
		PosterRainPrivate::SpawnBurst(GetWorld(), Center, Params.PopParticleMesh, Mat, Params.PopParticleCount, Size,
			FMath::Min(Params.FloorZ, (float)Center.Z), Params.TimeScale, Params.Seed);
	}
	if (!bPop && !bFadeFallback)
	{
		PosterRainPrivate::ApplyFade(FadeMaterials, Params.FadeToWhiteParameter, Params.FadeOpacityParameter, T);
	}

	// Scale about the visual centre so pivots at the bottom do not make it slide.
	const float S = FMath::Max(0.001f, PosterRainPrivate::VanishScale(bPop, bFadeFallback, T));
	FTransform X = StartTransform;
	X.SetLocation(Center + (StartTransform.GetLocation() - Center) * S);
	X.SetScale3D(StartTransform.GetScale3D() * S);
	(IsValid(ScaleComp) ? ScaleComp.Get() : TargetComp.Get())->SetWorldTransform(X);

	if (T >= 1.f)
	{
		Finish(false);
	}
}

// =====================================================================================
// APosterRainSpawnPoint
// =====================================================================================

APosterRainSpawnPoint::APosterRainSpawnPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	Block = CreateDefaultSubobject<UBoxComponent>(TEXT("Block"));
	Block->SetBoxExtent(FVector(15.f));
	Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Block->SetGenerateOverlapEvents(false);
	Block->SetCanEverAffectNavigation(false);
	Block->SetHiddenInGame(true);
	Block->ShapeColor = FColor(255, 170, 40);
	Block->SetLineThickness(2.f);
	SetRootComponent(Block);
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
}

// =====================================================================================
// APosterRainManager
// =====================================================================================

APosterRainManager::APosterRainManager()
{
	PrimaryActorTick.bCanEverTick = true;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	SpawnArea = CreateDefaultSubobject<UBoxComponent>(TEXT("SpawnArea"));
	SpawnArea->SetupAttachment(Root);
	SpawnArea->SetBoxExtent(FVector(250.f, 250.f, 20.f));
	SpawnArea->SetRelativeLocation(FVector(0.f, 0.f, 900.f));
	SpawnArea->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SpawnArea->SetGenerateOverlapEvents(false);
	SpawnArea->SetCanEverAffectNavigation(false);
	SpawnArea->ShapeColor = FColor(80, 170, 255);

	WalkArea = CreateDefaultSubobject<UBoxComponent>(TEXT("WalkArea"));
	WalkArea->SetupAttachment(Root);
	WalkArea->SetBoxExtent(FVector(350.f, 350.f, 5.f));
	WalkArea->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WalkArea->SetGenerateOverlapEvents(false);
	WalkArea->SetCanEverAffectNavigation(false);
	WalkArea->ShapeColor = FColor(90, 220, 120);

	ItemClass = APosterRainItem::StaticClass();
	SoftBodyClass = ASoftBodyActor::StaticClass();
	SoftPresetRules = {
		{ TEXT("SM_Mic_"), ESoftBodyPreset::Jelly },
		{ TEXT("SM_Dia_"), ESoftBodyPreset::Rubber },
		{ TEXT("SM_Ngt_"), ESoftBodyPreset::WaterBalloon } };

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMesh.Succeeded())
	{
		PopParticleMesh = SphereMesh.Object;
	}
}

void APosterRainManager::BeginPlay()
{
	Super::BeginPlay();

	if (bUseFixedSeed)
	{
		Random.Initialize(RandomSeed);
	}
	else
	{
		Random.GenerateNewSeed();
	}
	PlayStartTime = GetWorld()->GetTimeSeconds();

	if (IsValid(Globe))
	{
		if (USceneComponent* GlobeRoot = Globe->GetRootComponent())
		{
			if (GlobeRoot->Mobility != EComponentMobility::Movable)
			{
				GlobeRoot->SetMobility(EComponentMobility::Movable);
			}
		}
		GlobeStartTransform = Globe->GetActorTransform();
		FVector Origin;
		FVector Extent;
		Globe->GetActorBounds(false, Origin, Extent, true);
		GlobePivotWorld = bSpinGlobeAroundBoundsCenter ? Origin : GlobeStartTransform.GetLocation();
		GlobeAxisWorld = GlobeStartTransform.TransformVectorNoScale(GlobeSpinAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
		GlobeAngleDeg = 0.0;
		bGlobeReady = true;
	}

	RefreshObstacles();
	CacheCameraProjection();
	JiggleRandom.Initialize(bUseFixedSeed ? RandomSeed * 7 + 3 : FMath::Rand());
	BuildColliders();
	CollectSpawnPoints();
	CollectOriginals();

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		EnableInput(PC);
		if (InputComponent)
		{
			// Manual rain: Enter or the right mouse button, one per press, a quick stream while held.
			InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &APosterRainManager::OnManualPressed).bConsumeInput = false;
			InputComponent->BindKey(EKeys::Enter, IE_Released, this, &APosterRainManager::OnManualReleased).bConsumeInput = false;
			InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &APosterRainManager::OnManualPressed).bConsumeInput = false;
			InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &APosterRainManager::OnManualReleased).bConsumeInput = false;
			InputComponent->BindKey(EKeys::T, IE_Pressed, this, &APosterRainManager::OnTogglePressed).bConsumeInput = false;
			InputComponent->BindKey(EKeys::One, IE_Pressed, this, &APosterRainManager::OnSpawnBouncePressed).bConsumeInput = false;
			InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &APosterRainManager::OnSpawnWalkPressed).bConsumeInput = false;
			InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &APosterRainManager::OnSpawnFlutterPressed).bConsumeInput = false;
		}
	}

	ApplyCameraFocus();
	ApplyColorGrade();
	ApplyFog();
	ApplyFixedCameraView();
	// Possession or another camera manager can change the view target during the first frame; claim it again.
	GetWorldTimerManager().SetTimerForNextTick(this, &APosterRainManager::ApplyFixedCameraView);

	if (!Models.ContainsByPredicate([](const FPosterModel& M) { return M.StaticMesh || M.SkeletalMesh; }))
	{
		UE_LOG(LogPosterRain, Warning, TEXT("%s: Models is empty (or every entry has no mesh). Nothing will fall."), *GetName());
	}

	SetSpawnMode(bManualSpawn ? EPosterSpawnMode::Manual : EPosterSpawnMode::Automatic);
	UE_LOG(LogPosterRain, Log, TEXT("PosterRain: rain is %s"), bManualSpawn ? TEXT("manual (Enter / right mouse)") : TEXT("automatic"));
}

void APosterRainManager::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GradedCamera.IsValid() && ColorUnifyMID)
	{
		GradedCamera->PostProcessSettings.RemoveBlendable(ColorUnifyMID.Get());   // the runtime material leaves with the play session
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	if (Reason == EEndPlayReason::Destroyed || Reason == EEndPlayReason::RemovedFromWorld)
	{
		ClearSpawnedItems();
	}
	ReleaseFloorEffects();
	ActiveItems.Reset();
	LandedQueue.Reset();
	OriginalQueue.Reset();
	for (UPrimitiveComponent* C : Colliders)
	{
		if (IsValid(C))
		{
			C->DestroyComponent();
		}
	}
	Colliders.Reset();
	Super::EndPlay(Reason);
}

void APosterRainManager::CacheCameraProjection()
{
	bHasCameraView = false;
	if (!IsValid(FixedCamera))
	{
		return;
	}
	UCameraComponent* Cam = FixedCamera->FindComponentByClass<UCameraComponent>();
	if (!Cam)
	{
		return;
	}
	FMinimalViewInfo View;
	Cam->GetCameraView(0.f, View);
	CameraLocation = View.Location;
	CameraRotation = View.Rotation;
	const float Aspect = View.AspectRatio > KINDA_SMALL_NUMBER ? View.AspectRatio : 16.f / 9.f;
	CameraTanHalfH = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(View.FOV, 1.f, 170.f) * 0.5f));
	CameraTanHalfV = CameraTanHalfH / Aspect;
	bHasCameraView = true;
}

void APosterRainManager::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyCameraFocus();   // so the editor viewport through the camera shows the same blur
	ApplyColorGrade();
	ApplyFog();
}

void APosterRainManager::ApplyColorGrade()
{
	UCineCameraComponent* Cine = IsValid(FixedCamera) ? FixedCamera->FindComponentByClass<UCineCameraComponent>() : nullptr;
	if (GradedCamera.IsValid() && GradedCamera.Get() != Cine)
	{
		ClearColorGrade(GradedCamera.Get());   // the camera was changed: give the old one its own colours back
	}
	GradedCamera = Cine;
	if (!Cine)
	{
		return;
	}
	FPostProcessSettings& PP = Cine->PostProcessSettings;
	const bool bOn = bColorGrade;
	// Saturation and density (a mid-tone gamma: below 1 lightens and softens the colours, above 1 deepens them).
	PP.bOverride_ColorSaturation = bOn;
	PP.ColorSaturation = FVector4(1.f, 1.f, 1.f, bOn ? FMath::Max(0.f, GradeSaturation) : 1.f);
	PP.bOverride_ColorGamma = bOn;
	PP.ColorGamma = FVector4(1.f, 1.f, 1.f, bOn ? 1.f / FMath::Clamp(GradeDensity, 0.5f, 1.5f) : 1.f);
	// Fewer deep blacks: lift the darkest tones a little, tinted (blue by default).
	const float Lift = bOn ? FMath::Clamp(BlackLift, 0.f, 0.15f) : 0.f;
	PP.bOverride_ColorOffsetShadows = Lift > 0.f;
	PP.ColorOffsetShadows = FVector4(BlackTint.R * Lift, BlackTint.G * Lift, BlackTint.B * Lift, 0.f);
	// The shadow range must reach well above the lifted black, or tones just above it would end up darker than it.
	const float TintMax = FMath::Max3(BlackTint.R, BlackTint.G, BlackTint.B);
	PP.bOverride_ColorCorrectionShadowsMax = Lift > 0.f;
	PP.ColorCorrectionShadowsMax = FMath::Max(0.09f, 0.09f + 2.f * Lift * FMath::Max(0.f, TintMax));

	// Fewer colours: a post-process material nudges each hue toward the nearest of a few hues.
	// Only while playing / rendering (a runtime material instance must never be saved into the level's camera).
	UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	const bool bUnify = bOn && bGame && ColorUnifyStrength > 0.f;
	if (ColorUnifyMID)
	{
		PP.RemoveBlendable(ColorUnifyMID.Get());
	}
	if (!bGame && ColorUnifyMaterial)
	{
		PP.RemoveBlendable(ColorUnifyMaterial.Get());
	}
	if (!bUnify)
	{
		return;
	}
	if (!ColorUnifyMaterial)
	{
		ColorUnifyMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PosterRain/M_PosterColorUnify.M_PosterColorUnify"));
	}
	if (!ColorUnifyMaterial)
	{
		return;
	}
	if (!ColorUnifyMID)
	{
		ColorUnifyMID = UMaterialInstanceDynamic::Create(ColorUnifyMaterial, this);
	}
	ColorUnifyMID->SetScalarParameterValue(TEXT("Strength"), FMath::Clamp(ColorUnifyStrength, 0.f, 1.f));
	ColorUnifyMID->SetScalarParameterValue(TEXT("Count"), (float)FMath::Clamp(ColorUnifyCount, 2, 24));
	PP.AddBlendable(ColorUnifyMID.Get(), 1.f);
}

void APosterRainManager::ClearColorGrade(UCineCameraComponent* Cine)
{
	if (!Cine)
	{
		return;
	}
	FPostProcessSettings& PP = Cine->PostProcessSettings;
	PP.bOverride_ColorSaturation = false;
	PP.ColorSaturation = FVector4(1.f, 1.f, 1.f, 1.f);
	PP.bOverride_ColorGamma = false;
	PP.ColorGamma = FVector4(1.f, 1.f, 1.f, 1.f);
	PP.bOverride_ColorOffsetShadows = false;
	PP.ColorOffsetShadows = FVector4(0.f, 0.f, 0.f, 0.f);
	PP.bOverride_ColorCorrectionShadowsMax = false;
	PP.ColorCorrectionShadowsMax = 0.09f;
	if (ColorUnifyMID)
	{
		PP.RemoveBlendable(ColorUnifyMID.Get());
	}
}

void APosterRainManager::ApplyFog()
{
	if (!IsValid(RainFog) && GetWorld())
	{
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
		{
			RainFog = *It;   // the level's white haze (PosterRainFog)
			break;
		}
	}
	UExponentialHeightFogComponent* Fog = IsValid(RainFog) ? RainFog->FindComponentByClass<UExponentialHeightFogComponent>() : nullptr;
	if (!Fog)
	{
		return;
	}
	// Strength 1 = the accepted look; density scales with it, and the far white approaches its cap the same way
	// two layers of haze would (0 = none, 2 = as if doubled).
	const float S = FMath::Max(0.f, FogStrength);
	Fog->SetFogDensity(FMath::Max(0.f, FogBaseDensity) * S);
	Fog->SetFogMaxOpacity(1.f - FMath::Pow(1.f - FMath::Clamp(FogBaseMaxOpacity, 0.f, 0.999f), S));
	Fog->SetStartDistance(FMath::Max(0.f, FogStartDistance));
}

void APosterRainManager::ApplyCameraFocus()
{
	UCineCameraComponent* Cine = IsValid(FixedCamera) ? FixedCamera->FindComponentByClass<UCineCameraComponent>() : nullptr;
	if (!Cine)
	{
		return;
	}
	const float NormalF = FMath::Max(0.5f, CameraNormalAperture);
	float F = NormalF;
	if (bBackBlur && BlurStrength > 0.f)
	{
		// Focus near the front of the scene; a wide aperture softens what lies behind it.
		// (f/BaseFStop at strength 1; the lens minimum is lowered so strong settings are not clipped.)
		constexpr float BaseFStop = 0.7f;
		F = FMath::Clamp(BaseFStop / BlurStrength, 0.05f, 32.f);
		if (Cine->LensSettings.MinFStop > F)
		{
			Cine->LensSettings.MinFStop = F;
		}
		Cine->FocusSettings.FocusMethod = ECameraFocusMethod::Manual;
		Cine->FocusSettings.ManualFocusDistance = FMath::Max(100.f, BlurFocusDistance);
	}
	else
	{
		Cine->FocusSettings.FocusMethod = ECameraFocusMethod::Disable;
	}
	// The camera's exposure follows its aperture (physical camera exposure): opening the lens would brighten the
	// whole picture. Cancel exactly that in its exposure bias, keeping whatever bias the camera had on its own.
	// The compensation already in the bias is read back from the camera's own aperture, so nothing has to be
	// remembered elsewhere (safe with undo, another camera, or a duplicated manager).
	const float OldF = FMath::Max(0.01f, Cine->CurrentAperture);
	const float OldOffset = 2.f * FMath::Log2(OldF / NormalF);
	const float Offset = 2.f * FMath::Log2(F / NormalF);
	Cine->CurrentAperture = F;
	FPostProcessSettings& PP = Cine->PostProcessSettings;
	if (!FMath::IsNearlyEqual(Offset, OldOffset, 1.e-4f))
	{
		const float Base = PP.bOverride_AutoExposureBias ? PP.AutoExposureBias - OldOffset : 0.f;
		PP.bOverride_AutoExposureBias = true;
		PP.AutoExposureBias = Base + Offset;
	}
}

void APosterRainManager::ApplyFixedCameraView()
{
	if (!bUseFixedCameraView || !IsValid(FixedCamera) || !GetWorld())
	{
		return;
	}
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetViewTarget(FixedCamera);
	}
}

void APosterRainManager::RefreshObstacles()
{
	ObstacleCircles.Reset();
	auto AddObstacle = [this](AActor* Actor)
	{
		if (!IsValid(Actor))
		{
			return;
		}
		FVector Origin;
		FVector Extent;
		Actor->GetActorBounds(false, Origin, Extent, true);
		ObstacleCircles.Add(FVector(Origin.X, Origin.Y, FMath::Max(Extent.X, Extent.Y) + ObstaclePadding));
	};
	AddObstacle(Globe);
	for (AActor* Actor : WalkObstacles)
	{
		AddObstacle(Actor);
	}
}

void APosterRainManager::CollectOriginals()
{
	OriginalQueue.Reset();
	FloorTarget = 0;
	BalancedJelly = 0;
	BalancedBalloon = 0;
	MotionPicks = 0;
	FeatherPicks = 0;
	SmallMotionPicks = 0;
	SmallFeatherPicks = 0;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	if (bKeepFloorCount || bDropFloatingOriginals || bJiggleFloorOriginals || ShapeShiftMeshNames.Num() > 0)
	{
		// Floor mode: sort the poster's own objects over the floor into "on the floor" and "floating above it".
		struct FFound { AActor* Actor; UStaticMeshComponent* Comp; FVector Spot; };
		TArray<FFound> OnFloor;
		TArray<FFound> Floating;
		TArray<AActor*> ShiftTargets;
		TSet<FString> ShiftNamesTaken;
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			AStaticMeshActor* Actor = *It;
			if (!IsValid(Actor) || Actor == Globe || Actor->IsHidden())
			{
				continue;
			}
			UStaticMeshComponent* Comp = Actor->GetStaticMeshComponent();
			const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
			if (!Mesh)
			{
				continue;
			}
			const FString Name = Mesh->GetName();
			if (IsFloorExcluded(Name))
			{
				if (bGrassSway)
				{
					AttachGrassSway(Actor, Comp);   // grass: never removed, sways in the wind (walkers still avoid it)
				}
				continue;
			}
			if (WalkObstacles.Contains(Actor))
			{
				continue;
			}
			if (!OriginalNamePrefixes.ContainsByPredicate([&Name](const FString& Prefix) { return !Prefix.IsEmpty() && Name.StartsWith(Prefix); }))
			{
				continue;
			}
			// The mesh's own bounds (BoundsScale-free) in world space.
			const FBoxSphereBounds MB = Mesh->GetBounds();
			const FTransform T = Comp->GetComponentTransform();
			const FVector Center = T.TransformPosition(MB.Origin);
			const float Bottom = (float)Center.Z - (float)(MB.BoxExtent.Z * FMath::Abs(T.GetScale3D().Z));
			const FVector Ground(Center.X, Center.Y, GroundZ);
			const bool bFloating = Bottom > GroundZ + FloatingMinHeight;
			const bool bNearEdge = bFloating && bDropFloatingOriginals && FloatingEdgeMargin > 0.f
				&& IsInsideWalkArea(Ground, -FloatingEdgeMargin)
				&& IsVisibleFromCamera(Center);   // only the ones you can see in the shot
			// Something placed a little below the floor level can still show in the shot (SM_Dia_FlowerDiatom):
			// treat it as a floor object so it jiggles too, instead of leaving it frozen.
			const bool bSunkenButSeen = Bottom < GroundZ - 50.f && bHasCameraView && IsVisibleFromCamera(Center);
			if ((Bottom < GroundZ - 50.f && !bSunkenButSeen) || !(IsInsideWalkArea(Ground, 0.f) || bNearEdge))
			{
				continue;   // not over the floor (off-screen floaters, things hidden under the floor)
			}
			if (IsShapeShiftMesh(Name) && !ShiftNamesTaken.Contains(Name))
			{
				ShiftNamesTaken.Add(Name);   // one shape-shifter per listed model
				ShiftTargets.Add(Actor);
				continue;
			}
			(Bottom > GroundZ + FloatingMinHeight ? Floating : OnFloor).Add({ Actor, Comp, FVector(Center.X, Center.Y, GroundZ) });
		}
		auto ByName = [](const FFound& A, const FFound& B) { return A.Actor->GetName() < B.Actor->GetName(); };
		OnFloor.Sort(ByName);
		Floating.Sort(ByName);
		for (int32 i = OnFloor.Num() - 1; i > 0; --i)
		{
			OnFloor.Swap(i, Random.RandRange(0, i));
		}

		int32 Kept = 0;
		for (const FFound& F : OnFloor)
		{
			// Only the ones switched on may be replaced; the rest stay for good (they still tremble and can be bumped).
			if (IsReplaceable(F.Actor))
			{
				Spots.Add(F.Actor, F.Spot);
				DefaultSpots.Add(F.Spot);
				if (bKeepFloorCount)
				{
					OriginalQueue.Add(F.Actor);
				}
			}
			else
			{
				++Kept;
			}
			if (bJiggleFloorOriginals)
			{
				AttachJiggle(F.Actor, F.Comp);
			}
			USceneComponent* Root = F.Actor->GetRootComponent();
			if (Root && Root->Mobility == EComponentMobility::Movable)
			{
				const FVector Ext = F.Comp->GetStaticMesh()->GetBounds().BoxExtent * F.Comp->GetComponentScale().GetAbs();
				FPosterPushedOriginal P;
				P.Actor = F.Actor;
				P.Home = Root->GetComponentTransform();
				P.HomeXY = FVector2D(F.Spot.X, F.Spot.Y);
				P.Radius = FMath::Max(5.f, 0.45f * (float)(Ext.X + Ext.Y));
				P.HomeRot = Root->GetComponentQuat();
				P.WanderWait = JiggleRandom.FRandRange(0.2f, 3.f);   // they don't all set off together
				P.StepPhase = JiggleRandom.FRandRange(0.f, 2.f * PI);
				{
					// For the slow tumble: turned about the mesh centre, kept clear of the floor.
					const FBoxSphereBounds MB = F.Comp->GetStaticMesh()->GetBounds();
					P.CenterOffset = F.Comp->GetComponentTransform().TransformPosition(MB.Origin) - P.Home.GetLocation();
					P.BoxRot = F.Comp->GetComponentQuat();
					P.BoxExtent = Ext;
					P.TumbleSeed = JiggleRandom.FRandRange(0.f, 1000.f);
					P.TumbleDir = (JiggleRandom.FRand() < 0.5f ? -1.f : 1.f) * JiggleRandom.FRandRange(0.8f, 1.25f);
				}
				Pushed.Add(P);
			}
		}
		int32 Dropped = 0;
		PendingDropActors.Reset();
		PendingDropComps.Reset();
		if (bDropFloatingOriginals && FloatingDropDelay > 0.f && World->IsGameWorld())
		{
			// dropped later (TickPendingDrops); they still count toward the floor total
			for (const FFound& F : Floating)
			{
				if (F.Comp && F.Comp->GetStaticMesh())
				{
					PendingDropActors.Add(F.Actor);
					PendingDropComps.Add(F.Comp);
					++Dropped;
				}
			}
		}
		else if (bDropFloatingOriginals)
		{
			for (const FFound& F : Floating)
			{
				// Things floating at the start come down like the rain and are treated like it from then on:
				// not in the switch list, replaced in the same order as the rain.
				const bool bRep = true;
				if (DropFloatingOriginal(F.Actor, F.Comp, bRep))
				{
					if (bRep)
					{
						++Dropped;
					}
					else
					{
						++Kept;
					}
				}
			}
		}
		FloorTarget = bKeepFloorCount ? OriginalQueue.Num() + Dropped : 0;

		if (ShiftTargets.Num() > 0 && World->IsGameWorld())
		{
			ShiftTargets.Sort([](const AActor& A, const AActor& B) { return A.GetName() < B.GetName(); });
			TArray<UStaticMesh*> Pool;
			TArray<UStaticMesh*> Vivid;   // only the listed (brightly coloured) ones, if any are listed
			for (const FPosterModel& M : Models)
			{
				if (M.StaticMesh && !IsFloorExcluded(M.StaticMesh->GetName()))
				{
					Pool.AddUnique(M.StaticMesh);
					if (ShapeShiftTargetNames.Contains(M.StaticMesh->GetName()))
					{
						Vivid.AddUnique(M.StaticMesh);
					}
				}
			}
			if (ShapeShiftTargetNames.Num() > 0)
			{
				if (Vivid.Num() >= 2)
				{
					Pool = MoveTemp(Vivid);
				}
				else
				{
					UE_LOG(LogPosterRain, Warning, TEXT("%s: fewer than 2 of the 変身先の候補 are among the models; shape-shifters use every model."), *GetName());
				}
			}
			UE_LOG(LogPosterRain, Log, TEXT("PosterRain: shape-shifters change into %d models"), Pool.Num());
			FActorSpawnParameters P;
			P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const float Interval = FMath::Max(0.5f, ShapeShiftInterval);
			for (int32 k = 0; k < ShiftTargets.Num(); ++k)
			{
				AActor* Target = ShiftTargets[k];
				APosterRainShapeShifter* S = World->SpawnActor<APosterRainShapeShifter>(APosterRainShapeShifter::StaticClass(), Target->GetActorTransform(), P);
				if (!S)
				{
					continue;
				}
				S->StartShift(Target, Pool, Interval, Random.RandRange(1, MAX_int32 - 1), this);
				if (IsValid(S))
				{
					S->SetTimer(Interval * (k + 1) / ShiftTargets.Num());   // take turns instead of all changing at once
					ShapeShifters.Add(S);
				}
			}
		}
		FString ShiftList;
		for (const AActor* A : ShiftTargets)
		{
			ShiftList += (ShiftList.IsEmpty() ? TEXT("") : TEXT(", ")) + A->GetActorNameOrLabel();
		}
		UE_LOG(LogPosterRain, Display, TEXT("PosterRain: floor %d objects (+%d dropped from the air, keep %d, never replaced %d), shape-shifters [%s], grass %d."),
			OnFloor.Num(), Dropped, FloorTarget, Kept, ShiftList.IsEmpty() ? TEXT("none") : *ShiftList, GrassComps.Num());
		if (bKeepFloorCount || !bReplaceOriginalObjects)
		{
			return;
		}
		OriginalQueue.Reset();
	}
	if (!bReplaceOriginalObjects)
	{
		return;
	}

	TArray<AActor*> Found;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* Actor = *It;
		if (!IsValid(Actor) || Actor == Globe || Actor->IsHidden() || WalkObstacles.Contains(Actor))
		{
			continue;
		}
		const UStaticMeshComponent* Comp = Actor->GetStaticMeshComponent();
		const UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
		if (!Mesh)
		{
			continue;
		}
		const FString Name = Mesh->GetName();
		if (OriginalNamePrefixes.ContainsByPredicate([&Name](const FString& Prefix) { return !Prefix.IsEmpty() && Name.StartsWith(Prefix); })
			&& !IsFloorExcluded(Name) && IsReplaceable(Actor))
		{
			Found.Add(Actor);
		}
	}

	// Stable order first (actor iteration order is not guaranteed), then a seeded shuffle.
	Found.Sort([](const AActor& A, const AActor& B) { return A.GetName() < B.GetName(); });
	for (int32 i = Found.Num() - 1; i > 0; --i)
	{
		Found.Swap(i, Random.RandRange(0, i));
	}
	for (AActor* Actor : Found)
	{
		OriginalQueue.Add(Actor);
	}
	UE_LOG(LogPosterRain, Display, TEXT("PosterRain: %d original objects will be replaced over time."), OriginalQueue.Num());
}

EPosterRemoval APosterRainManager::ResolveRemovalStyle()
{
	if (RemovalStyle == EPosterRemoval::Random)
	{
		return Random.RandRange(0, 1) == 0 ? EPosterRemoval::WhiteFade : EPosterRemoval::Pop;
	}
	return RemovalStyle;
}

void APosterRainManager::RemoveNextOriginal()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	while (OriginalQueue.Num() > 0)
	{
		AActor* Target = OriginalQueue[0];
		OriginalQueue.RemoveAt(0);
		if (RemoveOriginal(Target))
		{
			return;
		}
	}
}

bool APosterRainManager::RemoveOriginal(AActor* Target)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || !IsValid(Target) || Target->IsHidden())
	{
		return false;
	}
	{
		const APosterRainItem* ItemDefaults = (ItemClass ? ItemClass.Get() : APosterRainItem::StaticClass())->GetDefaultObject<APosterRainItem>();
		FPosterVanishSetup Setup;
		Setup.Style = ResolveRemovalStyle();
		Setup.FadeMaterial = FadeMaterial;
		Setup.FadeSourceMaster = FadeSourceMaster;
		Setup.PopParticleMesh = PopParticleMesh;
		Setup.PopParticleCount = PopParticleCount;
		Setup.FloorZ = GroundZ;
		Setup.TimeScale = MotionTimeScale;
		Setup.Seed = Random.RandRange(1, MAX_int32 - 1);
		if (ItemDefaults)
		{
			Setup.FadeToWhiteParameter = ItemDefaults->FadeToWhiteParameter;
			Setup.FadeOpacityParameter = ItemDefaults->FadeOpacityParameter;
			Setup.FadeDuration = ItemDefaults->FadeDuration;
			Setup.PopDuration = ItemDefaults->PopDuration;
		}

		// Remember how it looked so RestartRain can bring it back (the real materials, not the soft copies):
		// its trembling ends here.
		for (int32 j = JiggleComps.Num() - 1; j >= 0; --j)
		{
			USoftBodyComponent* SB = JiggleComps[j];
			if (IsValid(SB) && SB->GetOwner() == Target)
			{
				SB->RestoreOriginalMaterials();
				SB->SetSoftBodyEnabled(false);
				SB->DestroyComponent();
				JiggleComps.RemoveAt(j);
				if (JiggleTimers.IsValidIndex(j))
				{
					JiggleTimers.RemoveAt(j);
				}
			}
		}
		if (USoftBodyComponent* SB = Target->FindComponentByClass<USoftBodyComponent>())
		{
			SB->RestoreOriginalMaterials();
		}
		FPosterOriginalRecord Record;
		Record.Actor = Target;
		if (USceneComponent* Root = Target->GetRootComponent())
		{
			const FPosterPushedOriginal* P = FindPushed(Target);
			Record.RootTransform = P ? P->Home : Root->GetComponentTransform();   // where it belongs, even if it was bumped
		}
		Pushed.RemoveAll([Target](const FPosterPushedOriginal& P) { return P.Actor.Get() == Target; });
		if (UMeshComponent* Mesh = Cast<UMeshComponent>(Target->GetRootComponent()))
		{
			for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
			{
				Record.Materials.Add(Mesh->GetMaterial(i));
			}
		}
		RemovedOriginals.Add(Record);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (APosterRainVanisher* Vanisher = World->SpawnActor<APosterRainVanisher>(APosterRainVanisher::StaticClass(), Target->GetActorTransform(), Params))
		{
			Vanisher->StartVanish(Target, Setup);
		}
		return true;
	}
}

void APosterRainManager::SetSpawnMode(EPosterSpawnMode NewMode)
{
	SpawnMode = NewMode;
	bManualSpawn = NewMode == EPosterSpawnMode::Manual;
	bEnterHeld = false;   // a hold that started in the other mode does not count
	ManualKeysHeld = 0;
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(SpawnTimer);
	Timers.ClearTimer(ManualRepeatTimer);
	PendingSizeScale = -1.f;
	if (SpawnMode == EPosterSpawnMode::Automatic)
	{
		const float Now = World->GetTimeSeconds();
		const float FirstDelay = FMath::Max(0.01f, PlayStartTime + StartDelay - Now);
		Timers.SetTimer(SpawnTimer, this, &APosterRainManager::AutoSpawnTick, FirstDelay, false);
	}
}

void APosterRainManager::AutoSpawnTick()
{
	bInAutoSpawn = true;
	SpawnBatch();
	bInAutoSpawn = false;
	ScheduleNextAutoSpawn();
}

void APosterRainManager::ScheduleNextAutoSpawn()
{
	UWorld* World = GetWorld();
	if (!World || SpawnMode != EPosterSpawnMode::Automatic)
	{
		return;
	}
	// Roll the next one's size now: a small one comes after the (shorter) small-item wait.
	// (With several per turn, the wait follows the first of them.) A size still waiting from a turned-away try is kept.
	if (PendingSizeScale <= 0.f)
	{
		PendingSizeScale = ResolveSizeScale(-1);
	}
	const float Wait = IsSmallSize(PendingSizeScale) ? SmallSpawnInterval : SpawnInterval;
	World->GetTimerManager().SetTimer(SpawnTimer, this, &APosterRainManager::AutoSpawnTick, FMath::Max(0.05f, Wait), false);
}

void APosterRainManager::ToggleSpawnMode()
{
	SetSpawnMode(SpawnMode == EPosterSpawnMode::Manual ? EPosterSpawnMode::Automatic : EPosterSpawnMode::Manual);
}

void APosterRainManager::OnManualPressed()
{
	if (SpawnMode != EPosterSpawnMode::Manual || !GetWorld())
	{
		return;
	}
	if (++ManualKeysHeld == 1)
	{
		ManualSpawnOne();   // one per press
		// Held down: after a moment they come out quickly one after another.
		GetWorldTimerManager().SetTimer(ManualRepeatTimer, this, &APosterRainManager::ManualSpawnOne,
			FMath::Max(0.03f, ManualRepeatInterval), true, FMath::Max(0.05f, ManualHoldDelay));
	}
}

void APosterRainManager::OnManualReleased()
{
	ManualKeysHeld = FMath::Max(0, ManualKeysHeld - 1);
	if (ManualKeysHeld == 0 && GetWorld())
	{
		GetWorldTimerManager().ClearTimer(ManualRepeatTimer);
	}
}

void APosterRainManager::ManualSpawnOne()
{
	SpawnOne(nullptr);
}

void APosterRainManager::OnEnterPressed()
{
	if (SpawnMode != EPosterSpawnMode::Manual)
	{
		return;
	}
	if (!bUseSizeSteps || SizeSteps.IsEmpty())
	{
		SpawnBatch();   // no sizes to choose from: spawn on press, as before
		return;
	}
	// The size is chosen by how long Enter is held; the object appears on release.
	bEnterHeld = true;
	EnterPressTime = GetWorld() ? (float)GetWorld()->GetRealTimeSeconds() : 0.f;
}

void APosterRainManager::OnEnterReleased()
{
	if (!bEnterHeld)
	{
		return;
	}
	bEnterHeld = false;
	if (SpawnMode != EPosterSpawnMode::Manual || !GetWorld())
	{
		return;
	}
	const float Held = (float)GetWorld()->GetRealTimeSeconds() - EnterPressTime;
	const int32 Step = PickSizeStep(Held);
	for (int32 n = 0; n < CountPerSpawn; ++n)
	{
		if (!SpawnOne(nullptr, Step))
		{
			break;
		}
	}
}

int32 APosterRainManager::PickSizeStep(float HoldSeconds) const
{
	int32 Step = 0;
	for (int32 i = 0; i < SizeSteps.Num(); ++i)
	{
		const float Need = HoldSecondsForStep.IsValidIndex(i) ? HoldSecondsForStep[i] : 0.5f * i;
		if (HoldSeconds >= Need)
		{
			Step = i;
		}
	}
	return Step;
}

bool APosterRainManager::IsFavoriteModel(const FPosterModel& Model) const
{
	const UObject* Asset = Model.SkeletalMesh ? static_cast<const UObject*>(Model.SkeletalMesh.Get()) : static_cast<const UObject*>(Model.StaticMesh.Get());
	return Asset && FavoriteMeshNames.Contains(Asset->GetName());
}

float APosterRainManager::ResolveSizeScale(int32 ForcedStep, float SmallShareOverride)
{
	if (!bUseSizeSteps || SizeSteps.IsEmpty())
	{
		return 0.f;   // 0 = the model's own Scale / AutoSizeRange, as before
	}
	const float Lo = FMath::Max(0.01f, FMath::Min(SizeMin, SizeMax));
	const float Hi = FMath::Max(Lo, FMath::Max(SizeMin, SizeMax));
	if (SizeSteps.IsValidIndex(ForcedStep))
	{
		return FMath::Clamp(SizeSteps[ForcedStep], Lo, Hi);   // Enter held: its step, kept inside the range
	}
	// On a log scale, bent so that SmallShare of the sizes fall in the smaller half (0.5 = even).
	const float Share = FMath::Clamp(SmallShareOverride >= 0.f ? SmallShareOverride : SmallShare, 0.05f, 0.95f);
	const float P = FMath::Loge(0.5f) / FMath::Loge(Share);
	const float U = FMath::Pow(Random.FRand(), P);
	return FMath::Exp(FMath::Lerp(FMath::Loge(Lo), FMath::Loge(Hi), U));
}

bool APosterRainManager::IsSmallSize(float SizeScale) const
{
	if (SizeScale <= 0.f)
	{
		return false;
	}
	const float Lo = FMath::Max(0.01f, FMath::Min(SizeMin, SizeMax));
	const float Hi = FMath::Max(Lo, FMath::Max(SizeMin, SizeMax));
	return SizeScale < FMath::Sqrt(Lo * Hi);   // the smaller half of the range (on the same log scale)
}

ESoftBodyPreset APosterRainManager::ResolveSoftPreset(const FPosterModel& Model) const
{
	if (Model.bOverrideSoftPreset)
	{
		return Model.SoftPreset;
	}
	const FString Name = Model.SkeletalMesh ? Model.SkeletalMesh->GetName() : (Model.StaticMesh ? Model.StaticMesh->GetName() : FString());
	for (const FPosterSoftPresetRule& Rule : SoftPresetRules)
	{
		if (!Rule.Prefix.IsEmpty() && Name.StartsWith(Rule.Prefix))
		{
			return Rule.Preset;
		}
	}
	return DefaultSoftPreset;
}

void APosterRainManager::BuildColliders()
{
	for (UPrimitiveComponent* C : Colliders)
	{
		if (IsValid(C))
		{
			C->DestroyComponent();
		}
	}
	Colliders.Reset();
	if (!bPhysicsBounce)
	{
		return;
	}

	auto Finalize = [this](UPrimitiveComponent* C)
	{
		C->SetMobility(EComponentMobility::Movable);
		C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		C->SetCollisionObjectType(ECC_WorldDynamic);
		C->SetCollisionResponseToAllChannels(ECR_Block);
		C->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
		C->SetHiddenInGame(true);
		C->SetVisibility(false);
		C->RegisterComponent();
		Colliders.Add(C);
	};

	// Floor and walls follow the walk area (its position, size and rotation); the floor's top is at GroundZ.
	const FVector E = WalkArea->GetScaledBoxExtent();
	const FQuat Q = WalkArea->GetComponentQuat();
	const FVector C0 = WalkArea->GetComponentLocation();
	const float Thick = 50.f;
	auto AddBox = [&](const TCHAR* Name, const FVector& LocalCenter, const FVector& Extent)
	{
		UBoxComponent* B = NewObject<UBoxComponent>(this, FName(Name));
		B->SetBoxExtent(Extent, false);
		B->SetWorldLocationAndRotation(FVector(C0.X, C0.Y, GroundZ) + Q.RotateVector(LocalCenter), Q);
		Finalize(B);
	};
	if (bInvisibleFloor)
	{
		// 1 cm above the visible floor so soft-body bulges do not cut into it.
		AddBox(TEXT("RainFloor"), FVector(0.f, 0.f, 1.f - Thick), FVector(E.X + Thick, E.Y + Thick, Thick));
	}
	if (bInvisibleWalls)
	{
		const float H = 0.5f * FMath::Max(10.f, InvisibleWallHeight);
		const float W = 10.f;
		AddBox(TEXT("RainWallXP"), FVector(E.X + W, 0.f, H), FVector(W, E.Y + 2.f * W, H));
		AddBox(TEXT("RainWallXN"), FVector(-E.X - W, 0.f, H), FVector(W, E.Y + 2.f * W, H));
		AddBox(TEXT("RainWallYP"), FVector(0.f, E.Y + W, H), FVector(E.X + 2.f * W, W, H));
		AddBox(TEXT("RainWallYN"), FVector(0.f, -E.Y - W, H), FVector(E.X + 2.f * W, W, H));
	}
	if (bGlobeCollider && IsValid(Globe))
	{
		FVector Origin;
		FVector Extent;
		Globe->GetActorBounds(false, Origin, Extent, true);
		USphereComponent* S = NewObject<USphereComponent>(this, TEXT("RainGlobeCollider"));
		S->SetSphereRadius(FMath::Max(1.f, (float)Extent.GetMin() * 0.97f), false);
		S->SetWorldLocation(Origin);
		Finalize(S);
	}
}

void APosterRainManager::CollectSpawnPoints()
{
	ActiveSpawnPoints.Reset();
	if (!bUseSpawnPoints || !GetWorld())
	{
		return;
	}
	if (SpawnPoints.Num() > 0)
	{
		for (APosterRainSpawnPoint* P : SpawnPoints)
		{
			if (IsValid(P) && P->Weight > 0.f)
			{
				ActiveSpawnPoints.Add(P);
			}
		}
	}
	else
	{
		for (TActorIterator<APosterRainSpawnPoint> It(GetWorld()); It; ++It)
		{
			if (IsValid(*It) && It->Weight > 0.f)
			{
				ActiveSpawnPoints.Add(*It);
			}
		}
	}
	ActiveSpawnPoints.Sort([](const APosterRainSpawnPoint& A, const APosterRainSpawnPoint& B) { return A.GetName() < B.GetName(); });
	UE_LOG(LogPosterRain, Display, TEXT("PosterRain: %d spawn block(s) in use."), ActiveSpawnPoints.Num());
}

void APosterRainManager::OnTogglePressed()
{
	ToggleSpawnMode();
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Cyan,
			SpawnMode == EPosterSpawnMode::Automatic ? TEXT("PosterRain: Automatic") : TEXT("PosterRain: Manual (Enter / Right mouse)"));
	}
#endif
}

void APosterRainManager::OnSpawnBouncePressed() { SpawnWithMotion(EPosterMotion::Bounce); }
void APosterRainManager::OnSpawnWalkPressed() { SpawnWithMotion(EPosterMotion::Walk); }
void APosterRainManager::OnSpawnFlutterPressed() { SpawnWithMotion(EPosterMotion::Flutter); }

EPosterMotion APosterRainManager::ChooseMotion(const FPosterModel& Model, bool bSmall)
{
	float W[3] = {
		Model.bAllowBounce ? FMath::Max(0.f, BounceWeight) : 0.f,
		Model.bAllowWalk ? FMath::Max(0.f, WalkWeight) : 0.f,
		Model.bAllowFlutter ? FMath::Max(0.f, FlutterWeight) : 0.f };
	float Sum = W[0] + W[1] + W[2];
	if (Sum <= KINDA_SMALL_NUMBER)
	{
		// Every weight is 0: pick evenly among the motions this model allows.
		W[0] = Model.bAllowBounce ? 1.f : 0.f;
		W[1] = Model.bAllowWalk ? 1.f : 0.f;
		W[2] = Model.bAllowFlutter ? 1.f : 0.f;
		Sum = W[0] + W[1] + W[2];
		if (Sum <= KINDA_SMALL_NUMBER)
		{
			return EPosterMotion::Bounce;
		}
	}
	// About FeatherShare of what falls (FeatherShareSmall of the small ones) flutters and dances in the air first;
	// the rest bounce or walk. Small and big are counted apart so each keeps its own share.
	int32& Picks = bSmall ? SmallMotionPicks : MotionPicks;
	int32& Feathers = bSmall ? SmallFeatherPicks : FeatherPicks;
	const float Share = FMath::Clamp(bSmall ? FeatherShareSmall : FeatherShare, 0.f, 1.f);
	const int32 N = ++Picks;
	if (Model.bAllowFlutter && FMath::FloorToInt(Share * N + 1.e-3f) > Feathers)
	{
		++Feathers;
		return EPosterMotion::Flutter;
	}
	if (W[0] + W[1] > KINDA_SMALL_NUMBER)
	{
		return Random.FRand() * (W[0] + W[1]) < W[0] ? EPosterMotion::Bounce : EPosterMotion::Walk;
	}
	return Model.bAllowFlutter ? EPosterMotion::Flutter : EPosterMotion::Bounce;
}

bool APosterRainManager::IsInsideWalkArea(const FVector& WorldPoint, float Inset) const
{
	const FTransform T(WalkArea->GetComponentQuat(), WalkArea->GetComponentLocation());
	const FVector Local = T.InverseTransformPosition(WorldPoint);
	const FVector E = WalkArea->GetScaledBoxExtent();
	return FMath::Abs(Local.X) <= E.X - Inset && FMath::Abs(Local.Y) <= E.Y - Inset;
}

bool APosterRainManager::IsVisibleFromCamera(const FVector& WorldPoint) const
{
	if (!bHasCameraView)
	{
		return true;
	}
	const FVector Local = CameraRotation.UnrotateVector(WorldPoint - CameraLocation);
	if (Local.X < 10.0)
	{
		return false;
	}
	const float NX = (float)(Local.Y / (Local.X * CameraTanHalfH));
	const float NY = (float)(Local.Z / (Local.X * CameraTanHalfV));
	const float Limit = FMath::Max(0.05f, 1.f - 2.f * CameraViewMargin);
	return FMath::Abs(NX) <= Limit && FMath::Abs(NY) <= Limit;
}

bool APosterRainManager::PickSpawnPoint(float ItemRadius, FVector& OutPoint)
{
	ActiveSpawnPoints.RemoveAll([](const TObjectPtr<APosterRainSpawnPoint>& P) { return !IsValid(P.Get()); });
	if (bUseSpawnPoints && ActiveSpawnPoints.Num() > 0)
	{
		float Sum = 0.f;
		for (const APosterRainSpawnPoint* P : ActiveSpawnPoints)
		{
			Sum += FMath::Max(0.f, P->Weight);
		}
		float R = Random.FRand() * Sum;
		const APosterRainSpawnPoint* Chosen = ActiveSpawnPoints.Last();
		for (const APosterRainSpawnPoint* P : ActiveSpawnPoints)
		{
			R -= FMath::Max(0.f, P->Weight);
			if (R <= 0.f)
			{
				Chosen = P;
				break;
			}
		}
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Dist = FMath::Sqrt(Random.FRand()) * FMath::Max(0.f, Chosen->Jitter);
		OutPoint = Chosen->GetActorLocation() + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f);
		OutPoint.Z = FMath::Max(OutPoint.Z, (double)GroundZ + 1.0);
		return true;
	}

	const FVector E = SpawnArea->GetUnscaledBoxExtent();
	const FTransform& T = SpawnArea->GetComponentTransform();
	FVector First = T.GetLocation();

	for (int32 Try = 0; Try < 32; ++Try)
	{
		const FVector Local(Random.FRandRange(-E.X, E.X), Random.FRandRange(-E.Y, E.Y), Random.FRandRange(-E.Z, E.Z));
		FVector P = T.TransformPosition(Local);
		P.Z = FMath::Max(P.Z, (double)GroundZ + 1.0);
		if (Try == 0)
		{
			First = P;
		}

		const FVector Landing(P.X, P.Y, GroundZ + ItemRadius);
		if (!IsInsideWalkArea(Landing, ItemRadius))
		{
			continue;
		}
		bool bBlocked = false;
		for (const FVector& O : ObstacleCircles)
		{
			if (FVector2D::Distance(FVector2D(P.X, P.Y), FVector2D(O.X, O.Y)) < O.Z + ItemRadius)
			{
				bBlocked = true;
				break;
			}
		}
		if (bBlocked)
		{
			continue;
		}
		if (bSpawnOnlyInCameraView && !IsVisibleFromCamera(Landing))
		{
			continue;
		}
		OutPoint = P;
		return true;
	}

	// No candidate passed: use the first one; the item clamps itself into the walk area and out of obstacles.
	OutPoint = First;
	return false;
}

APosterRainItem* APosterRainManager::SpawnOne(const EPosterMotion* ForcedMotion, int32 ForcedSizeStep)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return nullptr;
	}
	ActiveItems.RemoveAll([](const TObjectPtr<APosterRainItem>& I) { return !IsValid(I.Get()); });
	if (ActiveItems.Num() >= MaxActiveItems)
	{
		return nullptr;
	}

	// Never two of the same model on screen at once; it may come again once the other one is gone.
	TSet<const UObject*> InScene;
	if (bUniqueModels)
	{
		GatherSceneMeshes(InScene);
	}
	TArray<int32> ValidModels;
	for (int32 i = 0; i < Models.Num(); ++i)
	{
		const UObject* Asset = Models[i].SkeletalMesh ? static_cast<const UObject*>(Models[i].SkeletalMesh.Get()) : static_cast<const UObject*>(Models[i].StaticMesh.Get());
		if (Asset && !InScene.Contains(Asset))
		{
			ValidModels.Add(i);
		}
	}
	if (ValidModels.IsEmpty())
	{
		if (!bUniqueModels || FreeOneModel())
		{
			return nullptr;   // every model is on screen: one is on its way out, the next turn can use it
		}
		// Nothing can leave (they are all kept): a repeat is better than stopping the rain.
		for (int32 i = 0; i < Models.Num(); ++i)
		{
			if (Models[i].SkeletalMesh || Models[i].StaticMesh)
			{
				ValidModels.Add(i);
			}
		}
		if (ValidModels.IsEmpty())
		{
			return nullptr;
		}
	}

	UClass* SpawnClass = ItemClass ? ItemClass.Get() : APosterRainItem::StaticClass();
	const FTransform WalkT(WalkArea->GetComponentQuat(), WalkArea->GetComponentLocation());
	const FVector WalkE = WalkArea->GetScaledBoxExtent();
	const float EstimatedRadius = 0.5f * FMath::Max(1.f, (float)FMath::Max(AutoSizeRange.X, AutoSizeRange.Y));

	// The favourite (e.g. Geidaikun) comes up FavoriteChance of the time while it can (one on screen at a time);
	// otherwise one of the rest, evenly.
	TArray<int32> FavIdx, RestIdx;
	for (const int32 i : ValidModels)
	{
		(IsFavoriteModel(Models[i]) ? FavIdx : RestIdx).Add(i);
	}
	const bool bFavorite = !FavIdx.IsEmpty() && (RestIdx.IsEmpty() || Random.FRand() < FMath::Clamp(FavoriteChance, 0.f, 1.f));
	const TArray<int32>& Pool = bFavorite ? FavIdx : RestIdx;
	const FPosterModel& Model = Models[Pool[Random.RandRange(0, Pool.Num() - 1)]];
	float SizeScale;
	const bool bTakePending = bInAutoSpawn && ForcedSizeStep < 0 && !ForcedMotion && PendingSizeScale > 0.f;
	const float TakenPending = PendingSizeScale;
	if (bTakePending)
	{
		SizeScale = PendingSizeScale;   // rolled ahead by the automatic timer
		PendingSizeScale = -1.f;
	}
	else
	{
		SizeScale = ResolveSizeScale(ForcedSizeStep);
	}
	if (bFavorite && ForcedSizeStep < 0)
	{
		SizeScale = ResolveSizeScale(-1, 1.f - FMath::Clamp(FavoriteLargeShare, 0.05f, 0.95f));   // mostly the bigger half
		UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: favourite %s falls (size %.2f)"), Model.StaticMesh ? *Model.StaticMesh->GetName() : TEXT("?"), SizeScale);
	}
	const bool bSmallItem = IsSmallSize(SizeScale);
	// (kept so a spawn that is turned away below does not count toward the flutter shares)
	const int32 SavedPicks[4] = { MotionPicks, FeatherPicks, SmallMotionPicks, SmallFeatherPicks };
	const EPosterMotion ChosenMotion = ForcedMotion ? *ForcedMotion : ChooseMotion(Model, bSmallItem);
	// Flutter items drift sideways while falling; keep the whole drift inside the floor and the frame.
	float CheckRadius = EstimatedRadius;
	if (SizeScale > 0.f)
	{
		const FBoxSphereBounds B = Model.SkeletalMesh ? Model.SkeletalMesh->GetBounds() : Model.StaticMesh->GetBounds();   // same priority as InitializeItem
		CheckRadius = FMath::Max(5.f, (float)FMath::Max(B.BoxExtent.X, B.BoxExtent.Y) * SizeScale * (Model.Scale > 0.f ? Model.Scale : 1.f));
	}
	if (ChosenMotion == EPosterMotion::Flutter)
	{
		if (const APosterRainItem* ItemDefaults = SpawnClass->GetDefaultObject<APosterRainItem>())
		{
			CheckRadius += ItemDefaults->FlutterAmplitude * 1.3f;
		}
	}
	FVector SpawnPoint;
	PickSpawnPoint(CheckRadius, SpawnPoint);
	const bool bFromBlock = bUseSpawnPoints && ActiveSpawnPoints.Num() > 0;   // PickSpawnPoint drops blocks that are gone
	TWeakObjectPtr<AActor> Victim;
	FVector Aim = FVector::ZeroVector;
	const bool bAimMode = bAimAtVanishingSpots && bKeepFloorCount && FloorTarget > 0 && DefaultSpots.Num() > 0;
	const bool bAim = bAimMode && PickAimSpot(Victim, Aim);
	if (bAimMode && !bAim)
	{
		// Every object on the floor already has something falling onto it; wait for the next turn.
		MotionPicks = SavedPicks[0];
		FeatherPicks = SavedPicks[1];
		SmallMotionPicks = SavedPicks[2];
		SmallFeatherPicks = SavedPicks[3];
		if (bTakePending)
		{
			PendingSizeScale = TakenPending;   // the same one is tried next turn (its short/long wait already passed)
		}
		return nullptr;
	}
	if (bAim && !bFromBlock)
	{
		SpawnPoint.X = Aim.X;
		SpawnPoint.Y = Aim.Y;
	}
	// From a spawn block, it is thrown in an arc onto the spot instead of dropping straight onto it.
	const FVector LaunchTo(Aim.X, Aim.Y, GroundZ);
	APosterRainItem* Item = SpawnItem(Model, ChosenMotion, SpawnPoint, SizeScale, nullptr, bAim, bAim && bFromBlock ? &LaunchTo : nullptr);
	if (Item && bAim)
	{
		Spots.Add(Item, Aim);
		if (Victim.IsValid())
		{
			Claims.Add(Item, Victim);
		}
	}
	return Item;
}

TSet<AActor*> APosterRainManager::PurgeClaims()
{
	// Forget claims of items that are gone or already down; return who is still spoken for.
	TSet<AActor*> Claimed;
	for (auto It = Claims.CreateIterator(); It; ++It)
	{
		APosterRainItem* I = It.Key().Get();
		AActor* V = It.Value().Get();
		if (!IsValid(I) || I->IsRemoving() || LandedQueue.Contains(I) || !IsValid(V) || V->IsHidden())
		{
			It.RemoveCurrent();
			continue;
		}
		if (const APosterRainItem* VI = Cast<APosterRainItem>(V))
		{
			if (VI->IsRemoving())
			{
				It.RemoveCurrent();
				continue;
			}
		}
		Claimed.Add(V);
	}
	for (auto It = Spots.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
	return Claimed;
}

bool APosterRainManager::FreeOneModel()
{
	// Something already popping frees its model soon: wait for it.
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	if (TActorIterator<APosterRainVanisher>(World))
	{
		return true;
	}
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		if (IsValid(P.Get()) && P->IsRemoving())
		{
			return true;
		}
	}
	// Otherwise the oldest one on the floor that nothing is falling onto leaves early (the next arrival fills its place).
	TSet<const UObject*> ModelAssets;
	for (const FPosterModel& M : Models)
	{
		ModelAssets.Add(M.SkeletalMesh ? static_cast<const UObject*>(M.SkeletalMesh.Get()) : static_cast<const UObject*>(M.StaticMesh.Get()));
	}
	const TSet<AActor*> Claimed = PurgeClaims();
	LandedQueue.RemoveAll([](const TObjectPtr<APosterRainItem>& I) { return !IsValid(I.Get()) || I->IsRemoving(); });
	OriginalQueue.RemoveAll([](const TObjectPtr<AActor>& A) { return !IsValid(A.Get()) || A->IsHidden(); });
	AActor* PickOriginal = nullptr;
	for (AActor* A : OriginalQueue)
	{
		const AStaticMeshActor* S = Cast<AStaticMeshActor>(A);
		const UStaticMeshComponent* SC = S ? S->GetStaticMeshComponent() : nullptr;
		if (!Claimed.Contains(A) && SC && ModelAssets.Contains(SC->GetStaticMesh()))
		{
			PickOriginal = A;
			break;
		}
	}
	if (PickOriginal)
	{
		OriginalQueue.Remove(PickOriginal);
		return RemoveOriginal(PickOriginal);
	}
	APosterRainItem* PickItem = nullptr;
	for (APosterRainItem* I : LandedQueue)
	{
		if (!Claimed.Contains(I) && ModelAssets.Contains(I->GetVisualAsset()))
		{
			PickItem = I;
			break;
		}
	}
	if (PickItem)
	{
		LandedQueue.Remove(PickItem);
		PickItem->BeginRemoval(ResolveRemovalStyle());
		return true;
	}
	return false;
}

bool APosterRainManager::PickAimSpot(TWeakObjectPtr<AActor>& OutVictim, FVector& OutSpot)
{
	const TSet<AActor*> Claimed = PurgeClaims();
	LandedQueue.RemoveAll([](const TObjectPtr<APosterRainItem>& I) { return !IsValid(I.Get()) || I->IsRemoving(); });
	OriginalQueue.RemoveAll([](const TObjectPtr<AActor>& A) { return !IsValid(A.Get()) || A->IsHidden(); });

	// Things already falling that will add to the floor without taking anyone's place.
	int32 Adding = 0;
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		APosterRainItem* I = P.Get();
		if (IsValid(I) && !I->IsRemoving() && !LandedQueue.Contains(I) && !Claims.Contains(I) && !KeptItems.Contains(I))
		{
			++Adding;
		}
	}
	// Something went missing (fell out of the world): fill the emptiest of the poster's places, with no one popping.
	if (OriginalQueue.Num() + LandedQueue.Num() + Adding < FloorTarget)
	{
		float BestD = -1.f;
		for (const FVector& D : DefaultSpots)
		{
			float Nearest = MAX_flt;
			for (const auto& Pair : Spots)
			{
				const AActor* A = Pair.Key.Get();
				if (!IsValid(A) || A->IsHidden())
				{
					continue;
				}
				if (const APosterRainItem* I = Cast<APosterRainItem>(A))
				{
					if (I->IsRemoving())
					{
						continue;
					}
				}
				// (things walk about: measure from where each one stands now)
				FVector2D At(Pair.Value.X, Pair.Value.Y);
				if (const APosterRainItem* I = Cast<APosterRainItem>(A))
				{
					if (I->HasLanded())
					{
						const FVector F = I->GetFootCenter();
						At = FVector2D(F.X, F.Y);
					}
				}
				else if (const FPosterPushedOriginal* PO = FindPushed(A))
				{
					At = PO->HomeXY + PO->Wander + PO->Offset;
				}
				Nearest = FMath::Min(Nearest, (float)FVector2D::DistSquared(At, FVector2D(D.X, D.Y)));
			}
			for (const FPosterPushedOriginal& PO : Pushed)
			{
				const AActor* A = PO.Actor.Get();
				if (IsValid(A) && !A->IsHidden() && !Spots.Contains(A))
				{
					Nearest = FMath::Min(Nearest, (float)FVector2D::DistSquared(PO.HomeXY + PO.Wander + PO.Offset, FVector2D(D.X, D.Y)));
				}
			}
			if (Nearest > BestD)
			{
				BestD = Nearest;
				OutSpot = D;
			}
		}
		if (BestD >= 0.f)
		{
			OutVictim = nullptr;
			return true;
		}
	}
	// The next one to go: the poster's own objects first, then the oldest arrivals.
	auto TryPick = [&](AActor* A) -> bool
	{
		if (!IsValid(A) || A->IsHidden() || Claimed.Contains(A))
		{
			return false;
		}
		if (const APosterRainItem* I = Cast<APosterRainItem>(A))
		{
			if (I->IsRemoving())
			{
				return false;
			}
		}
		const FVector* S = Spots.Find(A);
		APosterRainItem* Walker = Cast<APosterRainItem>(A);
		if (!S && !Walker)
		{
			return false;
		}
		OutVictim = A;
		OutSpot = S ? *S : FVector::ZeroVector;
		if (const FPosterPushedOriginal* PO = (S && !Walker) ? FindPushed(A) : nullptr)
		{
			// The poster's own objects stroll too: aim at where it stands now (it waits there while claimed).
			OutSpot = FVector(PO->HomeXY.X + PO->Wander.X, PO->HomeXY.Y + PO->Wander.Y, S->Z);
			Spots.Add(A, OutSpot);
		}
		if (Walker)
		{
			// Things walk about: aim at where it stands now, and have it wait there for the arrival.
			const FVector F = Walker->GetFootCenter();
			OutSpot = FVector(F.X, F.Y, GroundZ);
			Spots.Add(A, OutSpot);
			Walker->HoldStill();
		}
		return true;
	};
	for (AActor* A : OriginalQueue)
	{
		if (TryPick(A))
		{
			return true;
		}
	}
	for (APosterRainItem* I : LandedQueue)
	{
		if (TryPick(I))
		{
			return true;
		}
	}
	// Everything on the floor is already spoken for.
	return false;
}

void APosterRainManager::RemoveOccupant(AActor* Occupant)
{
	if (!IsValid(Occupant))
	{
		return;
	}
	if (APosterRainItem* I = Cast<APosterRainItem>(Occupant))
	{
		if (!I->IsRemoving())
		{
			LandedQueue.Remove(I);
			I->BeginRemoval(ResolveRemovalStyle());
		}
		return;
	}
	if (OriginalQueue.Contains(Occupant))
	{
		OriginalQueue.Remove(Occupant);
		RemoveOriginal(Occupant);
	}
}

APosterRainItem* APosterRainManager::SpawnItem(const FPosterModel& Model, EPosterMotion ChosenMotion, const FVector& SpawnPoint, float SizeScale, const float* InitialYaw, bool bAimLanding, const FVector* LaunchTarget)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	UClass* SpawnClass = ItemClass ? ItemClass.Get() : APosterRainItem::StaticClass();
	const FTransform WalkT(WalkArea->GetComponentQuat(), WalkArea->GetComponentLocation());
	const FVector WalkE = WalkArea->GetScaledBoxExtent();
	const int32 ItemSeed = Random.RandRange(1, MAX_int32 - 1);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APosterRainItem* Item = World->SpawnActor<APosterRainItem>(SpawnClass, SpawnPoint, FRotator::ZeroRotator, Params);
	if (!IsValid(Item))
	{
		return nullptr;
	}

	FPosterItemSetup Setup;
	Setup.Model = Model;
	Setup.Motion = ChosenMotion;
	if (ChosenMotion == EPosterMotion::Flutter)
	{
		const float A = FMath::Max(0.f, (float)FMath::Min(FeatherSeconds.X, FeatherSeconds.Y));
		const float B = FMath::Max(0.f, (float)FMath::Max(FeatherSeconds.X, FeatherSeconds.Y));
		Setup.FeatherSeconds = Random.FRandRange(A, B);
		UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: feather (size %.2f) big %d/%d small %d/%d (dances %.1f s)"), SizeScale,
			FeatherPicks, MotionPicks, SmallFeatherPicks, SmallMotionPicks, Setup.FeatherSeconds);
	}
	Setup.FloorZ = GroundZ;
	Setup.AutoSizeRange = AutoSizeRange;
	Setup.WalkTransform = WalkT;
	Setup.WalkExtent = FVector2D(WalkE.X, WalkE.Y);
	Setup.Obstacles = ObstacleCircles;
	Setup.Seed = ItemSeed;
	Setup.TimeScale = MotionTimeScale;
	Setup.FadeMaterial = FadeMaterial;
	Setup.FadeSourceMaster = FadeSourceMaster;
	Setup.PopParticleMesh = PopParticleMesh;
	Setup.PopParticleCount = PopParticleCount;
	Setup.SizeScale = SizeScale;
	Setup.bPhysicsBounce = bPhysicsBounce;
	Setup.AirDrag = AirDrag;
	Setup.SoftBodyClass = SoftBodyClass;
	Setup.SoftPreset = Model.bOverrideSoftPreset ? Model.SoftPreset : BalanceSoftPreset(ResolveSoftPreset(Model));
	const float Strength = SoftStrength(Setup.SoftPreset);
	Setup.SoftIntensity = SoftIntensityForOthers * FallingWobble * Strength;
	Setup.PhysicsSoftIntensity = FallingWobble * Strength;
	if (const FPosterSoftTune* Tune = SoftTuneFor(Setup.SoftPreset))
	{
		Setup.SoftSpeed = Tune->Speed;
		Setup.SoftDuration = Tune->Duration;
		Setup.SoftStrength = FMath::Max(0.f, Tune->Strength);
	}
	Setup.bWalkAfterLanding = bWalkAfterLanding;
	Setup.bTumble = ChosenMotion == EPosterMotion::Flutter ? bSpinFlutter : bSpinWalkers;
	Setup.TumbleSeconds = SpinSecondsPerTurn;
	Setup.TumbleTilt = SpinTiltDegrees;
	Setup.TravelShare = TravelShare;
	Setup.WanderRadius = WanderRadius;
	Setup.TravelSpots = DefaultSpots;
	Setup.CollisionFit = PhysicsCollisionFit;
	if (InitialYaw)
	{
		Setup.bHasInitialYaw = true;
		Setup.InitialYaw = *InitialYaw;
	}
	Setup.bAimLanding = bAimLanding;
	if (LaunchTarget)
	{
		Setup.bLaunch = true;
		Setup.LaunchTarget = *LaunchTarget;
		if (IsValid(Globe))
		{
			FVector Origin;
			FVector Extent;
			Globe->GetActorBounds(false, Origin, Extent, true);
			Setup.LaunchAvoidCenter = Origin;
			Setup.LaunchAvoidRadius = (float)Extent.GetMin();
		}
	}

	Item->OnLanded.AddUObject(this, &APosterRainManager::HandleLanding);
	Item->SetSpaceManager(this);
	if (!Item->InitializeItem(Setup))
	{
		return nullptr;
	}
	ActiveItems.Add(Item);
	return Item;
}

void APosterRainManager::SpawnBatch()
{
	for (int32 n = 0; n < CountPerSpawn; ++n)
	{
		if (!SpawnOne(nullptr))
		{
			break;
		}
	}
}

void APosterRainManager::SpawnWithMotion(EPosterMotion InMotion)
{
	SpawnOne(&InMotion);
}

void APosterRainManager::HandleLanding(APosterRainItem* Item)
{
	if (IsValid(Item) && !Item->IsRemoving() && !KeptItems.Contains(Item))
	{
		LandedQueue.AddUnique(Item);
		TWeakObjectPtr<AActor> Victim;
		if (Claims.RemoveAndCopyValue(Item, Victim) && Victim.IsValid())
		{
			RemoveOccupant(Victim.Get());   // it lands where that one stood; that one pops
		}
	}
	if (IsValid(Item))
	{
		ShakeNear(Item->GetActorLocation(), 1.f);
	}
	// One new arrival takes the place of one of the objects the poster started with
	// (a switched-off floater that came down is not a new arrival).
	if (bReplaceOriginalObjects && !bKeepFloorCount && !KeptItems.Contains(Item))
	{
		for (int32 i = 0; i < OriginalRemovalsPerLanding; ++i)
		{
			RemoveNextOriginal();
		}
	}
	EnforceGroundLimit();
}

void APosterRainManager::EnforceGroundLimit()
{
	LandedQueue.RemoveAll([](const TObjectPtr<APosterRainItem>& I) { return !IsValid(I.Get()) || I->IsRemoving(); });
	if (bKeepFloorCount)
	{
		// The floor keeps the number it started with: the oldest goes first (the poster's own objects, then the oldest arrivals).
		// With nothing replaceable (switches all off) each arrival pops the one before it, so the floor never fills up.
		const int32 Target = FMath::Max(FloorTarget, 1);
		OriginalQueue.RemoveAll([](const TObjectPtr<AActor>& A) { return !IsValid(A.Get()) || A->IsHidden(); });
		if (OriginalQueue.Num() + LandedQueue.Num() <= Target)
		{
			return;
		}
		// Too many: the oldest that nothing is falling onto goes first (the poster's own objects, then the oldest arrivals).
		const TSet<AActor*> Claimed = PurgeClaims();
		int32 Guard = 1000;
		while (OriginalQueue.Num() + LandedQueue.Num() > Target && Guard-- > 0)
		{
			AActor* Pick = nullptr;
			for (AActor* A : OriginalQueue)
			{
				if (!Claimed.Contains(A))
				{
					Pick = A;
					break;
				}
			}
			if (!Pick)
			{
				for (APosterRainItem* I : LandedQueue)
				{
					if (!Claimed.Contains(I))
					{
						Pick = I;
						break;
					}
				}
			}
			if (!Pick)
			{
				Pick = OriginalQueue.Num() > 0 ? OriginalQueue[0].Get() : static_cast<AActor*>(LandedQueue[0].Get());
			}
			if (APosterRainItem* I = Cast<APosterRainItem>(Pick))
			{
				LandedQueue.Remove(I);
				if (IsValid(I) && !I->IsRemoving())
				{
					I->BeginRemoval(ResolveRemovalStyle());
				}
			}
			else
			{
				OriginalQueue.Remove(Pick);
				RemoveOriginal(Pick);
			}
		}
		return;
	}
	while (LandedQueue.Num() > FMath::Max(0, MaxGroundItems))
	{
		APosterRainItem* Oldest = LandedQueue[0];
		LandedQueue.RemoveAt(0);
		if (IsValid(Oldest))
		{
			Oldest->BeginRemoval(ResolveRemovalStyle());
		}
	}
}

void APosterRainManager::ClearSpawnedItems()
{
	for (APosterRainItem* Item : ActiveItems)
	{
		if (IsValid(Item))
		{
			Item->Destroy();   // EndPlay also removes its physics body
		}
	}
	ActiveItems.Reset();
	LandedQueue.Reset();
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<APosterRainBurst> It(World); It; ++It)
		{
			It->Destroy();
		}
		// Bodies of removed items that are still fading out.
		for (TActorIterator<APosterRainVanisher> It(World); It; ++It)
		{
			if (IsValid(It->GetTarget()) && It->GetTarget()->IsA<ASoftBodyActor>())
			{
				It->Finish(false);
			}
		}
	}
}

void APosterRainManager::RestartRain()
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld())
	{
		return;
	}
	ClearSpawnedItems();
	ReleaseFloorEffects();
	// Bring back the objects the poster started with.
	for (TActorIterator<APosterRainVanisher> It(World); It; ++It)
	{
		It->Finish(true);
	}
	for (const FPosterOriginalRecord& Rec : RemovedOriginals)
	{
		AActor* A = Rec.Actor.Get();
		if (!IsValid(A))
		{
			continue;
		}
		if (USceneComponent* Root = A->GetRootComponent())
		{
			Root->SetWorldTransform(Rec.RootTransform);
		}
		if (UMeshComponent* Mesh = Cast<UMeshComponent>(A->GetRootComponent()))
		{
			for (int32 i = 0; i < Rec.Materials.Num(); ++i)
			{
				Mesh->SetMaterial(i, Rec.Materials[i]);
			}
		}
		A->SetActorHiddenInGame(false);
		A->SetActorEnableCollision(true);
	}
	RemovedOriginals.Reset();
	if (bUseFixedSeed)
	{
		Random.Initialize(RandomSeed);
	}
	PlayStartTime = World->GetTimeSeconds();
	JiggleRandom.Initialize(bUseFixedSeed ? RandomSeed * 7 + 3 : FMath::Rand());
	GlobeAngleDeg = 0.0;
	if (bGlobeReady && IsValid(Globe))
	{
		Globe->SetActorTransform(GlobeStartTransform, false, nullptr, ETeleportType::TeleportPhysics);
	}
	CollectOriginals();
	SetSpawnMode(SpawnMode);
}

const FPosterSoftTune* APosterRainManager::SoftTuneFor(ESoftBodyPreset Preset) const
{
	switch (Preset)
	{
	case ESoftBodyPreset::Jelly:        return &JellyTune;
	case ESoftBodyPreset::WaterBalloon: return &WaterBalloonTune;
	case ESoftBodyPreset::Rubber:       return &RubberTune;
	default:                            return nullptr;
	}
}

float APosterRainManager::SoftStrength(ESoftBodyPreset Preset) const
{
	const FPosterSoftTune* Tune = SoftTuneFor(Preset);
	return Tune ? FMath::Max(0.f, Tune->Strength) : 1.f;
}

void APosterRainManager::TuneSoftBody(USoftBodyComponent* SB, ESoftBodyPreset Preset) const
{
	if (const FPosterSoftTune* Tune = SoftTuneFor(Preset))
	{
		PosterApplySoftTune(SB, Tune->Speed, Tune->Duration);
	}
}

ESoftBodyPreset APosterRainManager::BalanceSoftPreset(ESoftBodyPreset Preset)
{
	// Jelly and water balloon share out in the set ratio (balloon : jelly = WaterBalloonPerJelly : 1); others stay as they are.
	if (Preset != ESoftBodyPreset::Jelly && Preset != ESoftBodyPreset::WaterBalloon)
	{
		return Preset;
	}
	const float R = FMath::Max(0.f, WaterBalloonPerJelly);
	const float Share = R / (1.f + R);
	const int32 N = BalancedJelly + BalancedBalloon + 1;
	if (FMath::FloorToInt(Share * N + 1.e-3f) > BalancedBalloon)
	{
		++BalancedBalloon;
		return ESoftBodyPreset::WaterBalloon;
	}
	++BalancedJelly;
	return ESoftBodyPreset::Jelly;
}

bool APosterRainManager::IsShapeShiftMesh(const FString& MeshName) const
{
	return ShapeShiftMeshNames.ContainsByPredicate([&MeshName](const FString& S) { return !S.IsEmpty() && MeshName == S; });
}

bool APosterRainManager::IsFloorExcluded(const FString& MeshName) const
{
	return FloorExcludes.ContainsByPredicate([&MeshName](const FString& Ex) { return !Ex.IsEmpty() && MeshName.Contains(Ex); });
}

ESoftBodyPreset APosterRainManager::ResolveSoftPresetByName(const FString& MeshName) const
{
	for (const FPosterSoftPresetRule& Rule : SoftPresetRules)
	{
		if (!Rule.Prefix.IsEmpty() && MeshName.StartsWith(Rule.Prefix))
		{
			return Rule.Preset;
		}
	}
	return DefaultSoftPreset;
}

void APosterRainManager::AttachJiggle(AActor* Actor, UStaticMeshComponent* Comp)
{
	if (!IsValid(Actor) || !Comp || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}
	USoftBodyComponent* SB = NewObject<USoftBodyComponent>(Actor, NAME_None, RF_Transient);
	SB->DriveMode = ESoftBodyDriveMode::Kinematic;
	const ESoftBodyPreset Preset = BalanceSoftPreset(ResolveSoftPresetByName(Comp->GetStaticMesh()->GetName()));
	SB->ApplyPreset(Preset);
	TuneSoftBody(SB, Preset);
	SB->VisualComponents = { Comp };
	// Stiff presets (Rubber) and small objects barely showed their tremble: even it out so every one is seen to move.
	const FVector Ext = Comp->GetStaticMesh()->GetBounds().BoxExtent * Comp->GetComponentScale().GetAbs();
	const float Size = FMath::Max(1.f, (float)Ext.GetMax());
	const float Even = FMath::Clamp(0.12f / FMath::Max(0.02f, SB->WobbleAmplitude), 1.f, 3.f) * FMath::Clamp(25.f / Size, 1.f, 2.f);
	SB->Intensity = OriginalJiggleIntensity * Even * SoftStrength(Preset);
	SB->TimeScale = MotionTimeScale;
	SB->PhaseSeed = JiggleRandom.RandRange(1, MAX_int32 - 1);
	SB->RegisterComponent();   // BeginPlay -> SetupSoftBody (swaps to the soft copies of its materials)
	JiggleComps.Add(SB);
	JiggleTimers.Add(JiggleRandom.FRandRange(0.f, FMath::Max(0.1f, (float)OriginalJiggleInterval.Y)));
}

void APosterRainManager::TickPendingDrops()
{
	UWorld* World = GetWorld();
	if (World && DriftPosterDrops.Num() > 0)
	{
		TickDriftPosterDrops(World->GetTimeSeconds());
	}
	if (PendingDropActors.Num() == 0 || !World || World->GetTimeSeconds() - PlayStartTime < FloatingDropDelay)
	{
		return;
	}
	for (int32 I = 0; I < PendingDropActors.Num(); ++I)
	{
		AActor* A = PendingDropActors[I].Get();
		UStaticMeshComponent* C = PendingDropComps.IsValidIndex(I) ? PendingDropComps[I].Get() : nullptr;
		if (IsValid(A) && IsValid(C) && !A->IsHidden())       // (an original already hidden or replaced is left alone)
		{
			DropFloatingOriginal(A, C, true);
		}
	}
	PendingDropActors.Reset();
	PendingDropComps.Reset();
}

void APosterRainManager::TickDriftPosterDrops(float Now)
{
	for (FDriftPosterDrop& Drop : DriftPosterDrops)
	{
		AActor* Actor = Drop.Actor.Get();
		UStaticMeshComponent* Comp = Drop.Mesh.Get();
		if (Drop.bFinished || !Actor || !Comp) continue;
		const float Elapsed = FMath::Clamp(Now - Drop.Time, 0.f, Drop.Duration);
		const float U = Elapsed / Drop.Duration;
		const FSproutSwimSample Swim = FSproutLiquidMotion::SampleSwim(Elapsed, Drop.Duration, Drop.Phase,
			Drop.Width, DriftPosterPulsePeriod, DriftPosterPulseStrength);
		const float Envelope = FSproutSwimSample::LandingEnvelope(U);
		const float Rock = (Swim.RockDegrees + Drop.TurnRate * Elapsed) * Envelope;
		const FQuat Rotation = FQuat(Swim.RockAxis, FMath::DegreesToRadians(Rock)) * Drop.Start.GetRotation();
		FVector Position = Drop.Start.GetLocation() + Swim.Sideways * Envelope;
		Position.Z -= Drop.Depth * Swim.LandingProgress();
		Actor->SetActorLocationAndRotation(Position, Rotation);
		Comp->UpdateBounds();
		const double Bottom = Comp->Bounds.Origin.Z - Comp->Bounds.BoxExtent.Z;
		if (Bottom < GroundZ) Actor->AddActorWorldOffset(FVector(0.0, 0.0, GroundZ - Bottom));
		Drop.bFinished = U >= 1.f;
	}
}

bool APosterRainManager::DropFloatingOriginal(AActor* Actor, UStaticMeshComponent* Comp, bool bReplaceable)
{
	UWorld* World = GetWorld();
	UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
	if (!World || !World->IsGameWorld() || !Mesh)
	{
		return false;
	}
	if (bDriftPosterDrops)
	{
		FDriftPosterDrop& Drop = DriftPosterDrops.AddDefaulted_GetRef();
		Drop.Actor = Actor;
		Drop.Mesh = Comp;
		Drop.Start = Actor->GetActorTransform();
		Drop.Depth = FMath::Max(0.f, (float)(Comp->Bounds.Origin.Z - Comp->Bounds.BoxExtent.Z - GroundZ));
		Drop.Time = World->GetTimeSeconds();
		Drop.Duration = FMath::Max(0.4f, Drop.Depth / DriftPosterMotion.SinkSpeed.Sample(JiggleRandom, 1.f));
		Drop.Width = DriftPosterMotion.Lateral.Sample(JiggleRandom);
		Drop.TurnRate = DriftPosterMotion.TurnRate.Sample(JiggleRandom);
		Drop.Phase = JiggleRandom.FRand();
		return true;
	}
	// Same model entry as the rain uses (motions allowed, gait...), at the placed object's own size.
	FPosterModel Model;
	if (const FPosterModel* Found = Models.FindByPredicate([Mesh](const FPosterModel& M) { return M.StaticMesh == Mesh; }))
	{
		Model = *Found;
	}
	Model.StaticMesh = Mesh;
	Model.SkeletalMesh = nullptr;
	const FTransform T = Comp->GetComponentTransform();
	Model.Scale = (float)T.GetScale3D().GetAbs().GetMax();
	Model.GroundOffset = 0.f;
	const FBoxSphereBounds MB = Mesh->GetBounds();
	const FVector Center = T.TransformPosition(MB.Origin);
	FVector Foot(Center.X, Center.Y, Center.Z - MB.BoxExtent.Z * Model.Scale);
	{
		// Floaters just past the floor's edge are nudged inward so they land on it.
		const FTransform WT(WalkArea->GetComponentQuat(), WalkArea->GetComponentLocation());
		const FVector E = WalkArea->GetScaledBoxExtent();
		FVector L = WT.InverseTransformPosition(Foot);
		const float Rad = FMath::Min((float)FMath::Max(MB.BoxExtent.X, MB.BoxExtent.Y) * Model.Scale, 0.5f * (float)FMath::Min(E.X, E.Y));
		const float MX = FMath::Max(0.f, (float)E.X - Rad);
		const float MY = FMath::Max(0.f, (float)E.Y - Rad);
		if (FMath::Abs(L.X) > E.X || FMath::Abs(L.Y) > E.Y)
		{
			L.X = FMath::Clamp(L.X, (double)-MX, (double)MX);
			L.Y = FMath::Clamp(L.Y, (double)-MY, (double)MY);
			const double Z = Foot.Z;
			Foot = WT.TransformPosition(L);
			Foot.Z = Z;
		}
	}
	const float Yaw = (float)T.Rotator().Yaw;
	const EPosterMotion Motion = ChooseMotion(Model);
	if (APosterRainItem* Item = SpawnItem(Model, Motion, Foot, 0.f, &Yaw))
	{
		if (bReplaceable)
		{
			const FVector Spot(Foot.X, Foot.Y, GroundZ);
			Spots.Add(Item, Spot);
			DefaultSpots.Add(Spot);
		}
		else
		{
			KeptItems.Add(Item);   // lands and stays for good
		}
		Actor->SetActorHiddenInGame(true);   // only hidden; RestartRain shows it again
		DroppedOriginals.Add(Actor);
		return true;
	}
	return false;
}

void APosterRainManager::ReleaseFloorEffects()
{
	for (const FDriftPosterDrop& Drop : DriftPosterDrops)
	{
		if (AActor* Actor = Drop.Actor.Get()) Actor->SetActorTransform(Drop.Start);
	}
	DriftPosterDrops.Reset();
	for (USoftBodyComponent* SB : JiggleComps)
	{
		if (IsValid(SB))
		{
			SB->RestoreOriginalMaterials();
			SB->SetSoftBodyEnabled(false);
			SB->DestroyComponent();
		}
	}
	JiggleComps.Reset();
	JiggleTimers.Reset();
	for (AActor* A : DroppedOriginals)
	{
		if (IsValid(A))
		{
			A->SetActorHiddenInGame(false);
		}
	}
	DroppedOriginals.Reset();
	for (APosterRainShapeShifter* S : ShapeShifters)
	{
		if (IsValid(S))
		{
			S->Finish();
		}
	}
	ShapeShifters.Reset();
	FloorTarget = 0;
	for (USoftBodyComponent* SB : GrassComps)
	{
		if (IsValid(SB))
		{
			SB->WindOffset = FVector::ZeroVector;
			SB->RestoreOriginalMaterials();
			SB->SetSoftBodyEnabled(false);
			SB->DestroyComponent();
		}
	}
	GrassComps.Reset();
	GrassBase.Reset();
	GrassHeight.Reset();
	GrassPhase.Reset();
	GrassTime = 0.f;
	Spots.Reset();
	Claims.Reset();
	DefaultSpots.Reset();
	for (const FPosterPushedOriginal& P : Pushed)
	{
		AActor* A = P.Actor.Get();
		if (IsValid(A) && A->GetRootComponent())
		{
			A->GetRootComponent()->SetWorldTransform(P.Home);
		}
	}
	Pushed.Reset();
	TouchingPairs.Reset();
	PairCooldown.Reset();
	KeptItems.Reset();
	IdleTimers.Reset();
}

void APosterRainManager::AttachGrassSway(AActor* Actor, UStaticMeshComponent* Comp)
{
	UStaticMesh* Mesh = Comp ? Comp->GetStaticMesh() : nullptr;
	if (!IsValid(Actor) || !Mesh || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}
	USoftBodyComponent* SB = NewObject<USoftBodyComponent>(Actor, NAME_None, RF_Transient);
	SB->DriveMode = ESoftBodyDriveMode::Kinematic;
	SB->ApplyPreset(ResolveSoftPresetByName(Mesh->GetName()));
	SB->VisualComponents = { Comp };
	SB->Intensity = 1.f;
	SB->TimeScale = 1.f;
	SB->PhaseSeed = JiggleRandom.RandRange(1, MAX_int32 - 1);
	SB->RegisterComponent();
	const FBoxSphereBounds B = Mesh->GetBounds();
	const FTransform T = Comp->GetComponentTransform();
	const float Height = FMath::Max(1.f, 2.f * (float)(B.BoxExtent.Z * FMath::Abs(T.GetScale3D().Z)));
	// The tip can travel about 1.5 x strength x height sideways: widen the culling box so it is never cut off.
	const FVector S = T.GetScale3D().GetAbs();
	const float Across = FMath::Max(1.f, (float)FMath::Min(B.BoxExtent.X * S.X, B.BoxExtent.Y * S.Y));
	Comp->SetBoundsScale(FMath::Clamp(1.f + 1.5f * GrassSwayStrength * Height / Across, Comp->BoundsScale, 16.f));
	GrassComps.Add(SB);
	GrassBase.Add(T.TransformPosition(B.Origin));
	GrassHeight.Add(Height);
	GrassPhase.Add(JiggleRandom.FRandRange(0.f, 2.f * PI));
}

void APosterRainManager::TickGrass(float DeltaSeconds)
{
	if (GrassComps.IsEmpty())
	{
		return;
	}
	GrassTime += DeltaSeconds;
	const float Yaw = FMath::DegreesToRadians(GrassWindYaw);
	const FVector D(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
	const FVector Side(-D.Y, D.X, 0.f);
	const float T = GrassTime / FMath::Max(0.2f, GrassSwayPeriod);
	const float WaveLength = 700.f;   // a gust rolls across the floor
	for (int32 i = 0; i < GrassComps.Num(); ++i)
	{
		USoftBodyComponent* SB = GrassComps[i];
		if (!IsValid(SB) || !SB->EnableSoftBody || !SB->GetOwner() || SB->GetOwner()->IsHidden())
		{
			continue;
		}
		const FVector& P = GrassBase[i];
		const float Ph = GrassPhase[i];
		const float Wave = 2.f * PI * (T - (float)FVector::DotProduct(P, D) / WaveLength);
		const float Gust = 0.75f + 0.25f * FMath::Sin(2.f * PI * 0.37f * T + 1.3f);
		const float Lean = Gust * (0.2f + 0.8f * FMath::Sin(Wave)) + 0.12f * FMath::Sin(2.f * PI * 2.3f * T + Ph);   // to and fro, a little more downwind
		const float Amp = GrassSwayStrength * GrassHeight[i];
		SB->WindOffset = D * (Amp * Lean) + Side * (Amp * 0.15f * FMath::Sin(2.f * PI * 1.7f * T + 2.f * Ph));
		if (!SB->IsComponentTickEnabled())
		{
			SB->AddWobble(0.01f);   // wake it; the wind keeps it awake
		}
	}
}

void APosterRainManager::TickJiggle(float DeltaSeconds)
{
	const float Lo = FMath::Max(0.05f, (float)FMath::Min(OriginalJiggleInterval.X, OriginalJiggleInterval.Y));
	const float Hi = FMath::Max(Lo, (float)FMath::Max(OriginalJiggleInterval.X, OriginalJiggleInterval.Y));
	for (int32 i = 0; i < JiggleComps.Num() && i < JiggleTimers.Num(); ++i)
	{
		USoftBodyComponent* SB = JiggleComps[i];
		if (!IsValid(SB) || !SB->EnableSoftBody || !SB->GetOwner() || SB->GetOwner()->IsHidden())
		{
			continue;   // removed, or vanishing
		}
		JiggleTimers[i] -= DeltaSeconds;
		if (JiggleTimers[i] <= 0.f)
		{
			SB->AddWobble(JiggleRandom.FRandRange(0.35f, 0.75f));
			JiggleTimers[i] = JiggleRandom.FRandRange(Lo, Hi);
		}
	}
	for (APosterRainShapeShifter* S : ShapeShifters)
	{
		if (IsValid(S) && S->GetSoftBody() && S->GetSoftBody()->EnableSoftBody
			&& JiggleRandom.FRand() < DeltaSeconds / FMath::Max(0.1f, 0.5f * (Lo + Hi)))
		{
			S->GetSoftBody()->AddWobble(JiggleRandom.FRandRange(0.35f, 0.75f));
		}
	}
}

void APosterRainManager::ShakeNear(const FVector& Point, float Strength)
{
	if (LandingShakeRadius <= 0.f)
	{
		return;
	}
	for (USoftBodyComponent* SB : JiggleComps)
	{
		if (!IsValid(SB) || !SB->EnableSoftBody || !SB->GetOwner() || SB->GetOwner()->IsHidden())
		{
			continue;
		}
		const float D = (float)FVector::Dist2D(SB->GetOwner()->GetActorLocation(), Point);
		if (D < LandingShakeRadius)
		{
			SB->AddWobble(Strength * (1.f - D / LandingShakeRadius));
		}
	}
}

// =====================================================================================
// APosterRainShapeShifter
// =====================================================================================

APosterRainShapeShifter::APosterRainShapeShifter()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	GetRootComponent()->SetMobility(EComponentMobility::Movable);
	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	Pivot->SetupAttachment(GetRootComponent());
	Pivot->SetMobility(EComponentMobility::Movable);
	Pivot->SetUsingAbsoluteLocation(true);
	Pivot->SetUsingAbsoluteRotation(true);
	Pivot->SetUsingAbsoluteScale(true);
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Pivot);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
}

void APosterRainShapeShifter::SetupWobble()
{
	UStaticMesh* M = Mesh->GetStaticMesh();
	if (!M)
	{
		return;
	}
	const bool bNew = !SoftBody;
	if (bNew)
	{
		SoftBody = NewObject<USoftBodyComponent>(this, TEXT("SoftBody"), RF_Transient);
		SoftBody->DriveMode = ESoftBodyDriveMode::Kinematic;
	}
	float Strength = 0.9f;
	if (Manager)
	{
		const ESoftBodyPreset Preset = Manager->ResolveSoftPresetByName(M->GetName());
		SoftBody->ApplyPreset(Preset);
		Manager->TuneSoftBody(SoftBody, Preset);   // the same wobble settings as everything else of that softness
		SoftBody->TimeScale = Manager->MotionTimeScale;
		Strength *= Manager->SoftStrength(Preset);
		UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: shape-shifter %s is now %s (wobble %.2f)"), *GetName(), *M->GetName(), Strength);
	}
	SoftBody->VisualComponents.Reset();
	SoftBody->VisualComponents.Add(Mesh);
	SoftBody->Intensity = Strength;
	SoftBody->PhaseSeed = R.RandRange(1, MAX_int32 - 1);
	SoftBody->EnableSoftBody = true;
	if (bNew)
	{
		SoftBody->RegisterComponent();   // BeginPlay -> SetupSoftBody
	}
	else
	{
		SoftBody->SetupSoftBody();
	}
}

void APosterRainShapeShifter::StartShift(AActor* InOriginal, const TArray<UStaticMesh*>& InPool, float InInterval, int32 Seed, APosterRainManager* InManager)
{
	Original = InOriginal;
	Manager = InManager;
	Pool.Reset();
	for (UStaticMesh* M : InPool)
	{
		Pool.Add(M);
	}
	Interval = FMath::Max(0.5f, InInterval);
	R.Initialize(Seed);
	UStaticMeshComponent* Comp = IsValid(InOriginal) ? InOriginal->FindComponentByClass<UStaticMeshComponent>() : nullptr;
	UStaticMesh* Start = Comp ? Comp->GetStaticMesh() : nullptr;
	if (!Start)
	{
		Destroy();
		return;
	}
	// Remember where it stands and how big it is; every model is fitted to that.
	const FTransform T = Comp->GetComponentTransform();
	const FBoxSphereBounds MB = Start->GetBounds();
	const FVector Center = T.TransformPosition(MB.Origin);
	const FVector Ext = MB.BoxExtent * T.GetScale3D().GetAbs();
	BottomCenter = FVector(Center.X, Center.Y, Center.Z - Ext.Z);
	TargetLongest = 2.f * (float)Ext.GetMax();
	Yaw = FRotator(0.f, T.Rotator().Yaw, 0.f);

	ApplyMesh(Start);
	ApplyPose(1.f);
	SetupWobble();
	InOriginal->SetActorHiddenInGame(true);
	Step = 0;
	Timer = Interval;
}

void APosterRainShapeShifter::ApplyMesh(UStaticMesh* NewMesh)
{
	if (SoftBody)
	{
		SoftBody->RestoreOriginalMaterials();
	}
	Mesh->SetStaticMesh(NewMesh);
	Mesh->EmptyOverrideMaterials();
	MeshScale = TargetLongest / FMath::Max(1.f, 2.f * (float)NewMesh->GetBounds().BoxExtent.GetMax());
}

void APosterRainShapeShifter::ApplyPose(float S)
{
	UStaticMesh* M = Mesh->GetStaticMesh();
	if (!M)
	{
		return;
	}
	// Scale about the bottom centre so it always stands on the same spot.
	const FBoxSphereBounds MB = M->GetBounds();
	const float K = MeshScale * FMath::Max(0.001f, S);
	const FVector LocalBottom(MB.Origin.X, MB.Origin.Y, MB.Origin.Z - MB.BoxExtent.Z);
	Pivot->SetWorldScale3D(FVector(K));
	Pivot->SetWorldLocationAndRotation(BottomCenter - Yaw.RotateVector(LocalBottom * K), Yaw);
}

void APosterRainShapeShifter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Min(DeltaSeconds, 0.1f);
	const float ShrinkTime = 0.35f;
	const float GrowTime = 0.7f;
	switch (Step)
	{
	case 0:
		Timer -= Dt;
		if (Timer <= 0.f && Pool.Num() > 0)
		{
			if (SoftBody)
			{
				SoftBody->RestoreOriginalMaterials();
				SoftBody->SetSoftBodyEnabled(false);
				SoftBody->SetComponentTickEnabled(false);
			}
			Step = 1;
			PhaseAge = 0.f;
		}
		break;
	case 1:
	{
		PhaseAge += Dt;
		const float U = FMath::Clamp(PhaseAge / ShrinkTime, 0.f, 1.f);
		ApplyPose(FMath::Square(1.f - U) * (1.f + 0.8f * U));   // a little swell, then gone
		if (U >= 1.f)
		{
			UStaticMesh* Current = Mesh->GetStaticMesh();
			TSet<const UObject*> InScene;
			if (IsValid(Manager) && Manager->bUniqueModels)
			{
				Manager->GatherSceneMeshes(InScene, this);
			}
			TArray<UStaticMesh*> Choices;
			for (UStaticMesh* M : Pool)
			{
				if (M && M != Current && !InScene.Contains(M))
				{
					Choices.Add(M);
				}
			}
			if (Choices.Num() > 0)
			{
				ApplyMesh(Choices[R.RandRange(0, Choices.Num() - 1)]);
			}
			Step = 2;
			PhaseAge = 0.f;
		}
		break;
	}
	case 2:
	{
		PhaseAge += Dt;
		const float U = FMath::Clamp(PhaseAge / GrowTime, 0.f, 1.f);
		ApplyPose(1.f - FMath::Exp(-6.f * U) * FMath::Cos(4.5f * PI * U));   // pops out with an overshoot
		if (U >= 1.f)
		{
			ApplyPose(1.f);
			SetupWobble();
			if (SoftBody)
			{
				SoftBody->AddWobble(1.f);
			}
			Step = 0;
			Timer = Interval;
		}
		break;
	}
	default:
		break;
	}
}

const UStaticMesh* APosterRainShapeShifter::GetCurrentMesh() const
{
	return Mesh ? Mesh->GetStaticMesh() : nullptr;
}

void APosterRainShapeShifter::Finish()
{
	if (SoftBody)
	{
		SoftBody->RestoreOriginalMaterials();
	}
	if (IsValid(Original))
	{
		Original->SetActorHiddenInGame(false);
	}
	Original = nullptr;
	Destroy();
}

bool APosterRainManager::IsReplaceable(const AActor* Actor) const
{
	if (!bReplaceOriginalObjects)
	{
		return false;
	}
	for (const FPosterOriginalSwitch& S : OriginalSwitches)
	{
		if (S.Actor == Actor)
		{
			return S.bReplace;
		}
	}
	return true;   // not in the list: replace, as before
}

void APosterRainManager::GatherSceneMeshes(TSet<const UObject*>& Out, const AActor* Ignore) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		const AStaticMeshActor* A = *It;
		if (!IsValid(A) || A->IsHidden() || A == Ignore)
		{
			continue;   // hidden: tidied away, dropped (its copy counts), shape-shift source, or popped
		}
		const UStaticMeshComponent* C = A->GetStaticMeshComponent();
		if (const UStaticMesh* M = C ? C->GetStaticMesh() : nullptr)
		{
			Out.Add(M);
		}
	}
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		const APosterRainItem* I = P.Get();
		if (IsValid(I) && I != Ignore)
		{
			if (const UObject* M = I->GetVisualAsset())
			{
				Out.Add(M);
			}
		}
	}
	// Bodies still popping after their item is gone.
	for (TActorIterator<APosterRainVanisher> It(World); It; ++It)
	{
		if (const ASoftBodyActor* B = Cast<ASoftBodyActor>(It->GetTarget()))
		{
			if (B->Mesh)
			{
				Out.Add(B->Mesh.Get());
			}
		}
	}
	for (const APosterRainShapeShifter* S : ShapeShifters)
	{
		if (IsValid(S) && S != Ignore)
		{
			if (const UStaticMesh* M = S->GetCurrentMesh())
			{
				Out.Add(M);
			}
		}
	}
}

void APosterRainManager::TickIdleItems(float DeltaSeconds)
{
	// Things that fell and came to rest keep trembling now and then, like the poster's own objects.
	if (FallingWobble <= 0.f)
	{
		return;
	}
	const float Lo = FMath::Max(0.05f, (float)FMath::Min(OriginalJiggleInterval.X, OriginalJiggleInterval.Y));
	const float Hi = FMath::Max(Lo, (float)FMath::Max(OriginalJiggleInterval.X, OriginalJiggleInterval.Y));
	for (auto It = IdleTimers.CreateIterator(); It; ++It)
	{
		const APosterRainItem* I = It.Key().Get();
		if (!IsValid(I) || I->IsRemoving())
		{
			It.RemoveCurrent();
		}
	}
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		APosterRainItem* I = P.Get();
		if (!IsValid(I) || I->IsRemoving() || !I->HasLanded() || !I->IsIdle())
		{
			continue;
		}
		float& T = IdleTimers.FindOrAdd(I, JiggleRandom.FRandRange(0.f, Hi));
		T -= DeltaSeconds;
		if (T <= 0.f)
		{
			I->Poke(FMath::Min(1.f, JiggleRandom.FRandRange(0.35f, 0.75f) * FallingWobble));
			T = JiggleRandom.FRandRange(Lo, Hi);
		}
	}
}

FPosterPushedOriginal* APosterRainManager::FindPushed(const AActor* Actor)
{
	return Pushed.FindByPredicate([Actor](const FPosterPushedOriginal& P) { return P.Actor.Get() == Actor; });
}

void APosterRainManager::PushOriginal(FPosterPushedOriginal& P, const FVector2D& Dir, float Speed)
{
	P.Vel += Dir.GetSafeNormal() * Speed;
	P.LiftVel = FMath::Max(P.LiftVel, 0.45f * Speed);
	// Bumped while strolling: stop there and choose a new way after a moment (not straight back into what hit it).
	if (bOriginalsWander)
	{
		P.WanderGoal = P.Wander;
		P.WanderWait = JiggleRandom.FRandRange(0.5f, 1.5f);
	}
	if (AActor* A = P.Actor.Get())
	{
		if (USoftBodyComponent* SB = A->FindComponentByClass<USoftBodyComponent>())
		{
			SB->AddWobble(0.9f);
		}
	}
}

void APosterRainManager::TickContacts(float DeltaSeconds)
{
	if (!bBounceOnContact || BounceOnContactSpeed <= 0.f)
	{
		TouchingPairs.Reset();
	PairCooldown.Reset();
		return;
	}
	// Footprints on the floor (circles). Only things that have landed take part; falling ones aim at a spot that is about to pop.
	struct FDisc
	{
		const UObject* Key;
		APosterRainItem* Item;
		int32 Pushed;   // index into Pushed, or -1
		FVector2D C;
		float R;
	};
	TArray<FDisc> Discs;
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		APosterRainItem* I = P.Get();
		if (!IsValid(I) || I->IsRemoving() || !I->HasLanded())
		{
			continue;
		}
		const FVector C = I->GetFootCenter();
		if (C.Z > GroundZ + 4.f * I->GetFootRadius() + 60.f)
		{
			continue;   // high up in a bounce
		}
		Discs.Add({ I, I, -1, FVector2D(C.X, C.Y), 0.85f * I->GetFootRadius() });
	}
	for (int32 i = 0; i < Pushed.Num(); ++i)
	{
		const FPosterPushedOriginal& P = Pushed[i];
		const AActor* A = P.Actor.Get();
		if (!IsValid(A) || A->IsHidden())
		{
			continue;
		}
		Discs.Add({ A, nullptr, i, P.HomeXY + P.Wander + P.Offset, P.Radius });
	}
	for (APosterRainShapeShifter* S : ShapeShifters)
	{
		if (IsValid(S))
		{
			const FVector C = S->GetFootCenter();
			Discs.Add({ S, nullptr, -1, FVector2D(C.X, C.Y), S->GetFootRadius() });   // stands firm
		}
	}

	const float Speed = BounceOnContactSpeed;
	const float NowTime = GetWorld()->GetTimeSeconds();
	const float Cooldown = FMath::Max(1.5f, OriginalReturnSeconds + 1.f);
	for (auto It = PairCooldown.CreateIterator(); It; ++It)
	{
		if (It.Value() <= NowTime)
		{
			It.RemoveCurrent();
		}
	}
	TSet<uint64> Now;
	for (int32 a = 0; a < Discs.Num(); ++a)
	{
		for (int32 b = a + 1; b < Discs.Num(); ++b)
		{
			const FDisc& A = Discs[a];
			const FDisc& B = Discs[b];
			if (!A.Item && !B.Item)
			{
				continue;   // the poster's own objects do not bump each other
			}
			const FVector2D D = B.C - A.C;
			const float Dist = (float)D.Size();
			const float Touch = A.R + B.R;
			// A pair that already bumped counts as touching until it is clearly apart, so two things resting
			// side by side (right at the touching distance) do not go "pon" again and again.
			const float Release = Touch + FMath::Max(8.f, 0.25f * Touch);
			if (Dist >= Release)
			{
				continue;
			}
			const uint32 Ia = A.Key->GetUniqueID();
			const uint32 Ib = B.Key->GetUniqueID();
			const uint64 PairKey = ((uint64)FMath::Min(Ia, Ib) << 32) | (uint64)FMath::Max(Ia, Ib);
			if (TouchingPairs.Contains(PairKey))
			{
				Now.Add(PairKey);
				continue;   // still touching from before: only the moment they meet goes "pon"
			}
			if (Dist >= Touch)
			{
				continue;
			}
			Now.Add(PairKey);
			if (const float* Until = PairCooldown.Find(PairKey); Until && *Until > NowTime)
			{
				continue;   // these two just bumped (one is stuck by a wall or coming back home): not again yet
			}
			PairCooldown.Add(PairKey, NowTime + Cooldown);
			float Angle = 0.f;
			if (Dist <= 1.f)
			{
				Angle = JiggleRandom.FRandRange(0.f, 2.f * PI);   // right on top of each other: any way out, same every run
			}
			const FVector2D N = Dist > 1.f ? D / Dist : FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
			auto Hit = [this, Speed](const FDisc& X, const FVector2D& Away)
			{
				if (X.Item)
				{
					X.Item->Knock(Away, Speed, 1.1f * Speed);
				}
				else if (Pushed.IsValidIndex(X.Pushed))
				{
					PushOriginal(Pushed[X.Pushed], Away, 0.8f * Speed);
				}
			};
			Hit(A, -N);
			Hit(B, N);
			UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: pon %s <-> %s (%.0f cm apart, touch at %.0f)"),
				*GetNameSafe(A.Key), *GetNameSafe(B.Key), Dist, A.R + B.R);
		}
	}
	TouchingPairs = MoveTemp(Now);
}

void APosterRainManager::GatherRoomOccupants()
{
	// Everything that takes up room on the floor (once per frame): things standing, where things are walking to or
	// coming down, the poster's own objects, shape-shifters and the globe.
	if (RoomOccupantsFrame == GFrameCounter)
	{
		return;
	}
	RoomOccupantsFrame = GFrameCounter;
	RoomOccupants.Reset();
	for (const TObjectPtr<APosterRainItem>& P : ActiveItems)
	{
		const APosterRainItem* I = P.Get();
		if (!IsValid(I) || I->IsRemoving())
		{
			continue;
		}
		if (I->HasLanded())
		{
			const FVector F = I->GetFootCenter();
			RoomOccupants.Add({ FVector2D(F.X, F.Y), I->GetFootRadius(), I });
		}
		else if (const FVector* S = Spots.Find(I))
		{
			RoomOccupants.Add({ FVector2D(S->X, S->Y), I->GetFootRadius(), I });
		}
		FVector2D TD;
		if (I->GetTravelDest(TD))
		{
			RoomOccupants.Add({ TD, I->GetFootRadius(), I });   // where it is walking to (taken, so others pick another gap)
		}
	}
	for (const FPosterPushedOriginal& P : Pushed)
	{
		const AActor* A = P.Actor.Get();
		if (IsValid(A) && !A->IsHidden())
		{
			RoomOccupants.Add({ P.HomeXY + P.Wander + P.Offset, P.Radius, A });
			if (!P.WanderGoal.Equals(P.Wander, 1.f))
			{
				RoomOccupants.Add({ P.HomeXY + P.WanderGoal, P.Radius, A });   // where it is heading
			}
		}
	}
	for (const auto& Pair : Spots)
	{
		const AActor* A = Pair.Key.Get();
		if (!IsValid(A) || A->IsHidden() || Cast<APosterRainItem>(A) || FindPushed(A))
		{
			continue;
		}
		FVector Origin, Extent;
		A->GetActorBounds(true, Origin, Extent);
		RoomOccupants.Add({ FVector2D(Pair.Value.X, Pair.Value.Y), FMath::Max(5.f, 0.45f * (float)(Extent.X + Extent.Y)), A });
	}
	for (const TObjectPtr<APosterRainShapeShifter>& S : ShapeShifters)
	{
		if (IsValid(S))
		{
			const FVector C = S->GetFootCenter();
			RoomOccupants.Add({ FVector2D(C.X, C.Y), S->GetFootRadius(), S.Get() });
		}
	}
	for (const FVector& O : ObstacleCircles)
	{
		RoomOccupants.Add({ FVector2D(O.X, O.Y), (float)O.Z, nullptr });
	}
}

float APosterRainManager::ScreenRoom(const FVector2D& P, float SelfRadius, const AActor* Self)
{
	const UCineCameraComponent* Cine = IsValid(FixedCamera) ? FixedCamera->FindComponentByClass<UCineCameraComponent>() : nullptr;
	if (!Cine)
	{
		return 0.f;
	}
	const FTransform CamT = Cine->GetComponentTransform();
	const float TanH = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Cine->GetHorizontalFieldOfView(), 1.f, 170.f) * 0.5f));
	const float TanV = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Cine->GetVerticalFieldOfView(), 1.f, 170.f) * 0.5f));
	// Screen position in half-widths of the picture (same unit across and up, so distances are round), and a radius.
	auto Project = [&](const FVector2D& XY, float R, FVector2D& OutS, float& OutR, FVector& OutL) -> bool
	{
		OutL = CamT.InverseTransformPositionNoScale(FVector(XY.X, XY.Y, GroundZ + R));
		if (OutL.X < 10.f)
		{
			return false;
		}
		OutS = FVector2D(OutL.Y / OutL.X, OutL.Z / OutL.X) / TanH;
		OutR = R / (float)OutL.X / TanH;
		return true;
	};
	FVector2D Me;
	float MeR;
	FVector L;
	if (!Project(P, FMath::Max(5.f, SelfRadius), Me, MeR, L))
	{
		return -10.f;
	}
	// Off the picture (or right at its edge) is no good room.
	const float OutX = FMath::Abs((float)(L.Y / L.X)) / TanH - 0.9f;
	const float OutY = FMath::Abs((float)(L.Z / L.X)) / TanV - 0.9f;
	if (OutX > 0.f || OutY > 0.f)
	{
		return -1.f - FMath::Max(OutX, OutY);
	}
	GatherRoomOccupants();
	float Room = 1.f;   // (more than this counts the same: plenty)
	for (const FRoomOccupant& O : RoomOccupants)
	{
		if (Self && O.Owner.Get() == Self)
		{
			continue;
		}
		FVector2D S;
		float R;
		FVector OL;
		if (Project(O.XY, O.Radius, S, R, OL))
		{
			Room = FMath::Min(Room, (float)FVector2D::Distance(S, Me) - R - MeR);
		}
	}
	return Room;
}

int32 APosterRainManager::PickRoomiest(const TArray<FVector2D>& Candidates, float SelfRadius, const AActor* Self)
{
	if (Candidates.Num() <= 1 || !bSeekOpenSpace || SeekOpenSpaceStrength <= 0.f || JiggleRandom.FRand() >= SeekOpenSpaceStrength)
	{
		return 0;   // the plain random choice
	}
	int32 Best = 0;
	float BestRoom = -MAX_flt;
	float FirstRoom = 0.f;
	for (int32 k = 0; k < Candidates.Num(); ++k)
	{
		const float Room = ScreenRoom(Candidates[k], SelfRadius, Self);
		if (k == 0)
		{
			FirstRoom = Room;
		}
		if (Room > BestRoom)
		{
			BestRoom = Room;
			Best = k;
		}
	}
	RoomOccupantsFrame = MAX_uint64;   // (the chooser is about to head there: the next one this frame sees that)
	UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: room %s picks %d/%d (room %.3f, random one %.3f)"), *GetNameSafe(Self), Best, Candidates.Num(), BestRoom, FirstRoom);
	return Best;
}

void APosterRainManager::GatherPendingLandings(TArray<FVector>& Out, const AActor* Except) const
{
	// Where things still in the air are coming down: their aim spots (and the spot of whatever they will replace).
	for (const auto& Pair : Spots)
	{
		const APosterRainItem* I = Cast<APosterRainItem>(Pair.Key.Get());
		if (IsValid(I) && !I->IsRemoving() && !I->HasLanded())
		{
			Out.Add(FVector(Pair.Value.X, Pair.Value.Y, I->GetFootRadius() + 30.f));
		}
	}
	for (const auto& Pair : Claims)
	{
		const APosterRainItem* I = Pair.Key.Get();
		const AActor* V = Pair.Value.Get();
		if (!IsValid(I) || I->IsRemoving() || !IsValid(V) || V == Except)
		{
			continue;
		}
		if (const FVector* S = Spots.Find(V))
		{
			Out.Add(FVector(S->X, S->Y, I->GetFootRadius() + 30.f));
		}
	}
}

namespace
{
	/** Squared distance from C to the segment A-B (2D). */
	double SegDistSq2D(const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		const FVector2D AB = B - A;
		const double L = AB.SizeSquared();
		const double T = L > 1.e-4 ? FMath::Clamp(FVector2D::DotProduct(C - A, AB) / L, 0.0, 1.0) : 0.0;
		return FVector2D::DistSquared(A + AB * T, C);
	}

	/** The way from A to B is blocked by a circle (C, Need) it would come closer to. (One already inside can walk out.) */
	bool PathHits(const FVector2D& A, const FVector2D& B, const FVector2D& C, double Need)
	{
		if (SegDistSq2D(A, B, C) >= Need * Need)
		{
			return false;   // passes clear of the circle
		}
		const bool bStartInside = FVector2D::DistSquared(A, C) < Need * Need;
		return !(bStartInside && FVector2D::DotProduct(B - A, C - A) <= 0.0);   // inside and heading away: it may walk out
	}
}

FVector2D APosterRainManager::PickOriginalWanderGoal(const FPosterPushedOriginal& P, int32 Self)
{
	// A point around its own place, on the floor, reached on a clear straight path: not through the globe or other
	// obstacles, neighbours (where they stand and where they are heading), things on the floor, or where something lands.
	const float R = FMath::Max(5.f, OriginalWanderRadius);
	const FVector2D From = P.HomeXY + P.Wander;
	TArray<FVector> Landings;
	GatherPendingLandings(Landings, P.Actor.Get());
	TArray<FVector2D> FreeGoals;   // (the first is the plain random choice)
	TArray<FVector2D> FreePoints;
	for (int32 Try = 0; Try < 14 && FreeGoals.Num() < 5; ++Try)
	{
		const FVector2D G = FVector2D(JiggleRandom.FRandRange(-1.f, 1.f), JiggleRandom.FRandRange(-1.f, 1.f)).GetClampedToMaxSize(1.f) * R;
		const FVector2D W = P.HomeXY + G;
		if (!IsInsideWalkArea(FVector(W.X, W.Y, GroundZ), P.Radius))
		{
			continue;
		}
		bool bFree = true;
		for (int32 j = 0; j < ObstacleCircles.Num() && bFree; ++j)
		{
			const FVector& O = ObstacleCircles[j];
			bFree = !PathHits(From, W, FVector2D(O.X, O.Y), O.Z + P.Radius);
		}
		for (int32 j = 0; j < Pushed.Num() && bFree; ++j)
		{
			if (j == Self || !Pushed[j].Actor.IsValid() || Pushed[j].Actor->IsHidden())
			{
				continue;
			}
			const FPosterPushedOriginal& O = Pushed[j];
			const float Need = P.Radius + O.Radius + 10.f;
			bFree = !PathHits(From, W, O.HomeXY + O.Wander + O.Offset, Need)
				&& FVector2D::DistSquared(W, O.HomeXY + O.WanderGoal) > Need * Need;
		}
		for (int32 j = 0; j < ShapeShifters.Num() && bFree; ++j)
		{
			if (IsValid(ShapeShifters[j]))
			{
				const FVector C = ShapeShifters[j]->GetFootCenter();
				bFree = !PathHits(From, W, FVector2D(C.X, C.Y), P.Radius + ShapeShifters[j]->GetFootRadius() + 10.f);
			}
		}
		for (int32 j = 0; j < ActiveItems.Num() && bFree; ++j)
		{
			const APosterRainItem* I = ActiveItems[j].Get();
			if (IsValid(I) && !I->IsRemoving() && I->HasLanded())
			{
				const FVector C = I->GetFootCenter();
				const float Need = P.Radius + 0.85f * I->GetFootRadius() + 10.f;
				bFree = FVector2D::DistSquared(W, FVector2D(C.X, C.Y)) > Need * Need;
			}
		}
		for (int32 j = 0; j < Landings.Num() && bFree; ++j)
		{
			bFree = !PathHits(From, W, FVector2D(Landings[j].X, Landings[j].Y), P.Radius + Landings[j].Z);
		}
		if (bFree)
		{
			FreeGoals.Add(G);
			FreePoints.Add(W);
		}
	}
	if (FreeGoals.Num() > 0)
	{
		return FreeGoals[PickRoomiest(FreePoints, P.Radius, P.Actor.Get())];
	}
	return P.Wander;   // nowhere free: stay put this time
}

void APosterRainManager::TickPushedOriginals(float DeltaSeconds)
{
	// Bumped objects slide off, hop a little, then drift slowly back home (the motion runs at the scene's slowed pace).
	const float Ts = FMath::Max(0.05f, MotionTimeScale);
	// The poster's own objects also stroll about their places. One that something is falling onto waits for it.
	TSet<const AActor*> Awaited;
	for (AActor* V : PurgeClaims())   // (only live claims: a lost item never freezes its target)
	{
		Awaited.Add(V);
	}
	TArray<FVector> Landings;
	GatherPendingLandings(Landings, nullptr);
	{
		const float Dt = FMath::Min(DeltaSeconds, 0.1f) * Ts;
		const float Speed = FMath::Max(1.f, OriginalWanderSpeed);
		const float PauseLo = FMath::Max(0.f, (float)FMath::Min(OriginalWanderPause.X, OriginalWanderPause.Y));
		const float PauseHi = FMath::Max(PauseLo, (float)FMath::Max(OriginalWanderPause.X, OriginalWanderPause.Y));
		for (int32 i = 0; i < Pushed.Num(); ++i)
		{
			FPosterPushedOriginal& P = Pushed[i];
			const AActor* A = P.Actor.Get();
			const bool bBumped = !P.Vel.IsNearlyZero(5.f) || P.Lift > 0.f;
			float WantMoving = 0.f;
			if (!bOriginalsWander)
			{
				P.WanderGoal = FVector2D::ZeroVector;   // walk back to its place and stay
			}
			if (IsValid(A) && !A->IsHidden() && !Awaited.Contains(A) && !bBumped)
			{
				const FVector2D To = P.WanderGoal - P.Wander;
				const float Dist = (float)To.Size();
				// Something started coming down where it is heading: stop short and choose again later.
				if (bOriginalsWander && Dist > 1.f)
				{
					const FVector2D Goal = P.HomeXY + P.WanderGoal;
					for (const FVector& L : Landings)
					{
						if (PathHits(P.HomeXY + P.Wander, Goal, FVector2D(L.X, L.Y), P.Radius + L.Z))
						{
							P.WanderGoal = P.Wander;
							P.WanderWait = JiggleRandom.FRandRange(PauseLo, PauseHi);
							break;
						}
					}
				}
				const FVector2D To2 = P.WanderGoal - P.Wander;
				const float Dist2 = (float)To2.Size();
				if (Dist2 > 1.f)
				{
					const float Step = FMath::Min(Dist2, Speed * (0.35f + 0.65f * P.Moving) * Dt);
					const FVector2D Dir = To2 / Dist2;
					const FVector2D Cur = P.HomeXY + P.Wander + P.Offset;
					// Never walk into another of the poster's objects (moving away from one is always allowed).
					auto Blocked = [&](const FVector2D& Next)
					{
						for (int32 j = 0; j < Pushed.Num(); ++j)
						{
							const FPosterPushedOriginal& O = Pushed[j];
							if (j == i || !O.Actor.IsValid() || O.Actor->IsHidden())
							{
								continue;
							}
							const FVector2D OC = O.HomeXY + O.Wander + O.Offset;
							const double Need = P.Radius + O.Radius + 5.f;
							const double DN = FVector2D::DistSquared(Next, OC);
							if (DN < Need * Need && DN < FVector2D::DistSquared(Cur, OC))
							{
								return true;
							}
						}
						return false;
					};
					if (!Blocked(Cur + Dir * Step))
					{
						P.Wander += Dir * Step;
						WantMoving = 1.f;
					}
					else if (bOriginalsWander)
					{
						P.WanderGoal = P.Wander;   // wait, then pick another way
						P.WanderWait = JiggleRandom.FRandRange(PauseLo, PauseHi);
					}
					else
					{
						// Walking home with someone in the way: side-step around them.
						const FVector2D Side(-Dir.Y, Dir.X);
						if (!Blocked(Cur + Side * Step))
						{
							P.Wander += Side * Step;
							WantMoving = 1.f;
						}
					}
				}
				else if (bOriginalsWander)
				{
					P.WanderWait -= Dt / Ts;   // the pause is in video seconds
					if (P.WanderWait <= 0.f)
					{
						P.WanderGoal = PickOriginalWanderGoal(P, i);
						P.WanderWait = JiggleRandom.FRandRange(PauseLo, PauseHi);
					}
				}
			}
			P.Moving = FMath::FInterpTo(P.Moving, WantMoving, Dt, 4.f);
			P.StepPhase += Dt * 2.f * PI * 1.6f * P.Moving;
			// Slow tumble (video seconds per turn); switched off, it eases upright and keeps the way it faces.
			{
				const float VDt = Dt / Ts;
				const bool bSpin = bSpinOriginals && IsValid(A) && !A->IsHidden();
				P.TumbleOn = FMath::FInterpConstantTo(P.TumbleOn, bSpin ? 1.f : 0.f, VDt, 0.5f);
				P.TumbleClock += VDt * P.TumbleOn;
				P.TumbleYaw = FMath::Fmod(P.TumbleYaw + P.TumbleDir * 360.f / FMath::Max(1.f, SpinSecondsPerTurn) * VDt * P.TumbleOn, 360.f);
			}
		}
	}
	const float ReturnRate = 3.f / FMath::Max(0.1f, OriginalReturnSeconds * Ts);   // ~95 % home after OriginalReturnSeconds
	const float Friction = 6.f;
	float Left = FMath::Min(DeltaSeconds, 0.1f) * Ts;
	while (Left > KINDA_SMALL_NUMBER)
	{
		const float H = FMath::Min(Left, 1.f / 120.f);
		Left -= H;
		for (FPosterPushedOriginal& P : Pushed)
		{
			if (P.Vel.IsNearlyZero(0.5f) && P.Offset.IsNearlyZero(0.05f) && P.Lift <= 0.f && P.LiftVel <= 0.f)
			{
				if (!P.Offset.IsZero())
				{
					UE_LOG(LogPosterRain, Verbose, TEXT("PosterRain: %s is back home"), *GetNameSafe(P.Actor.Get()));
				}
				P.Vel = P.Offset = FVector2D::ZeroVector;
				continue;
			}
			P.Offset += P.Vel * H;
			P.Vel *= FMath::Exp(-Friction * H);
			const float Settle = 1.f - FMath::Clamp((float)P.Vel.Size() / 20.f, 0.f, 1.f);
			P.Offset *= FMath::Exp(-ReturnRate * Settle * H);
			const float MaxOff = FMath::Max(40.f, 3.f * P.Radius);
			if (P.Offset.Size() > MaxOff)
			{
				P.Offset = P.Offset.GetSafeNormal() * MaxOff;
			}
			P.LiftVel -= 980.f * H;
			P.Lift += P.LiftVel * H;
			if (P.Lift <= 0.f)
			{
				P.Lift = 0.f;
				P.LiftVel = 0.f;
			}
		}
	}
	for (FPosterPushedOriginal& P : Pushed)
	{
		AActor* A = P.Actor.Get();
		USceneComponent* Root = IsValid(A) ? A->GetRootComponent() : nullptr;
		if (!Root || A->IsHidden())
		{
			continue;
		}
		// A little hop and waddle with each step while it walks.
		const float Hop = P.Moving * FMath::Min(4.f, 0.12f * P.Radius) * FMath::Abs(FMath::Sin(P.StepPhase));
		// The tumble turns it about its mesh centre and lifts it just enough that no corner sinks into the floor.
		const FQuat TQ = PosterRainPrivate::TumbleRotation(P.TumbleYaw, P.TumbleClock, FMath::Max(0.f, SpinTiltDegrees), P.TumbleOn, P.TumbleSeed);
		// The waddle with each step, as one eased vector (axis * angle) so a new heading never snaps it.
		const FVector2D Heading = (P.WanderGoal - P.Wander).GetSafeNormal();
		const float Roll = P.Moving * FMath::DegreesToRadians(5.f) * FMath::Sin(P.StepPhase);
		P.RollVec = FMath::Vector2DInterpTo(P.RollVec, Heading * Roll, FMath::Min(DeltaSeconds, 0.1f), 12.f);
		const float RollAngle = (float)P.RollVec.Size();
		const FQuat FullQ = RollAngle < 1.e-4f ? TQ : FQuat(FVector(P.RollVec.X / RollAngle, P.RollVec.Y / RollAngle, 0.f), RollAngle) * TQ;
		const float FloorLift = FMath::Max(0.f, PosterRainPrivate::BoxHalfZ(FullQ * P.BoxRot, P.BoxExtent) - PosterRainPrivate::BoxHalfZ(P.BoxRot, P.BoxExtent));
		const FVector Pivot = P.CenterOffset - FullQ.RotateVector(P.CenterOffset);
		const FVector Want = P.Home.GetLocation() + Pivot + FVector(P.Wander.X + P.Offset.X, P.Wander.Y + P.Offset.Y, P.Lift + Hop + FloorLift);
		if (!Root->GetComponentLocation().Equals(Want, 0.01))
		{
			Root->SetWorldLocation(Want);
		}
		const FQuat WantRot = FullQ * P.HomeRot;
		if (!Root->GetComponentQuat().Equals(WantRot, 1.e-5f))
		{
			Root->SetWorldRotation(WantRot);
		}
	}
}

void APosterRainManager::TickGlobe(float DeltaSeconds)
{
	if (!bGlobeReady || !IsValid(Globe) || FMath::IsNearlyZero(GlobeDegreesPerSecond))
	{
		return;
	}
	// Rotate from the start transform by an absolute angle, so no error builds up over long runs.
	GlobeAngleDeg = FMath::Fmod(GlobeAngleDeg + (double)GlobeDegreesPerSecond * DeltaSeconds, 360.0);
	const FQuat Q(GlobeAxisWorld, FMath::DegreesToRadians(GlobeAngleDeg));
	const FVector Location = GlobePivotWorld + Q.RotateVector(GlobeStartTransform.GetLocation() - GlobePivotWorld);
	const FQuat Rotation = Q * GlobeStartTransform.GetRotation();
	Globe->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
}

void APosterRainManager::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ApplyCameraFocus();   // (cheap; lets the blur settings be changed while playing)
	ApplyColorGrade();
	ApplyFog();
	TickGlobe(DeltaSeconds);
	TickJiggle(DeltaSeconds);
	TickGrass(DeltaSeconds);
	ActiveItems.RemoveAll([](const TObjectPtr<APosterRainItem>& I) { return !IsValid(I.Get()); });
	TickIdleItems(DeltaSeconds);
	TickContacts(DeltaSeconds);
	TickPushedOriginals(DeltaSeconds);
	TickPendingDrops();
	EnforceGroundLimit();
#if !UE_BUILD_SHIPPING
	if (bEnterHeld && GEngine && GetWorld() && SizeSteps.Num() > 0)
	{
		const float Held = (float)GetWorld()->GetRealTimeSeconds() - EnterPressTime;
		const int32 Step = PickSizeStep(Held);
		FString Bar;
		for (int32 i = 0; i < SizeSteps.Num(); ++i)
		{
			Bar += i <= Step ? TEXT("#") : TEXT("-");
		}
		GEngine->AddOnScreenDebugMessage((uint64)GetUniqueID(), 0.f, FColor::Yellow,
			FString::Printf(TEXT("Size [%s]  x%.1f"), *Bar, SizeSteps[Step]));
	}
#endif
}

#if WITH_EDITOR
void APosterRainManager::RefreshOriginalSwitches()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	TMap<const AActor*, bool> Before;
	for (const FPosterOriginalSwitch& S : OriginalSwitches)
	{
		if (S.Actor)
		{
			Before.Add(S.Actor.Get(), S.bReplace);
		}
	}
	TArray<FPosterOriginalSwitch> List;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* A = *It;
		if (!IsValid(A) || A == Globe || A->IsHidden())
		{
			continue;   // hidden = tidied away
		}
		const UStaticMeshComponent* C = A->GetStaticMeshComponent();
		const UStaticMesh* M = C ? C->GetStaticMesh() : nullptr;
		if (!M)
		{
			continue;
		}
		const FString Name = M->GetName();
		if (IsFloorExcluded(Name) || IsShapeShiftMesh(Name)
			|| !OriginalNamePrefixes.ContainsByPredicate([&Name](const FString& Prefix) { return !Prefix.IsEmpty() && Name.StartsWith(Prefix); }))
		{
			continue;
		}
		{
			// Things floating at the start come down like the rain; they are not in this list.
			const FBoxSphereBounds MB = M->GetBounds();
			const FTransform T = C->GetComponentTransform();
			const float Bottom = (float)T.TransformPosition(MB.Origin).Z - (float)(MB.BoxExtent.Z * FMath::Abs(T.GetScale3D().Z));
			if (Bottom > GroundZ + FloatingMinHeight)
			{
				continue;
			}
		}
		FPosterOriginalSwitch S;
		S.Actor = A;
		S.Name = A->GetActorLabel();
		const bool* Old = Before.Find(A);
		S.bReplace = Old ? *Old : true;
		List.Add(S);
	}
	List.Sort([](const FPosterOriginalSwitch& X, const FPosterOriginalSwitch& Y) { return X.Name < Y.Name; });
	Modify();
	OriginalSwitches = MoveTemp(List);
	UE_LOG(LogPosterRain, Display, TEXT("PosterRain: %d originals in the replace list."), OriginalSwitches.Num());
}

void APosterRainManager::CollectModelsFromFolder()
{
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	FString Folder = ModelFolder;
	Folder.RemoveFromEnd(TEXT("/"));
	Registry.ScanPathsSynchronous({ Folder }, false);

	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*Folder));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UStaticMesh::StaticClass()->GetClassPathName());

	TArray<FAssetData> Found;
	Registry.GetAssets(Filter, Found);
	Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });

	Modify();
	const TArray<FPosterModel> Previous = Models;   // keep per-model tuning for meshes that were already listed
	Models.Reset();
	for (const FAssetData& Asset : Found)
	{
		const FString Name = Asset.AssetName.ToString();
		if (ModelNamePrefixes.Num() > 0 && !ModelNamePrefixes.ContainsByPredicate([&Name](const FString& Prefix) { return !Prefix.IsEmpty() && Name.StartsWith(Prefix); }))
		{
			continue;
		}
		if (ModelNameExcludes.ContainsByPredicate([&Name](const FString& Ex) { return !Ex.IsEmpty() && Name.Contains(Ex); }))
		{
			continue;
		}
		UStaticMesh* Mesh = Cast<UStaticMesh>(Asset.GetAsset());
		if (!Mesh)
		{
			continue;
		}
		const FPosterModel* Old = Previous.FindByPredicate([Mesh](const FPosterModel& M) { return M.StaticMesh == Mesh; });
		FPosterModel Entry = Old ? *Old : FPosterModel();
		Entry.StaticMesh = Mesh;
		Models.Add(Entry);
	}
	UE_LOG(LogPosterRain, Display, TEXT("PosterRain: collected %d models from %s"), Models.Num(), *Folder);
}
#endif
