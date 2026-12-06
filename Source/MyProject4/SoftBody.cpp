#include "SoftBody.h"

#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "UnrealClient.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSoftBody, Log, All);

namespace SoftBodyPrivate
{
	constexpr float MaxSubStep = 1.f / 240.f;
	constexpr int32 NumSlots = 7;        // float4 slots: Custom Primitive Data 0..27
	static const FName SlotParam0(TEXT("SoftBody_SB0"));

	/** Volume-keeping scale S along unit axis N: P*I + (S - P) N Nᵀ applied to V. */
	static FVector AxisScale(const FVector& N, float S, float P, const FVector& V)
	{
		return P * V + (S - P) * N * FVector::DotProduct(N, V);
	}

	/** Half-size of a component's oriented box along a world direction. */
	static float Support(const FTransform& X, const FVector& LocalExtent, const FVector& Dir)
	{
		const FVector S = X.GetScale3D().GetAbs();
		const FQuat Q = X.GetRotation();
		return FMath::Abs(FVector::DotProduct(Dir, Q.GetAxisX())) * LocalExtent.X * S.X
			+ FMath::Abs(FVector::DotProduct(Dir, Q.GetAxisY())) * LocalExtent.Y * S.Y
			+ FMath::Abs(FVector::DotProduct(Dir, Q.GetAxisZ())) * LocalExtent.Z * S.Z;
	}

	/** Damped oscillator step (semi-implicit Euler): x'' = -w^2 (x - eq) - 2 d x'. */
	template <typename T>
	static void Oscillate(T& X, T& V, const T& Eq, float W, float D, float H)
	{
		V += (-(W * W) * (X - Eq) - 2.f * D * V) * H;
		X += V * H;
	}
}

int32 USoftBodyComponent::AwakeCount = 0;
int32 USoftBodyComponent::TotalCount = 0;

// =====================================================================================
// Presets
// =====================================================================================

FSoftBodySettings USoftBodyPresetLibrary::GetSoftBodyPreset(ESoftBodyPreset Preset)
{
	FSoftBodySettings S;   // WaterBalloon = the defaults of the spec, slightly heavier liquid
	S.InertiaStrength = 0.22f;
	switch (Preset)
	{
	case ESoftBodyPreset::Jelly:        // very soft, wobbles for a long time
		S.Softness = 0.8f; S.Mass = 0.6f; S.Restitution = 0.35f; S.Friction = 0.5f;
		S.SquashStrength = 0.4f; S.StretchStrength = 0.3f; S.MaxCompression = 0.45f; S.MaxStretch = 1.5f;
		S.WobbleAmplitude = 0.12f; S.WobbleFrequency = 5.f; S.WobbleDamping = 1.6f; S.InertiaStrength = 0.2f;
		S.SpringStiffness = 60.f; S.SpringDamping = 2.6f; S.SurfaceWaveSpeed = 3.f;
		break;
	case ESoftBodyPreset::Slime:        // squashes a lot, comes back slowly
		S.Softness = 1.f; S.Mass = 1.2f; S.Restitution = 0.08f; S.Friction = 0.9f;
		S.SquashStrength = 0.6f; S.StretchStrength = 0.35f; S.MaxCompression = 0.65f; S.MaxStretch = 1.7f;
		S.WobbleAmplitude = 0.07f; S.WobbleFrequency = 1.5f; S.WobbleDamping = 2.2f; S.InertiaStrength = 0.3f;
		S.SpringStiffness = 10.f; S.SpringDamping = 5.5f; S.SurfaceWaveSpeed = 1.f; S.ImpactThreshold = 30.f;
		break;
	case ESoftBodyPreset::Rubber:       // springy, bounces high
		S.Softness = 0.3f; S.Mass = 0.8f; S.Restitution = 0.8f; S.Friction = 0.9f;
		S.SquashStrength = 0.28f; S.StretchStrength = 0.2f; S.MaxCompression = 0.35f; S.MaxStretch = 1.35f;
		S.WobbleAmplitude = 0.04f; S.WobbleFrequency = 6.f; S.WobbleDamping = 8.f; S.InertiaStrength = 0.06f;
		S.SpringStiffness = 140.f; S.SpringDamping = 9.f; S.SurfaceWaveSpeed = 4.f;
		break;
	case ESoftBodyPreset::Marshmallow:  // soft, hardly bounces, no jiggle
		S.Softness = 0.75f; S.Mass = 0.3f; S.Restitution = 0.12f; S.Friction = 0.8f;
		S.SquashStrength = 0.5f; S.StretchStrength = 0.1f; S.MaxCompression = 0.55f; S.MaxStretch = 1.2f;
		S.WobbleAmplitude = 0.03f; S.WobbleFrequency = 3.f; S.WobbleDamping = 9.f; S.InertiaStrength = 0.05f;
		S.SpringStiffness = 22.f; S.SpringDamping = 9.f; S.SurfaceWaveSpeed = 2.f;
		break;
	case ESoftBodyPreset::Pudding:      // fine, quick surface tremble
		S.Softness = 0.55f; S.Mass = 0.9f; S.Restitution = 0.3f; S.Friction = 0.5f;
		S.SquashStrength = 0.3f; S.StretchStrength = 0.2f; S.MaxCompression = 0.45f; S.MaxStretch = 1.4f;
		S.WobbleAmplitude = 0.07f; S.WobbleFrequency = 8.f; S.WobbleDamping = 2.8f; S.InertiaStrength = 0.12f;
		S.SpringStiffness = 80.f; S.SpringDamping = 4.5f; S.SurfaceWaveSpeed = 5.f;
		break;
	case ESoftBodyPreset::WaterBalloon:
	case ESoftBodyPreset::Custom:
	default:
		break;
	}
	return S;
}

// =====================================================================================
// USoftBodyComponent
// =====================================================================================

USoftBodyComponent::USoftBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;   // read this frame's physics result
	MaterialLibrary = TSoftObjectPtr<USoftBodyMaterialLibrary>(FSoftObjectPath(TEXT("/Game/SoftBody/DA_SoftBodyMaterials.DA_SoftBodyMaterials")));
	ApplySettings(USoftBodyPresetLibrary::GetSoftBodyPreset(ESoftBodyPreset::WaterBalloon), false);
}

#if WITH_EDITOR
void USoftBodyComponent::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetMemberPropertyName();
	if (Name == GET_MEMBER_NAME_CHECKED(USoftBodyComponent, Preset))
	{
		if (Preset != ESoftBodyPreset::Custom)
		{
			ApplySettings(USoftBodyPresetLibrary::GetSoftBodyPreset(Preset), false);
		}
	}
	else if (FSoftBodySettings::StaticStruct()->FindPropertyByName(Name))
	{
		Preset = ESoftBodyPreset::Custom;   // a value was tuned by hand
		RefreshPhysicsSettings();
	}
}
#endif

FSoftBodySettings USoftBodyComponent::GetSettings() const
{
	FSoftBodySettings S;
	S.EnableSoftBody = EnableSoftBody; S.EnableBounce = EnableBounce; S.EnableSquash = EnableSquash;
	S.EnableWobble = EnableWobble; S.EnableInertia = EnableInertia;
	S.Softness = Softness; S.Mass = Mass; S.Restitution = Restitution; S.Friction = Friction;
	S.SquashStrength = SquashStrength; S.StretchStrength = StretchStrength; S.MaxCompression = MaxCompression; S.MaxStretch = MaxStretch;
	S.WobbleAmplitude = WobbleAmplitude; S.WobbleFrequency = WobbleFrequency; S.WobbleDamping = WobbleDamping;
	S.InertiaStrength = InertiaStrength; S.SpringStiffness = SpringStiffness; S.SpringDamping = SpringDamping;
	S.VolumePreservation = VolumePreservation; S.ImpactThreshold = ImpactThreshold; S.SurfaceWaveSpeed = SurfaceWaveSpeed;
	S.RandomPhase = RandomPhase;
	return S;
}

void USoftBodyComponent::ApplySettings(const FSoftBodySettings& S, bool bMarkCustom)
{
	EnableSoftBody = S.EnableSoftBody; EnableBounce = S.EnableBounce; EnableSquash = S.EnableSquash;
	EnableWobble = S.EnableWobble; EnableInertia = S.EnableInertia;
	Softness = FMath::Clamp(S.Softness, 0.f, 1.f);
	Mass = FMath::Clamp(S.Mass, 0.01f, 1000.f);
	Restitution = FMath::Clamp(S.Restitution, 0.f, 1.f);
	Friction = FMath::Clamp(S.Friction, 0.f, 4.f);
	SquashStrength = FMath::Clamp(S.SquashStrength, 0.f, 2.f);
	StretchStrength = FMath::Clamp(S.StretchStrength, 0.f, 2.f);
	MaxCompression = FMath::Clamp(S.MaxCompression, 0.f, 0.9f);
	MaxStretch = FMath::Clamp(S.MaxStretch, 1.f, 3.f);
	WobbleAmplitude = FMath::Clamp(S.WobbleAmplitude, 0.f, 0.5f);
	WobbleFrequency = FMath::Clamp(S.WobbleFrequency, 0.1f, 20.f);
	WobbleDamping = FMath::Clamp(S.WobbleDamping, 0.f, 30.f);
	InertiaStrength = FMath::Clamp(S.InertiaStrength, 0.f, 1.f);
	SpringStiffness = FMath::Clamp(S.SpringStiffness, 1.f, 1000.f);
	SpringDamping = FMath::Clamp(S.SpringDamping, 0.f, 100.f);
	VolumePreservation = FMath::Clamp(S.VolumePreservation, 0.f, 1.f);
	ImpactThreshold = FMath::Clamp(S.ImpactThreshold, 0.f, 5000.f);
	SurfaceWaveSpeed = FMath::Clamp(S.SurfaceWaveSpeed, 0.1f, 20.f);
	RandomPhase = S.RandomPhase;
	if (bMarkCustom)
	{
		Preset = ESoftBodyPreset::Custom;
	}
	if (HasBegunPlay())
	{
		RefreshPhysicsSettings();
		WakeSoftBody();
	}
}

void USoftBodyComponent::ApplyPreset(ESoftBodyPreset NewPreset)
{
	ApplySettings(USoftBodyPresetLibrary::GetSoftBodyPreset(NewPreset), false);
	Preset = NewPreset;
}

void USoftBodyComponent::BeginPlay()
{
	Super::BeginPlay();
	++TotalCount;
	SetupSoftBody();
}

void USoftBodyComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	SetAwake(false);
	--TotalCount;
	if (PhysicsComponent)
	{
		PhysicsComponent->OnComponentHit.RemoveDynamic(this, &USoftBodyComponent::HandleHit);
		PhysicsComponent->OnComponentWake.RemoveDynamic(this, &USoftBodyComponent::HandleWake);
	}
	Super::EndPlay(Reason);
}

void USoftBodyComponent::SetupSoftBody()
{
	if (bSetupDone)
	{
		RestoreOriginalMaterials();
		if (PhysicsComponent)
		{
			PhysicsComponent->OnComponentHit.RemoveDynamic(this, &USoftBodyComponent::HandleHit);
			PhysicsComponent->OnComponentWake.RemoveDynamic(this, &USoftBodyComponent::HandleWake);
		}
	}
	bSetupDone = true;

	ResolveComponents();
	if (Visuals.IsEmpty())
	{
		// Nothing to deform: stay asleep.
		SetComponentTickEnabled(false);
		return;
	}

	bPhysicsDriven = PhysicsComponent && (DriveMode == ESoftBodyDriveMode::Physics
		|| (DriveMode == ESoftBodyDriveMode::Auto && PhysicsComponent->IsSimulatingPhysics()));
	if (bPhysicsDriven)
	{
		PhysicsComponent->SetNotifyRigidBodyCollision(true);
		PhysicsComponent->OnComponentHit.AddUniqueDynamic(this, &USoftBodyComponent::HandleHit);
		PhysicsComponent->OnComponentWake.AddUniqueDynamic(this, &USoftBodyComponent::HandleWake);
	}
	RefreshPhysicsSettings();

	// Per-object phase. Spawners pass PhaseSeed so fixed-seed renders repeat;
	// placed actors fall back to a hash of their (saved, stable) name.
	const AActor* Owner = GetOwner();
	FRandomStream R(PhaseSeed != 0 ? PhaseSeed : (Owner ? (int32)FCrc::StrCrc32(*Owner->GetName()) : 1));
	PhaseOffset = RandomPhase ? R.FRandRange(0.f, 2.f * PI) : 0.f;

	if (bSwapToSoftMaterials)
	{
		SwapMaterials();
	}
	else
	{
		for (FVisualInfo& V : Visuals)
		{
			UMeshComponent* C = V.Comp.Get();
			FLinearColor Dummy;
			V.bHasSoftMaterial = C && C->GetNumMaterials() > 0;
			for (int32 i = 0; C && i < C->GetNumMaterials(); ++i)
			{
				UMaterialInterface* M = C->GetMaterial(i);
				V.bHasSoftMaterial &= M && M->GetVectorParameterValue(FHashedMaterialParameterInfo(SoftBodyPrivate::SlotParam0), Dummy);
			}
		}
	}

	ResetDeformation();
	PrevPosition = GetVisualCenter();
	PrevBodyQuat = GetBodyQuat();
	bHasPrevVelocity = false;
	bResting = false;
	SetComponentTickEnabled(true);
	SetComponentTickInterval(0.f);
	SetAwake(true);
}

void USoftBodyComponent::ResolveComponents()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	if (!PhysicsComponent)
	{
		PhysicsComponent = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
	}

	TArray<UMeshComponent*> Meshes;
	if (VisualComponents.Num() > 0)
	{
		for (UMeshComponent* M : VisualComponents)
		{
			if (M)
			{
				Meshes.Add(M);
			}
		}
	}
	else
	{
		Owner->GetComponents<UMeshComponent>(Meshes);
		Meshes.RemoveAll([this](UMeshComponent* M) { return M == PhysicsComponent || !M->IsVisible(); });
	}

	TMap<UMeshComponent*, float> KnownBoundsScale;
	for (const FVisualInfo& Old : Visuals)
	{
		if (UMeshComponent* C = Old.Comp.Get())
		{
			KnownBoundsScale.Add(C, Old.OriginalBoundsScale);
		}
	}
	Visuals.Reset();
	Radius = 1.f;
	for (UMeshComponent* M : Meshes)
	{
		FVisualInfo Info;
		Info.Comp = M;
		// CalcBounds already includes BoundsScale (raised below, and maybe by an earlier soft body): measure the mesh itself.
		FBoxSphereBounds Local = M->CalcBounds(FTransform::Identity);
		Local.BoxExtent /= FMath::Max(M->BoundsScale, KINDA_SMALL_NUMBER);
		Info.LocalCenter = Local.Origin;
		Info.LocalExtent = Local.BoxExtent.ComponentMax(FVector(0.5f));
		Info.OriginalRelScale = M->GetRelativeScale3D();
		const float* Known = KnownBoundsScale.Find(M);
		Info.OriginalBoundsScale = Known ? *Known : M->BoundsScale;
		M->SetBoundsScale(FMath::Max(M->BoundsScale, 1.5f));   // deformed vertices must not be culled
		Radius = FMath::Max(Radius, (float)(Info.LocalExtent * M->GetComponentScale().GetAbs()).GetMax());
		Visuals.Add(Info);
	}
}

void USoftBodyComponent::SwapMaterials()
{
	USoftBodyMaterialLibrary* Lib = MaterialLibrary.LoadSynchronous();
	if (Lib)
	{
		KeepAlive.AddUnique(Cast<UMaterialInterface>(Lib->SoftMaster));
	}
	const UMaterial* SourceBase = Lib && Lib->SourceMaster ? Lib->SourceMaster->GetBaseMaterial() : nullptr;

	for (FVisualInfo& V : Visuals)
	{
		UMeshComponent* C = V.Comp.Get();
		if (!C)
		{
			continue;
		}
		V.OriginalMaterials.Reset();
		V.bHasSoftMaterial = C->GetNumMaterials() > 0;
		for (int32 i = 0; i < C->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Original = C->GetMaterial(i);
			V.OriginalMaterials.Add(Original);
			FLinearColor Dummy;
			bool bSoft = false;
			if (Original && Original->GetVectorParameterValue(FHashedMaterialParameterInfo(SoftBodyPrivate::SlotParam0), Dummy))
			{
				bSoft = true;   // already has MF_SoftBodyDeformation
			}
			else if (Lib)
			{
				if (const TObjectPtr<UMaterialInterface>* Variant = Lib->Variants.Find(Original))
				{
					if (*Variant)
					{
						C->SetMaterial(i, *Variant);
						bSoft = true;
					}
				}
				else if (Lib->SoftMaster && Original && SourceBase && Original->GetBaseMaterial() == SourceBase)
				{
					// A new model that is not in the table yet: make a per-object instance with the same look.
					UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Lib->SoftMaster, C);
					if (UMaterialInstance* MI = Cast<UMaterialInstance>(Original))
					{
						MID->CopyParameterOverrides(MI);
					}
					C->SetMaterial(i, MID);
					KeepAlive.Add(MID);
					bSoft = true;
				}
			}
			V.bHasSoftMaterial &= bSoft;
		}
		if (!V.bHasSoftMaterial)
		{
			UE_LOG(LogSoftBody, Verbose, TEXT("%s: %s has a material without MF_SoftBodyDeformation; using the scale fallback."),
				*GetNameSafe(GetOwner()), *C->GetName());
		}
	}
	bMaterialsSwapped = true;
}

void USoftBodyComponent::RestoreOriginalMaterials()
{
	WriteDeformation(true);
	if (!bMaterialsSwapped)
	{
		return;
	}
	for (FVisualInfo& V : Visuals)
	{
		UMeshComponent* C = V.Comp.Get();
		if (!C)
		{
			continue;
		}
		for (int32 i = 0; i < V.OriginalMaterials.Num() && i < C->GetNumMaterials(); ++i)
		{
			C->SetMaterial(i, V.OriginalMaterials[i]);
		}
		V.bHasSoftMaterial = false;
		C->SetBoundsScale(V.OriginalBoundsScale);
	}
	bMaterialsSwapped = false;
}

void USoftBodyComponent::RefreshPhysicsSettings()
{
	if (!bPhysicsDriven || !PhysicsComponent || !PhysicsComponent->IsSimulatingPhysics())
	{
		return;
	}
	PhysicsComponent->SetMassOverrideInKg(NAME_None, Mass, true);

	UPhysicalMaterial* PM = NewObject<UPhysicalMaterial>(this);
	PM->Friction = Friction;
	PM->StaticFriction = Friction;
	PM->Restitution = EnableBounce ? Restitution : 0.f;
	PM->bOverrideFrictionCombineMode = true;
	PM->FrictionCombineMode = EFrictionCombineMode::Average;
	PM->bOverrideRestitutionCombineMode = true;
	PM->RestitutionCombineMode = EFrictionCombineMode::Max;   // the floor's own restitution must not kill the bounce
	RuntimePhysMat = PM;
	PhysicsComponent->SetPhysMaterialOverride(PM);

	// Slow motion: gravity x TimeScale^2 keeps the same arcs, only slower.
	bCustomGravity = !FMath::IsNearlyEqual(TimeScale, 1.f, 0.001f);
	PhysicsComponent->SetEnableGravity(!bCustomGravity);
}

FQuat USoftBodyComponent::GetBodyQuat() const
{
	if (PhysicsComponent)
	{
		return PhysicsComponent->GetComponentQuat();
	}
	const AActor* Owner = GetOwner();
	return Owner && Owner->GetRootComponent() ? Owner->GetRootComponent()->GetComponentQuat() : FQuat::Identity;
}

FVector USoftBodyComponent::GetVisualCenter() const
{
	FVector Sum = FVector::ZeroVector;
	int32 N = 0;
	for (const FVisualInfo& V : Visuals)
	{
		if (const UMeshComponent* C = V.Comp.Get())
		{
			Sum += C->GetComponentTransform().TransformPosition(V.LocalCenter);
			++N;
		}
	}
	if (N > 0)
	{
		return Sum / N;
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

void USoftBodyComponent::SetAwake(bool bAwake)
{
	if (bAwake != bCountedAwake)
	{
		bCountedAwake = bAwake;
		AwakeCount += bAwake ? 1 : -1;
	}
}

int32 USoftBodyComponent::GetAwakeCount() { return AwakeCount; }
int32 USoftBodyComponent::GetTotalCount() { return TotalCount; }

void USoftBodyComponent::WakeSoftBody()
{
	if (!bSetupDone)
	{
		return;
	}
	if (bResting)
	{
		bResting = false;
		RestTimer = 0.f;
		bHasPrevVelocity = false;
		AccelLowPass = FVector::ZeroVector;
		PrevPosition = GetVisualCenter();
		PrevBodyQuat = GetBodyQuat();
	}
	SetComponentTickEnabled(true);
	SetComponentTickInterval(0.f);
	SetAwake(true);
	if (bPhysicsDriven && PhysicsComponent && PhysicsComponent->IsSimulatingPhysics())
	{
		PhysicsComponent->WakeAllRigidBodies();
	}
}

void USoftBodyComponent::HandleWake(UPrimitiveComponent* WakingComponent, FName BoneName)
{
	WakeSoftBody();
}

void USoftBodyComponent::HandleHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	if (!EnableSoftBody || !PhysicsComponent)
	{
		return;
	}
	const FVector Center = GetVisualCenter();
	FVector N = Hit.ImpactNormal.GetSafeNormal();
	if (N.IsNearlyZero())
	{
		N = FVector::UpVector;
	}
	if (FVector::DotProduct(N, Center - Hit.ImpactPoint) < 0.f)
	{
		N = -N;   // always from the surface towards this body
	}

	// Speed along the normal just before the hit; also estimated from the impulse.
	FVector OtherVel = FVector::ZeroVector;
	if (OtherComp && OtherComp->IsSimulatingPhysics())
	{
		OtherVel = OtherComp->GetPhysicsLinearVelocity();
	}
	// The approach speed is the reliable measure. The impulse also carries the weight of anything stacked on top,
	// so it is only used when no velocity from the previous frame is known (just woken up).
	const float ByVelocity = FMath::Max(0.f, -(float)FVector::DotProduct(PrevVelocity - OtherVel, N));
	const float ByImpulse = (float)NormalImpulse.Size() / FMath::Max(0.01f, Mass) / (1.f + (EnableBounce ? Restitution : 0.f));
	const float Speed = (bHasPrevVelocity && !bResting ? ByVelocity : ByImpulse) / FMath::Max(0.01f, TimeScale);   // normal-time cm/s

	ContactNormal = N;
	ContactAge = 0.f;
	if (bResting && Speed < ImpactThreshold)
	{
		return;   // resting contact; nothing new happened
	}
	if (!bPendingImpact || Speed > PendingSpeed)
	{
		bPendingImpact = true;
		PendingPoint = Hit.ImpactPoint;
		PendingNormal = N;
		PendingSpeed = Speed;
	}
	WakeSoftBody();
}

void USoftBodyComponent::AddImpact(FVector WorldPoint, FVector WorldNormal, float Speed)
{
	const FVector N = WorldNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	ContactNormal = N;
	ContactAge = 0.f;
	if (!bPendingImpact || Speed > PendingSpeed)
	{
		bPendingImpact = true;
		PendingPoint = WorldPoint;
		PendingNormal = N;
		PendingSpeed = Speed;
	}
	WakeSoftBody();
}

void USoftBodyComponent::AddWobble(float Strength)
{
	const float S = FMath::Clamp(Strength, 0.f, 1.f) * Intensity;
	const float W = 2.f * PI * WobbleFrequency;
	BreathV += S * WobbleAmplitude * W;
	RippleAmp = FMath::Min(0.3f, RippleAmp + S * WobbleAmplitude);
	WakeSoftBody();
}

void USoftBodyComponent::ProcessImpact(const FVector& Point, const FVector& Normal, float SpeedN)
{
	if (!EnableSoftBody || SpeedN < ImpactThreshold)
	{
		return;
	}
	const float Range = FMath::Max(1.f, ReferenceImpactSpeed - ImpactThreshold);
	const float N = FMath::Clamp((SpeedN - ImpactThreshold) / Range, 0.f, 1.f);
	// Softness scales every response; 0.6 (the default) = 1.
	const float Gain = Intensity * (0.35f + 0.65f * Softness) / (0.35f + 0.65f * 0.6f);
	const FVector Center = GetVisualCenter();

	if (EnableSquash)
	{
		// Add to the running squash instead of restarting it; turn the axis towards the new normal by how much each contributes.
		const float Kick = N * SquashStrength * Gain;
		FVector Axis = Normal;
		if (FMath::Abs(SquashQ) > 0.01f)
		{
			FVector Old = SquashAxis;
			if (FVector::DotProduct(Old, Normal) < 0.f)
			{
				Old = -Old;
			}
			Axis = (Old * FMath::Abs(SquashQ) + Normal * Kick).GetSafeNormal(UE_SMALL_NUMBER, Normal);
		}
		SquashAxis = Axis;
		// An impulse of v on the spring peaks at about v / w (a bit less with damping): 1.5 makes the peak ~= Kick.
		SquashV += Kick * FMath::Sqrt(SpringStiffness) * 1.5f;
	}
	if (EnableWobble)
	{
		const float W = 2.f * PI * WobbleFrequency;
		BreathV += N * WobbleAmplitude * Gain * W * 0.6f;
		RippleAmp = FMath::Min(0.3f, RippleAmp + N * WobbleAmplitude * Gain);
		RippleOriginLocal = GetBodyQuat().UnrotateVector(Point - Center);
	}

	DebugImpactPoint = Point;
	DebugImpactNormal = Normal;
	DebugImpactStrength = N;
	DebugImpactAge = 0.f;
	OnSoftBodyImpact.Broadcast(Point, Normal, N);
}

void USoftBodyComponent::StepSprings(float Dt)
{
	using namespace SoftBodyPrivate;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Dt / MaxSubStep), 1, 64);
	const float H = Dt / Steps;

	const float Ws = FMath::Sqrt(SpringStiffness);
	const float Ds = 0.5f * SpringDamping;        // x'' = -K x - C x'  ->  d = C / 2
	const float Ww = 2.f * PI * WobbleFrequency;
	const float Dw = WobbleDamping;
	const float Wl = Ww * 0.45f;                   // liquid sloshes slower and longer than the skin
	const float Dl = Dw * 0.6f;

	// Resting under its own weight: a small sag along the contact normal while touching.
	const bool bTouching = ContactAge < 0.2f;
	const float Sag = (bTouching && EnableSquash) ? 0.06f * Softness * Intensity : 0.f;
	const float QMin = 1.f - MaxStretch;
	const float QMax = MaxCompression;

	for (int32 i = 0; i < Steps; ++i)
	{
		Oscillate(SquashQ, SquashV, Sag, Ws, Ds, H);
		if (SquashQ > QMax) { SquashQ = QMax; SquashV = FMath::Min(SquashV, 0.f); }
		if (SquashQ < QMin) { SquashQ = QMin; SquashV = FMath::Max(SquashV, 0.f); }

		Oscillate(BreathQ, BreathV, 0.f, Ww, Dw, H);
		BreathQ = FMath::Clamp(BreathQ, -0.3f, 0.3f);

		Oscillate(SwayQ, SwayV, WindOffset, Wl, Dl, H);
		const float SwayMax = FMath::Max(0.6f * Radius, 1.3f * (float)WindOffset.Size());
		if (SwayQ.SizeSquared() > SwayMax * SwayMax)
		{
			SwayQ = SwayQ.GetSafeNormal() * SwayMax;
			SwayV *= 0.5f;
		}
	}
	RippleAmp *= FMath::Exp(-Dw * Dt);
	WaveTime += Dt;
	if (bTouching)
	{
		// The flattening stays on the floor side while rolling.
		SquashAxis = FMath::Lerp(SquashAxis, ContactNormal * (FVector::DotProduct(SquashAxis, ContactNormal) < 0.f ? -1.f : 1.f),
			1.f - FMath::Exp(-12.f * Dt)).GetSafeNormal(UE_SMALL_NUMBER, ContactNormal);
	}
}

void USoftBodyComponent::ResetDeformation()
{
	SquashQ = SquashV = 0.f;
	BreathQ = BreathV = 0.f;
	SwayQ = SwayV = FVector::ZeroVector;
	RippleAmp = 0.f;
	StretchAmount = 0.f;
	bPendingImpact = false;
	WriteDeformation(true);
}

void USoftBodyComponent::SetSoftBodyEnabled(bool bEnabled)
{
	EnableSoftBody = bEnabled;
	if (!bEnabled)
	{
		ResetDeformation();
	}
	else
	{
		WakeSoftBody();
	}
}

bool USoftBodyComponent::IsSpeedTrackingOnly() const
{
	return !bPhysicsDriven;
}

void USoftBodyComponent::GoToRest()
{
	SquashV = 0.f;
	SquashQ = ContactAge < 0.2f && EnableSquash ? 0.06f * Softness * Intensity : 0.f;
	BreathQ = BreathV = 0.f;
	SwayQ = SwayV = FVector::ZeroVector;
	RippleAmp = 0.f;
	StretchAmount = 0.f;
	WriteDeformation(!EnableSoftBody);
	bResting = true;
	SetAwake(false);

	const bool bWakeEvents = bPhysicsDriven && PhysicsComponent && PhysicsComponent->BodyInstance.bGenerateWakeEvents;
	if (bWakeEvents)
	{
		// Nothing to do until something hits or wakes the body.
		if (bCustomGravity && PhysicsComponent->IsSimulatingPhysics())
		{
			PhysicsComponent->PutAllRigidBodiesToSleep();
		}
		SetComponentTickEnabled(false);
	}
	else
	{
		SetComponentTickInterval(0.25f);   // doze: check now and then whether it moves again
	}
}

void USoftBodyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bSetupDone || Visuals.Num() == 0)
	{
		return;
	}

	const float RealDt = FMath::Clamp(DeltaTime, 1e-4f, 0.1f);
	const float Ts = FMath::Max(0.01f, TimeScale);
	const float Dt = RealDt * Ts;
	const FVector Center = GetVisualCenter();
	const FQuat BodyQuat = GetBodyQuat();
	const bool bSimulating = bPhysicsDriven && PhysicsComponent && PhysicsComponent->IsSimulatingPhysics();

	FVector Vel = FVector::ZeroVector;
	if (bSimulating)
	{
		Vel = PhysicsComponent->GetPhysicsLinearVelocity();
	}
	else if (bHasPrevVelocity || !bResting)
	{
		Vel = (Center - PrevPosition) / RealDt;
	}

	if (bResting)
	{
		// Dozing: wake up when it moves again.
		PrevPosition = Center;
		if (Vel.Size() / Ts > 5.f)
		{
			WakeSoftBody();
		}
		return;
	}

	if (bSimulating && bCustomGravity && PhysicsComponent->IsAnyRigidBodyAwake())
	{
		PhysicsComponent->AddForce(FVector(0.f, 0.f, GetWorld()->GetGravityZ() * Ts * Ts), NAME_None, true);
	}

	const FVector VelN = Vel / Ts;   // normal-time cm/s
	const float SpeedN = VelN.Size();

	// Inertia: the liquid lags behind every change of velocity that is not free fall.
	if (bHasPrevVelocity && EnableInertia && EnableSoftBody)
	{
		FVector DeltaV = VelN - PrevVelocity / Ts;
		if (bSimulating)
		{
			DeltaV -= FVector(0.f, 0.f, GetWorld()->GetGravityZ()) * Dt;   // free fall does not slosh
		}
		else
		{
			DeltaV.Z = 0.f;   // hand-made falls report their landing through AddImpact
		}
		// Only changes of acceleration slosh: a steady push (resting on the floor, a long slide) fades out.
		const FVector Accel = DeltaV / FMath::Max(1e-4f, Dt);
		AccelLowPass = FMath::Lerp(AccelLowPass, Accel, 1.f - FMath::Exp(-Dt / 0.3f));
		const FVector Drive = (Accel - AccelLowPass) * Dt;
		const float Wl = 2.f * PI * WobbleFrequency * 0.45f;
		const float Gain = InertiaStrength * Intensity * (0.35f + 0.65f * Softness) / (0.35f + 0.65f * 0.6f);
		SwayV += -Drive / FMath::Max(1.f, ReferenceImpactSpeed) * Gain * Radius * Wl;
	}

	// Air stretch along the direction of travel, faded out while touching something.
	const float ContactWeight = FMath::Exp(-ContactAge * 8.f);
	if (EnableSquash && EnableSoftBody)
	{
		const float Target = StretchStrength * Intensity * FMath::Clamp(SpeedN / FMath::Max(1.f, ReferenceImpactSpeed), 0.f, 1.f) * (1.f - ContactWeight);
		StretchAmount = FMath::FInterpTo(StretchAmount, Target, Dt, 10.f);
		if (SpeedN > 1.f)
		{
			StretchDir = VelN / SpeedN;
		}
	}
	else
	{
		StretchAmount = 0.f;
	}

	// Airborne: the squash axis turns with the body.
	if (ContactAge >= 0.2f)
	{
		SquashAxis = (BodyQuat * PrevBodyQuat.Inverse()).RotateVector(SquashAxis).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	}

	if (bPendingImpact)
	{
		bPendingImpact = false;
		ProcessImpact(PendingPoint, PendingNormal, PendingSpeed);
	}

	StepSprings(Dt);
	ContactAge += Dt;
	DebugImpactAge += Dt;
	WriteDeformation(!EnableSoftBody);

	// Stop ticking once everything has settled.
	const float Sag = ContactAge < 0.2f && EnableSquash ? 0.06f * Softness * Intensity : 0.f;
	const float Energy = FMath::Abs(SquashQ - Sag) + FMath::Abs(SquashV) / FMath::Sqrt(SpringStiffness)
		+ FMath::Abs(BreathQ) + FMath::Abs(BreathV) / (2.f * PI * WobbleFrequency)
		+ (SwayQ.Size() + SwayV.Size() / (2.f * PI * WobbleFrequency * 0.45f)) / FMath::Max(1.f, Radius)
		+ RippleAmp + StretchAmount;
	const bool bStill = bSimulating ? (!PhysicsComponent->IsAnyRigidBodyAwake() || SpeedN < 4.f) : SpeedN < 2.f;
	if (Energy < 0.003f && bStill && WindOffset.IsNearlyZero())
	{
		RestTimer += RealDt;
		if (RestTimer > 0.5f)
		{
			GoToRest();
		}
	}
	else
	{
		RestTimer = 0.f;
	}

	if (bShowDebug)
	{
		DrawDebug(RealDt);
	}

	PrevVelocity = Vel;
	PrevPosition = Center;
	PrevBodyQuat = BodyQuat;
	bHasPrevVelocity = true;
}

void USoftBodyComponent::WriteDeformation(bool bZero)
{
	using namespace SoftBodyPrivate;
	const float S = 1.f - SquashQ;
	const float P = FMath::Pow(1.f / FMath::Sqrt(FMath::Max(0.05f, S)), VolumePreservation);
	const float Sv = FMath::Min(1.f + StretchAmount, MaxStretch);
	const float Pv = FMath::Pow(1.f / FMath::Sqrt(Sv), VolumePreservation);
	const float ContactWeight = FMath::Exp(-ContactAge * 8.f);
	const FVector Center = GetVisualCenter();
	const FQuat BodyQuat = GetBodyQuat();

	// M = Msquash * Mstretch, then (M - I) by rows.
	FVector Cols[3];
	const FVector E[3] = { FVector(1, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1) };
	for (int32 j = 0; j < 3; ++j)
	{
		const FVector A = AxisScale(StretchDir, Sv, Pv, E[j]);
		Cols[j] = AxisScale(SquashAxis, S, P, A);
	}
	FVector Rows[3];
	for (int32 i = 0; i < 3; ++i)
	{
		Rows[i] = FVector(Cols[0][i], Cols[1][i], Cols[2][i]) - E[i];
	}

	LastDeformation = bZero ? 0.f : FMath::Max3(FMath::Abs(S - 1.f), FMath::Abs(Sv - 1.f),
		FMath::Max3(FMath::Abs(BreathQ), RippleAmp, (float)SwayQ.Size() / FMath::Max(1.f, Radius)));

	const float RipplePhase = FMath::Fmod(2.f * PI * WobbleFrequency * WaveTime + PhaseOffset, 2.f * PI * 64.f);
	const float RippleK = WobbleFrequency / FMath::Max(0.1f, SurfaceWaveSpeed);   // waves per radius
	const FVector RippleOrigin = BodyQuat.RotateVector(RippleOriginLocal);

	for (FVisualInfo& V : Visuals)
	{
		UMeshComponent* C = V.Comp.Get();
		if (!C)
		{
			continue;
		}
		if (!V.bHasSoftMaterial)
		{
			// No MF_SoftBodyDeformation in the material: approximate with the component scale (local axes only).
			FVector Scale = V.OriginalRelScale;
			if (!bZero)
			{
				const FQuat Q = C->GetComponentQuat();
				const FVector Ax[3] = { Q.GetAxisX(), Q.GetAxisY(), Q.GetAxisZ() };
				for (int32 a = 0; a < 3; ++a)
				{
					const FVector Mv = AxisScale(SquashAxis, S, P, AxisScale(StretchDir, Sv, Pv, Ax[a]));
					Scale[a] *= FMath::Clamp((float)FVector::DotProduct(Ax[a], Mv) * (1.f + BreathQ), 0.3f, 2.f);
				}
			}
			C->SetRelativeScale3D(Scale);
			continue;
		}

		if (bZero)
		{
			for (int32 k = 0; k < NumSlots; ++k)
			{
				C->SetCustomPrimitiveDataVector4(k * 4, FVector4(0, 0, 0, 0));
			}
			continue;
		}

		const FTransform X = C->GetComponentTransform();
		// The material's ObjectPositionWS is the bounds centre, not the pivot: measure everything from there.
		const FVector O = C->Bounds.Origin;
		const FVector MyCenter = X.TransformPosition(V.LocalCenter);
		// Squash about the contact point so the bottom stays on the floor; about the centre in the air.
		FVector ContactSide = ContactNormal;
		const FVector Pivot = MyCenter - ContactSide * Support(X, V.LocalExtent, ContactSide) * ContactWeight;

		C->SetCustomPrimitiveDataVector4(0, FVector4(Rows[0], Radius));
		C->SetCustomPrimitiveDataVector4(4, FVector4(Rows[1], BreathQ));
		C->SetCustomPrimitiveDataVector4(8, FVector4(Rows[2], EnableWobble ? RippleAmp : 0.f));
		C->SetCustomPrimitiveDataVector4(12, FVector4(Pivot - O, RipplePhase));
		C->SetCustomPrimitiveDataVector4(16, FVector4(MyCenter - O, RippleK));
		C->SetCustomPrimitiveDataVector4(20, FVector4(SwayQ, 1.f));
		// With wind, the lag is measured from the base (grass bends, its root stays).
		const float SwayHeight = WindOffset.IsNearlyZero() ? 0.f : FMath::Max(1.f, (float)(V.LocalExtent.Z * FMath::Abs(X.GetScale3D().Z)));
		C->SetCustomPrimitiveDataVector4(24, FVector4(RippleOrigin + (Center - MyCenter), SwayHeight));
	}
}

void USoftBodyComponent::DrawDebug(float RealDt) const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FVector Center = GetVisualCenter();
	if (DebugImpactAge < 1.5f)
	{
		const FColor Col = FColor::MakeRedToGreenColorFromScalar(1.f - DebugImpactStrength);
		DrawDebugPoint(World, DebugImpactPoint, 12.f, Col, false, 0.f, SDPG_Foreground);
		DrawDebugDirectionalArrow(World, DebugImpactPoint, DebugImpactPoint + DebugImpactNormal * 60.f, 12.f, Col, false, 0.f, SDPG_Foreground, 1.5f);
		DrawDebugString(World, DebugImpactPoint + FVector(0, 0, 10), FString::Printf(TEXT("hit %.2f"), DebugImpactStrength), nullptr, Col, 0.f, true);
	}
	const FVector V = bPhysicsDriven && PhysicsComponent ? PhysicsComponent->GetPhysicsLinearVelocity() : PrevVelocity;
	DrawDebugDirectionalArrow(World, Center, Center + V * 0.15f, 10.f, FColor::Cyan, false, 0.f, SDPG_Foreground, 1.f);
	DrawDebugString(World, Center + FVector(0, 0, Radius + 15.f),
		FString::Printf(TEXT("v %.0f  def %.2f%s"), V.Size() / FMath::Max(0.01f, TimeScale), LastDeformation, bResting ? TEXT(" (rest)") : TEXT("")),
		nullptr, FColor::White, 0.f, true);

	// Physics collision
	if (PhysicsComponent)
	{
		const FTransform X = PhysicsComponent->GetComponentTransform();
		const FColor Col = FColor(255, 160, 40);
		if (const UBodySetup* BS = PhysicsComponent->GetBodySetup())
		{
			const FVector S = X.GetScale3D().GetAbs();
			for (const FKSphereElem& E : BS->AggGeom.SphereElems)
			{
				DrawDebugSphere(World, X.TransformPosition(E.Center), E.Radius * S.GetMin(), 16, Col, false, 0.f, SDPG_World, 0.5f);
			}
			for (const FKBoxElem& E : BS->AggGeom.BoxElems)
			{
				const FTransform BX = E.GetTransform() * X;
				DrawDebugBox(World, BX.GetLocation(), FVector(E.X, E.Y, E.Z) * 0.5f * S, BX.GetRotation(), Col, false, 0.f, SDPG_World, 0.5f);
			}
			if (BS->AggGeom.ConvexElems.Num() > 0 || BS->AggGeom.SphylElems.Num() > 0)
			{
				const FBoxSphereBounds B = PhysicsComponent->Bounds;
				DrawDebugBox(World, B.Origin, B.BoxExtent, Col, false, 0.f, SDPG_World, 0.5f);
			}
		}
	}
#endif
}

// =====================================================================================
// ASoftBodyActor
// =====================================================================================

ASoftBodyActor::ASoftBodyActor()
{
	PrimaryActorTick.bCanEverTick = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ProxySphere = SphereFinder.Object;
	ProxyCube = CubeFinder.Object;
	ProxyCylinder = CylinderFinder.Object;

	PhysicsBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PhysicsBody"));
	SetRootComponent(PhysicsBody);
	PhysicsBody->SetStaticMesh(ProxySphere);
	PhysicsBody->SetVisibleFlag(false);           // collision only
	PhysicsBody->SetCastShadow(false);
	PhysicsBody->SetCollisionProfileName(TEXT("PhysicsActor"));
	PhysicsBody->SetSimulatePhysics(true);
	PhysicsBody->SetNotifyRigidBodyCollision(true);
	PhysicsBody->BodyInstance.bGenerateWakeEvents = true;
	PhysicsBody->BodyInstance.bUseCCD = true;
	PhysicsBody->SetLinearDamping(0.05f);
	PhysicsBody->SetAngularDamping(AngularDamping);
	PhysicsBody->SetCanEverAffectNavigation(false);

	VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
	VisualMesh->SetupAttachment(PhysicsBody);
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMesh->SetGenerateOverlapEvents(false);
	VisualMesh->SetCanEverAffectNavigation(false);
	VisualMesh->SetUsingAbsoluteScale(true);      // the collision proxy's scale must not stretch the model
	VisualMesh->SetBoundsScale(1.5f);

	SoftBody = CreateDefaultSubobject<USoftBodyComponent>(TEXT("SoftBody"));
	SoftBody->DriveMode = ESoftBodyDriveMode::Physics;
	SoftBody->PhysicsComponent = PhysicsBody;
	SoftBody->VisualComponents.Add(VisualMesh);
}

void ASoftBodyActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RebuildBody();
}

void ASoftBodyActor::RebuildBody()
{
	if (!Mesh)
	{
		VisualMesh->SetStaticMesh(nullptr);
		PhysicsBody->SetStaticMesh(ProxySphere);
		PhysicsBody->SetRelativeScale3D(FVector(0.5f));
		ResolvedShape = ESoftBodyCollisionShape::Sphere;
		return;
	}

	VisualMesh->SetStaticMesh(Mesh);
	const FBoxSphereBounds B = Mesh->GetBounds();
	const float Longest = 2.f * (float)B.BoxExtent.GetMax();
	const float Scale = TargetSize > 0.f ? TargetSize / FMath::Max(1.f, Longest) : MeshScale;
	const FVector Ext = (B.BoxExtent * Scale).ComponentMax(FVector(1.f));
	const float Ratio = (float)(Ext.GetMin() / Ext.GetMax());

	ResolvedShape = CollisionShape;
	if (ResolvedShape == ESoftBodyCollisionShape::Auto)
	{
		ResolvedShape = Ratio >= 0.6f ? ESoftBodyCollisionShape::Sphere : ESoftBodyCollisionShape::Box;
	}

	FVector ProxyScale;
	switch (ResolvedShape)
	{
	case ESoftBodyCollisionShape::Box:
		PhysicsBody->SetStaticMesh(ProxyCube);
		ProxyScale = Ext * CollisionFit / 50.f;          // engine cube = 100 cm
		break;
	case ESoftBodyCollisionShape::Cylinder:
		PhysicsBody->SetStaticMesh(ProxyCylinder);
		ProxyScale = Ext * CollisionFit / 50.f;
		break;
	case ESoftBodyCollisionShape::Sphere:
	default:
		PhysicsBody->SetStaticMesh(ProxySphere);
		ProxyScale = FVector((float)(Ext.X + Ext.Y + Ext.Z) / 3.f * CollisionFit / 50.f);   // spheres scale uniformly
		break;
	}
	ProxyScale = ProxyScale.ComponentMax(FVector(0.01f));
	PhysicsBody->SetRelativeScale3D(ProxyScale);
	PhysicsBody->SetAngularDamping(AngularDamping);

	// The model's bounds centre sits on the proxy's centre. The parent scale applies to the offset.
	VisualMesh->SetRelativeScale3D(FVector(Scale));
	VisualMesh->SetRelativeRotation(FRotator::ZeroRotator);
	VisualMesh->SetRelativeLocation(-(B.Origin * Scale) / ProxyScale);
}

void ASoftBodyActor::InitSoftBody(UStaticMesh* InMesh, float InTargetSize, ESoftBodyPreset InPreset, float InTimeScale)
{
	Mesh = InMesh;
	TargetSize = InTargetSize;
	SoftBody->TimeScale = InTimeScale;
	SoftBody->ApplyPreset(InPreset);
	RebuildBody();
	if (HasActorBegunPlay())
	{
		SoftBody->SetupSoftBody();
	}
}

void ASoftBodyActor::BeginPlay()
{
	Super::BeginPlay();
	if (PhysicsBody->IsSimulatingPhysics())
	{
		const float Ts = SoftBody ? SoftBody->TimeScale : 1.f;
		if (!InitialVelocity.IsNearlyZero())
		{
			PhysicsBody->SetPhysicsLinearVelocity(InitialVelocity * Ts);
		}
		if (!InitialAngularVelocity.IsNearlyZero())
		{
			PhysicsBody->SetPhysicsAngularVelocityInDegrees(InitialAngularVelocity * Ts);
		}
	}
}

// =====================================================================================
// ASoftBodyTestSpawner
// =====================================================================================

ASoftBodyTestSpawner::ASoftBodyTestSpawner()
{
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetRootComponent());
	Camera->SetRelativeLocationAndRotation(FVector(-1250.f, 0.f, 430.f), FRotator(-14.f, 0.f, 0.f));
	Camera->SetFieldOfView(62.f);
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;   // sharp frames for checking the shape
	Camera->PostProcessSettings.MotionBlurAmount = 0.f;
	SoftBodyClass = ASoftBodyActor::StaticClass();
}

void ASoftBodyTestSpawner::BeginPlay()
{
	Super::BeginPlay();
	Random.Initialize(7);
	for (const TCHAR* Path : { TEXT("/Engine/BasicShapes/Sphere.Sphere"), TEXT("/Engine/BasicShapes/Cube.Cube"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder") })
	{
		if (UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, Path))
		{
			FallbackMeshes.Add(M);
		}
	}

	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->SetViewTarget(this);
		if (APawn* Pawn = PC->GetPawn())
		{
			Pawn->SetActorHiddenInGame(true);   // the default pawn's sphere would sit in the middle of the test
			Pawn->SetActorEnableCollision(false);
		}
		EnableInput(PC);
		if (InputComponent)
		{
			InputComponent->BindKey(EKeys::One, IE_Pressed, this, &ASoftBodyTestSpawner::SpawnPresetComparison);
			InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ASoftBodyTestSpawner::Spawn50);
			InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ASoftBodyTestSpawner::Spawn100);
			InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ASoftBodyTestSpawner::Spawn200);
			InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &ASoftBodyTestSpawner::SpawnWallTest);
			InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &ASoftBodyTestSpawner::SpawnRampTest);
			InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &ASoftBodyTestSpawner::SpawnPairCollision);
			InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &ASoftBodyTestSpawner::SpawnHeightTest);
			InputComponent->BindKey(EKeys::P, IE_Pressed, this, &ASoftBodyTestSpawner::CyclePresetForAll);
			InputComponent->BindKey(EKeys::Up, IE_Pressed, this, &ASoftBodyTestSpawner::SoftnessUp);
			InputComponent->BindKey(EKeys::Down, IE_Pressed, this, &ASoftBodyTestSpawner::SoftnessDown);
			InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ASoftBodyTestSpawner::ToggleDebug);
			InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ASoftBodyTestSpawner::ClearAll);
		}
	}
	bSelfTest = FParse::Param(FCommandLine::Get(), TEXT("SoftBodySelfTest"));
}

UStaticMesh* ASoftBodyTestSpawner::PickMesh(int32 Index) const
{
	if (Meshes.Num() > 0)
	{
		const int32 i = ((Index % Meshes.Num()) + Meshes.Num()) % Meshes.Num();
		if (Meshes[i])
		{
			return Meshes[i];
		}
	}
	return FallbackMeshes.Num() > 0 ? FallbackMeshes[((Index % FallbackMeshes.Num()) + FallbackMeshes.Num()) % FallbackMeshes.Num()].Get() : nullptr;
}

ASoftBodyActor* ASoftBodyTestSpawner::SpawnOne(const FVector& Location, ESoftBodyPreset Preset, UStaticMesh* InMesh, const FVector& Velocity)
{
	UClass* Cls = SoftBodyClass ? SoftBodyClass.Get() : ASoftBodyActor::StaticClass();
	const FTransform T(FRotator(0.f, Random.FRandRange(-180.f, 180.f), 0.f), Location);
	ASoftBodyActor* A = GetWorld()->SpawnActorDeferred<ASoftBodyActor>(Cls, T, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!A)
	{
		return nullptr;
	}
	A->Mesh = InMesh;
	A->TargetSize = ObjectSize;
	A->InitialVelocity = Velocity;
	A->InitialAngularVelocity = Random.VRand() * 40.f;
	A->SoftBody->ApplyPreset(Preset);
	A->SoftBody->TimeScale = TestTimeScale;
	A->SoftBody->bShowDebug = bDebug;
	A->FinishSpawning(T);
	Spawned.Add(A);
	return A;
}

void ASoftBodyTestSpawner::SpawnPresetComparison()
{
	// One column per preset, three heights each, same model so only the softness differs.
	const ESoftBodyPreset Presets[] = { ESoftBodyPreset::WaterBalloon, ESoftBodyPreset::Jelly, ESoftBodyPreset::Slime,
		ESoftBodyPreset::Rubber, ESoftBodyPreset::Marshmallow, ESoftBodyPreset::Pudding };
	const float Heights[] = { 250.f, 500.f, 800.f };
	for (int32 p = 0; p < 6; ++p)
	{
		for (int32 h = 0; h < 3; ++h)
		{
			const FVector L = GetActorLocation() + FVector(-250.f + 250.f * h, -625.f + 250.f * p, Heights[h]);
			SpawnOne(L, Presets[p], PickMesh(p));
		}
	}
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(10, 4.f, FColor::Yellow, TEXT("左から WaterBalloon / Jelly / Slime / Rubber / Marshmallow / Pudding"));
	}
}

void ASoftBodyTestSpawner::SpawnStress(int32 Count)
{
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector2D D = FVector2D(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f)).GetSafeNormal() * FMath::Sqrt(Random.FRand()) * StressRadius;
		const FVector L = GetActorLocation() + FVector(D.X, D.Y, StressHeight + Random.FRandRange(0.f, 500.f));
		SpawnOne(L, (ESoftBodyPreset)Random.RandRange(0, 5), PickMesh(Random.RandRange(0, 1000)));
	}
}

void ASoftBodyTestSpawner::SpawnWallTest()
{
	for (int32 i = 0; i < 5; ++i)
	{
		const FVector L = WallTestOrigin + FVector(-400.f + 200.f * i, 500.f, 0.f);
		SpawnOne(L, (ESoftBodyPreset)i, PickMesh(i + 3), FVector(0.f, -950.f, 250.f));
	}
}

void ASoftBodyTestSpawner::SpawnRampTest()
{
	for (int32 i = 0; i < 4; ++i)
	{
		SpawnOne(RampTop + FVector(0.f, -300.f + 200.f * i, 60.f), (ESoftBodyPreset)i, FallbackMeshes.Num() > 0 ? FallbackMeshes[0].Get() : PickMesh(i));
	}
}

void ASoftBodyTestSpawner::SpawnPairCollision()
{
	for (int32 i = 0; i < 3; ++i)
	{
		const FVector Base = GetActorLocation() + FVector(-200.f + 300.f * i, 0.f, 160.f);
		SpawnOne(Base + FVector(0.f, -450.f, 0.f), (ESoftBodyPreset)(i * 2), PickMesh(i), FVector(0.f, 800.f, 260.f));
		SpawnOne(Base + FVector(0.f, 450.f, 0.f), (ESoftBodyPreset)(i * 2 + 1), PickMesh(i + 5), FVector(0.f, -800.f, 260.f));
	}
}

void ASoftBodyTestSpawner::SpawnHeightTest()
{
	const float Heights[] = { 150.f, 400.f, 800.f, 1200.f, 1600.f };
	for (int32 i = 0; i < 5; ++i)
	{
		SpawnOne(GetActorLocation() + FVector(300.f, -500.f + 250.f * i, Heights[i]), ESoftBodyPreset::WaterBalloon, PickMesh(0));
	}
}

void ASoftBodyTestSpawner::ClearAll()
{
	for (ASoftBodyActor* A : Spawned)
	{
		if (IsValid(A))
		{
			A->Destroy();
		}
	}
	Spawned.Reset();
}

void ASoftBodyTestSpawner::CyclePresetForAll()
{
	CyclePreset = (ESoftBodyPreset)(((int32)CyclePreset + 1) % 6);
	for (ASoftBodyActor* A : Spawned)
	{
		if (IsValid(A))
		{
			A->SoftBody->ApplyPreset(CyclePreset);
			A->SoftBody->AddWobble(0.6f);
		}
	}
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(11, 2.f, FColor::Yellow, FString::Printf(TEXT("Preset: %s"), *UEnum::GetDisplayValueAsText(CyclePreset).ToString()));
	}
}

void ASoftBodyTestSpawner::ChangeSoftnessForAll(float Delta)
{
	float Shown = 0.f;
	for (ASoftBodyActor* A : Spawned)
	{
		if (IsValid(A))
		{
			FSoftBodySettings S = A->SoftBody->GetSettings();
			S.Softness = FMath::Clamp(S.Softness + Delta, 0.f, 1.f);
			A->SoftBody->ApplySettings(S, true);
			A->SoftBody->AddWobble(0.5f);
			Shown = S.Softness;
		}
	}
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(11, 2.f, FColor::Yellow, FString::Printf(TEXT("Softness: %.1f"), Shown));
	}
}

void ASoftBodyTestSpawner::ToggleDebug()
{
	bDebug = !bDebug;
	for (ASoftBodyActor* A : Spawned)
	{
		if (IsValid(A))
		{
			A->SoftBody->bShowDebug = bDebug;
			if (bDebug)
			{
				A->SoftBody->WakeSoftBody();
			}
		}
	}
}

void ASoftBodyTestSpawner::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Spawned.RemoveAll([](const TObjectPtr<ASoftBodyActor>& A) { return !IsValid(A.Get()); });
	FrameTimeAvg = FrameTimeAvg <= 0.f ? DeltaSeconds : FMath::Lerp(FrameTimeAvg, DeltaSeconds, 0.05f);

	if (bShowHelp && GEngine)
	{
		GEngine->AddOnScreenDebugMessage(1, 0.f, FColor::White,
			TEXT("1 プリセット比較  2/3/4 50/100/200個  5 壁  6 坂  7 物同士  8 高さ違い  P プリセット変更  ↑↓ 柔らかさ  F デバッグ  R 消す"));
		GEngine->AddOnScreenDebugMessage(2, 0.f, FColor::Green,
			FString::Printf(TEXT("objects %d   soft-body ticking %d   %.1f fps"), USoftBodyComponent::GetTotalCount(), USoftBodyComponent::GetAwakeCount(),
				FrameTimeAvg > 0.f ? 1.f / FrameTimeAvg : 0.f));
	}
	if (bSelfTest)
	{
		SelfTestClock += DeltaSeconds;
		SelfTestStep();
	}
}

void ASoftBodyTestSpawner::SelfTestStep()
{
	// A scripted run for -SoftBodySelfTest: screenshots + stats in the log, then quit.
	struct FStep { float Time; int32 Action; const TCHAR* Shot; };
	static const FStep Steps[] = {
		{ 0.5f, 1, nullptr },               // preset comparison
		{ 1.05f, 0, TEXT("sb01_falling") },
		{ 1.35f, 0, TEXT("sb02_impact") },
		{ 1.6f, 0, TEXT("sb03_rebound") },
		{ 2.4f, 0, TEXT("sb04_wobble") },
		{ 6.0f, 9, TEXT("sb05_settled") },  // log
		{ 6.05f, 10, nullptr },             // clear
		{ 6.1f, 5, nullptr },               // wall + pairs + ramp
		{ 6.75f, 0, TEXT("sb06_wall_pairs") },
		{ 7.2f, 0, TEXT("sb07_wall_pairs") },
		{ 8.5f, 0, TEXT("sb08_ramp") },
		{ 11.0f, 9, nullptr },
		{ 11.05f, 10, nullptr },
		{ 11.1f, 2, nullptr },              // 200 objects
		{ 12.6f, 0, TEXT("sb09_stress") },
		{ 14.5f, 0, TEXT("sb10_stress_pile") },
		{ 24.0f, 9, TEXT("sb11_stress_rest") },
		{ 24.05f, 10, nullptr },
		{ 24.1f, 3, nullptr },              // debug + height test
		{ 25.6f, 0, TEXT("sb12_debug") },
		{ 27.0f, 4, nullptr },              // preset change at runtime
		{ 27.4f, 0, TEXT("sb13_preset_change") },
		{ 29.0f, 10, nullptr },
		{ 29.1f, 6, nullptr },              // close-up: impact lands at ~+0.75 s
		{ 29.75f, 0, TEXT("sb14_close_fall") },
		{ 29.88f, 0, TEXT("sb15_close_impact") },
		{ 29.96f, 0, TEXT("sb16_close_squash") },
		{ 30.08f, 0, TEXT("sb17_close_rebound") },
		{ 30.3f, 0, TEXT("sb18_close_air") },
		{ 30.7f, 0, TEXT("sb19_close_second") },
		{ 31.4f, 0, TEXT("sb20_close_wobble") },
		{ 33.0f, 9, TEXT("sb21_close_rest") },
		{ 33.2f, 8, nullptr },              // quit
	};
	while (SelfTestStage < (int32)UE_ARRAY_COUNT(Steps) && SelfTestClock >= Steps[SelfTestStage].Time)
	{
		const FStep& S = Steps[SelfTestStage++];
		switch (S.Action)
		{
		case 1: SpawnPresetComparison(); break;
		case 2: SpawnStress(200); break;
		case 3: ToggleDebug(); SpawnHeightTest(); break;
		case 4: CyclePresetForAll(); break;
		case 5: SpawnWallTest(); SpawnPairCollision(); SpawnRampTest(); break;
		case 8:
			UE_LOG(LogSoftBody, Display, TEXT("SBTEST done"));
			FPlatformMisc::RequestExit(false);
			break;
		case 9:
		{
			float MaxDef = 0.f;
			for (ASoftBodyActor* A : Spawned)
			{
				if (IsValid(A))
				{
					MaxDef = FMath::Max(MaxDef, A->SoftBody->GetDeformationAmount());
				}
			}
			UE_LOG(LogSoftBody, Display, TEXT("SBTEST t=%.1f objects=%d ticking=%d maxdef=%.3f avg_fps=%.1f"), SelfTestClock,
				USoftBodyComponent::GetTotalCount(), USoftBodyComponent::GetAwakeCount(), MaxDef, FrameTimeAvg > 0.f ? 1.f / FrameTimeAvg : 0.f);
			break;
		}
		case 10: ClearAll(); break;
		case 6:
		{
			// Three big objects right in front of the camera.
			const float Keep = ObjectSize;
			ObjectSize = 150.f;
			const ESoftBodyPreset P[] = { ESoftBodyPreset::WaterBalloon, ESoftBodyPreset::Jelly, ESoftBodyPreset::Slime };
			for (int32 i = 0; i < 3; ++i)
			{
				if (ASoftBodyActor* A = SpawnOne(GetActorLocation() + FVector(-650.f, -230.f + 230.f * i, 330.f), P[i],
					i == 0 && FallbackMeshes.Num() > 0 ? FallbackMeshes[0].Get() : PickMesh(i == 1 ? 2 : 0)))
				{
					A->PhysicsBody->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				}
			}
			ObjectSize = Keep;
			break;
		}
		default: break;
		}
		if (S.Shot)
		{
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s.png"), S.Shot), false, false);
			UE_LOG(LogSoftBody, Display, TEXT("SBTEST shot %s t=%.2f objects=%d ticking=%d"), S.Shot, SelfTestClock,
				USoftBodyComponent::GetTotalCount(), USoftBodyComponent::GetAwakeCount());
		}
	}
}
