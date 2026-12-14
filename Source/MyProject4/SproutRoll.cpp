// SPROUT v5 roll director: see SproutRoll.h. Every pose is a closed-form function of time and of the plan.
// Names here are kept apart from the other Sprout files (unity builds put them in one translation unit).
#include "SproutRoll.h"

#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

namespace SproutRollMath
{
	constexpr float Dormant = 1e-4f;    // unborn pieces wait at this scale (kept visible so their shaders are ready)
	constexpr float TrailSeg = 10.f;    // rainbow band segment length (cm)

	static float Clamp01(float X) { return FMath::Clamp(X, 0.f, 1.f); }
	static float Smooth(float A, float B, float X)
	{
		const float T = Clamp01((X - A) / FMath::Max(1e-4f, B - A));
		return T * T * (3.f - 2.f * T);
	}
	static float Smoother(float T)
	{
		T = Clamp01(T);
		return T * T * T * (T * (6.f * T - 15.f) + 10.f);
	}
	static float EaseOutCubic(float T) { T = Clamp01(T); return 1.f - FMath::Pow(1.f - T, 3.f); }
	static FVector Squash(float G, float Q)
	{
		const float Z = FMath::Max(0.f, G * (1.f + Q));
		const float XY = FMath::Max(0.f, G / FMath::Sqrt(FMath::Max(0.2f, 1.f + Q)));
		return FVector(XY, XY, Z);
	}
	static FTransform ComposeAt(const FVector& AnchorLocal, const FVector& AnchorWorld, const FQuat& Rot, const FVector& Scale)
	{
		return FTransform(Rot, AnchorWorld - Rot.RotateVector(Scale * AnchorLocal), Scale);
	}
	static FVector2D YawDir(float YawDeg)
	{
		const float R = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(R), FMath::Sin(R));
	}
	static FVector RandUnit(FRandomStream& Rng)
	{
		return FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f)).GetSafeNormal(1e-4f, FVector::UpVector);
	}
}
namespace SRM = SproutRollMath;

// grass, stems, sprouts and weeds (made bigger and more of them); the long ones are vines that creep along the band
static bool SproutRollIsGrassy(const UStaticMesh* M)
{
	if (!M) return false;
	const FString N = M->GetName();
	return N.Contains(TEXT("Grass")) || N.Contains(TEXT("Stem")) || N.Contains(TEXT("GreenSprouts")) || N.Contains(TEXT("Weed"));
}
static bool SproutRollIsVine(const UStaticMesh* M)
{
	if (!M) return false;
	const FString N = M->GetName();
	return N.Contains(TEXT("Strip")) || N.Contains(TEXT("Stem"));
}

float ASproutRollDirector::RainHeight(float FallSpeed, float Left) const
{
	// steady speed high up; over the last RainSettle seconds it slows to a soft touch (no gravity snap)
	const float Ts = FMath::Max(0.05f, RainSettle);
	Left = FMath::Max(0.f, Left);
	return FallSpeed * (Left - Ts * (1.f - FMath::Exp(-Left / Ts)));
}

static UStaticMeshComponent* SproutRollMakeMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Mats)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
	C->SetupAttachment(Parent);
	C->SetUsingAbsoluteLocation(true);
	C->SetUsingAbsoluteRotation(true);
	C->SetUsingAbsoluteScale(true);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetGenerateOverlapEvents(false);
	C->SetCanEverAffectNavigation(false);
	C->SetStaticMesh(Mesh);
	for (int32 I = 0; I < Mats.Num(); ++I) if (Mats[I]) C->SetMaterial(I, Mats[I]);
	C->SetCastShadow(false);
	C->SetVisibility(false);
	C->RegisterComponent();
	return C;
}

static void SproutRollInitPiece(FSproutRollPiece& P, const FSproutRollItem& It)
{
	P.Mesh = It.Mesh;
	P.Materials.Reset();
	P.BaseScale = It.Transform.GetScale3D();
	P.BaseRot = It.Transform.GetRotation();
	P.Foot = It.Transform.GetLocation();
	if (!P.Mesh) return;
	const TArray<FStaticMaterial>& SM = P.Mesh->GetStaticMaterials();
	for (int32 I = 0; I < SM.Num(); ++I)
	{
		UMaterialInterface* M = (It.Materials.IsValidIndex(I) && It.Materials[I]) ? It.Materials[I].Get() : SM[I].MaterialInterface.Get();
		P.Materials.Add(M);
	}
	const FBox Box = P.Mesh->GetBoundingBox();
	P.LocalCenter = Box.GetCenter();
	P.LocalBottom = FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
	P.Height = Box.GetSize().Z * P.BaseScale.Z;
	P.Size = (Box.GetSize() * P.BaseScale).GetMax();
}

// ====================================================================== actor

ASproutRollDirector::ASproutRollDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bAllowTickBeforeBeginPlay = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);
	SetupCameraDefaults();
}

void ASproutRollDirector::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPlanBuilt = false;
}

void ASproutRollDirector::BeginPlay()
{
	Super::BeginPlay();
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
	CamPreviewBind();
}

void ASproutRollDirector::Destroyed()
{
	ClearComponents();
	Super::Destroyed();
}

#if WITH_EDITOR
void ASproutRollDirector::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetPropertyName();
	static const TSet<FName> TimeOnly = {
		GET_MEMBER_NAME_CHECKED(ASproutRollDirector, TimelineSeconds), GET_MEMBER_NAME_CHECKED(ASproutRollDirector, PreviewTime),
		GET_MEMBER_NAME_CHECKED(ASproutRollDirector, bUsePreviewTime),
		// the camera work never changes the plan (it is laid out for the original camera)
		GET_MEMBER_NAME_CHECKED(ASproutRollDirector, CameraPresetKey), GET_MEMBER_NAME_CHECKED(ASproutRollDirector, CameraMode),
		GET_MEMBER_NAME_CHECKED(ASproutRollDirector, CameraSequence) };
	if (!TimeOnly.Contains(Name)) bPlanBuilt = false;
	LastEvaluated = -1.f;
	Evaluate(EffectiveTime());
}
#endif

void ASproutRollDirector::SetTimelineSeconds(float NewSeconds)
{
	TimelineSeconds = NewSeconds;
	Evaluate(EffectiveTime());
}

float ASproutRollDirector::EffectiveTime() const
{
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	return (!bGame && bUsePreviewTime) ? PreviewTime : TimelineSeconds;
}

void ASproutRollDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	CamPreviewTick(DeltaSeconds);       // only after a preview key was pressed while playing
	const float T = EffectiveTime();
	if (!bPlanBuilt || !FMath::IsNearlyEqual(T, LastEvaluated, 1e-5f) || CameraPresetKey != LastEvalPresetKey || BuiltSignature != PlanSignature()) Evaluate(T);
}

void ASproutRollDirector::RebuildPlan()
{
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutRollDirector::EvaluateAt(float Seconds)
{
	Evaluate(Seconds);
}

// ====================================================================== the Earth's roll

namespace SproutPace
{
	constexpr float Rate = 240.f;          // table samples per second
	/** the speed the points ask for at T (smootherstep between points: no jolt at a point) */
	static float SpeedAt(const TArray<FVector2D>& K, float T)
	{
		if (K.Num() == 0 || T <= K[0].X) return 0.f;
		for (int32 I = 1; I < K.Num(); ++I)
		{
			if (T < K[I].X)
			{
				const float U = (T - K[I - 1].X) / FMath::Max(1e-3f, K[I].X - K[I - 1].X);
				const float W = U * U * U * (U * (U * 6.f - 15.f) + 10.f);
				return FMath::Max(0.f, FMath::Lerp(K[I - 1].Y, K[I].Y, W));
			}
		}
		return FMath::Max(0.f, K.Last().Y);
	}
	static TArray<FVector2D> Sorted(const TArray<FVector2D>& In)
	{
		TArray<FVector2D> K = In;
		K.Sort([](const FVector2D& L, const FVector2D& R) { return L.X < R.X; });
		return K;
	}
}

int32 ASproutRollDirector::EarthPaceIndex() const
{
	const int32 Id = CamPresetId();
	// only with the Arc camera (and 14 Reference, always steady unless keyed): every other camera keeps the usual roll
	const bool bRef = Id == 14 || (Id >= 40 && Id <= 42) || Id == 15 || (Id >= 50 && Id <= 52);
	if (!bRef && !(Id == 13 || (Id >= 30 && Id <= 33))) return -1;
	const bool bVaried = EarthPaceKey > -0.5f ? EarthPaceKey >= 0.5f : (!bRef && ArcEarthPace == ESproutEarthPace::Varied);
	const TArray<FVector2D>& K = bVaried ? EarthPaceVaried : EarthPaceSteady;
	if (K.Num() < 2) return -1;
	return &K == &EarthPaceVaried ? 1 : 0;
}

float ASproutRollDirector::RollStartInUse() const
{
	const int32 Pace = EarthPaceIndex();
	if (Pace < 0) return RollStart;
	const TArray<FVector2D> K = SproutPace::Sorted(Pace ? EarthPaceVaried : EarthPaceSteady);
	return FMath::Max(0.f, K[0].X);
}

float ASproutRollDirector::ArcDriftRefSpeed() const
{
	if (EarthPaceIndex() < 0) return RollSpeed;
	const float T0 = 3.f, T1 = FMath::Max(T0 + 1.f, WhiteFadeStart);
	return FMath::Clamp((RollDistance(T1) - RollDistance(T0)) / (T1 - T0), 60.f, 500.f);
}

float ASproutRollDirector::RollDistance(float T) const
{
	const int32 Pace = EarthPaceIndex();
	if (Pace >= 0)
	{
		// an Arc pace: the speed points summed up once into a table (Simpson on each step), then read from it
		TArray<float>& Tab = PaceDist[Pace];
		const TArray<FVector2D> K = Tab.Num() ? TArray<FVector2D>() : SproutPace::Sorted(Pace ? EarthPaceVaried : EarthPaceSteady);
		if (Tab.Num() == 0)
		{
			const int32 N = FMath::CeilToInt((TotalDuration + 45.f) * SproutPace::Rate) + 1;
			Tab.SetNumUninitialized(N);
			Tab[0] = 0.f;
			const float H = 1.f / SproutPace::Rate;
			for (int32 I = 1; I < N; ++I)
			{
				const float A = (I - 1) * H;
				Tab[I] = Tab[I - 1] + H / 6.f * (SproutPace::SpeedAt(K, A) + 4.f * SproutPace::SpeedAt(K, A + 0.5f * H) + SproutPace::SpeedAt(K, A + H));
			}
			// (the last step's speed, to carry on past the table)
			Tab.Add(SproutPace::SpeedAt(K, (N - 1) * H));
		}
		const int32 N = Tab.Num() - 1;
		const float X = FMath::Max(0.f, T) * SproutPace::Rate;
		if (X >= N - 1) return Tab[N - 1] + Tab[N] * (X - (N - 1)) / SproutPace::Rate;
		const int32 I = FMath::FloorToInt(X);
		return FMath::Lerp(Tab[I], Tab[I + 1], X - I);
	}
	const float Tau = T - RollStart;
	if (Tau <= 0.f) return 0.f;
	const float A = 0.7f;                                  // gets going over about a second
	return RollSpeed * (Tau - A * (1.f - FMath::Exp(-Tau / A)));
}

float ASproutRollDirector::TimeAtDistance(float S) const
{
	const float R0 = RollStartInUse();
	if (S <= 0.f) return R0;
	// (the usual roll keeps its old bounds exactly: the same steps, the same last bit)
	float Lo = R0, Hi = TotalDuration + (EarthPaceIndex() < 0 ? 30.f : 40.f);
	for (int32 K = 0; K < 40; ++K)
	{
		const float M = 0.5f * (Lo + Hi);
		if (RollDistance(M) < S) Lo = M; else Hi = M;
	}
	return 0.5f * (Lo + Hi);
}

void ASproutRollDirector::PathAt(float S, FVector2D& OutXY, float& OutYaw, FQuat& OutRot) const
{
	const int32 N = PathXY.Num();
	if (N < 2) { OutXY = EarthStart; OutYaw = 0.f; OutRot = EarthItem.Transform.GetRotation(); return; }
	const float X = FMath::Clamp(S / PathStep, 0.f, float(N - 1) - 1e-3f);
	const int32 I = FMath::FloorToInt(X);
	const float A = X - I;
	OutXY = FMath::Lerp(PathXY[I], PathXY[I + 1], A);
	OutYaw = FMath::Lerp(PathYaw[I], PathYaw[I + 1], A);
	OutRot = FQuat::Slerp(PathRot[I], PathRot[I + 1], A);
}

float ASproutRollDirector::HopHeight(float T, float* OutVz, float* OutSinceImpact, float* OutStrength) const
{
	float H = 0.f, Vz = 0.f;
	float LastLand = -1e9f, LastStrength = 0.f;
	for (const FSproutRollHop& Hop : Hops)
	{
		const float End = Hop.Start + Hop.Duration;
		if (T >= End) { LastLand = End; LastStrength = Hop.Strength; continue; }
		if (T >= Hop.Start)
		{
			const float X = (T - Hop.Start) / Hop.Duration;
			H = 4.f * Hop.Height * X * (1.f - X);
			Vz = 4.f * Hop.Height * (1.f - 2.f * X) / Hop.Duration;
		}
		break;
	}
	// the pop itself wobbles it (14 Reference: a stronger "pon")
	if (LastLand < -1e8f) { LastLand = EarthPopTime; LastStrength = 0.6f * (IsRefCam() ? 1.f + 0.5f * FMath::Max(0.f, RefPopStrength) : 1.f); }
	if (OutVz) *OutVz = Vz;
	if (OutSinceImpact) *OutSinceImpact = T - LastLand;
	if (OutStrength) *OutStrength = LastStrength;
	return H;
}

FVector ASproutRollDirector::EarthCenterAt(float T, bool bWithHop) const
{
	FVector2D XY;
	float Yaw;
	FQuat R;
	PathAt(RollDistance(T), XY, Yaw, R);
	return FVector(XY.X, XY.Y, GroundZ + 0.96f * EarthRadius + (bWithHop ? HopHeight(T) : 0.f));
}

void ASproutRollDirector::EarthSoft(float T, FVector& OutPivot, FVector& OutScale, float& OutJellyTime, float& OutJellyAmp) const
{
	float Vz = 0.f, Since = 0.f, Str = 0.f;
	const float H = HopHeight(T, &Vz, &Since, &Str);
	float MaxH = 1.f;
	for (const FVector2D& B : Bounces) MaxH = FMath::Max(MaxH, B.Y);
	const float VMax = FMath::Sqrt(2.f * BounceGravity * MaxH);
	// lands: flattens against the floor and wobbles back; in the air: stretched along its fall
	const float Q = SoftSquash * Str * FMath::Exp(-5.f * Since) * FMath::Cos(2.f * PI * 3.f * FMath::Max(0.f, Since));
	const float Stretch = SoftStretch * FMath::Abs(Vz) / FMath::Max(1.f, VMax);
	const float Rolling = T > RollStartInUse() ? 0.025f * FMath::Exp(-H / 6.f) : 0.f;       // a soft ball sags a little as it rolls
	const float Sz = FMath::Clamp(1.f - Q + Stretch - Rolling, 0.55f, 1.5f);
	const float Sxy = 1.f / FMath::Sqrt(Sz);
	OutScale = FVector(Sxy, Sxy, Sz);
	const FVector C = EarthCenterAt(T, true);
	OutPivot = C - FVector(0.f, 0.f, 0.96f * EarthRadius * FMath::Exp(-H / 10.f));
	OutJellyTime = FMath::Max(0.f, Since);
	OutJellyAmp = 0.05f + 0.14f * Str * FMath::Exp(-1.5f * FMath::Max(0.f, Since));
}

// ====================================================================== plan

void ASproutRollDirector::BuildPlan()
{
	TGuardValue<bool> PlanCamera(bPlanningCamera, true);      // laid out for the original camera, whatever camera is in use
	BuiltSignature = PlanSignature();                          // (FeatherFlutter's rain is laid out for the camera in use)
	ArcSideCache.Reset();
	ArcExitCache.Reset();
	PaceDist[0].Reset();
	PaceDist[1].Reset();
	ClearComponents();
	Pieces.Reset();
	PathXY.Reset();
	PathYaw.Reset();
	PathRot.Reset();
	Hops.Reset();
	SegContact.Reset();
	EarthIndex = INDEX_NONE;
	LastTrailS = -1.f;
	FRandomStream Rng(RandomSeed);

	const FVector2D PcDir = SRM::YawDir(PosterCamRotation.Yaw);
	const FVector2D PcLoc(PosterCamLocation.X, PosterCamLocation.Y);

	// The field the poster camera shows.
	FVector2D Sum(0.f);
	int32 Count = 0;
	for (const FSproutRollItem& It : PosterItems)
	{
		const FVector2D Q(It.Transform.GetLocation());
		const FVector2D V = Q - PcLoc;
		const float Fwd = FVector2D::DotProduct(V, PcDir), Side = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
		if (Fwd > 0.f && Side < 0.36f * Fwd) { Sum += Q; ++Count; }
	}
	FieldCenter = Count > 0 ? Sum / float(Count) : FVector2D(300.f, 100.f);

	// ---- the rolling Earth
	if (EarthItem.Mesh)
	{
		FSproutRollPiece E;
		SproutRollInitPiece(E, EarthItem);
		E.Role = ESproutRollRole::Earth;
		E.Birth = EarthPopTime;
		EarthRadius = 0.5f * E.Height;
		EarthIndex = Pieces.Add(E);
	}

	// hops: each bounce series gets lower by BounceKeep until it is under 2 cm (or the next series starts)
	{
		TArray<FVector2D> B = Bounces;
		B.Sort([](const FVector2D& L, const FVector2D& R) { return L.X < R.X; });
		float MaxH = 1.f;
		for (const FVector2D& V : B) MaxH = FMath::Max(MaxH, V.Y);
		for (int32 I = 0; I < B.Num(); ++I)
		{
			const float Limit = I + 1 < B.Num() ? B[I + 1].X : TotalDuration + 10.f;
			float T = FMath::Max(B[I].X, Hops.Num() ? Hops.Last().Start + Hops.Last().Duration : 0.f);
			float H = B[I].Y;
			while (H >= FMath::Max(2.f, BounceMin) && T < Limit)
			{
				FSproutRollHop Hop;
				Hop.Start = T;
				Hop.Height = H;
				Hop.Duration = 2.f * FMath::Sqrt(2.f * H / FMath::Max(10.f, BounceGravity));
				Hop.Strength = FMath::Sqrt(H / MaxH);
				Hops.Add(Hop);
				T += Hop.Duration;
				H *= FMath::Clamp(BounceKeep, 0.1f, 0.95f);
			}
		}
	}

	// path: starts where it pops (the middle of cut 1's frame) and heads to the lower left of that frame, then wanders.
	{
		const float Yaw1 = LightYaw + Cut1YawOffset;     // the opening camera has the light behind it: the Earth's lit side
		const FVector2D F1 = SRM::YawDir(Yaw1), R1 = SRM::YawDir(Yaw1 + 90.f);
		const FVector2D D0 = (-0.8f * F1 - 0.6f * R1).GetSafeNormal();
		const float Yaw0 = FMath::RadiansToDegrees(FMath::Atan2(D0.Y, D0.X));
		EarthStart = FieldCenter;
		const float Total = RollDistance(TotalDuration) + 100.f;
		const int32 N = FMath::CeilToInt(Total / PathStep) + 2;
		PathXY.SetNum(N);
		PathYaw.SetNum(N);
		PathRot.SetNum(N);
		const FQuat Rot0 = EarthItem.Transform.GetRotation();
		const float SCut1 = RollDistance(Cut2Time);
		const float SWig = 1.f;
		const float SBig = FMath::Max(200.f, RollDistance(WhiteFadeStart) - SCut1);       // the big S spans the rest of the roll
		for (int32 I = 0; I < N; ++I)
		{
			const float S = I * PathStep;
			// zigzag: nearly straight runs joined by quicker turns (a squared-off sine), straight at the start
			const float Wave = FMath::Sin(2.f * PI * (S - SCut1) / FMath::Max(100.f, PathWiggleCm));
			const float Zig = PathZigzag > 0.01f ? FMath::Tanh(PathZigzag * Wave) / FMath::Tanh(PathZigzag) : Wave;
			// one big S: turns one way, then back the other way to the first heading (curvature = sine, zero at both ends)
			const float US = FMath::Clamp((S - SCut1) / SBig, 0.f, 1.f);
			const float SHead = PathSDeg * 0.5f * (1.f - FMath::Cos(2.f * PI * US));
			PathYaw[I] = Yaw0 + SHead + PathWiggleDeg * SWig * Zig * SRM::Smooth(SCut1 - 100.f, SCut1 + 250.f, S);
			if (I == 0) { PathXY[0] = EarthStart; PathRot[0] = Rot0; continue; }
			const FVector2D D = SRM::YawDir(PathYaw[I - 1]);
			PathXY[I] = PathXY[I - 1] + PathStep * D;
			const FVector Axis = FVector::CrossProduct(FVector::UpVector, FVector(D.X, D.Y, 0.f));
			PathRot[I] = FQuat(Axis, PathStep / FMath::Max(1.f, EarthRadius)) * PathRot[I - 1];
		}
		// the band follows the whole roll, unbroken (also under the hops)
		const int32 NS = FMath::CeilToInt(Total / SRM::TrailSeg);
		SegContact.Init(1, NS);
	}

	auto Normal = [](float Yaw) { return SRM::YawDir(Yaw + 90.f); };
	const int32 NC = FMath::Max(1, TrailColors.Num());
	const float BandHalf = 0.5f * (NC * StripeWidth + (NC - 1) * StripeGap);

	// how near the nearest piece of the same mesh already placed is (so the same object never shows up twice nearby)
	auto SameNear = [this](const UStaticMesh* Mesh, const FVector2D& XY)
	{
		float D = 1e9f;
		for (const FSproutRollPiece& O : Pieces)
			if ((O.Role == ESproutRollRole::Sprout || O.Role == ESproutRollRole::Rain) && O.Mesh == Mesh)
				D = FMath::Min(D, FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), XY));
		return D;
	};

	// ---- sprouts beside the band
	{
		TArray<int32> Grass, Other;
		for (int32 I = 0; I < PosterItems.Num(); ++I)
		{
			const FSproutRollItem& It = PosterItems[I];
			if (!It.Mesh) continue;
			FSproutRollPiece Probe;
			SproutRollInitPiece(Probe, It);
			if (Probe.Size > 150.f || PaleMeshes.Contains(It.Mesh)) continue;
			(SproutRollIsGrassy(It.Mesh) ? Grass : Other).Add(I);
		}
		const float SEnd = RollDistance(WhiteFadeStart - 1.2f);
		// 14 Reference (2026-12-13): smaller and more of them, only within a band's width of the band (denser near it),
		// and they come up as the Earth draws level with them
		const bool bRef = IsRefCam();
		const float RefReach = RefSproutReach > 0.f ? RefSproutReach : 2.f * BandHalf;
		float S = 70.f;
		while (S < SEnd && (Grass.Num() + Other.Num()) > 0)
		{
			const bool bGrass = Grass.Num() > 0 && (Other.Num() == 0 || Rng.FRand() < GrassShare);
			const TArray<int32>& Pool = bGrass ? Grass : Other;
			const float Side = Rng.FRand() < 0.5f ? -1.f : 1.f;
			const float Out = FMath::Pow(Rng.FRand(), 1.4f) * SproutSpread;
			bool bVine = false;
			FVector2D C;
			float Yaw;
			FQuat R;
			PathAt(S, C, Yaw, R);
			// a mesh that is not already standing near here
			FSproutRollPiece P;
			float Lat = 0.f, BestNear = bRef ? -1e9f : -1.f, BestCrowd = 0.f;
			FVector2D XY = C;
			for (int32 Try = 0; Try < 12 && BestNear < 700.f; ++Try)
			{
				FSproutRollPiece Q;
				SproutRollInitPiece(Q, PosterItems[Pool[Rng.RandHelper(Pool.Num())]]);
				const float K = SproutScale * (bGrass ? GrassScale : 1.f) * (bRef ? FMath::Max(0.05f, RefSproutSize) : 1.f);
				Q.BaseScale *= K;
				Q.Height *= K;
				Q.Size *= K;
				// vines (long grass strips, leafy stems) creep along the band's edge
				const bool bV = bGrass && SproutRollIsVine(Q.Mesh);
				float L = Side * (BandHalf + 10.f + 0.3f * Q.Size + (bV ? 0.15f * Out : Out));
				float Crowd = 0.f;
				if (bRef)
				{
					// its own distance out each try (more often near the band); the foot stays within the reach
					const float O = FMath::Pow(Rng.FRand(), FMath::Max(0.2f, RefSproutCrowd)) * FMath::Max(0.f, RefReach - 6.f - 0.3f * Q.Size);
					L = Side * (BandHalf + 6.f + 0.3f * Q.Size + (bV ? 0.3f * O : O));
				}
				const FVector2D Cand = C + Normal(Yaw) * L;
				float Near = SameNear(Q.Mesh, Cand);
				if (bRef)
				{
					// small and many: keep them from growing into each other (the room counts for more than the same-mesh rule)
					float Room = 1e9f;
					for (int32 K2 = Pieces.Num() - 1; K2 >= 0 && K2 >= Pieces.Num() - 60; --K2)
					{
						const FSproutRollPiece& O2 = Pieces[K2];
						if (O2.Role != ESproutRollRole::Sprout) continue;
						Room = FMath::Min(Room, FVector2D::Distance(FVector2D(O2.Foot.X, O2.Foot.Y), Cand) - 0.4f * (O2.Size + Q.Size));
					}
					Crowd = FMath::Min(Room, 0.f);
					Near = FMath::Min(Near, 700.f) + 20.f * Crowd;
				}
				if (Near > BestNear) { BestNear = Near; P = Q; Lat = L; XY = Cand; bVine = bV; BestCrowd = Crowd; }
			}
			// (14 Reference: no room here at all - this spot stays empty rather than growing into its neighbours)
			const bool bSkip = bRef && (!P.Mesh || BestCrowd < -20.f);
			P.Role = ESproutRollRole::Sprout;
			P.Phase = Rng.FRand();
			P.Foot = FVector(XY.X, XY.Y, GroundZ + FMath::Clamp(P.Foot.Z - GroundZ, -40.f, 10.f));
			if (bVine && P.Mesh)
			{
				// turn its long side along the band
				const FVector Ext = P.Mesh->GetBoundingBox().GetSize();
				const FVector Long = P.BaseRot.RotateVector(Ext.X >= Ext.Y ? FVector::ForwardVector : FVector::RightVector);
				const float Now = FMath::RadiansToDegrees(FMath::Atan2(Long.Y, Long.X));
				P.BaseRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw - Now + Rng.FRandRange(-12.f, 12.f) + (Rng.FRand() < 0.5f ? 180.f : 0.f))) * P.BaseRot;
			}
			else
				P.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI)) * P.BaseRot;
			const float Az = Rng.FRandRange(0.f, 2.f * PI);
			P.TiltAxis = FVector(FMath::Cos(Az), FMath::Sin(Az), 0.f);
			// after the Earth has rolled clear of the spot; the farther out, the later
			P.Birth = TimeAtDistance(S + 0.9f * EarthRadius) + SproutDelay * Rng.FRandRange(0.6f, 1.6f) + (FMath::Abs(Lat) - BandHalf) / 450.f;
			// on the camera's side (once the camera is out in front), they may come up before the Earth gets there
			// (only where the rolling ball cannot touch them: its side reach is the radius, a little more when it squashes)
			if (!bRef && S > RollDistance(FollowStart) && FVector2D::DotProduct(Normal(Yaw), -SRM::YawDir(LightYaw)) * Lat > 0.f && Rng.FRand() < 0.75f
				&& FMath::Abs(Lat) - 0.5f * P.Size > 1.15f * EarthRadius)
				P.Birth = FMath::Max(FollowStart, TimeAtDistance(S) - Rng.FRandRange(0.8f, 2.6f));
			if (bRef)
			{
				// level with the Earth: as soon as the ball's side has cleared the spot (its nearest part, at full height
				// with the pop), so it pops up right beside the rolling Earth and never inside it
				const float Rb = EarthRadius + 8.f;
				const float Lc = FMath::Max(0.f, FMath::Abs(Lat) - 0.35f * P.Size);
				const float Hc = P.Height * (1.f + 0.3f * FMath::Max(0.f, RefPopStrength));
				const float D2 = Rb * Rb - Lc * Lc - FMath::Square(FMath::Max(0.f, Rb - Hc));
				P.Birth = TimeAtDistance(S + (D2 > 0.f ? FMath::Sqrt(D2) : 0.f)) + FMath::Max(0.f, RefSproutLag) + Rng.FRandRange(0.f, 0.12f);
			}
			if (!bSkip && P.Birth < WhiteFadeStart - 0.4f) Pieces.Add(P);
			// sparse at first, denser and denser as it rolls on
			const float Ramp = FMath::Lerp(SproutSpacingRamp.X, SproutSpacingRamp.Y, SRM::Smooth(0.f, 1.f, S / FMath::Max(1.f, SEnd)));
			S += SproutSpacing * (bRef ? FMath::Max(0.05f, RefSproutSpacing) : 1.f) * FMath::Max(0.1f, Ramp) * Rng.FRandRange(0.55f, 1.45f);
		}
	}

	// ---- the soft rain (cut 2): drifts down around the Earth and lands
	TArray<int32> SkyPool;
	for (int32 I = 0; I < SkyItems.Num(); ++I) if (SkyItems[I].Mesh && !PaleMeshes.Contains(SkyItems[I].Mesh)) SkyPool.Add(I);
	if (SkyPool.Num() > 0)
	{
		const float R0 = FMath::Max(Cut2Time, RainStart);
		const float L1 = WhiteFadeStart - 0.2f;
		const float SStop = RollDistance(WhiteFadeStart);
		// FeatherFlutter (2026-12-13): its own rain, from the start, laid out round the camera in use (and no pieces held
		// in front of the lens); the original rain below is then skipped
		const bool bFlutterRain = EffectiveFallMode() == ESproutRollFallMode::FeatherFlutter;
		// (no rain at all: neither rain; the one that falls past the lens into the white stays)
		const bool bNoRain = EffectiveFallMode() == ESproutRollFallMode::None;
		if (bFlutterRain) BuildFlutterRain(SkyPool);
		for (int32 I = 0; I < ((bFlutterRain || bNoRain) ? 0 : RainCount); ++I)
		{
			FSproutRollPiece P;
			const bool bFarOne = (I % 3) == 2;                  // every third one far off, and bigger
			const float Target = bFarOne ? Rng.FRandRange(80.f, 150.f) : Rng.FRandRange(42.f, 95.f);
			// births spread out after RainStart (so the rain builds up instead of all appearing at once)
			const float Born = FMath::Lerp(R0, L1 - 3.5f, (I + Rng.FRand()) / FMath::Max(1, RainCount));
			P.Land = FMath::Min(Born + Rng.FRandRange(3.5f, 6.f), L1);
			const float SLand = RollDistance(P.Land);
			// The best of 40 tries: the spot with the most room (from the camera, the Earth's later path, the sprouts and
			// the rain already placed); a spot with room everywhere is taken at once.
			FVector2D XY = EarthStart;
			float BestRoom = -1e9f;
			for (int32 Try = 0; Try < 40 && BestRoom < 0.f; ++Try)
			{
				FVector2D C;
				float Yaw;
				FQuat R;
				// around the Earth, never near the lens (checked below)
				PathAt(SLand + Rng.FRandRange(-500.f, 150.f), C, Yaw, R);
				const FVector2D Cand = C + Normal(Yaw) * (Rng.FRand() < 0.5f ? -1.f : 1.f) * (bFarOne ? Rng.FRandRange(650.f, 1400.f) : Rng.FRandRange(170.f, 600.f));
				float Room = 1e9f;
				for (float Tc = FMath::Max(Cut2Time, P.Land - 6.f); Tc < WhiteFadeStart; Tc += 0.5f)
				{
					FVector CL, CF;
					FQuat CQ;
					CameraPoseOriginal(Tc, CL, CQ, CF);
					Room = FMath::Min(Room, FVector2D::Distance(FVector2D(CL.X, CL.Y), Cand) - 380.f);
				}
				for (float S = SLand - 150.f; S < SStop; S += 20.f)
				{
					FVector2D Q;
					PathAt(S, Q, Yaw, R);
					Room = FMath::Min(Room, FVector2D::Distance(Q, Cand) - (EarthRadius + 0.5f * Target + 30.f));
				}
				for (const FSproutRollPiece& O : Pieces)
				{
					if (O.Role != ESproutRollRole::Sprout && O.Role != ESproutRollRole::Rain) continue;
					Room = FMath::Min(Room, FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), Cand) - (0.5f * (Target + O.Size) + 12.f));
				}
				if (Room > BestRoom) { BestRoom = Room; XY = Cand; }
			}
			// a mesh not already near this spot
			{
				int32 Pick = SkyPool[I % SkyPool.Num()];
				float BestNear = -1.f;
				for (int32 Try = 0; Try < 12 && BestNear < 900.f; ++Try)
				{
					const int32 Cand = SkyPool[Rng.RandHelper(SkyPool.Num())];
					const float Near = SameNear(SkyItems[Cand].Mesh, XY);
					if (Near > BestNear) { BestNear = Near; Pick = Cand; }
				}
				SproutRollInitPiece(P, SkyItems[Pick]);
				P.BaseScale *= Target / FMath::Max(1.f, P.Size);
				P.Height *= Target / FMath::Max(1.f, P.Size);
				P.Size = Target;
			}
			P.Role = ESproutRollRole::Rain;
			P.Phase = Rng.FRand();
			P.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI));
			P.Foot = FVector(XY.X, XY.Y, GroundZ);
			P.FallSpeed = Rng.FRandRange(RainSpeed.X, RainSpeed.Y);
			P.Birth = Born;       // only late in the roll
			P.SwayAmp = FVector2D(Rng.FRandRange(18.f, 45.f), Rng.FRandRange(18.f, 45.f));
			P.SpinAxis = SRM::RandUnit(Rng);
			P.SpinDeg = Rng.FRandRange(90.f, 260.f);
			P.Burst = P.Land + RainPopDelay * Rng.FRandRange(0.8f, 1.3f);
			if (const FLinearColor* Col = MainColors.Find(P.Mesh)) P.Color = *Col;
			Pieces.Add(P);
		}

		// the one that falls right past the lens
		int32 Best = SkyPool[0];
		float BestSize = 0.f;
		for (int32 I : SkyPool)
		{
			FSproutRollPiece Probe;
			SproutRollInitPiece(Probe, SkyItems[I]);
			const FVector Ext = Probe.Mesh->GetBoundingBox().GetSize();
			const float Chunk = Ext.GetMin() / FMath::Max(1.f, Ext.GetMax());     // round-ish and big
			if (Chunk * Probe.Size > BestSize) { BestSize = Chunk * Probe.Size; Best = I; }
		}
		FSproutRollPiece X;
		SproutRollInitPiece(X, SkyItems[Best]);
		X.Role = ESproutRollRole::Cross;
		X.BaseScale *= CrossSize / FMath::Max(1.f, X.Size);
		X.Size = CrossSize;
		X.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI));
		X.SpinAxis = SRM::RandUnit(Rng);
		X.SpinDeg = 70.f;
		X.Birth = CrossTime;
		Pieces.Add(X);

		// a few drift down close in front of the lens, out of focus, off to the sides of the Earth
		// (14 Reference moves in to the Earth then: the ones in front of the lens would pass through it)
		const bool bRefNoNear = IsRefCam() && RefCloseUpLead > 0.f;
		for (int32 I = 0; I < ((bFlutterRain || bNoRain || bRefNoNear) ? 0 : NearCount); ++I)
		{
			const float T0 = FMath::Max(Cut2Time + 0.6f, RainStart) + 2.3f, T1 = FMath::Max(T0 + 1.f, CrossTime - 1.2f);     // whole pass after RainStart
			const float Mid = FMath::Lerp(T0, T1, (I + Rng.FRandRange(0.2f, 0.8f)) / FMath::Max(1, NearCount));
			const float Dur = Rng.FRandRange(3.2f, 4.6f);
			int32 Pick = SkyPool[Rng.RandHelper(SkyPool.Num())];
			for (int32 Try = 0; Try < 12; ++Try)     // not the same as the last near ones
			{
				bool bUsed = false;
				for (int32 K = FMath::Max(0, Pieces.Num() - 4); K < Pieces.Num(); ++K)
					if (Pieces[K].Role == ESproutRollRole::Near && Pieces[K].Mesh == SkyItems[Pick].Mesh) bUsed = true;
				if (!bUsed) break;
				Pick = SkyPool[Rng.RandHelper(SkyPool.Num())];
			}
			FSproutRollPiece N;
			SproutRollInitPiece(N, SkyItems[Pick]);
			N.Role = ESproutRollRole::Near;
			const float Target = Rng.FRandRange(30.f, 62.f);
			N.BaseScale *= Target / FMath::Max(1.f, N.Size);
			N.Size = Target;
			N.Depth = Rng.FRandRange(240.f, 520.f);
			N.Lateral = (I % 2 ? 1.f : -1.f) * Rng.FRandRange(0.4f, 0.85f);     // share of the half frame
			N.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI));
			N.SpinAxis = SRM::RandUnit(Rng);
			N.SpinDeg = Rng.FRandRange(90.f, 220.f);
			N.Phase = Rng.FRand();
			N.SwayAmp = FVector2D(Rng.FRandRange(6.f, 16.f), 0.f);
			N.Birth = Mid - 0.5f * Dur;
			N.Land = Mid + 0.5f * Dur;
			Pieces.Add(N);
		}
	}

	// ---- fill the white: where the frame shows bare floor for a while, something grows there (farther = bigger)
	{
		TArray<int32> Pool;
		for (int32 I = 0; I < PosterItems.Num(); ++I)
		{
			const FSproutRollItem& It = PosterItems[I];
			if (!It.Mesh || PaleMeshes.Contains(It.Mesh)) continue;
			FSproutRollPiece Probe;
			SproutRollInitPiece(Probe, It);
			if (Probe.Size <= 150.f) Pool.Add(I);
		}
		const float SensorW = 24.f, SensorH = 24.f * 16.f / 9.f, Focal = 30.f;
		const float TanH = 0.5f * SensorW / Focal, TanV = 0.5f * SensorH / Focal;
		const int32 GX = 4, GY = 7;
		const float SAll = RollDistance(WhiteFadeStart);
		// fill pieces pulled to the band stand this far from its centre line: clear of it at the biggest size any of them grows to
		float FillEdge = BandHalf + 20.f;
		for (int32 I : Pool)
		{
			FSproutRollPiece Probe;
			SproutRollInitPiece(Probe, PosterItems[I]);
			FillEdge = FMath::Max(FillEdge, BandHalf + 20.f + 0.35f * FMath::Min(2.f * SproutScale * Probe.Size, FMath::Max(SproutScale * Probe.Size, FillMaxSize)));
		}
		int32 Added = 0;
		for (float Tc = FMath::Max(RollStartInUse() + 0.8f, FillStart + 0.3f); Tc < WhiteFadeStart - 0.8f && Added < FillMax && Pool.Num() > 0; Tc += 0.4f)
		{
			FVector L, F;
			FQuat Q;
			CameraPoseOriginal(Tc, L, Q, F);
			const FVector Fw = Q.GetForwardVector(), Rt = Q.GetRightVector(), Up = Q.GetUpVector();
			// what is on screen now: the Earth, the sprouts that are up, the rain still there
			bool Full[GX][GY] = {};
			auto Mark = [&](const FVector& W, float Radius)
			{
				const FVector V = W - L;
				const float X = FVector::DotProduct(V, Fw);
				if (X < 30.f) return;
				const float U = FVector::DotProduct(V, Rt) / X / TanH, Vv = FVector::DotProduct(V, Up) / X / TanV;
				const float Ru = Radius / X / TanH, Rv = Radius / X / TanV;
				for (int32 Cx = 0; Cx < GX; ++Cx)
					for (int32 Cy = 0; Cy < GY; ++Cy)
					{
						const float U0 = -1.f + 2.f * Cx / GX, U1 = U0 + 2.f / GX;
						const float V1 = 1.f - 2.f * Cy / GY, V0 = V1 - 2.f / GY;
						if (U + Ru > U0 && U - Ru < U1 && Vv + Rv > V0 && Vv - Rv < V1) Full[Cx][Cy] = true;
					}
			};
			Mark(EarthCenterAt(Tc, true), EarthRadius);
			for (const FSproutRollPiece& O : Pieces)
			{
				if (O.Role == ESproutRollRole::Sprout && O.Birth + 0.4f < Tc) Mark(O.Foot + FVector(0.f, 0.f, 0.5f * O.Height), 0.6f * O.Size);
				else if (O.Role == ESproutRollRole::Rain && O.Birth < Tc && Tc < O.Burst + 0.3f)
					Mark(O.bFlutter ? RainCenterAt(O, Tc) : O.Foot + FVector(0.f, 0.f, 0.5f * O.Height + RainHeight(O.FallSpeed, FMath::Max(0.f, O.Land - Tc))), 0.6f * O.Size);
			}
			int32 HereAdded = 0;
			for (int32 Cy = GY - 1; Cy >= 1 && HereAdded < 3 && Added < FillMax; --Cy)       // from the bottom; never the top row
				for (int32 Cx = 0; Cx < GX && HereAdded < 3 && Added < FillMax; ++Cx)
				{
					if (Full[Cx][Cy]) continue;
					const float U = -1.f + 2.f * (Cx + Rng.FRandRange(0.25f, 0.75f)) / GX, Vv = 1.f - 2.f * (Cy + Rng.FRandRange(0.25f, 0.75f)) / GY;
					const FVector Dir = Fw + Rt * (U * TanH) + Up * (Vv * TanV);
					if (Dir.Z > -0.02f) continue;                      // above the horizon
					const float K = (GroundZ - L.Z) / Dir.Z;
					FVector G = L + Dir * K;
					if (FVector::Dist(G, L) < 300.f || FVector::Dist(G, L) > 2600.f) continue;
					const float Born = FMath::Max(FMath::Max(RollStartInUse() + 0.3f, FillStart - 0.3f), Tc - Rng.FRandRange(0.5f, 1.3f));
					// near the rainbow band (user, draft 10): the spot moves to the band's edge, on the stretch of band that is
					// on screen nearest this white cell (and on the same side of the band)
					if (FillBandReach > 0.f)
					{
						const float Off = FillEdge + Rng.FRandRange(0.f, FillBandReach);
						float BestScr = 1e9f;
						FVector2D BestXY(G);
						// only the band already laid when it comes up, behind the Earth (never the stretch it has yet to roll)
						const float SLaid = FMath::Min(SAll, RollDistance(Born) - 1.3f * EarthRadius);
						for (float S = 0.f; S < SLaid; S += 20.f)
						{
							FVector2D C;
							float Yw;
							FQuat R;
							PathAt(S, C, Yw, R);
							const FVector2D Nrm = Normal(Yw);
							const float Side = FVector2D::DotProduct(FVector2D(G) - C, Nrm) >= 0.f ? 1.f : -1.f;
							const FVector2D Cand = C + Nrm * (Side * Off);
							const FVector V = FVector(Cand.X, Cand.Y, GroundZ) - L;
							const float X = FVector::DotProduct(V, Fw);
							if (X < 30.f || V.Size() < 300.f || V.Size() > 2600.f) continue;
							const float Uc = FVector::DotProduct(V, Rt) / X / TanH, Vc = FVector::DotProduct(V, Up) / X / TanV;
							if (FMath::Abs(Uc) > 0.92f || Vc < -0.95f || Vc > 1.f - 2.f / GY) continue;      // in the frame, never the top row
							const float Scr = FMath::Square(Uc - U) + FMath::Square(Vc - Vv);
							if (Scr < BestScr) { BestScr = Scr; BestXY = Cand; }
						}
						if (BestScr > 1e8f) continue;                  // no band on screen here
						G = FVector(BestXY.X, BestXY.Y, GroundZ);
					}
					FSproutRollPiece P;
					SproutRollInitPiece(P, PosterItems[Pool[Rng.RandHelper(Pool.Num())]]);
					// a mesh not standing near here already (at the spot it really stands on)
					float BestNear = SameNear(P.Mesh, FVector2D(G));
					for (int32 Try = 0; Try < 10 && BestNear < 700.f; ++Try)
					{
						FSproutRollPiece Q2;
						SproutRollInitPiece(Q2, PosterItems[Pool[Rng.RandHelper(Pool.Num())]]);
						const float Nn = SameNear(Q2.Mesh, FVector2D(G));
						if (Nn > BestNear) { BestNear = Nn; P = Q2; }
					}
					const float Dist = FVector::Dist(G, L);
					if (Dist < 300.f) continue;
					// farther = bigger (so they still read), but never a giant: at most FillMaxSize cm
					const float Grow = FMath::Min(SproutScale * FMath::Clamp(Dist / 750.f, 1.f, 2.f), FMath::Max(SproutScale, FillMaxSize / FMath::Max(1.f, P.Size)));
					P.BaseScale *= Grow;
					P.Height *= Grow;
					P.Size *= Grow;
					P.Birth = Born;
					const FVector2D XY(G);
					// the cell of the frame it really shows in (its middle, as Mark() sees it). Pulled to the band it may join a
					// part of the frame that already has things (the band's own sprouts): that is the point (user, draft 10);
					// only the room checks below keep pieces apart.
					int32 MCx = Cx, MCy = Cy;
					{
						const FVector V = FVector(XY.X, XY.Y, GroundZ + 0.5f * P.Height) - L;
						const float X = FMath::Max(30.f, FVector::DotProduct(V, Fw));
						const float Uc = FVector::DotProduct(V, Rt) / X / TanH, Vc = FVector::DotProduct(V, Up) / X / TanV;
						MCx = FMath::Clamp(FMath::FloorToInt(0.5f * (Uc + 1.f) * GX), 0, GX - 1);
						MCy = FMath::Clamp(FMath::FloorToInt(0.5f * (1.f - Vc) * GY), 0, GY - 1);
						if (FillBandReach <= 0.f && Full[MCx][MCy] && (MCx != Cx || MCy != Cy)) continue;
					}
					// room: off the band, never where the Earth will still roll, away from the lens and from the others
					bool bOk = true;
					const float SBorn = RollDistance(P.Birth - 0.3f);
					for (float S = 0.f; S < SAll && bOk; S += 20.f)
					{
						FVector2D C;
						float Yw;
						FQuat R;
						PathAt(S, C, Yw, R);
						const float D = FVector2D::Distance(C, XY);
						if (D < BandHalf + 0.35f * P.Size + 15.f) bOk = false;
						if (S >= SBorn && D < 1.15f * EarthRadius + 0.5f * P.Size) bOk = false;
					}
					for (float Tl = P.Birth; Tl < WhiteFadeStart && bOk; Tl += 0.5f)
					{
						FVector CL, CF;
						FQuat CQ;
						CameraPoseOriginal(Tl, CL, CQ, CF);
						if (FVector::Dist(CL, FVector(XY.X, XY.Y, GroundZ + 0.5f * P.Height)) < 260.f + 0.6f * P.Size) bOk = false;
					}
					// nor where a piece drifting down in front of the lens would pass through it
					for (const FSproutRollPiece& O : Pieces)
					{
						if (!bOk) break;
						if (O.Role != ESproutRollRole::Near || O.Land < P.Birth) continue;
						for (float Tl = FMath::Max(P.Birth, O.Birth); Tl <= O.Land && bOk; Tl += 0.1f)
						{
							FTransform NX;
							float J1, J2, J3;
							if (!PiecePose(O, Tl, NX, J1, J2, J3)) continue;
							const FVector NearC = NX.TransformPosition(O.LocalCenter);
							if (FVector::Dist(NearC, FVector(XY.X, XY.Y, GroundZ + 0.5f * P.Height)) < 0.5f * (P.Size + O.Size) + 20.f) bOk = false;
						}
					}
					for (const FSproutRollPiece& O : Pieces)
					{
						if (!bOk) break;
						if (O.Role != ESproutRollRole::Sprout && O.Role != ESproutRollRole::Rain) continue;
						const float Sway = O.bFlutter ? 1.45f * O.Flutter.AmpA + 1.35f * O.Flutter.AmpB : 0.f;     // (FeatherFlutter: room for its sway)
						if (FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), XY) < 0.5f * (P.Size + O.Size) + 15.f + Sway) bOk = false;
					}
					if (!bOk) continue;
					P.Role = ESproutRollRole::Sprout;
					P.Phase = Rng.FRand();
					P.Foot = FVector(XY.X, XY.Y, GroundZ + FMath::Clamp(P.Foot.Z - GroundZ, -40.f, 10.f));
					P.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI)) * P.BaseRot;
					const float Az = Rng.FRandRange(0.f, 2.f * PI);
					P.TiltAxis = FVector(FMath::Cos(Az), FMath::Sin(Az), 0.f);
					P.bFill = true;
					Pieces.Add(P);
					Full[Cx][Cy] = true;
					Full[MCx][MCy] = true;
					++HereAdded;
					++Added;
				}
		}
		FillCount = Added;
	}

	// ---- the main visual: the poster as it is; its floating objects come down into place
	for (const FSproutRollItem& It : PosterItems)
	{
		if (!It.Mesh) continue;
		FSproutRollPiece P;
		SproutRollInitPiece(P, It);
		P.Role = ESproutRollRole::PosterItem;
		P.Birth = PosterCutTime;
		Pieces.Add(P);
	}
	if (EarthItem.Mesh)
	{
		FSproutRollPiece P;
		SproutRollInitPiece(P, EarthItem);
		P.Role = ESproutRollRole::PosterEarth;
		P.Birth = PosterCutTime;
		Pieces.Add(P);
	}
	for (const FSproutRollItem& It : SkyItems)
	{
		if (!It.Mesh) continue;
		FSproutRollPiece P;
		SproutRollInitPiece(P, It);
		P.Role = ESproutRollRole::Sky;
		P.Birth = PosterCutTime;
		P.Phase = Rng.FRand();
		P.FallSpeed = SkyFallSpeed * Rng.FRandRange(0.8f, 1.25f);
		P.SpinAxis = SRM::RandUnit(Rng);
		P.SpinDeg = Rng.FRandRange(8.f, 20.f);      // degrees per second, unwinding to its poster pose at the end
		P.SwayAmp = FVector2D(Rng.FRandRange(4.f, 12.f), Rng.FRandRange(4.f, 12.f));
		Pieces.Add(P);
	}

	BuildRefForeground();          // (14 Reference only: beside its way, for parallax; the camera's own way never avoids them)
	CreateComponents();
	ArcSideCache.Reset();          // (found again with every piece: during the plan the fill sprouts were not there yet)
	ArcExitCache.Reset();
	bPlanBuilt = true;
}

void ASproutRollDirector::ClearComponents()
{
	auto Kill = [](UActorComponent* C) { if (IsValid(C)) C->DestroyComponent(); };
	for (UStaticMeshComponent* C : PieceComps) Kill(C);
	PieceComps.Reset();
	PieceMids.Reset();
	for (UInstancedStaticMeshComponent* C : TrailComps) Kill(C);
	TrailComps.Reset();
	for (UNiagaraComponent* C : FxComps) Kill(C);
	FxComps.Reset();
	Kill(VoidComp); VoidComp = nullptr;
	Kill(RainbowComp); RainbowComp = nullptr;
	Kill(WhiteComp); WhiteComp = nullptr;
	Kill(WipeComp); WipeComp = nullptr; WipeMID = nullptr;
	Kill(LogoTextComp); LogoTextComp = nullptr;
	Kill(LogoPlaneComp); LogoPlaneComp = nullptr;
	Kill(TitlePlaneComp); TitlePlaneComp = nullptr;
	if (OverlayCamera && ColorUnifyMID) OverlayCamera->GetCineCameraComponent()->PostProcessSettings.RemoveBlendable(ColorUnifyMID.Get());
	EarthMID = WhiteMID = LogoMID = LogoImageMID = TitleMID = ColorUnifyMID = nullptr;
	OverlayParent = nullptr;
}

void ASproutRollDirector::CreateComponents()
{
	PieceComps.Reset();
	PieceMids.Reset();
	for (FSproutRollPiece& P : Pieces)
	{
		P.Mids.Reset();
		UStaticMeshComponent* C = SproutRollMakeMesh(this, Root, P.Mesh, P.Materials);
		P.Comp = PieceComps.Add(C);
		P.Fx = INDEX_NONE;
		if (SporeSystem && P.Role == ESproutRollRole::Rain && P.Burst < WhiteFadeEnd)
		{
			UNiagaraComponent* N = NewObject<UNiagaraComponent>(this, NAME_None, RF_Transient);
			N->SetupAttachment(Root);
			N->SetUsingAbsoluteLocation(true);
			N->SetUsingAbsoluteRotation(true);
			N->SetUsingAbsoluteScale(true);
			N->SetAutoActivate(false);
			N->SetAsset(SporeSystem);
			N->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
			N->SetCanRenderWhileSeeking(true);
			N->SetCastShadow(false);
			N->RegisterComponent();
			// the v4 burst is made for an 85 cm object: scale it with this one (half again bigger: these land farther off)
			const float Sc = FMath::Max(0.45f, 1.5f * P.Size / 85.f);
			N->SetWorldTransform(FTransform(FQuat::Identity, P.Foot + FVector(0.f, 0.f, 0.45f * P.Height), FVector(Sc)));
			N->SetVariableLinearColor(FName(TEXT("User.SporeColor")), P.Color);
			P.Fx = FxComps.Add(N);
		}
		if (P.Role == ESproutRollRole::Earth && EarthSoftMaterial)
		{
			EarthMID = UMaterialInstanceDynamic::Create(EarthSoftMaterial, this);
			EarthMID->SetScalarParameterValue(TEXT("BloomOpen"), 1.f);
			EarthMID->SetScalarParameterValue(TEXT("JellyFreq"), 1.6f);
			EarthMID->SetScalarParameterValue(TEXT("JellyDecay"), 1.4f);
			C->SetMaterial(0, EarthMID);
			C->SetBoundsScale(1.8f);
			P.Mids.Add(PieceMids.Add(EarthMID));
			continue;
		}
		const bool bStatic = P.Role == ESproutRollRole::PosterItem || P.Role == ESproutRollRole::PosterEarth;
		for (int32 S = 0; S < P.Materials.Num(); ++S)
		{
			const TObjectPtr<UMaterialInterface>* J = P.Materials[S] ? JellyMaterialMap.Find(P.Materials[S]) : nullptr;
			if (!J || !*J) continue;
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(*J, this);
			M->SetScalarParameterValue(TEXT("JellyTime"), -1.f);
			M->SetScalarParameterValue(TEXT("JellyAmp"), 0.f);
			M->SetScalarParameterValue(TEXT("JellyDirAngle"), 360.f * P.Phase);
			M->SetScalarParameterValue(TEXT("JellyFreq"), 1.4f);
			M->SetScalarParameterValue(TEXT("JellyDecay"), 1.6f);
			M->SetScalarParameterValue(TEXT("BloomOpen"), P.Role == ESproutRollRole::Sprout ? 0.f : 1.f);
			M->SetScalarParameterValue(TEXT("BloomCurl"), BudCurl);
			C->SetMaterial(S, M);
			if (!bStatic) P.Mids.Add(PieceMids.Add(M));
			else PieceMids.Add(M);
		}
	}

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	// the rainbow band: one instanced plane per colour
	if (Plane && TrailMaterial)
	{
		for (const FLinearColor& Col : TrailColors)
		{
			UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
			C->SetupAttachment(Root);
			C->SetUsingAbsoluteLocation(true);
			C->SetUsingAbsoluteRotation(true);
			C->SetUsingAbsoluteScale(true);
			C->SetMobility(EComponentMobility::Movable);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCanEverAffectNavigation(false);
			C->SetCastShadow(false);
			C->SetStaticMesh(Plane);
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(TrailMaterial, this);
			M->SetVectorParameterValue(TEXT("Color"), Col);
			M->SetScalarParameterValue(TEXT("Brightness"), TrailBrightness);
			M->SetScalarParameterValue(TEXT("Saturation"), TrailSaturation);
			C->SetNumCustomDataFloats(1);         // [0] = how far it has melted into the white (the band's start)
			C->SetMaterial(0, M);
			C->SetAffectDynamicIndirectLighting(false);
			C->RegisterComponent();
			C->SetWorldTransform(FTransform::Identity);
			TrailComps.Add(C);
		}
	}
	if (VoidMaterial)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			VoidComp = SproutRollMakeMesh(this, Root, Sphere, { VoidMaterial.Get() });
			VoidComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(FieldCenter.X, FieldCenter.Y, 0.f), FVector(-4000.f, 4000.f, 4000.f)));
			VoidComp->SetVisibility(true);
		}
	}
	if (RainbowFloor.Mesh)
	{
		TArray<UMaterialInterface*> RM;
		for (UMaterialInterface* M : RainbowFloor.Materials) RM.Add(M);
		RainbowComp = SproutRollMakeMesh(this, Root, RainbowFloor.Mesh, RM);
		RainbowComp->SetWorldTransform(RainbowFloor.Transform);
	}

	// White, the logo and the title: planes / text held in front of the overlay camera.
	if (OverlayMaterial && Plane)
	{
		auto MakeOverlay = [&](UMaterialInstanceDynamic*& OutMid, UTexture2D* Tex, int32 Sort)
		{
			OutMid = UMaterialInstanceDynamic::Create(OverlayMaterial, this);
			if (Tex) OutMid->SetTextureParameterValue(TEXT("LogoTexture"), Tex);
			UStaticMeshComponent* C = SproutRollMakeMesh(this, Root, Plane, { OutMid });
			C->SetUsingAbsoluteLocation(false);
			C->SetUsingAbsoluteRotation(false);
			C->SetUsingAbsoluteScale(false);
			C->SetTranslucentSortPriority(Sort);
			return C;
		};
		UMaterialInstanceDynamic* M = nullptr;
		WhiteComp = MakeOverlay(M, nullptr, 0); WhiteMID = M;
		WipeComp = MakeOverlay(M, nullptr, 0); WipeMID = M;
		if (LogoTexture) { LogoPlaneComp = MakeOverlay(M, LogoTexture, 10); LogoImageMID = M; }
		if (TitleTexture) { TitlePlaneComp = MakeOverlay(M, TitleTexture, 10); TitleMID = M; }
	}
	LogoTextComp = NewObject<UTextRenderComponent>(this, NAME_None, RF_Transient);
	LogoTextComp->SetupAttachment(Root);
	LogoTextComp->SetMobility(EComponentMobility::Movable);
	LogoTextComp->SetHorizontalAlignment(EHTA_Center);
	LogoTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	LogoTextComp->SetWorldSize(10.f);
	if (TextMaterial)
	{
		LogoMID = UMaterialInstanceDynamic::Create(TextMaterial, this);
		LogoTextComp->SetTextMaterial(LogoMID);
	}
	LogoTextComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LogoTextComp->SetCastShadow(false);
	LogoTextComp->SetVisibility(false);
	LogoTextComp->RegisterComponent();
}

// ====================================================================== poses

bool ASproutRollDirector::PiecePose(const FSproutRollPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp, float& OutBloom) const
{
	OutJellyTime = -1.f;
	OutJellyAmp = 0.f;
	OutBloom = 1.f;
	if (!P.Mesh) return false;
	const bool bMain = T >= PosterCutTime;
	const float Tau = T - P.Birth;
	if (Tau < 0.f) return false;

	switch (P.Role)
	{
	case ESproutRollRole::PosterItem:
	case ESproutRollRole::PosterEarth:
		Out = FTransform(P.BaseRot, P.Foot, P.BaseScale);
		return bMain;

	case ESproutRollRole::Sky:
	{
		if (!bMain) return false;
		const float Left = FMath::Max(0.f, TotalDuration - T);       // reaches its poster place at the very end
		const FVector Sway(P.SwayAmp.X * FMath::Sin(2.f * PI * (0.17f * T + P.Phase)), P.SwayAmp.Y * FMath::Sin(2.f * PI * (0.13f * T + 0.4f + P.Phase)), 0.f);
		const FQuat Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * Left)) * P.BaseRot;
		const FVector Center = P.Foot + P.BaseRot.RotateVector(P.BaseScale * P.LocalCenter) + FVector(0.f, 0.f, P.FallSpeed * Left) + Sway * FMath::Min(1.f, Left);
		Out = SRM::ComposeAt(P.LocalCenter, Center, Rot, P.BaseScale);
		return true;
	}

	case ESproutRollRole::Earth:
	{
		if (bMain) return false;
		float G;
		const float Pop = IsRefCam() ? FMath::Max(0.f, RefPopStrength) : 0.f;
		if (Pop > 0.f)
		{
			// 14 Reference: "pon" - shoots out past its size in 0.2 s, then a springy wobble back
			const float Sw = 0.28f * Pop;
			if (Tau < 0.2f) G = (1.f + Sw) * SRM::EaseOutCubic(Tau / 0.2f);
			else
			{
				const float S = Tau - 0.2f;
				G = 1.f + Sw * FMath::Exp(-3.2f * S) * FMath::Cos(2.f * PI * 2.2f * S);
			}
		}
		else if (Tau < 0.3f) G = 1.15f * SRM::EaseOutCubic(Tau / 0.3f);
		else
		{
			const float S = Tau - 0.3f;
			G = 1.f + 0.15f * FMath::Exp(-4.f * S) * FMath::Cos(2.f * PI * 1.8f * S);
		}
		if (G < 1e-3f) return false;
		FVector2D XY;
		float Yaw;
		FQuat Rot;
		PathAt(RollDistance(T), XY, Yaw, Rot);
		Out = SRM::ComposeAt(P.LocalCenter, EarthCenterAt(T, true), Rot, P.BaseScale * G);
		return true;
	}

	case ESproutRollRole::Sprout:
	{
		if (bMain) return false;
		// Squeezes up out of the (invisible) floor: grows from its foot, stretched and wriggling, then a springy settle.
		const float Pop = IsRefCam() ? FMath::Max(0.f, RefPopStrength) : 0.f;
		if (Pop > 0.f)
		{
			// 14 Reference: pops up out of the floor ("pon"), stretched as it shoots up, then a springy, squashy settle
			const float D = FMath::Max(0.08f, RefSproutPopSeconds);
			const float Sw = 0.3f * Pop;
			float G, Q;
			if (Tau < D)
			{
				const float E = Tau / D;
				G = (1.f + Sw) * SRM::EaseOutCubic(E);
				Q = 0.3f * Pop * FMath::Sin(PI * E);
			}
			else
			{
				const float S = Tau - D;
				const float Env = FMath::Exp(-3.f * S);
				G = 1.f + Sw * Env * FMath::Cos(2.f * PI * 2.f * S);
				Q = -0.25f * Pop * Env * FMath::Sin(2.f * PI * 2.f * S);
			}
			if (G < 1e-3f) return false;
			Out = FTransform(P.BaseRot, P.Foot, P.BaseScale * SRM::Squash(G, Q));
			OutBloom = SRM::Smooth(0.2f * D, 0.2f * D + BudOpenSeconds, Tau);
			OutJellyTime = Tau;
			OutJellyAmp = 0.04f + SproutJelly * FMath::Exp(-1.6f * Tau);
			return true;
		}
		const float D = FMath::Max(0.1f, EmergeSeconds);
		const float E = Tau / D;
		float G, Q, Tilt = 0.f;
		if (E < 1.f)
		{
			const float Rise = SRM::EaseOutCubic(E);
			G = Rise * (1.f + SproutOvershoot * SRM::Smooth(0.6f, 1.f, E));
			Q = 0.55f * FMath::Sin(PI * FMath::Min(1.f, 1.4f * E)) * (1.f - E) + 0.12f * FMath::Sin(2.f * PI * 2.8f * Tau) * (1.f - E);
			Tilt = WriggleDeg * FMath::Sin(2.f * PI * (1.8f * Tau + P.Phase)) * (1.f - E);
		}
		else
		{
			const float S = Tau - D;
			G = 1.f + SproutOvershoot * FMath::Exp(-2.4f * S) * FMath::Cos(2.f * PI * 1.5f * S);
			Q = -SproutSquash * FMath::Exp(-2.4f * S) * FMath::Sin(2.f * PI * 1.5f * S);
		}
		if (G < 1e-3f) return false;
		const FQuat Rot = FQuat(P.TiltAxis, FMath::DegreesToRadians(Tilt)) * P.BaseRot;
		Out = FTransform(Rot, P.Foot, P.BaseScale * SRM::Squash(G, Q));
		OutBloom = SRM::Smooth(0.3f * D, 0.3f * D + BudOpenSeconds, Tau);
		OutJellyTime = Tau;
		OutJellyAmp = 0.04f + SproutJelly * FMath::Exp(-1.6f * Tau);
		return true;
	}

	case ESproutRollRole::Rain:
	{
		if (bMain) return false;
		if (P.bFlutter) return FlutterPose(P, T, Out, OutJellyTime, OutJellyAmp);
		const float G = 1.08f * SRM::EaseOutCubic(Tau / 0.45f) - 0.08f * SRM::Smooth(0.45f, 0.8f, Tau);
		if (G < 1e-3f) return false;
		const FVector HalfUp = P.BaseRot.RotateVector(P.BaseScale * (P.LocalCenter - P.LocalBottom));
		if (T < P.Land)
		{
			const float Left = P.Land - T;
			const float Fall = FMath::Max(0.1f, P.Land - P.Birth);
			const float Calm = FMath::Min(1.f, Left / 1.5f);
			const FVector Sway(P.SwayAmp.X * FMath::Sin(2.f * PI * (0.23f * T + P.Phase)), P.SwayAmp.Y * FMath::Sin(2.f * PI * (0.19f * T + 0.3f + P.Phase)), 0.f);
			const FQuat Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * Left / Fall)) * P.BaseRot;
			const FVector Center = P.Foot + HalfUp + FVector(0.f, 0.f, RainHeight(P.FallSpeed, Left)) + Sway * Calm;
			Out = SRM::ComposeAt(P.LocalCenter, Center, Rot, P.BaseScale * SRM::Squash(G, 0.06f * Calm));
			OutJellyTime = Tau;
			OutJellyAmp = 0.05f;
			return true;
		}
		const float S = T - P.Land;           // lands softly (flattens), then pops and is gone, as in Poster Rain
		float Q = -0.15f * FMath::Exp(-4.5f * S) * FMath::Sin(2.f * PI * 2.4f * S);     // it settles slowly, so only a small squash
		float Gb = 1.f;
		const float B = T - P.Burst;
		if (B >= 0.f)
		{
			// 0.3 s in all: a quick swell to 1.3x, then it pops (the little balls fly out at 0.165 s)
			if (B < 0.165f) { const float U = B / 0.165f; Gb = 1.f + 0.3f * FMath::Sin(0.5f * PI * U); Q += -0.08f * U; }
			else if (B < 0.3f) { const float K = (B - 0.165f) / 0.135f; Gb = 1.3f * FMath::Square(1.f - K); Q += -0.08f; }
			else return false;
		}
		if (G * Gb < 1e-3f) return false;
		Out = SRM::ComposeAt(P.LocalBottom, P.Foot, P.BaseRot, P.BaseScale * SRM::Squash(G * Gb, Q));
		OutJellyTime = S;
		OutJellyAmp = 0.04f + 0.22f * FMath::Exp(-1.6f * S);
		return true;
	}

	case ESproutRollRole::Near:
	{
		const float U = (T - P.Birth) / FMath::Max(0.1f, P.Land - P.Birth);
		if (U < 0.f || U > 1.f || bMain) return false;
		FVector L, F;
		FQuat Q;
		CameraPose(T, L, Q, F);
		const UCineCameraComponent* Cam = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
		const float SensorH = Cam ? Cam->Filmback.SensorHeight : 42.67f, SensorW = Cam ? Cam->Filmback.SensorWidth : 24.f;
		const float LensF = ActiveFocal(T);
		const float HalfV = P.Depth * 0.5f * SensorH / LensF, HalfH = P.Depth * 0.5f * SensorW / LensF;
		const float Edge = HalfV + 0.7f * P.Size;
		const float Y = FMath::Lerp(Edge, -Edge, U);
		const float X = P.Lateral * HalfH + P.SwayAmp.X * FMath::Sin(2.f * PI * (0.35f * T + P.Phase));
		const FVector Center = L + Q.GetForwardVector() * P.Depth + Q.GetUpVector() * Y + Q.GetRightVector() * X;
		const FQuat Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * U)) * P.BaseRot;
		Out = SRM::ComposeAt(P.LocalCenter, Center, Rot, P.BaseScale);
		OutJellyTime = T - P.Birth;
		OutJellyAmp = 0.05f;
		return true;
	}

	case ESproutRollRole::Cross:
	{
		const float U = Tau / FMath::Max(0.1f, CrossSeconds);
		if (U > 1.f || bMain) return false;
		FVector L, F;
		FQuat Q;
		CameraPose(T, L, Q, F);
		const UCineCameraComponent* Cam = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
		const float SensorH = Cam ? Cam->Filmback.SensorHeight : 42.67f, SensorW = Cam ? Cam->Filmback.SensorWidth : 24.f;
		const float LensF = ActiveFocal(T);
		const float HalfV = CrossDistance * 0.5f * SensorH / LensF, HalfH = CrossDistance * 0.5f * SensorW / LensF;
		const float Edge = HalfV + 0.6f * P.Size;
		const float Y = FMath::Lerp(Edge, -Edge, FMath::Pow(U, 1.12f));
		const FVector Center = L + Q.GetForwardVector() * CrossDistance + Q.GetUpVector() * Y + Q.GetRightVector() * (0.12f * HalfH);
		const FQuat Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * U)) * P.BaseRot;
		Out = SRM::ComposeAt(P.LocalCenter, Center, Rot, P.BaseScale * SRM::Squash(1.f, 0.1f));
		OutJellyTime = Tau;
		OutJellyAmp = 0.1f;
		return true;
	}
	}
	return false;
}

void ASproutRollDirector::Evaluate(float T)
{
	EnsurePlan();
	T = FMath::Clamp(T, 0.f, TotalDuration);
	LastEvaluated = T;
	LastEvalPresetKey = CameraPresetKey;
	const bool bHideFill = CamHidesFill();
	for (const FSproutRollPiece& P : Pieces)
	{
		UStaticMeshComponent* C = PieceComps.IsValidIndex(P.Comp) ? PieceComps[P.Comp].Get() : nullptr;
		if (!IsValid(C)) { bPlanBuilt = false; continue; }
		FTransform X;
		float JT = -1.f, JA = 0.f, BO = 1.f;
		if ((P.bFill && bHideFill) || !PiecePose(P, T, X, JT, JA, BO))
		{
			// waiting (or done): tiny and out of sight, still "visible" so nothing has to compile when it appears
			C->SetWorldTransform(FTransform(FQuat::Identity, P.Foot - FVector(0.f, 0.f, 200.f), FVector(SRM::Dormant)));
			if (!C->IsVisible()) C->SetVisibility(true);
			continue;
		}
		C->SetWorldTransform(X);
		if (!C->IsVisible()) C->SetVisibility(true);
		for (int32 M : P.Mids)
		{
			UMaterialInstanceDynamic* Mid = PieceMids.IsValidIndex(M) ? PieceMids[M].Get() : nullptr;
			if (!Mid) continue;
			if (P.Role == ESproutRollRole::Earth)
			{
				FVector Pivot, Scale;
				EarthSoft(T, Pivot, Scale, JT, JA);
				Mid->SetVectorParameterValue(TEXT("SoftPivot"), FLinearColor(Pivot.X, Pivot.Y, Pivot.Z, 0.f));
				Mid->SetVectorParameterValue(TEXT("SoftScale"), FLinearColor(Scale.X, Scale.Y, Scale.Z, 1.f));
			}
			Mid->SetScalarParameterValue(TEXT("JellyTime"), JT);
			Mid->SetScalarParameterValue(TEXT("JellyAmp"), JA);
			Mid->SetScalarParameterValue(TEXT("BloomOpen"), BO);
		}
	}
	// the pops' little balls: the lightweight emitter is a pure function of its age, so it simply follows the timeline
	for (const FSproutRollPiece& P : Pieces)
	{
		UNiagaraComponent* N = FxComps.IsValidIndex(P.Fx) ? FxComps[P.Fx].Get() : nullptr;
		if (!IsValid(N)) continue;
		const float Age = T - (P.Burst + 0.165f);
		if (Age >= 0.f && T < WhiteFadeEnd + 0.1f)
		{
			if (!N->IsActive()) N->Activate(true);
			N->SetDesiredAge(Age);
			if (!N->IsVisible()) N->SetVisibility(true);
		}
		else if (N->IsActive() || N->IsVisible())
		{
			N->DeactivateImmediate();
			N->SetVisibility(false);
		}
	}
	EvaluateTrail(T);
	if (RainbowComp)
	{
		const bool bShow = T >= PosterCutTime;
		if (RainbowComp->IsVisible() != bShow) RainbowComp->SetVisibility(bShow);
	}
	ApplyColorGrade();
	EvaluateOverlay(T);
}

float ASproutRollDirector::TrailHeightAt(float S, float SNow) const
{
	// Under the Earth the band meets its bottom exactly; further back it relaxes into a smooth, gentle wave
	// (the hop arcs averaged over about a metre), so the trail never shows sharp corners at the landings.
	const float Raw = HopHeight(TimeAtDistance(S));
	const float Blend = SRM::Smooth(0.f, 1.2f * EarthRadius, SNow - S);
	if (Blend <= 0.f) return GroundZ + 0.4f + Raw;
	float Sum = 0.f, WSum = 0.f;
	for (int32 K = -6; K <= 6; ++K)
	{
		const float W = FMath::Exp(-0.5f * FMath::Square(K / 3.f));
		if (S + K * 12.f < 0.f) continue;        // only the trail itself (no made-up floor before its start)
		Sum += W * HopHeight(TimeAtDistance(S + K * 12.f));
		WSum += W;
	}
	return GroundZ + 0.4f + FMath::Lerp(Raw, WSum > 0.f ? Sum / WSum : Raw, Blend);
}

void ASproutRollDirector::EvaluateTrail(float T)
{
	if (TrailComps.Num() == 0) return;
	const bool bShow = T < PosterCutTime;
	const float SNow = bShow ? RollDistance(T) : -1.f;
	for (UInstancedStaticMeshComponent* C : TrailComps) if (C && C->IsVisible() != bShow) C->SetVisibility(bShow);
	if (!bShow || FMath::IsNearlyEqual(SNow, LastTrailS, 0.01f)) return;
	LastTrailS = SNow;
	const int32 NC = TrailComps.Num();
	const float Half = 0.5f * (NC * StripeWidth + (NC - 1) * StripeGap);
	TArray<TArray<FTransform>> Xf;
	Xf.SetNum(NC);
	TArray<float> Fade;
	for (int32 K = 0; K < SegContact.Num() && K * SRM::TrailSeg < SNow; ++K)
	{
		if (!SegContact[K]) continue;
		const float S0 = K * SRM::TrailSeg, S1 = FMath::Min(S0 + SRM::TrailSeg, SNow);
		const float Len = S1 - S0;
		if (Len < 0.5f) continue;
		// The band follows the bottom of the Earth in 3D: on the floor while it rolls, up through the air when it hops.
		// It ends right under the Earth, so the point where it is being drawn is always hidden by the ball.
		const float Mid = 0.5f * (S0 + S1);
		FVector2D XY;
		float Yaw;
		FQuat R;
		PathAt(Mid, XY, Yaw, R);
		const float Z0 = TrailHeightAt(S0, SNow), Z1 = TrailHeightAt(S1, SNow);
		const float Slope = FMath::Atan2(Z1 - Z0, Len);
		const float Along = FMath::Sqrt(Len * Len + (Z1 - Z0) * (Z1 - Z0));
		const FVector2D N = SRM::YawDir(Yaw + 90.f);
		const FQuat Q = FRotator(FMath::RadiansToDegrees(Slope), Yaw, 0.f).Quaternion();
		const float F = 1.f - SRM::Smooth(0.f, FMath::Max(1.f, TrailFadeCm), Mid);     // the start melts softly into the white
		Fade.Add(F);
		for (int32 J = 0; J < NC; ++J)
		{
			const float Off = -Half + 0.5f * StripeWidth + J * (StripeWidth + StripeGap);
			const FVector2D P = XY + N * Off;
			// (segments overlap a little to close the bends; not where they are see-through, or the overlaps show as bars)
			Xf[J].Add(FTransform(Q, FVector(P.X, P.Y, 0.5f * (Z0 + Z1)), FVector((Along + (F > 1e-3f ? 0.f : 1.5f)) / 100.f, StripeWidth / 100.f, 1.f)));
		}
	}
	for (int32 J = 0; J < NC; ++J)
	{
		UInstancedStaticMeshComponent* C = TrailComps[J];
		if (!C) continue;
		C->ClearInstances();
		if (Xf[J].Num())
		{
			C->AddInstances(Xf[J], false, true, false);
			for (int32 I = 0; I < Xf[J].Num() && I < Fade.Num(); ++I) C->SetCustomDataValue(I, 0, Fade[I], false);
			C->MarkRenderStateDirty();
		}
	}
}

// ====================================================================== camera

void ASproutRollDirector::CameraPoseOriginal(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const
{
	auto LookFrom = [](const FVector& Loc, const FVector& At) { return FRotationMatrix::MakeFromXZ(At - Loc, FVector::UpVector).ToQuat(); };
	if (T >= PosterCutTime)
	{
		// The poster composition (cut under full white); a very slow push in.
		const FVector Field(FieldCenter.X, FieldCenter.Y, GroundZ + 40.f);
		const FVector Fwd = PosterCamRotation.Vector();
		OutLoc = PosterCamLocation + Fwd * (30.f * SRM::Smooth(PosterCutTime, TotalDuration + 2.f, T));
		OutRot = PosterCamRotation.Quaternion();
		OutFocus = OutLoc + Fwd * FMath::Max(300.f, FVector::DotProduct(Field - PosterCamLocation, Fwd));
		return;
	}
	// One continuous shot. It opens on the Earth popping in the middle of the frame (the light behind the camera), and
	// as the Earth rolls off to the lower left the camera eases round in front of it and follows it, staying on its lit
	// side, a little above, with the rainbow trail behind it.
	const float Yaw1 = LightYaw + Cut1YawOffset;
	const FRotator R1(-Cut1Pitch, Yaw1, 0.f);
	const FVector E0(EarthStart.X, EarthStart.Y, GroundZ + 0.96f * EarthRadius);
	const FVector LocA = E0 - R1.Vector() * (Cut1Distance - 50.f * SRM::Smooth(0.f, Cut2Time, T));
	const FVector AimA = FMath::Lerp(E0, EarthCenterAt(T, false), 0.4f * SRM::Smooth(RollStart + 0.5f, Cut2Time + 1.f, T));

	FVector2D XY;
	float Yaw;
	FQuat R;
	PathAt(RollDistance(T), XY, Yaw, R);
	const FVector Ec = EarthCenterAt(T, false);
	const float Dist = Cut2Distance + 120.f * SRM::Smooth(Cut2Time, WhiteFadeStart, T);
	const FVector2D Ahead = SRM::YawDir(Yaw);
	const FVector2D ToLight = -SRM::YawDir(LightYaw);
	FVector2D Out = (0.55f * Ahead + 0.45f * ToLight).GetSafeNormal();
	if (Out.IsNearlyZero()) Out = Ahead;
	const float P = FMath::DegreesToRadians(Cut2Pitch);
	const FVector LocB = Ec + FVector(Out.X, Out.Y, 0.f) * Dist * FMath::Cos(P) + FVector(0.f, 0.f, Dist * FMath::Sin(P));
	const FVector AimB = Ec + FVector(Ahead.X, Ahead.Y, 0.f) * 40.f - FVector(0.f, 0.f, 25.f);

	const float W = SRM::Smoother((T - FollowStart) / FMath::Max(0.5f, Cut2Time - FollowStart));
	OutLoc = FMath::Lerp(LocA, LocB, W);
	OutRot = LookFrom(OutLoc, FMath::Lerp(AimA, AimB, W));
	OutFocus = Ec;
}

FSproutCamPose ASproutRollDirector::CamOriginal(float T) const
{
	FSproutCamPose P;
	FQuat Q;
	CameraPoseOriginal(T, P.Loc, Q, P.Focus);
	// the point it looks at, along its own view line (so a blend can move the place and the aim apart)
	P.Aim = P.Loc + Q.GetForwardVector() * FMath::Max(100.f, FVector::Dist(P.Loc, P.Focus));
	P.Focal = T >= PosterCutTime ? PosterFocal : 30.f;
	P.Aperture = CamOriginalAperture(T);
	P.YawHint = Q.Rotator().Yaw;
	return P;
}

void ASproutRollDirector::GetCameraPoseAt(float Seconds, FVector& OutLocation, FRotator& OutRotation)
{
	EnsurePlan();
	FQuat Q; FVector F;
	CameraPose(FMath::Clamp(Seconds, 0.f, TotalDuration), OutLocation, Q, F);
	OutRotation = Q.Rotator();
}

float ASproutRollDirector::CamOriginalAperture(float T) const
{
	return FMath::Lerp(4.f, 3.5f, SRM::Smooth(FollowStart, Cut2Time, T));
}

void ASproutRollDirector::GetFocusAt(float Seconds, float& OutDistance, float& OutAperture)
{
	EnsurePlan();
	const float T = FMath::Clamp(Seconds, 0.f, TotalDuration);
	const FSproutCamPose P = CamFinal(T);
	const FQuat Q = CamRotation(P);
	OutDistance = FMath::Max(20.f, FVector::DotProduct(P.Focus - P.Loc, Q.GetForwardVector()));
	if (T >= PosterCutTime) { OutAperture = 8.f; return; }
	OutAperture = P.Aperture;
	// pull focus onto the object falling past the lens
	OutDistance = FMath::Lerp(OutDistance, CrossDistance, SRM::Smooth(CrossTime - 0.05f, CrossTime + 0.25f, T));
}

void ASproutRollDirector::GetLensAt(float Seconds, float& OutFocal, float& OutSensorOffset)
{
	const bool bPoster = Seconds >= PosterCutTime;
	OutFocal = bPoster ? PosterFocal : ActiveFocal(FMath::Clamp(Seconds, 0.f, TotalDuration));
	OutSensorOffset = bPoster ? PosterSensorOffset : 0.f;
}

// ====================================================================== overlay

void ASproutRollDirector::EvaluateOverlay(float T)
{
	UCineCameraComponent* Cam = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	if (!Cam) return;
	if (OverlayParent != Cam)
	{
		for (USceneComponent* C : { (USceneComponent*)WhiteComp.Get(), (USceneComponent*)WipeComp.Get(), (USceneComponent*)LogoTextComp.Get(), (USceneComponent*)LogoPlaneComp.Get(), (USceneComponent*)TitlePlaneComp.Get() })
			if (C) C->AttachToComponent(Cam, FAttachmentTransformRules::KeepRelativeTransform);
		OverlayParent = Cam;
	}
	float LensFocal = 30.f, LensOffset = 0.f;
	GetLensAt(T, LensFocal, LensOffset);          // the keyed lens, not the camera's (it can be a frame behind at a switch)
	const float Focal = FMath::Max(1.f, LensFocal);
	const float TanH = 0.5f * Cam->Filmback.SensorWidth / Focal;
	const float TanV = 0.5f * Cam->Filmback.SensorHeight / Focal;
	const float OffV = LensOffset / Focal;
	const FRotator Facing(0.f, 180.f, 0.f);          // text renders toward +X: turn it to face the lens
	const FQuat PlaneFacing = FRotator(90.f, 0.f, 0.f).Quaternion() * FQuat(FVector::UpVector, FMath::DegreesToRadians(-90.f));
	auto FrameAt = [&](float D, float& W, float& Hh, float& Mid) { W = 2.f * D * TanH; Hh = 2.f * D * TanV; Mid = D * OffV; };
	// An image plane: WidthFrac of the frame wide, its centre YFrac from the top.
	auto PlaceImage = [&](UStaticMeshComponent* C, UTexture2D* Tex, float D, float WidthFrac, float YFrac)
	{
		float FW, FH, Mid;
		FrameAt(D, FW, FH, Mid);
		const float Aspect = Tex && Tex->GetSizeY() > 0 ? float(Tex->GetSizeX()) / Tex->GetSizeY() : 2.56f;
		const float WCm = WidthFrac * FW;
		C->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - YFrac) * FH), PlaneFacing.Rotator());
		C->SetRelativeScale3D(FVector(-WCm / 100.f, -WCm / Aspect / 100.f, 1.f));
	};

	if (WhiteComp)
	{
		const float Dn = T < WhiteOutStart ? SRM::Smooth(WhiteFadeStart, WhiteFadeEnd, T) : 1.f - SRM::Smooth(WhiteOutStart, WhiteOutStart + WhiteOutSeconds, T);
		const float E = FMath::Max(1.f, WhiteBrightness);
		const float Alpha = Dn <= 0.f ? 0.f : (Dn >= 1.f ? 1.f : Dn / (E * (1.f - Dn) + Dn));
		const bool bShow = Alpha > 1e-4f;
		if (bShow)
		{
			const float D = 6.f;
			float W, Hh, Mid;
			FrameAt(D, W, Hh, Mid);
			WhiteComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid), FRotator(90.f, 0.f, 0.f));
			WhiteComp->SetRelativeScale3D(FVector(1.5f * Hh / 100.f, 1.5f * W / 100.f, 1.f));
			if (WhiteMID)
			{
				WhiteMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(E, E, E, 1.f));
				WhiteMID->SetScalarParameterValue(TEXT("LogoOpacity"), Alpha);
			}
		}
		if (WhiteComp->IsVisible() != bShow) WhiteComp->SetVisibility(bShow);
	}

	// The wipe: white behind the object falling past the lens. It sits just beyond that object, so the object hides
	// its edge: above the object the frame is already white, below it the scene still shows. Full white when it is gone.
	if (WipeComp)
	{
		const float U = (T - CrossTime) / FMath::Max(0.1f, CrossSeconds);
		const bool bShow = U > 0.f && T < WhiteFadeEnd + 0.05f;
		if (bShow)
		{
			const float Dw = CrossDistance + 70.f;
			const float HalfV = CrossDistance * 0.5f * Cam->Filmback.SensorHeight / ActiveFocal(T);    // as the falling object's path
			const float Edge = HalfV + 0.6f * CrossSize;
			const float Y = FMath::Lerp(Edge, -Edge, FMath::Pow(FMath::Min(U, 1.f), 1.12f)) * Dw / CrossDistance;
			float W, Hh, Mid;
			FrameAt(Dw, W, Hh, Mid);
			const float Top = Mid + 0.8f * Hh;
			const float Bottom = FMath::Min(Y + 0.12f * CrossSize * Dw / CrossDistance, Top);    // a little under the object's centre
			const float Tall = FMath::Max(1.f, Top - Bottom);
			WipeComp->SetRelativeLocationAndRotation(FVector(Dw, 0.f, 0.5f * (Top + Bottom)), FRotator(90.f, 0.f, 0.f));
			WipeComp->SetRelativeScale3D(FVector(Tall / 100.f, 1.6f * W / 100.f, 1.f));
			if (WipeMID)
			{
				const float E = FMath::Max(1.f, WhiteBrightness);
				WipeMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(E, E, E, 1.f));
				WipeMID->SetScalarParameterValue(TEXT("LogoOpacity"), 1.f);
			}
		}
		if (WipeComp->IsVisible() != bShow) WipeComp->SetVisibility(bShow);
	}

	// The logo (5): pops at the centre on the white and is gone (under full white) before the poster.
	{
		// no movement: it comes out of the white and melts back into it before the poster
		const float Since = T - LogoStartTime;
		const float Width = LogoWidth;
		const float Opacity = SRM::Smooth(LogoStartTime, LogoStartTime + FMath::Max(0.01f, LogoFadeIn), T)
			* (1.f - SRM::Smooth(PosterCutTime - FMath::Max(0.01f, LogoFadeOut), PosterCutTime, T));
		const bool bOn = Since >= 0.f && T < PosterCutTime && Width > 1e-3f;
		const bool bImage = LogoPlaneComp != nullptr && LogoTexture != nullptr;
		if (LogoPlaneComp)
		{
			const bool bShow = bOn && bImage;
			if (bShow)
			{
				PlaceImage(LogoPlaneComp, LogoTexture, 4.5f, Width, 0.45f);
				if (LogoImageMID)
				{
					LogoImageMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(TitleBrightness, TitleBrightness, TitleBrightness, 1.f));
					LogoImageMID->SetScalarParameterValue(TEXT("LogoOpacity"), Opacity);
				}
			}
			if (LogoPlaneComp->IsVisible() != bShow) LogoPlaneComp->SetVisibility(bShow);
		}
		if (LogoTextComp)
		{
			const bool bShow = bOn && !bImage;
			if (bShow)
			{
				const float D = 4.5f;
				float FW, FH, Mid;
				FrameAt(D, FW, FH, Mid);
				LogoTextComp->SetText(FText::FromString(LogoText));
				LogoTextComp->SetWorldSize(10.f);
				const FVector Local = LogoTextComp->GetTextLocalSize();
				const float Scale = (Width * FW) / FMath::Max(1e-3f, FMath::Max(Local.Y, Local.X));
				LogoTextComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - 0.45f) * FH), Facing);
				LogoTextComp->SetRelativeScale3D(FVector(Scale));
				if (LogoMID)
				{
					LogoMID->SetVectorParameterValue(TEXT("TextColor"), LogoColor);
					LogoMID->SetScalarParameterValue(TEXT("TextOpacity"), Opacity);
				}
			}
			if (LogoTextComp->IsVisible() != bShow) LogoTextComp->SetVisibility(bShow);
		}
	}

	// The title (6): comes out of the white with the poster composition (no movement).
	if (TitlePlaneComp)
	{
		const bool bShow = T >= PosterCutTime && TitleTexture != nullptr;
		if (bShow)
		{
			PlaceImage(TitlePlaneComp, TitleTexture, 4.5f, TitleWidth, TitleY);
			if (TitleMID)
			{
				TitleMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(TitleBrightness, TitleBrightness, TitleBrightness, 1.f));
				TitleMID->SetScalarParameterValue(TEXT("LogoOpacity"), SRM::Smooth(PosterCutTime, PosterCutTime + FMath::Max(0.01f, TitleFadeIn), T));
			}
		}
		if (TitlePlaneComp->IsVisible() != bShow) TitlePlaneComp->SetVisibility(bShow);
	}
}

// ====================================================================== colour (as in Poster Rain's 「色味」 settings)

void ASproutRollDirector::ApplyColorGrade()
{
	UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	if (!Cine) return;
	// The ending map: the Poster Rain manager grades its own fixed camera; the render camera takes the same look
	// (post process, colour unify, back blur and exposure) from it every frame instead of grading on its own.
	if (UCineCameraComponent* Src = PostProcessSource ? PostProcessSource->GetCineCameraComponent() : nullptr)
	{
		Cine->PostProcessSettings = Src->PostProcessSettings;
		Cine->PostProcessBlendWeight = Src->PostProcessBlendWeight;
		Cine->LensSettings.MinFStop = FMath::Min(Cine->LensSettings.MinFStop, Src->LensSettings.MinFStop);   // or f/0.7 is clamped (darker, less blur)
		Cine->CurrentAperture = Src->CurrentAperture;
		Cine->FocusSettings = Src->FocusSettings;
		return;
	}
	FPostProcessSettings& PP = Cine->PostProcessSettings;
	const bool bOn = bColorGrade;
	PP.bOverride_ColorSaturation = bOn;
	PP.ColorSaturation = FVector4(1.f, 1.f, 1.f, bOn ? FMath::Max(0.f, GradeSaturation) : 1.f);
	PP.bOverride_ColorGamma = bOn;
	PP.ColorGamma = FVector4(1.f, 1.f, 1.f, bOn ? 1.f / FMath::Clamp(GradeDensity, 0.5f, 1.5f) : 1.f);
	const float Lift = bOn ? FMath::Clamp(BlackLift, 0.f, 0.15f) : 0.f;
	PP.bOverride_ColorOffsetShadows = Lift > 0.f;
	PP.ColorOffsetShadows = FVector4(BlackTint.R * Lift, BlackTint.G * Lift, BlackTint.B * Lift, 0.f);
	const float TintMax = FMath::Max3(BlackTint.R, BlackTint.G, BlackTint.B);
	PP.bOverride_ColorCorrectionShadowsMax = Lift > 0.f;
	PP.ColorCorrectionShadowsMax = FMath::Max(0.09f, 0.09f + 2.f * Lift * FMath::Max(0.f, TintMax));
	UWorld* World = GetWorld();
	const bool bUnify = bOn && World && World->IsGameWorld() && ColorUnifyStrength > 0.f && ColorUnifyMaterial;
	if (!bUnify)
	{
		if (ColorUnifyMID) PP.RemoveBlendable(ColorUnifyMID.Get());
		return;
	}
	if (!ColorUnifyMID) ColorUnifyMID = UMaterialInstanceDynamic::Create(ColorUnifyMaterial, this);
	ColorUnifyMID->SetScalarParameterValue(TEXT("Strength"), FMath::Clamp(ColorUnifyStrength, 0.f, 1.f));
	ColorUnifyMID->SetScalarParameterValue(TEXT("Count"), (float)FMath::Clamp(ColorUnifyCount, 2, 24));
	bool bHas = false;
	for (const FWeightedBlendable& W : PP.WeightedBlendables.Array) if (W.Object == ColorUnifyMID) { bHas = true; break; }
	if (!bHas) PP.AddBlendable(ColorUnifyMID.Get(), 1.f);
}

// ====================================================================== info

TMap<FString, float> ASproutRollDirector::GetKeyEventTimes()
{
	EnsurePlan();
	TMap<FString, float> Out;
	Out.Add(TEXT("1 Earth pop"), EarthPopTime);
	Out.Add(TEXT("Roll"), RollStartInUse());
	Out.Add(TEXT("Follow"), FollowStart);
	Out.Add(TEXT("Cross"), CrossTime);
	Out.Add(TEXT("White"), WhiteFadeStart);
	Out.Add(TEXT("Logo"), LogoStartTime);
	Out.Add(TEXT("Main visual"), WhiteOutStart);
	return Out;
}

FString ASproutRollDirector::DumpPlan()
{
	EnsurePlan();
	int32 Counts[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	for (const FSproutRollPiece& P : Pieces) ++Counts[(int32)P.Role];
	int32 Laid = 0;
	for (uint8 C : SegContact) Laid += C;
	FString S = FString::Printf(TEXT("fill %d\n"), FillCount);
	S += FString::Printf(TEXT("pieces %d: earth %d, sprouts %d, rain %d, cross %d, near %d, poster %d+%d, sky %d; path %.0f cm, earth radius %.0f, start (%.0f, %.0f); hops %d; band %d of %d segments\n"),
		Pieces.Num(), Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Counts[5], Counts[6], Counts[7], PathXY.Num() * PathStep, EarthRadius,
		EarthStart.X, EarthStart.Y, Hops.Num(), Laid, SegContact.Num());
	for (const FSproutRollHop& H : Hops) S += FString::Printf(TEXT("hop %.2f s  %.2f s  %.0f cm\n"), H.Start, H.Duration, H.Height);
	static const TCHAR* Names[] = { TEXT("EARTH"), TEXT("sprout"), TEXT("rain"), TEXT("CROSS"), TEXT("near"), TEXT("poster"), TEXT("posterEarth"), TEXT("sky") };
	for (const FSproutRollPiece& P : Pieces)
		S += FString::Printf(TEXT("%s %s foot (%.0f, %.0f, %.0f) size %.0f birth %.2f land %.2f\n"), Names[(int32)P.Role],
			P.Mesh ? *P.Mesh->GetName() : TEXT("-"), P.Foot.X, P.Foot.Y, P.Foot.Z, P.Size, P.Birth, P.Land < 1e8f ? P.Land : -1.f);
	return S;
}

// ====================================================================== 14 Reference: things right past the lens

void ASproutRollDirector::BuildRefForeground()
{
	if (!IsRefCam()) return;
	const FSproutArcCamSettings& A = ArcSettings();
	const int32 Count = FMath::Clamp(A.ForegroundCount, 0, 30);
	const int32 PassN = IsFlyCam() ? FMath::Clamp(A.PassByCount, 0, 30) : 0;      // (15 Flythrough: beside the lens as it surges)
	if (Count == 0 && PassN == 0) return;
	// the sprouts' meshes (as beside the band: not pale, not huge)
	TArray<int32> Pool;
	for (int32 I = 0; I < PosterItems.Num(); ++I)
	{
		const FSproutRollItem& It = PosterItems[I];
		if (!It.Mesh || PaleMeshes.Contains(It.Mesh)) continue;
		FSproutRollPiece Probe;
		SproutRollInitPiece(Probe, It);
		if (Probe.Size <= 150.f) Pool.Add(I);
	}
	if (Pool.Num() == 0) return;
	FRandomStream Rng(RandomSeed + 7919);

	// the camera in use every 0.05 s (its way does not depend on these pieces: FindSide skips them)
	ArcSideCache.Reset();
	ArcExitCache.Reset();
	constexpr float Dt = 0.05f;
	const float TEnd = WhiteFadeStart;
	const int32 NC = FMath::CeilToInt(TEnd / Dt) + 1;
	TArray<FVector> CL;
	TArray<FQuat> CQ;
	TArray<float> CF;
	{
		TGuardValue<bool> Real(bPlanningCamera, false);
		for (int32 K = 0; K < NC; ++K)
		{
			FVector L, Fo;
			FQuat Q;
			CameraPose(K * Dt, L, Q, Fo);
			CL.Add(L);
			CQ.Add(Q);
			CF.Add(ActiveFocal(K * Dt));
		}
	}
	const UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	const float SensorW = Cine ? Cine->Filmback.SensorWidth : 24.f, SensorH = Cine ? Cine->Filmback.SensorHeight : 42.67f;
	auto OnScreen = [&](int32 K, const FVector& P, float Margin)
	{
		const FVector V = P - CL[K];
		const FVector F = CQ[K].GetForwardVector();
		const float X = FVector::DotProduct(V, F);
		if (X < 30.f) return false;
		const float U = FVector::DotProduct(V, CQ[K].GetRightVector()) / X / (0.5f * SensorW / CF[K]);
		const float W = FVector::DotProduct(V, CQ[K].GetUpVector()) / X / (0.5f * SensorH / CF[K]);
		return FMath::Abs(U) < Margin && FMath::Abs(W) < Margin;
	};
	auto Tangent = [&](int32 K, const FVector& P, FVector2D& Out)
	{
		const FVector V = P - CL[K];
		const float X = FVector::DotProduct(V, CQ[K].GetForwardVector());
		if (X < 30.f) return false;
		Out = FVector2D(FVector::DotProduct(V, CQ[K].GetRightVector()), FVector::DotProduct(V, CQ[K].GetUpVector())) / X;
		return true;
	};
	const float Tab = ArcPassTime();
	const float W0 = Tab - 0.3f, W1 = FMath::Min(FMath::Min(RefHandoffTime(), TEnd - 1.f), Tab + 5.f);
	const float SStop = RollDistance(TEnd);
	const bool bHideFill = CamHidesFill();
	int32 Made = 0;
	int32 NoGround = 0, NearCam = 0, OnWay = 0, Crowded = 0, Covers = 0;
	for (int32 I = 0; I < Count; ++I)
	{
		// the moment it is in the picture: spread over the turn and the chase
		const float Tk = FMath::Lerp(W0, W1, (I + Rng.FRandRange(0.2f, 0.8f)) / Count);
		const int32 Kk = FMath::Clamp(FMath::RoundToInt(Tk / Dt), 0, NC - 1);
		const float HalfW = 0.5f * SensorW / CF[Kk], HalfH = 0.5f * SensorH / CF[Kk];
		// mostly on the side of the picture away from the Earth (its way is on the Earth's side)
		FVector2D Pe0;
		const float Away = Tangent(Kk, EarthCenterAt(Kk * Dt, false), Pe0) ? (Pe0.X > 0.f ? -1.f : 1.f) : 1.f;
		for (int32 Try = 0; Try < 150; ++Try)
		{
			// a place on the ground seen low in the picture, toward a side, at that moment
			const float Su = (Rng.FRand() < 0.8f ? Away : -Away) * Rng.FRandRange(0.2f, 0.95f), Sw = Rng.FRandRange(-0.95f, -0.2f);
			const FVector Ray = (CQ[Kk].GetForwardVector() + CQ[Kk].GetRightVector() * (Su * HalfW) + CQ[Kk].GetUpVector() * (Sw * HalfH)).GetSafeNormal();
			if (Ray.Z > -0.05f) { ++NoGround; continue; }
			const FVector Hit = CL[Kk] + Ray * ((GroundZ - CL[Kk].Z) / Ray.Z);
			const float D = FVector2D::Distance(FVector2D(Hit), FVector2D(CL[Kk]));
			if (D < A.ForegroundRange.X || D > FMath::Max(A.ForegroundRange.X, A.ForegroundRange.Y)) { ++NoGround; continue; }
			FSproutRollPiece P;
			SproutRollInitPiece(P, PosterItems[Pool[Rng.RandHelper(Pool.Num())]]);
			// (as small as the band's sprouts now are: RefSproutSize, user 2026-12-13)
			const float Target = Rng.FRandRange(A.ForegroundRange.Z, FMath::Max(A.ForegroundRange.Z, A.ForegroundRange.W)) * FMath::Max(0.05f, RefSproutSize);
			const float Kc = Target / FMath::Max(1.f, P.Size);
			P.BaseScale *= Kc;
			P.Height *= Kc;
			P.Size = Target;
			const FVector2D XY(Hit.X, Hit.Y);
			const FVector Mid(XY.X, XY.Y, GroundZ + 0.5f * P.Height);
			// never in the camera's way (it would push the camera), never on the Earth's way, room from the others
			bool bOk = true;
			const float NeedCam = 0.55f * P.Size + 80.f;
			for (int32 K = 0; K < NC && bOk; ++K) if (FVector::Dist(CL[K], Mid) < NeedCam) bOk = false;
			if (!bOk) { ++NearCam; continue; }
			// it grows in before it first shows: the way the Earth has already gone by then only needs it off the trail
			int32 First = -1;
			for (int32 K = 0; K < NC && First < 0; ++K) if (OnScreen(K, Mid, 1.1f)) First = K;
			if (First < 0) { ++NoGround; continue; }
			const float Birth = First * Dt - FMath::Max(0.3f, EmergeSeconds) - 0.4f;
			const float SBorn = RollDistance(FMath::Max(0.f, Birth - 0.5f));
			for (float S = 0.f; S < SStop && bOk; S += 25.f)
			{
				FVector2D Q;
				float Yw;
				FQuat Rq;
				PathAt(S, Q, Yw, Rq);
				const float Need = (S >= SBorn ? 1.05f * EarthRadius + 15.f : 0.9f * EarthRadius) + 0.5f * P.Size;
				if (FVector2D::Distance(Q, XY) < Need) bOk = false;
			}
			if (!bOk) { ++OnWay; continue; }
			for (const FSproutRollPiece& O : Pieces)
			{
				if (!bOk) break;
				if (O.Role != ESproutRollRole::Sprout && O.Role != ESproutRollRole::Rain) continue;
				if (O.Role == ESproutRollRole::Sprout && O.bFill && bHideFill) continue;
				if (O.Role == ESproutRollRole::Rain && O.Burst + 0.5f < Birth) continue;      // (popped before this one grows)
				const float Sway = O.bFlutter ? 1.45f * O.Flutter.AmpA + 1.35f * O.Flutter.AmpB : 0.f;
				if (FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), XY) < 0.5f * (P.Size + O.Size) + 15.f + Sway) bOk = false;
			}
			// nor where a piece drifting down in front of the lens would pass through it (only with the original fall)
			{
				TGuardValue<bool> Real(bPlanningCamera, false);
				for (const FSproutRollPiece& O : Pieces)
				{
					if (!bOk) break;
					if (O.Role != ESproutRollRole::Near || O.Land < Birth) continue;
					for (float Tl = FMath::Max(Birth, O.Birth); Tl <= O.Land && bOk; Tl += 0.1f)
					{
						FTransform NX;
						float J1, J2, J3;
						if (!PiecePose(O, Tl, NX, J1, J2, J3)) continue;
						if (FVector::Dist(NX.TransformPosition(O.LocalCenter), Mid) < 0.5f * (P.Size + O.Size) + 20.f) bOk = false;
					}
				}
			}
			if (!bOk) { ++Crowded; continue; }
			// never in front of the Earth's middle
			for (int32 K = First; K < NC && bOk; ++K)
			{
				if (!OnScreen(K, Mid, 1.1f)) continue;
				const FVector Ek = EarthCenterAt(K * Dt, false);
				FVector2D Po, Pe;
				if (FVector::Dist(CL[K], Mid) < FVector::Dist(CL[K], Ek) && Tangent(K, Mid, Po) && Tangent(K, Ek, Pe)
					&& FVector2D::Distance(Po, Pe) < 0.65f * P.Size / FMath::Max(30.f, FVector::Dist(CL[K], Mid)) + 0.5f * EarthRadius / FMath::Max(30.f, FVector::Dist(CL[K], Ek)))
					bOk = false;
			}
			if (!bOk) { ++Covers; continue; }
			P.Role = ESproutRollRole::Sprout;
			P.bForeground = true;
			P.Phase = Rng.FRand();
			P.Foot = FVector(XY.X, XY.Y, GroundZ + FMath::Clamp(P.Foot.Z - GroundZ, -40.f, 10.f));
			P.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI)) * P.BaseRot;
			const float Az = Rng.FRandRange(0.f, 2.f * PI);
			P.TiltAxis = FVector(FMath::Cos(Az), FMath::Sin(Az), 0.f);
			P.Birth = Birth;
			Pieces.Add(P);
			++Made;
			break;
		}
	}
	// ---- 15 Flythrough: low things right beside the lens while it surges, both sides (the lens rushes past them)
	int32 PassMade = 0;
	if (PassN > 0)
	{
		float S0, S1;
		FlySurgeWindow(S0, S1);
		FRandomStream Rp(RandomSeed + 104729);
		for (int32 I = 0; I < PassN; ++I)
		{
			for (int32 Try = 0; Try < 80; ++Try)
			{
				// when the lens passes it, and the side (alternating; the other side when this one has no room)
				const float Tp = FMath::Lerp(S0, S1, (I + Rp.FRandRange(0.15f, 0.85f)) / PassN);
				const int32 Kp = FMath::Clamp(FMath::RoundToInt(Tp / Dt), 1, NC - 2);
				FVector2D Vh(CL[Kp + 1] - CL[Kp - 1]);
				if (Vh.Size() < 1.f) Vh = FVector2D(CQ[Kp].GetForwardVector());
				Vh.Normalize();
				const FVector2D Rt(-Vh.Y, Vh.X);
				const float Sd = ((I + Try) % 2) ? 1.f : -1.f;
				FSproutRollPiece P;
				SproutRollInitPiece(P, PosterItems[Pool[Rp.RandHelper(Pool.Num())]]);
				const float Target = Rp.FRandRange(A.PassBySize.X, FMath::Max(A.PassBySize.X, A.PassBySize.Y));
				const float Kc = Target / FMath::Max(1.f, P.Size);
				P.BaseScale *= Kc;
				P.Height *= Kc;
				P.Size = Target;
				const float Lat = Rp.FRandRange(A.PassByLateral.X, FMath::Max(A.PassByLateral.X, A.PassByLateral.Y)) + 0.3f * Target;
				const FVector2D XY = FVector2D(CL[Kp]) + Rt * (Sd * Lat) + Vh * Rp.FRandRange(-40.f, 40.f);
				const FVector Mid(XY.X, XY.Y, GroundZ + 0.5f * P.Height);
				bool bOk = true;
				const float NeedCam = 0.55f * P.Size + 80.f;
				for (int32 K = 0; K < NC && bOk; ++K) if (FVector::Dist(CL[K], Mid) < NeedCam) bOk = false;
				if (!bOk) { ++NearCam; continue; }
				int32 First = -1;
				for (int32 K = 0; K < NC && First < 0; ++K) if (OnScreen(K, Mid, 1.1f)) First = K;
				if (First < 0) { ++NoGround; continue; }
				// born before it shows, or (where the Earth rolls by first) it pops up once the ball has cleared the spot,
				// even in view: it only has to be full grown well before the lens reaches it
				float Birth = First * Dt - FMath::Max(0.3f, EmergeSeconds) - 0.4f;
				{
					float SLast = -1.f;
					const float NeedE = 1.05f * EarthRadius + 15.f + 0.5f * P.Size;
					for (float S = 0.f; S < SStop; S += 25.f)
					{
						FVector2D Q;
						float Yw;
						FQuat Rq;
						PathAt(S, Q, Yw, Rq);
						if (FVector2D::Distance(Q, XY) < NeedE) SLast = S;
					}
					if (SLast >= 0.f) Birth = FMath::Max(Birth, TimeAtDistance(SLast + 25.f) + 0.1f);
					if (Birth > Tp - FMath::Max(0.3f, RefSproutPopSeconds) - 0.5f) bOk = false;
				}
				if (!bOk) { ++OnWay; continue; }
				for (const FSproutRollPiece& O : Pieces)
				{
					if (!bOk) break;
					if (O.Role != ESproutRollRole::Sprout && O.Role != ESproutRollRole::Rain) continue;
					if (O.Role == ESproutRollRole::Sprout && O.bFill && bHideFill) continue;
					if (O.Role == ESproutRollRole::Rain && O.Burst + 0.5f < Birth) continue;
					const float Sway = O.bFlutter ? 1.45f * O.Flutter.AmpA + 1.35f * O.Flutter.AmpB : 0.f;
					if (FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), XY) < 0.5f * (P.Size + O.Size) + 15.f + Sway) bOk = false;
				}
				// nor where a piece drifting down in front of the lens would pass through it (only with the original fall)
				{
					TGuardValue<bool> Real(bPlanningCamera, false);
					for (const FSproutRollPiece& O : Pieces)
					{
						if (!bOk) break;
						if (O.Role != ESproutRollRole::Near || O.Land < Birth) continue;
						for (float Tl = FMath::Max(Birth, O.Birth); Tl <= O.Land && bOk; Tl += 0.1f)
						{
							FTransform NX;
							float J1, J2, J3;
							if (!PiecePose(O, Tl, NX, J1, J2, J3)) continue;
							if (FVector::Dist(NX.TransformPosition(O.LocalCenter), Mid) < 0.5f * (P.Size + O.Size) + 20.f) bOk = false;
						}
					}
				}
				if (!bOk) { ++Crowded; continue; }
				for (int32 K = First; K < NC && bOk; ++K)
				{
					if (!OnScreen(K, Mid, 1.1f)) continue;
					const FVector Ek = EarthCenterAt(K * Dt, false);
					FVector2D Po, Pe;
					if (FVector::Dist(CL[K], Mid) < FVector::Dist(CL[K], Ek) && Tangent(K, Mid, Po) && Tangent(K, Ek, Pe)
						&& FVector2D::Distance(Po, Pe) < 0.65f * P.Size / FMath::Max(30.f, FVector::Dist(CL[K], Mid)) + 0.5f * EarthRadius / FMath::Max(30.f, FVector::Dist(CL[K], Ek)))
						bOk = false;
				}
				if (!bOk) { ++Covers; continue; }
				P.Role = ESproutRollRole::Sprout;
				P.bForeground = true;
				P.Phase = Rp.FRand();
				P.Foot = FVector(XY.X, XY.Y, GroundZ + FMath::Clamp(P.Foot.Z - GroundZ, -40.f, 10.f));
				P.BaseRot = FQuat(FVector::UpVector, Rp.FRandRange(0.f, 2.f * PI)) * P.BaseRot;
				const float Az = Rp.FRandRange(0.f, 2.f * PI);
				P.TiltAxis = FVector(FMath::Cos(Az), FMath::Sin(Az), 0.f);
				P.Birth = Birth;
				Pieces.Add(P);
				++PassMade;
				break;
			}
		}
		UE_LOG(LogTemp, Log, TEXT("SPROUT v5 Flythrough: %d of %d pieces right beside the lens in the surge (%.2f-%.2f s)"), PassMade, PassN, S0, S1);
	}
	ArcSideCache.Reset();
	ArcExitCache.Reset();
	UE_LOG(LogTemp, Log, TEXT("SPROUT v5 Reference: %d of %d pieces beside the camera's way (tries out: %d not on the ground, %d near the camera, %d on the Earth's way, %d crowded, %d over the Earth)"),
		Made, Count, NoGround, NearCam, OnWay, Crowded, Covers);
}
