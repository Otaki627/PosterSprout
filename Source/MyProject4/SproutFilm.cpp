// SPROUT v2 film director: see SproutFilm.h. Every pose is a closed-form function of time and of the plan.
// Names here are kept apart from SproutDirector.cpp (unity builds put both files in one translation unit).
#include "SproutFilm.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogSproutFilm, Log, All);

namespace SproutFilmMath
{
	constexpr float Never = 1e9f;

	static float Clamp01(float X) { return FMath::Clamp(X, 0.f, 1.f); }
	static float Smooth(float A, float B, float X)
	{
		if (B <= A) return X >= B ? 1.f : 0.f;
		const float U = Clamp01((X - A) / (B - A));
		return U * U * (3.f - 2.f * U);
	}
	static float Smoother(float U)
	{
		U = Clamp01(U);
		return U * U * U * (U * (U * 6.f - 15.f) + 10.f);
	}
	static float EaseOutCubic(float U) { U = Clamp01(U); const float V = 1.f - U; return 1.f - V * V * V; }

	/** A springy pop. G = size factor (From -> Overshoot -> 1 with bounces), Q = stretch (+ taller, - squashed). */
	struct FPop
	{
		float G = 0.f;
		float Q = 0.f;
		float TiltX = 0.f;
		float TiltY = 0.f;
		bool bSettled = false;
	};

	static FPop PopCurve(float Tau, float Duration, float From, float Overshoot, float Phase, float Decay)
	{
		FPop S;
		if (Tau < 0.f) return S;
		const float D = FMath::Max(0.05f, Duration);
		const float Wob = 2.f * PI * Phase;
		if (Tau < D)
		{
			const float E = Tau / D;
			S.G = From + (Overshoot - From) * EaseOutCubic(E);
			// Out of the ground: thin and tall first. Out of a merge: squashed first, then springing up.
			S.Q = From < 0.05f ? 0.6f * (1.f - E) * (1.f - E) : -0.3f * (1.f - E) * (1.f - E);
			S.TiltX = 4.f * FMath::Sin(Wob + 9.f * E) * (1.f - E);
			return S;
		}
		const float T2 = Tau - D;
		const float K = FMath::Exp(-Decay * T2);
		S.G = 1.f + (Overshoot - 1.f) * K * FMath::Cos(2.f * PI * 1.9f * T2);
		S.Q = -0.32f * FMath::Exp(-1.3f * Decay * T2) * FMath::Sin(2.f * PI * 2.7f * T2);
		S.TiltX = 6.f * K * FMath::Sin(2.f * PI * 1.6f * T2 + Wob);
		S.TiltY = 4.f * K * FMath::Sin(2.f * PI * 1.3f * T2 + 1.7f * Wob);
		if (K < 0.01f) { S.G = 1.f; S.Q = 0.f; S.TiltX = S.TiltY = 0.f; S.bSettled = true; }
		return S;
	}

	/** Volume-keeping scale from a size and a stretch. */
	static FVector Squash(float G, float Q)
	{
		const float Z = FMath::Max(0.f, G * (1.f + Q));
		const float XY = FMath::Max(0.f, G / FMath::Sqrt(FMath::Max(0.2f, 1.f + Q)));
		return FVector(XY, XY, Z);
	}

	static FTransform ComposeAt(const FVector& AnchorLocal, const FVector& AnchorWorld, const FQuat& Rot, const FVector& Scale)
	{
		const FVector L = AnchorWorld - Rot.RotateVector(Scale * AnchorLocal);
		return FTransform(Rot, L, Scale);
	}

	/** Deterministic 0..1 noise from two integers (pair scoring without touching the random stream). */
	static float Hash01(int32 A, int32 B)
	{
		uint32 H = uint32(A) * 73856093u ^ uint32(B) * 19349663u;
		H ^= H >> 13; H *= 0x5bd1e995u; H ^= H >> 15;
		return float(H & 0xFFFFu) / 65535.f;
	}

	constexpr float Gravity = 980.f * 1.5f;
	constexpr float DormantScale = 1e-4f;  // cut-2 objects (and unborn pieces) wait at this scale during cut 1 (kept visible
	                                       // so their materials are compiled before the render reaches cut 2)
}

namespace SFM = SproutFilmMath;

// ====================================================================== actor

ASproutFilmDirector::ASproutFilmDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;   // after Sequencer has written TimelineSeconds and the cameras
	bAllowTickBeforeBeginPlay = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);
}

void ASproutFilmDirector::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPlanBuilt = false;
}

void ASproutFilmDirector::BeginPlay()
{
	Super::BeginPlay();
	GameClock = 0.f;
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutFilmDirector::Destroyed()
{
	ClearComponents();
	Super::Destroyed();
}

#if WITH_EDITOR
void ASproutFilmDirector::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetPropertyName();
	static const TSet<FName> TimeOnly = {
		GET_MEMBER_NAME_CHECKED(ASproutFilmDirector, TimelineSeconds), GET_MEMBER_NAME_CHECKED(ASproutFilmDirector, PreviewTime),
		GET_MEMBER_NAME_CHECKED(ASproutFilmDirector, bUsePreviewTime), GET_MEMBER_NAME_CHECKED(ASproutFilmDirector, bShowDebugText),
		GET_MEMBER_NAME_CHECKED(ASproutFilmDirector, bAutoPlayWithoutSequence) };
	if (!TimeOnly.Contains(Name)) bPlanBuilt = false;
	LastEvaluated = -1.f;
	Evaluate(EffectiveTime());
}
#endif

void ASproutFilmDirector::SetTimelineSeconds(float NewSeconds)
{
	TimelineSeconds = NewSeconds;
	if (!bUsePreviewTime || (GetWorld() && GetWorld()->IsGameWorld())) Evaluate(EffectiveTime());
}

float ASproutFilmDirector::EffectiveTime() const
{
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	if (bGame) return bAutoPlayWithoutSequence ? GameClock : TimelineSeconds;
	return bUsePreviewTime ? PreviewTime : TimelineSeconds;
}

void ASproutFilmDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	if (bGame && bAutoPlayWithoutSequence) GameClock = FMath::Min(GameClock + DeltaSeconds, TotalDuration);
	if (!bGame && bPreviewPlaying)
	{
		PreviewTime = FMath::Min(PreviewTime + DeltaSeconds, PreviewPlayEnd);
		if (PreviewTime >= PreviewPlayEnd) bPreviewPlaying = false;
	}
	const float T = EffectiveTime();
	// Re-evaluate every tick: the overlay follows whichever camera is active.
	if (!bPlanBuilt || !FMath::IsNearlyEqual(T, LastEvaluated, 1e-5f) || OverlayParent != ActiveCamera(T)) Evaluate(T);
}

void ASproutFilmDirector::DebugPlayRange(float From, float To)
{
	bUsePreviewTime = true;
	PreviewTime = FMath::Clamp(From, 0.f, TotalDuration);
	PreviewPlayEnd = FMath::Clamp(To, PreviewTime, TotalDuration);
	bPreviewPlaying = true;
	Evaluate(PreviewTime);
}

void ASproutFilmDirector::DebugResetToStart()
{
	bUsePreviewTime = true;
	bPreviewPlaying = false;
	PreviewTime = 0.f;
	bPlanBuilt = false;
	Evaluate(0.f);
}

void ASproutFilmDirector::DebugShowFinal()
{
	bUsePreviewTime = true;
	bPreviewPlaying = false;
	PreviewTime = TotalDuration;
	Evaluate(PreviewTime);
}

void ASproutFilmDirector::RebuildPlan()
{
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutFilmDirector::EvaluateAt(float Seconds)
{
	Evaluate(Seconds);
}

FString ASproutFilmDirector::GetSceneNameAt(float Seconds) const
{
	if (Seconds >= CutTime) return TEXT("CUT2 ポスター");
	if (Seconds >= LogoStartTime) return TEXT("CUT1 ロゴ");
	if (Seconds >= WhiteFadeStart) return TEXT("CUT1 白へ");
	if (Seconds >= EarthBirthTime) return TEXT("CUT1 地球");
	if (Seconds >= FallStartTime) return TEXT("CUT1 雨とくっつき");
	if (Seconds >= SproutStartTime) return TEXT("CUT1 周りから生える");
	return TEXT("CUT1 プルン");
}

// ====================================================================== plan helpers

UStaticMesh* ASproutFilmDirector::PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng, UStaticMesh* AvoidA, UStaticMesh* AvoidB) const
{
	TArray<UStaticMesh*> Valid;
	for (UStaticMesh* M : List) if (M && M != AvoidA && M != AvoidB) Valid.Add(M);
	if (Valid.Num() == 0) for (UStaticMesh* M : List) if (M) Valid.Add(M);
	if (Valid.Num() == 0) for (const FSproutPosterItem& It : PosterItems) if (It.Mesh) Valid.Add(It.Mesh);
	return Valid.Num() ? Valid[Rng.RandHelper(Valid.Num())] : nullptr;
}

UStaticMesh* ASproutFilmDirector::MergeMeshFor(UStaticMesh* A, UStaticMesh* B, float SizeCm, FRandomStream& Rng) const
{
	for (const FSproutTransformRule& Rule : TransformRules)
	{
		if (!Rule.Result) continue;
		if ((Rule.MeshA == A && Rule.MeshB == B) || (Rule.MeshA == B && Rule.MeshB == A)) return Rule.Result;
	}
	const bool bLarge = SizeCm >= LargeSizeCm && LargeMergeMeshes.Num() > 0;
	return PickMesh(bLarge ? LargeMergeMeshes : MergeMeshes, Rng, A, B);
}

float ASproutFilmDirector::ScaleForSize(UStaticMesh* Mesh, float SizeCm) const
{
	if (!Mesh) return 1.f;
	const float Longest = FMath::Max(1.f, Mesh->GetBoundingBox().GetSize().GetMax());
	return SizeCm / Longest;
}

void ASproutFilmDirector::InitGeometry(FSproutFilmPiece& P, UStaticMesh* Mesh, float Scale, float YawDeg, const FVector& Foot) const
{
	P.Mesh = Mesh;
	P.Materials.Reset();
	if (!Mesh) return;
	for (const FStaticMaterial& SM : Mesh->GetStaticMaterials()) P.Materials.Add(SM.MaterialInterface);
	const FBox Box = Mesh->GetBoundingBox();
	const FVector C = Box.GetCenter();
	P.LocalCenter = C;
	P.LocalPivot = FVector(C.X, C.Y, Box.Min.Z);
	const FQuat Rot(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
	const FVector S(Scale);
	P.Home = FTransform(Rot, Foot - Rot.RotateVector(S * P.LocalPivot), S);
	const FVector E = Box.GetExtent();
	P.Radius = FMath::Max(E.X, E.Y) * Scale;
	P.Height = 2.f * E.Z * Scale;
	P.SizeCm = Box.GetSize().GetMax() * Scale;
}

FVector ASproutFilmDirector::FootOf(const FSproutFilmPiece& P) const
{
	return P.Home.TransformPosition(P.LocalPivot);
}

bool ASproutFilmDirector::AliveAt(const FSproutFilmPiece& P, float T) const
{
	return P.Mesh && T >= P.Birth && T < P.End;
}

bool ASproutFilmDirector::IsFreeAt(const FVector2D& Pt, float R, float T) const
{
	for (const FSproutFilmPiece& Q : Pieces)
	{
		if (!Q.bPlaced || Q.End <= T || Q.Role == ESproutFilmRole::Earth) continue;
		if (Q.Role == ESproutFilmRole::Faller && Q.bNear) continue;   // sits on top of another object
		const FVector F = FootOf(Q);
		if (FVector2D::Distance(Pt, FVector2D(F.X, F.Y)) < R + Q.Radius) return false;
	}
	return true;
}

int32 ASproutFilmDirector::AddMerge(const TArray<int32>& Parts, float Start, float End, const FVector& Foot, bool bEarth, FRandomStream& Rng)
{
	float Vol = 0.f, Biggest = 0.f;
	int32 Depth = 0;
	bool bCenter = bEarth;
	UStaticMesh* MA = nullptr;
	UStaticMesh* MB = nullptr;
	for (int32 I : Parts)
	{
		const FSproutFilmPiece& Q = Pieces[I];
		Vol += FMath::Pow(Q.SizeCm, 3.f);
		Biggest = FMath::Max(Biggest, Q.SizeCm);
		Depth = FMath::Max(Depth, Q.Depth + 1);
		bCenter |= Q.bCenter;
		if (!MA) MA = Q.Mesh; else if (!MB) MB = Q.Mesh;
	}
	const float SizeCm = FMath::Pow(Vol, 1.f / 3.f) * MergeGrowth;

	FSproutFilmPiece R;
	R.Role = bEarth ? ESproutFilmRole::Earth : ESproutFilmRole::Merged;
	// The centre object stays round (orbs, planets) on its way to becoming the Earth.
	UStaticMesh* Mesh = bEarth ? EarthItem.Mesh.Get()
		: (bCenter && LargeMergeMeshes.Num() ? PickMesh(LargeMergeMeshes, Rng, MA, MB) : MergeMeshFor(MA, MB, SizeCm, Rng));
	// Merged objects are sized by their bulk (not their longest side), so a round shape and a spiky one of the
	// same size look equally big and the chain only ever grows.
	float Scale = ScaleForSize(Mesh, SizeCm);
	if (Mesh && !bEarth)
	{
		const FVector Ext = Mesh->GetBoundingBox().GetSize().ComponentMax(FVector(1.f));
		Scale = SizeCm / FMath::Pow(Ext.X * Ext.Y * Ext.Z, 1.f / 3.f);
	}
	InitGeometry(R, Mesh, Scale, Rng.FRandRange(0.f, 360.f), Foot);
	R.SizeCm = SizeCm;
	if (bEarth)
	{
		R.Materials.Reset();
		for (UMaterialInterface* M : EarthItem.Materials) R.Materials.Add(M);
	}
	R.Birth = End;
	R.Ready = End + (End >= EarthBirthTime - 1.6f ? 0.18f : 0.35f);
	R.PopFrom = FMath::Clamp(0.92f * Biggest / FMath::Max(1.f, SizeCm), 0.5f, 0.92f);   // starts about the size of the biggest part: it only grows
	R.PopDuration = 0.2f;
	R.Overshoot = 1.22f;
	R.PopDecay = 4.5f;
	R.JellyAmp = JellyStrength * 0.8f;
	R.Phase = Rng.FRand();
	R.bCenter = bCenter;
	R.bPlaced = true;
	R.Depth = Depth;
	const int32 Index = Pieces.Add(R);

	for (int32 I : Parts)
	{
		FSproutFilmPiece& Q = Pieces[I];
		Q.MoveStart = FMath::Clamp(Start, Q.Birth + 0.02f, End - 0.04f);
		if (Q.Role == ESproutFilmRole::Faller) Q.MoveStart = FMath::Clamp(FMath::Max(Q.MoveStart, Q.Land + Q.HopTime), Q.Birth + 0.02f, End - 0.04f);
		Q.End = End;
		Q.MoveTo = Foot;
		Q.MergedInto = Index;
	}
	MergeTimes.Add(End);
	if (bCenter) CenterMergeTimes.Add(End);
	return Index;
}

// ====================================================================== plan

void ASproutFilmDirector::PlanHero(FRandomStream& Rng)
{
	FSproutFilmPiece P;
	P.Role = ESproutFilmRole::Hero;
	UStaticMesh* Mesh = HeroMesh ? HeroMesh.Get() : PickMesh(SproutMeshes, Rng);
	InitGeometry(P, Mesh, ScaleForSize(Mesh, HeroSizeCm), -30.f, FVector(CenterLocation.X, CenterLocation.Y, GroundZ));
	P.Birth = HeroStartTime;
	P.Ready = MergeStartTime;
	P.PopDuration = 0.3f * HeroPopSeconds;
	P.PopDecay = 4.6f / FMath::Max(0.3f, 0.7f * HeroPopSeconds);   // settled when the pop time is over
	P.Overshoot = 1.35f;
	P.JellyAmp = JellyStrength;
	P.Phase = 0.15f;
	P.bCenter = true;
	P.bPlaced = true;
	Pieces.Add(P);
}

void ASproutFilmDirector::PlanSprouts(FRandomStream& Rng)
{
	const int32 N = FMath::Min(SproutCount, MaxObjectCount - 1);
	UStaticMesh* Prev = nullptr;
	for (int32 I = 0; I < N; ++I)
	{
		const float U = (I + 0.5f) / FMath::Max(1, N);
		const float Birth = SproutStartTime + (SproutEndTime - SproutStartTime - 0.6f) * FMath::Pow(U, 0.6f);
		UStaticMesh* Mesh = PickMesh(SproutMeshes, Rng, Prev);
		if (!Mesh) break;
		const float Size = SproutSizeCm * Rng.FRandRange(MinObjectScale, MaxObjectScale);
		const float Scale = ScaleForSize(Mesh, Size);
		const float R = FMath::Max(Mesh->GetBoundingBox().GetExtent().X, Mesh->GetBoundingBox().GetExtent().Y) * Scale;
		// Near the centre first, spreading outward.
		bool bFound = false;
		FVector2D Pt = FVector2D::ZeroVector;
		for (int32 Try = 0; Try < 40 && !bFound; ++Try)
		{
			const float Ring = FMath::Lerp(SproutRingMinCm, SproutRingMaxCm, FMath::Clamp(FMath::Pow(U, 0.8f) + Rng.FRandRange(-0.12f, 0.12f) + 0.02f * Try, 0.f, 1.f));
			const float Ang = Rng.FRandRange(0.f, 2.f * PI);
			Pt = FVector2D(CenterLocation.X + Ring * FMath::Cos(Ang), CenterLocation.Y + Ring * FMath::Sin(Ang));
			bFound = IsFreeAt(Pt, R + 6.f, Birth);
		}
		if (!bFound) continue;
		FSproutFilmPiece P;
		P.Role = ESproutFilmRole::Sprout;
		InitGeometry(P, Mesh, Scale, Rng.FRandRange(0.f, 360.f), FVector(Pt.X, Pt.Y, GroundZ));
		P.Birth = Birth;
		P.Ready = FMath::Max(MergeStartTime, Birth + SproutPopSeconds + 0.3f);
		P.PopDuration = 0.4f * SproutPopSeconds;
		P.PopDecay = 4.2f;
		P.Overshoot = SproutOvershoot;
		P.JellyAmp = JellyStrength * 0.7f;
		P.Phase = Rng.FRand();
		P.bPlaced = true;
		Pieces.Add(P);
		Prev = Mesh;
	}
}

void ASproutFilmDirector::PlanRain(FRandomStream& Rng)
{
	const float Span = FMath::Max(0.1f, FallEndTime - FallStartTime);
	const float WSum = FMath::Max(1e-3f, FallModeWeights.X + FallModeWeights.Y + FallModeWeights.Z);
	float T = FallStartTime;
	UStaticMesh* Prev = nullptr;
	while (T <= FallEndTime && Pieces.Num() < MaxObjectCount)
	{
		const float U = (T - FallStartTime) / Span;
		UStaticMesh* Mesh = PickMesh(FallingMeshes, Rng, Prev);
		if (!Mesh) break;
		FSproutFilmPiece P;
		P.Role = ESproutFilmRole::Faller;
		InitGeometry(P, Mesh, Rng.FRandRange(FallScaleMin, FallScaleMax), Rng.FRandRange(0.f, 360.f), FVector(CenterLocation.X, CenterLocation.Y, GroundZ));
		const float W = Rng.FRand() * WSum;
		P.FallMode = W < FallModeWeights.X ? ESproutFallMode::Gravity : (W < FallModeWeights.X + FallModeWeights.Y ? ESproutFallMode::Bounce : ESproutFallMode::Flutter);
		P.FallHeight = FallHeight * Rng.FRandRange(0.85f, 1.15f);
		P.Birth = T;
		const float Drop = FMath::Sqrt(2.f * P.FallHeight / SFM::Gravity);
		P.Land = T + (P.FallMode == ESproutFallMode::Flutter ? Drop * 2.f + Rng.FRandRange(0.f, 0.4f) : Drop);
		P.HopTime = P.FallMode == ESproutFallMode::Bounce ? 0.42f : 0.f;
		P.bNear = Rng.FRand() < RainNearShare;
		P.Spin = Rng.FRandRange(-260.f, 260.f);
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		P.SwayDir = FVector2D(FMath::Cos(A), FMath::Sin(A));
		P.Phase = Rng.FRand();
		P.JellyAmp = JellyStrength * 0.6f;
		P.PopDecay = 4.f;
		P.Ready = SFM::Never;
		Pieces.Add(P);
		Prev = Mesh;
		T += FallInterval * FMath::Lerp(2.f, 1.f, U) * Rng.FRandRange(0.7f, 1.3f);
	}
}

void ASproutFilmDirector::PlanMerges(FRandomStream& Rng)
{
	const FVector C(CenterLocation.X, CenterLocation.Y, GroundZ);
	const FVector2D C2(C.X, C.Y);
	const float Dt = 1.f / 60.f;
	const float FinalWindow = 1.6f;
	const float PlanEnd = EarthBirthTime - FinalWindow;    // until here: merges paced by the population curve
	const float LastCall = EarthBirthTime - 0.55f;          // here: everything left slides into the centre

	TArray<int32> Fallers;
	int32 Free = 0, Base = 0;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		if (Pieces[I].Role == ESproutFilmRole::Faller) { Fallers.Add(I); if (!Pieces[I].bNear) ++Free; }
		else ++Base;
	}
	const float Peak = float(Base + Free);
	int32 NextFaller = 0;

	auto OnGround = [&](int32 I, float T) -> bool
	{
		const FSproutFilmPiece& Q = Pieces[I];
		if (!Q.bPlaced || Q.End < SFM::Never || Q.Role == ESproutFilmRole::Earth) return false;
		if (Q.Role == ESproutFilmRole::Faller) return Q.Ready <= T;
		return Q.Ready <= T && Q.Birth <= T;
	};
	auto CenterOf = [&]() -> int32
	{
		for (int32 I = Pieces.Num() - 1; I >= 0; --I) if (Pieces[I].bCenter && Pieces[I].End >= SFM::Never) return I;
		return INDEX_NONE;
	};
	auto Foot2 = [&](int32 I) { const FVector F = FootOf(Pieces[I]); return FVector2D(F.X, F.Y); };
	auto Population = [&](float T) -> int32
	{
		int32 N = 0;
		for (const FSproutFilmPiece& Q : Pieces)
		{
			if (Q.End < SFM::Never || Q.Role == ESproutFilmRole::Earth) continue;
			if (Q.Role == ESproutFilmRole::Faller && !Q.bPlaced) continue;
			if (Q.Role == ESproutFilmRole::Faller && Q.bNear) continue;
			if (Q.Birth <= T || Q.Role == ESproutFilmRole::Merged) ++N;
		}
		return N;
	};
	// Where two (or more) objects meet: their volume-weighted middle, drawn toward the centre as the film goes on.
	auto MeetPoint = [&](const TArray<int32>& Parts, float U) -> FVector
	{
		FVector2D M(0, 0);
		float W = 0.f;
		for (int32 I : Parts)
		{
			if (Pieces[I].bCenter) return C;
			const float V = FMath::Pow(Pieces[I].SizeCm, 3.f);
			M += Foot2(I) * V;
			W += V;
		}
		M /= FMath::Max(W, 1e-3f);
		M = FMath::Lerp(M, C2, FMath::Clamp(CenterPull * U, 0.f, 0.9f) * 0.5f);
		// Not on top of the centre object: stop just outside it (they touch, and merge into it soon).
		float NewR = 0.f;
		for (int32 I : Parts) NewR = FMath::Max(NewR, Pieces[I].Radius);
		NewR *= 1.25f;
		float CenterR = 0.f;
		for (const FSproutFilmPiece& Q : Pieces) if (Q.bCenter && Q.End >= SFM::Never) CenterR = FMath::Max(CenterR, Q.Radius);
		const FVector2D Off = M - C2;
		const float Keep = CenterR + 0.9f * NewR;
		if (Off.Size() < Keep)
		{
			FVector2D Dir = Off.GetSafeNormal();
			if (Dir.IsNearlyZero()) Dir = (Foot2(Parts[0]) - C2).GetSafeNormal();
			if (Dir.IsNearlyZero()) Dir = FVector2D(1, 0);
			M = C2 + Dir * Keep;
		}
		return FVector(M.X, M.Y, GroundZ);
	};
	auto SlideTime = [&](const TArray<int32>& Parts, const FVector& To) -> float
	{
		float D = 0.f;
		for (int32 I : Parts) D = FMath::Max(D, FVector2D::Distance(Foot2(I), FVector2D(To.X, To.Y)));
		return FMath::Clamp(D / FMath::Max(50.f, SlideSpeedCm), 0.18f, 0.75f);
	};

	for (float T = FMath::Min(FallStartTime, MergeStartTime); T < LastCall; T += Dt)
	{
		const float U = SFM::Clamp01((T - MergeStartTime) / FMath::Max(0.5f, PlanEnd - MergeStartTime));

		// 1. Fallers released now get their landing spot.
		while (NextFaller < Fallers.Num() && Pieces[Fallers[NextFaller]].Birth <= T)
		{
			const int32 FI = Fallers[NextFaller++];
			const float Contact = Pieces[FI].Land + Pieces[FI].HopTime;
			int32 Target = INDEX_NONE;
			if (Pieces[FI].bNear && Contact < LastCall - 0.15f)
			{
				TArray<int32> Cands;
				for (int32 I = 0; I < Pieces.Num(); ++I)
				{
					if (I == FI || !OnGround(I, T)) continue;
					if (FVector2D::Distance(Foot2(I), C2) > RainRadiusCm * 1.1f) continue;
					Cands.Add(I);
				}
				if (Cands.Num()) Target = Cands[Rng.RandHelper(Cands.Num())];
			}
			if (Target != INDEX_NONE)
			{
				// Lands on top of the target, and the two become something new.
				const FSproutFilmPiece& X = Pieces[Target];
				const FVector XF = FootOf(X);
				const float A = Rng.FRandRange(0.f, 2.f * PI), Rr = 0.3f * X.Radius * FMath::Sqrt(Rng.FRand());
				const FVector Top(XF.X + Rr * FMath::Cos(A), XF.Y + Rr * FMath::Sin(A), XF.Z + 0.9f * X.Height);
				FSproutFilmPiece& F = Pieces[FI];
				InitGeometry(F, F.Mesh, F.Home.GetScale3D().X, Rng.FRandRange(0.f, 360.f), Top);
				F.bPlaced = true;
				const FVector M = X.bCenter ? C : FMath::Lerp(XF, MeetPoint({ Target, FI }, U), 0.35f);
				AddMerge({ Target, FI }, Contact, Contact + 0.12f, FVector(M.X, M.Y, GroundZ), false, Rng);
			}
			else
			{
				FSproutFilmPiece& F = Pieces[FI];
				F.bNear = false;
				FVector2D Pt = C2;
				bool bFound = false;
				for (int32 Try = 0; Try < 60 && !bFound; ++Try)
				{
					const float R = RainRadiusCm * FMath::Sqrt(Rng.FRand());
					const float A = Rng.FRandRange(0.f, 2.f * PI);
					Pt = C2 + FVector2D(R * FMath::Cos(A), R * FMath::Sin(A));
					bFound = IsFreeAt(Pt, F.Radius + 8.f, T);
				}
				InitGeometry(F, F.Mesh, F.Home.GetScale3D().X, Rng.FRandRange(0.f, 360.f), FVector(Pt.X, Pt.Y, GroundZ));
				F.bPlaced = true;
				F.Ready = Contact + 0.4f;
			}
		}
		if (T < MergeStartTime) continue;

		TArray<int32> Ground;
		for (int32 I = 0; I < Pieces.Num(); ++I) if (OnGround(I, T)) Ground.Add(I);
		const int32 Center = CenterOf();

		if (T < PlanEnd)
		{
			// 2. Chain reaction: a freshly made object that overlaps a neighbour swallows it straight away.
			const int32 Pop = Population(T);
			const float PMax = 2.f + (Peak - 2.f) * FMath::Pow(1.f - U, MergePace);
			bool bMerged = false;
			for (int32 I : Ground)
			{
				const FSproutFilmPiece& R = Pieces[I];
				if (R.Role != ESproutFilmRole::Merged || T - R.Ready > Dt * 1.5f || Pop <= PMax * 0.7f) continue;
				int32 Best = INDEX_NONE;
				float BestGap = 0.f;
				for (int32 J : Ground)
				{
					if (J == I) continue;
					const float Gap = FVector2D::Distance(Foot2(I), Foot2(J)) - R.Radius - Pieces[J].Radius;
					if (Gap < -0.25f * FMath::Min(R.Radius, Pieces[J].Radius) && Gap < BestGap) { BestGap = Gap; Best = J; }
				}
				if (Best != INDEX_NONE)
				{
					const FVector M = MeetPoint({ I, Best }, U);
					AddMerge({ I, Best }, T, T + FMath::Min(0.3f, SlideTime({ I, Best }, M)), M, false, Rng);
					bMerged = true;
					break;
				}
			}
			// 3. Paced merges: neighbours meet when there are more objects than the curve allows.
			if (!bMerged && Pop > PMax && Ground.Num() >= 2)
			{
				int32 BA = INDEX_NONE, BB = INDEX_NONE;
				float BestScore = TNumericLimits<float>::Max();
				for (int32 IA = 0; IA < Ground.Num(); ++IA)
				{
					for (int32 IB = IA + 1; IB < Ground.Num(); ++IB)
					{
						const int32 A = Ground[IA], B = Ground[IB];
						const bool bC = Pieces[A].bCenter || Pieces[B].bCenter;
						if (bC && U < 0.1f) continue;
						const float Gap = FVector2D::Distance(Foot2(A), Foot2(B)) - Pieces[A].Radius - Pieces[B].Radius;
						const float Score = FMath::Max(Gap, 0.f) * (0.8f + 0.5f * SFM::Hash01(A, B)) - (bC ? 80.f + 260.f * U : 0.f);   // the centre is hungry: it grows faster than the rest
						if (Score < BestScore) { BestScore = Score; BA = A; BB = B; }
					}
				}
				if (BA != INDEX_NONE)
				{
					const FVector M = MeetPoint({ BA, BB }, U);
					AddMerge({ BA, BB }, T, T + SlideTime({ BA, BB }, M), M, false, Rng);
				}
			}
		}
		else if (Center != INDEX_NONE && OnGround(Center, T))
		{
			// 4. Final window: the centre swallows its neighbours one by one, faster and faster.
			int32 Best = INDEX_NONE;
			float BestD = TNumericLimits<float>::Max();
			int32 Left = 0;
			for (int32 I : Ground)
			{
				if (I == Center) continue;
				++Left;
				const float D = FVector2D::Distance(Foot2(I), C2) - Pieces[I].Radius;
				if (D < BestD) { BestD = D; Best = I; }
			}
			if (Best != INDEX_NONE && Left >= 2)
			{
				const float D = FMath::Clamp(SlideTime({ Best }, C), 0.2f, 0.45f);
				if (T + D <= LastCall) AddMerge({ Center, Best }, T, T + D, C, false, Rng);
			}
		}
	}

	// 5. The last merge at the centre makes the Earth.
	TArray<int32> Last;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		const FSproutFilmPiece& Q = Pieces[I];
		if (Q.End < SFM::Never || Q.Role == ESproutFilmRole::Earth || !Q.Mesh) continue;
		if (Q.Role == ESproutFilmRole::Faller && !Q.bPlaced) { Pieces[I].End = Q.Birth; continue; }   // never released
		Last.Add(I);
	}
	if (EarthItem.Mesh)
	{
		EarthPiece = AddMerge(Last, LastCall, EarthBirthTime, C, true, Rng);
		EarthBaseSizeCm = Pieces[EarthPiece].SizeCm;
		Pieces[EarthPiece].Ready = SFM::Never;
		Pieces[EarthPiece].End = CutTime;
	}
	else
	{
		EarthPiece = INDEX_NONE;
		for (int32 I : Last) Pieces[I].End = CutTime;
	}
	for (FSproutFilmPiece& Q : Pieces) Q.End = FMath::Min(Q.End, CutTime);
}

void ASproutFilmDirector::BuildPlan()
{
	ClearComponents();
	Pieces.Reset();
	MergeTimes.Reset();
	CenterMergeTimes.Reset();
	EarthPiece = INDEX_NONE;
	FRandomStream Rng(RandomSeed);
	PlanHero(Rng);
	PlanSprouts(Rng);
	PlanRain(Rng);
	PlanMerges(Rng);
	MergeTimes.Sort();
	CenterMergeTimes.Sort();

	// Cut 2: which poster objects breathe a little.
	FRandomStream PR(RandomSeed + 7);
	PosterWobble.Reset();
	PosterPhase.Reset();
	for (int32 I = 0; I < PosterItems.Num(); ++I)
	{
		PosterWobble.Add(PR.FRand() < PosterWobbleShare ? 1 : 0);
		PosterPhase.Add(PR.FRand());
	}

	CreateComponents();
	bPlanBuilt = true;

	int32 Counts[5] = { 0 };
	for (const FSproutFilmPiece& P : Pieces) ++Counts[FMath::Clamp(int32(P.Role), 0, 4)];
	UE_LOG(LogSproutFilm, Log, TEXT("SPROUT v2 plan: %d pieces (hero %d, sprouts %d, fallers %d, merged %d, earth %d), merges %d (centre %d), earth base %.0f cm"),
		Pieces.Num(), Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], MergeTimes.Num(), CenterMergeTimes.Num(), EarthBaseSizeCm);
}

// ====================================================================== components

void ASproutFilmDirector::ClearComponents()
{
	auto Kill = [](UActorComponent* C) { if (IsValid(C)) C->DestroyComponent(); };
	for (UStaticMeshComponent* C : PieceComps) Kill(C);
	for (UStaticMeshComponent* C : PosterComps) Kill(C);
	PieceComps.Reset();
	PieceMids.Reset();
	PosterComps.Reset();
	Kill(FloorComp); FloorComp = nullptr;
	Kill(Floor1Comp); Floor1Comp = nullptr;
	Kill(PosterEarthComp); PosterEarthComp = nullptr;
	Kill(VoidComp); VoidComp = nullptr;
	Kill(WhiteComp); WhiteComp = nullptr;
	Kill(LogoPlaneComp); LogoPlaneComp = nullptr;
	Kill(LogoTextComp); LogoTextComp = nullptr;
	Kill(SubtitleComp); SubtitleComp = nullptr;
	Kill(DebugTextComp); DebugTextComp = nullptr;
	Floor1MID = WhiteMID = LogoMID = SubtitleMID = LogoImageMID = EarthMID = nullptr;
	OverlayParent = nullptr;
}

static UStaticMeshComponent* SproutFilmMakeMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Mats)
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
	C->SetVisibility(false);
	C->RegisterComponent();
	return C;
}

static UTextRenderComponent* SproutFilmMakeText(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Mat)
{
	UTextRenderComponent* T = NewObject<UTextRenderComponent>(Owner, NAME_None, RF_Transient);
	T->SetupAttachment(Parent);
	T->SetMobility(EComponentMobility::Movable);
	T->SetHorizontalAlignment(EHTA_Center);
	T->SetVerticalAlignment(EVRTA_TextCenter);
	T->SetWorldSize(10.f);
	if (Mat) T->SetTextMaterial(Mat);
	T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	T->SetCastShadow(false);
	T->SetVisibility(false);
	T->RegisterComponent();
	return T;
}

static UStaticMeshComponent* SproutFilmMakeOverlayPlane(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Mat)
{
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (!Plane) return nullptr;
	UStaticMeshComponent* C = SproutFilmMakeMesh(Owner, Parent, Plane, { Mat });
	C->SetUsingAbsoluteLocation(false);
	C->SetUsingAbsoluteRotation(false);
	C->SetUsingAbsoluteScale(false);
	C->SetCastShadow(false);
	return C;
}

void ASproutFilmDirector::CreateComponents()
{
	PieceComps.Reset();
	PieceMids.Reset();
	for (FSproutFilmPiece& P : Pieces)
	{
		P.Mids.Reset();
		UStaticMeshComponent* C = SproutFilmMakeMesh(this, Root, P.Mesh, P.Materials);
		P.Comp = PieceComps.Add(C);
		if (P.Role == ESproutFilmRole::Earth)
		{
			if (EarthGrowMaterial)
			{
				EarthMID = UMaterialInstanceDynamic::Create(EarthGrowMaterial, this);
				for (int32 S = 0; S < FMath::Max(1, P.Materials.Num()); ++S) C->SetMaterial(S, EarthMID);
			}
			continue;
		}
		// Jelly: one dynamic instance per slot, from the jelly copy of the slot's material.
		for (int32 S = 0; S < P.Materials.Num(); ++S)
		{
			const TObjectPtr<UMaterialInterface>* Jelly = P.Materials[S] ? JellyMaterialMap.Find(P.Materials[S]) : nullptr;
			if (!Jelly || !*Jelly) continue;
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(*Jelly, this);
			M->SetScalarParameterValue(TEXT("JellyTime"), -1.f);
			M->SetScalarParameterValue(TEXT("JellyAmp"), 0.f);
			M->SetScalarParameterValue(TEXT("JellyDirAngle"), 360.f * P.Phase);
			M->SetScalarParameterValue(TEXT("JellyDecay"), FMath::Clamp(P.PopDecay * 0.9f, 1.5f, 5.f));
			C->SetMaterial(S, M);
			P.Mids.Add(PieceMids.Add(M));
		}
	}

	// Cut 1 ground: the poster floor without the rainbow lines.
	if (FloorItem.Mesh)
	{
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : FloorItem.Materials) Mats.Add(M);
		Floor1Comp = SproutFilmMakeMesh(this, Root, FloorItem.Mesh, Mats);
		Floor1Comp->SetWorldTransform(FloorItem.Transform);
		if (FloorCut1Material)
		{
			Floor1MID = UMaterialInstanceDynamic::Create(FloorCut1Material, this);
			Floor1MID->SetScalarParameterValue(TEXT("RevealDistanceCm"), 0.f);
			Floor1MID->SetScalarParameterValue(TEXT("FrontGlowStrength"), 0.f);
			for (int32 W = 0; W < 4; ++W) Floor1MID->SetVectorParameterValue(*FString::Printf(TEXT("Wave%d"), W), FLinearColor(0, -1, 0, 0));
			Floor1Comp->SetMaterial(0, Floor1MID);
		}
		// Cut 2 ground: the poster floor as it is.
		FloorComp = SproutFilmMakeMesh(this, Root, FloorItem.Mesh, Mats);
		FloorComp->SetWorldTransform(FloorItem.Transform);
	}

	// Cut 2: the poster composition.
	PosterComps.Reset();
	for (const FSproutPosterItem& It : PosterItems)
	{
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : It.Materials) Mats.Add(M);
		PosterComps.Add(SproutFilmMakeMesh(this, Root, It.Mesh, Mats));
	}
	if (EarthItem.Mesh)
	{
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : EarthItem.Materials) Mats.Add(M);
		PosterEarthComp = SproutFilmMakeMesh(this, Root, EarthItem.Mesh, Mats);
	}

	if (VoidMaterial)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			VoidComp = SproutFilmMakeMesh(this, Root, Sphere, { VoidMaterial.Get() });
			VoidComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(CenterLocation.X, CenterLocation.Y, 0.f), FVector(-600.f, 600.f, 600.f)));
			VoidComp->SetCastShadow(false);
			VoidComp->SetVisibility(true);
		}
	}

	// Overlay in front of the active camera: the white, the logo, the subtitle, the debug line.
	if (OverlayMaterial)
	{
		WhiteMID = UMaterialInstanceDynamic::Create(OverlayMaterial, this);
		WhiteComp = SproutFilmMakeOverlayPlane(this, Root, WhiteMID);
		if (LogoTexture)
		{
			LogoImageMID = UMaterialInstanceDynamic::Create(OverlayMaterial, this);
			LogoImageMID->SetTextureParameterValue(TEXT("LogoTexture"), LogoTexture);
			LogoPlaneComp = SproutFilmMakeOverlayPlane(this, Root, LogoImageMID);
		}
	}
	if (TextMaterial)
	{
		LogoMID = UMaterialInstanceDynamic::Create(TextMaterial, this);
		SubtitleMID = UMaterialInstanceDynamic::Create(TextMaterial, this);
	}
	LogoTextComp = SproutFilmMakeText(this, Root, LogoMID);
	SubtitleComp = SproutFilmMakeText(this, Root, SubtitleMID);
	DebugTextComp = SproutFilmMakeText(this, Root, TextMaterial ? UMaterialInstanceDynamic::Create(TextMaterial, this) : nullptr);
	DebugTextComp->SetHorizontalAlignment(EHTA_Left);
	if (UMaterialInstanceDynamic* DM = Cast<UMaterialInstanceDynamic>(DebugTextComp->TextMaterial))
	{
		DM->SetVectorParameterValue(TEXT("TextColor"), FLinearColor(0.f, 0.f, 0.f, 1.f));
		DM->SetScalarParameterValue(TEXT("TextOpacity"), 1.f);
	}
	OverlayParent = nullptr;
}

// ====================================================================== evaluation

UCineCameraComponent* ASproutFilmDirector::ActiveCamera(float T) const
{
	ACineCameraActor* Cam = T < CutTime ? Cut1Camera.Get() : Cut2Camera.Get();
	if (!Cam) Cam = Cut1Camera ? Cut1Camera.Get() : Cut2Camera.Get();
	return Cam ? Cam->GetCineCameraComponent() : nullptr;
}

void ASproutFilmDirector::Evaluate(float T)
{
	if (!bPlanBuilt) BuildPlan();
	T = FMath::Clamp(T, 0.f, TotalDuration);
	LastEvaluated = T;
	EvaluatePieces(T);
	EvaluatePoster(T);
	EvaluateOverlay(T);
}

float ASproutFilmDirector::EarthGrowAt(float T) const
{
	if (EarthPiece == INDEX_NONE || T < EarthBirthTime) return 0.f;
	const float Since = T - EarthBirthTime;
	const SFM::FPop Pop = SFM::PopCurve(Since, 0.22f, 0.6f, 1.15f, 0.3f, 3.5f);
	const float GrowStart = 0.35f;
	const float Grow = SFM::Smoother((Since - GrowStart) / FMath::Max(0.2f, EarthFillTime - EarthBirthTime - GrowStart));
	return FMath::Lerp(EarthBaseSizeCm, FMath::Max(EarthBaseSizeCm, EarthFillSizeCm), Grow) * Pop.G;
}

bool ASproutFilmDirector::PiecePose(const FSproutFilmPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const
{
	OutJellyTime = -1.f;
	OutJellyAmp = 0.f;
	if (!P.Mesh || T < P.Birth || T >= P.End || T >= CutTime) return false;

	const FVector HomeScale = P.Home.GetScale3D();
	const FQuat HomeRot = P.Home.GetRotation();
	const FVector PivotW = P.Home.TransformPosition(P.LocalPivot);

	FVector Anchor = P.LocalPivot;
	FVector AnchorW = PivotW;
	FQuat Rot = HomeRot;
	FVector Mul(1.f);

	if (P.Role == ESproutFilmRole::Earth)
	{
		const float Size = EarthGrowAt(T);
		const float Longest = FMath::Max(1.f, P.Mesh->GetBoundingBox().GetSize().GetMax());
		const FQuat Spin(FVector::UpVector, FMath::DegreesToRadians(EarthRotationSpeed * (T - EarthBirthTime)));
		const FQuat Base = EarthItem.Transform.GetRotation();
		Out = SFM::ComposeAt(P.LocalCenter, PivotW + FVector(0, 0, 0.5f * Size), Spin * Base, FVector(Size / Longest));
		return Size > 1e-2f;
	}

	if (P.Role == ESproutFilmRole::Faller)
	{
		const FVector CenterW = P.Home.TransformPosition(P.LocalCenter);
		if (T < P.Land)
		{
			const float FallDur = FMath::Max(0.05f, P.Land - P.Birth);
			const float E = SFM::Clamp01((T - P.Birth) / FallDur);
			Anchor = P.LocalCenter;
			if (P.FallMode == ESproutFallMode::Flutter)
			{
				// Like a feather: swinging side to side, banking, slowing down near the ground.
				const float Tau = T - P.Birth;
				const float Z = P.FallHeight * FMath::Pow(1.f - E, 1.25f);
				const float Swing = FMath::Sin(2.f * PI * (0.75f * Tau + P.Phase));
				const FVector2D Side = P.SwayDir * 75.f * (1.f - E) * Swing;
				AnchorW = CenterW + FVector(Side.X, Side.Y, Z);
				const FVector Axis(-P.SwayDir.Y, P.SwayDir.X, 0.f);
				const float Bank = 28.f * (1.f - E) * FMath::Cos(2.f * PI * (0.75f * Tau + P.Phase));
				Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(P.Spin * 0.25f * (P.Land - T))) * FQuat(Axis, FMath::DegreesToRadians(Bank)) * HomeRot;
			}
			else
			{
				AnchorW = CenterW + FVector(0, 0, P.FallHeight * (1.f - E * E));
				const FVector Axis = FVector(P.SwayDir.X, P.SwayDir.Y, 0.6f).GetSafeNormal();
				Rot = FQuat(Axis, FMath::DegreesToRadians(P.Spin * (P.Land - T))) * HomeRot;
				Mul = SFM::Squash(1.f, 0.22f * E);
			}
		}
		else
		{
			float S = T - P.Land;
			if (P.FallMode == ESproutFallMode::Bounce && S < P.HopTime)
			{
				// One springy hop in place.
				const float U = S / P.HopTime;
				AnchorW = PivotW + FVector(0, 0, 4.f * 55.f * U * (1.f - U));
				Mul = SFM::Squash(1.f, U < 0.15f ? -0.35f * (1.f - U / 0.15f) : 0.12f * FMath::Sin(PI * U));
			}
			else
			{
				S -= P.HopTime;
				const float Amp = P.FallMode == ESproutFallMode::Flutter ? 0.14f : 0.34f;
				Mul = SFM::Squash(1.f, -Amp * FMath::Exp(-5.f * S) * FMath::Cos(2.f * PI * 2.4f * S));
			}
			OutJellyTime = T - P.Land;
			OutJellyAmp = P.JellyAmp;
		}
	}
	else
	{
		// Popping out: of the ground (hero, sprouts) or of a merge (a bigger, new object).
		const SFM::FPop S = SFM::PopCurve(T - P.Birth, P.PopDuration, P.PopFrom, P.Overshoot, P.Phase, P.PopDecay);
		Mul = SFM::Squash(S.G, S.Q);
		Rot = HomeRot * FQuat(FRotator(S.TiltY, 0.f, S.TiltX));
		OutJellyTime = T - P.Birth;
		OutJellyAmp = P.JellyAmp;
		if (S.bSettled)
		{
			// Alive: a slow breath.
			const float W = 2.f * PI * (0.5f * T + P.Phase);
			Mul.Z *= 1.f + 0.015f * FMath::Sin(W);
			Mul.X *= 1.f - 0.0075f * FMath::Sin(W);
			Mul.Y = Mul.X;
		}
	}

	// Merging: pulled toward the meeting point, faster and faster, squeezed into the new object.
	if (T >= P.MoveStart && P.End < SFM::Never)
	{
		const float U = SFM::Clamp01((T - P.MoveStart) / FMath::Max(0.02f, P.End - P.MoveStart));
		const float E = U * U;
		const FVector From = AnchorW;
		const FVector To = P.MoveTo + (Anchor == P.LocalCenter ? FVector(0, 0, P.Height * 0.5f) : FVector::ZeroVector);
		const float Hop = FMath::Min(30.f, 0.08f * FVector::Dist2D(PivotW, P.MoveTo)) * FMath::Sin(PI * U);
		AnchorW = FMath::Lerp(From, To, E) + FVector(0, 0, Hop);
		Mul *= SFM::Squash(1.f - 0.35f * U * U * U, 0.22f * FMath::Sin(PI * U));
		OutJellyTime = T - P.MoveStart;
		OutJellyAmp = FMath::Max(OutJellyAmp * FMath::Exp(-3.f * (T - P.Birth)), 0.25f);
	}

	const FVector Scale = HomeScale * Mul;
	if (Scale.GetMin() < 1e-3f) return false;
	Out = SFM::ComposeAt(Anchor, AnchorW, Rot, Scale);
	return true;
}

void ASproutFilmDirector::EvaluatePieces(float T)
{
	for (const FSproutFilmPiece& P : Pieces)
	{
		UStaticMeshComponent* C = PieceComps.IsValidIndex(P.Comp) ? PieceComps[P.Comp].Get() : nullptr;
		if (!IsValid(C)) { bPlanBuilt = false; continue; }
		FTransform X;
		float JT = -1.f, JA = 0.f;
		bool bShow = PiecePose(P, T, X, JT, JA);
		if (!bShow && P.Mesh && T < P.Birth && T < CutTime)
		{
			// Not born yet: drawn at a sub-pixel size instead of hidden, so the renderer has prepared its
			// shaders long before it appears (a component made visible mid-render shows one grey frame).
			X = P.Home;
			X.SetScale3D(P.Home.GetScale3D() * SFM::DormantScale);
			C->SetWorldTransform(X);
			if (!C->IsVisible()) C->SetVisibility(true);
			continue;
		}
		if (bShow)
		{
			C->SetWorldTransform(X);
			for (int32 M : P.Mids)
			{
				if (UMaterialInstanceDynamic* Mid = PieceMids.IsValidIndex(M) ? PieceMids[M].Get() : nullptr)
				{
					Mid->SetScalarParameterValue(TEXT("JellyTime"), JT);
					Mid->SetScalarParameterValue(TEXT("JellyAmp"), JA);
				}
			}
		}
		if (C->IsVisible() != bShow) C->SetVisibility(bShow);
	}

	if (EarthMID)
	{
		const float B = EarthBirthTime;
		EarthMID->SetScalarParameterValue(TEXT("SproutOcean"), SFM::Smooth(B + 0.25f, B + 1.1f, T));
		EarthMID->SetScalarParameterValue(TEXT("SproutLand"), SFM::Smooth(B + 0.9f, B + 1.8f, T));
		EarthMID->SetScalarParameterValue(TEXT("SproutLandRise"), SFM::Smooth(B + 1.0f, B + 2.0f, T));
		EarthMID->SetScalarParameterValue(TEXT("SproutGlow"), 0.f);
	}
}

void ASproutFilmDirector::EvaluatePoster(float T)
{
	const bool bCut2 = T >= CutTime;
	const float Park = bCut2 ? 1.f : SFM::DormantScale;
	const float LastFrame = FMath::Max(0.f, TotalDuration - 1.f / 30.f);
	const float Ramp = SFM::Smooth(CutTime, CutTime + 1.5f, T);

	for (int32 I = 0; I < PosterComps.Num() && I < PosterItems.Num(); ++I)
	{
		UStaticMeshComponent* C = PosterComps[I];
		if (!IsValid(C)) continue;
		const FSproutPosterItem& It = PosterItems[I];
		FTransform X = It.Transform;
		X.SetScale3D(X.GetScale3D() * Park);
		if (bCut2 && PosterWobble.IsValidIndex(I) && PosterWobble[I])
		{
			// A quiet breath (zero on the last frame, so the film ends on the exact poster).
			const float Ph = PosterPhase[I];
			const float W = FMath::Sin(2.f * PI * (0.45f + 0.2f * Ph) * (T - LastFrame));
			if (It.bFloating)
			{
				X.AddToTranslation(FVector(0, 0, 3.f * Ramp * W));
			}
			else if (It.Mesh)
			{
				const FBox Box = It.Mesh->GetBoundingBox();
				const FVector PivotL(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
				const FVector PivotW = It.Transform.TransformPosition(PivotL);
				const FVector S = It.Transform.GetScale3D() * FVector(1.f - 0.01f * Ramp * W, 1.f - 0.01f * Ramp * W, 1.f + 0.02f * Ramp * W);
				X = SFM::ComposeAt(PivotL, PivotW, It.Transform.GetRotation(), S);
			}
		}
		C->SetWorldTransform(X);
		if (!C->IsVisible()) C->SetVisibility(true);
	}
	if (PosterEarthComp)
	{
		const FTransform& H = EarthItem.Transform;
		const FQuat Spin(FVector::UpVector, FMath::DegreesToRadians(EarthRotationSpeed * (T - LastFrame)));
		const FVector Pivot = EarthItem.Mesh ? H.TransformPosition(EarthItem.Mesh->GetBoundingBox().GetCenter()) : H.GetLocation();
		FTransform X(Spin * H.GetRotation(), FVector::ZeroVector, H.GetScale3D());
		X.SetLocation(Pivot - X.TransformVector(EarthItem.Mesh ? EarthItem.Mesh->GetBoundingBox().GetCenter() : FVector::ZeroVector));
		X.SetScale3D(X.GetScale3D() * Park);
		PosterEarthComp->SetWorldTransform(X);
		if (!PosterEarthComp->IsVisible()) PosterEarthComp->SetVisibility(true);
	}
	if (FloorComp)
	{
		FTransform X = FloorItem.Transform;
		X.SetScale3D(X.GetScale3D() * Park);
		FloorComp->SetWorldTransform(X);
		if (!FloorComp->IsVisible()) FloorComp->SetVisibility(true);
	}
	if (Floor1Comp && Floor1Comp->IsVisible() == bCut2) Floor1Comp->SetVisibility(!bCut2);
}

void ASproutFilmDirector::EvaluateOverlay(float T)
{
	UCineCameraComponent* Cam = ActiveCamera(T);
	if (!Cam) return;
	if (OverlayParent != Cam)
	{
		for (USceneComponent* C : { (USceneComponent*)WhiteComp.Get(), (USceneComponent*)LogoPlaneComp.Get(), (USceneComponent*)LogoTextComp.Get(),
			(USceneComponent*)SubtitleComp.Get(), (USceneComponent*)DebugTextComp.Get() })
		{
			if (C) C->AttachToComponent(Cam, FAttachmentTransformRules::KeepRelativeTransform);
		}
		OverlayParent = Cam;
	}

	const float Focal = FMath::Max(1.f, Cam->CurrentFocalLength);
	const float TanH = 0.5f * Cam->Filmback.SensorWidth / Focal;
	const float TanV = 0.5f * Cam->Filmback.SensorHeight / Focal;
	const float OffV = Cam->Filmback.SensorVerticalOffset / Focal;   // the frame centre is shifted up by this (per cm of depth)
	const FRotator Facing(0.f, 180.f, 0.f);                           // text renders toward +X: turn it to face the lens
	const FRotator PlaneFacing(90.f, 0.f, 0.f);                       // the plane's face (+Z) turned toward the lens (-X)

	auto FrameAt = [&](float D, float& W, float& H, float& Mid) { W = 2.f * D * TanH; H = 2.f * D * TanV; Mid = D * OffV; };

	// White: in at the end of cut 1, out at the start of cut 2. The opacity is shaped so the fade looks even
	// although the white is much brighter than the scene.
	if (WhiteComp)
	{
		float Dn;
		if (T < CutTime) Dn = SFM::Smooth(WhiteFadeStart, WhiteFadeEnd, T);
		else Dn = 1.f - SFM::Smooth(CutTime, CutTime + WhiteOutSeconds, T);
		const float E = FMath::Max(1.f, WhiteBrightness);
		const float Alpha = Dn <= 0.f ? 0.f : (Dn >= 1.f ? 1.f : Dn / (E * (1.f - Dn) + Dn));
		const bool bShow = Alpha > 1e-4f;
		if (bShow)
		{
			const float D = 80.f;
			float W, H, Mid;
			FrameAt(D, W, H, Mid);
			WhiteComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid), PlaneFacing);
			WhiteComp->SetRelativeScale3D(FVector(1.5f * H / 100.f, 1.5f * W / 100.f, 1.f));
			if (WhiteMID)
			{
				WhiteMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(E, E, E, 1.f));
				WhiteMID->SetScalarParameterValue(TEXT("LogoOpacity"), Alpha);
			}
		}
		if (WhiteComp->IsVisible() != bShow) WhiteComp->SetVisibility(bShow);
	}

	// Logo: pops at the centre on the white, then moves to the top and stays there through cut 2.
	const float D = 60.f;
	float FrameW, FrameH, Mid;
	FrameAt(D, FrameW, FrameH, Mid);
	auto Place = [&](USceneComponent* C, float WidthFrac, float YFrac, float LocalW, float LocalH)
	{
		const float Scale = (WidthFrac * FrameW) / FMath::Max(1e-3f, LocalW);
		C->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - YFrac) * FrameH), Facing);
		C->SetRelativeScale3D(FVector(Scale));
		return LocalH * Scale / FrameH;
	};

	const float Since = T - LogoStartTime;
	const bool bLogo = Since >= 0.f;
	const SFM::FPop Pop = SFM::PopCurve(Since, 0.35f, 0.f, 1.15f, 0.1f, 4.2f);
	const float Move = SFM::Smoother((T - LogoMoveTime) / 0.8f);
	const float Width = FMath::Lerp(LogoHeroWidth, LogoFinalWidth, Move) * FMath::Max(Pop.G, 0.f);
	const float Y = FMath::Lerp(0.45f, LogoFinalY, Move);
	const float Alpha = SFM::Smooth(0.f, 0.18f, Since);
	float LogoHFrac = 0.08f;
	const bool bImage = LogoPlaneComp != nullptr && LogoTexture != nullptr;

	if (LogoTextComp)
	{
		LogoTextComp->SetText(FText::FromString(LogoText));
		const bool bShow = bLogo && !bImage && Width > 1e-3f;
		if (bShow)
		{
			LogoTextComp->SetWorldSize(10.f);
			const FVector Local = LogoTextComp->GetTextLocalSize();
			LogoHFrac = Place(LogoTextComp, Width, Y, FMath::Max(Local.Y, Local.X), Local.Z);
			if (LogoMID)
			{
				LogoMID->SetVectorParameterValue(TEXT("TextColor"), LogoColor);
				LogoMID->SetScalarParameterValue(TEXT("TextOpacity"), Alpha);
			}
		}
		if (LogoTextComp->IsVisible() != bShow) LogoTextComp->SetVisibility(bShow);
	}
	if (bImage)
	{
		const bool bShow = bLogo && Width > 1e-3f;
		if (bShow)
		{
			const float Aspect = LogoTexture->GetSizeY() > 0 ? float(LogoTexture->GetSizeX()) / LogoTexture->GetSizeY() : 4.f;
			const float WCm = Width * FrameW;
			LogoPlaneComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - Y) * FrameH), PlaneFacing);
			LogoPlaneComp->SetRelativeScale3D(FVector(WCm / Aspect / 100.f, WCm / 100.f, 1.f));
			LogoHFrac = (WCm / Aspect) / FrameH;
			if (LogoImageMID) LogoImageMID->SetScalarParameterValue(TEXT("LogoOpacity"), Alpha);
		}
		if (LogoPlaneComp->IsVisible() != bShow) LogoPlaneComp->SetVisibility(bShow);
	}
	if (SubtitleComp)
	{
		const float SA = SFM::Smooth(LogoMoveTime + 0.5f, LogoMoveTime + 1.0f, T);
		const bool bShow = SA > 0.f && !SubtitleText.IsEmpty();
		if (bShow)
		{
			SubtitleComp->SetText(FText::FromString(SubtitleText));
			SubtitleComp->SetWorldSize(10.f);
			const FVector Local = SubtitleComp->GetTextLocalSize();
			Place(SubtitleComp, SubtitleWidth, LogoFinalY + 0.5f * LogoHFrac + 0.035f, FMath::Max(Local.Y, Local.X), Local.Z);
			if (SubtitleMID)
			{
				SubtitleMID->SetVectorParameterValue(TEXT("TextColor"), SubtitleColor);
				SubtitleMID->SetScalarParameterValue(TEXT("TextOpacity"), SA);
			}
		}
		if (SubtitleComp->IsVisible() != bShow) SubtitleComp->SetVisibility(bShow);
	}

	if (DebugTextComp)
	{
		if (bShowDebugText)
		{
			int32 Alive = 0, Done = 0;
			for (const FSproutFilmPiece& P : Pieces) if (AliveAt(P, T)) ++Alive;
			for (float M : MergeTimes) if (M <= T) ++Done;
			DebugTextComp->SetText(FText::FromString(FString::Printf(TEXT("t=%.2fs  %s  frame %d  objects %d  merges %d/%d"),
				T, *GetSceneNameAt(T), FMath::RoundToInt(T * 30.f), Alive, Done, MergeTimes.Num())));
			DebugTextComp->SetWorldSize(1.6f);
			DebugTextComp->SetRelativeLocationAndRotation(FVector(D, 0.46f * FrameW, Mid + 0.47f * FrameH), Facing);
			DebugTextComp->SetRelativeScale3D(FVector(1.f));
		}
		if (DebugTextComp->IsVisible() != bShowDebugText) DebugTextComp->SetVisibility(bShowDebugText);
	}
}

// ====================================================================== queries for the setup script

void ASproutFilmDirector::GetEarthSphereAt(float Seconds, FVector& OutCenter, float& OutRadius)
{
	if (!bPlanBuilt) BuildPlan();
	const FVector C(CenterLocation.X, CenterLocation.Y, GroundZ);
	if (EarthPiece != INDEX_NONE && Seconds >= EarthBirthTime)
	{
		OutRadius = 0.5f * EarthGrowAt(Seconds);
		OutCenter = C + FVector(0, 0, OutRadius);
		return;
	}
	// Before the Earth: the object at the centre.
	OutCenter = C;
	OutRadius = 0.f;
	for (const FSproutFilmPiece& P : Pieces)
	{
		if (!P.bCenter || !AliveAt(P, Seconds) || P.Role == ESproutFilmRole::Earth) continue;
		OutRadius = 0.5f * P.SizeCm;
		OutCenter = C + FVector(0, 0, 0.5f * P.Height);
	}
}

void ASproutFilmDirector::GetSpreadAt(float Seconds, FVector& OutCenter, float& OutRadius)
{
	if (!bPlanBuilt) BuildPlan();
	const FVector C(CenterLocation.X, CenterLocation.Y, GroundZ);
	OutCenter = C;
	OutRadius = 0.f;
	for (const FSproutFilmPiece& P : Pieces)
	{
		if (!AliveAt(P, Seconds)) continue;
		if (P.Role == ESproutFilmRole::Faller && Seconds < P.Land) continue;
		if (P.Role == ESproutFilmRole::Earth) { OutRadius = FMath::Max(OutRadius, 0.5f * EarthGrowAt(Seconds)); continue; }
		OutRadius = FMath::Max(OutRadius, FVector::Dist2D(FootOf(P), C) + P.Radius);
	}
}

TMap<FString, float> ASproutFilmDirector::GetKeyEventTimes()
{
	if (!bPlanBuilt) BuildPlan();
	TMap<FString, float> Out;
	Out.Add(TEXT("CUT1 プルン"), HeroStartTime);
	Out.Add(TEXT("周りから生える"), SproutStartTime);
	Out.Add(TEXT("雨"), FallStartTime);
	if (MergeTimes.Num()) Out.Add(TEXT("最初のくっつき"), MergeTimes[0]);
	int32 N = 0;
	for (float M : CenterMergeTimes)
	{
		if (M < EarthBirthTime - 1e-3f) Out.Add(FString::Printf(TEXT("中央が変化 %02d"), ++N), M);
	}
	Out.Add(TEXT("地球"), EarthBirthTime);
	Out.Add(TEXT("地球が画面いっぱい"), EarthFillTime);
	Out.Add(TEXT("白へ"), WhiteFadeStart);
	Out.Add(TEXT("ロゴ"), LogoStartTime);
	Out.Add(TEXT("CUT2 ポスター"), CutTime);
	return Out;
}

FString ASproutFilmDirector::DumpPlan()
{
	if (!bPlanBuilt) BuildPlan();
	static const TCHAR* Roles[] = { TEXT("hero"), TEXT("sprout"), TEXT("faller"), TEXT("merged"), TEXT("earth") };
	FString Out;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		const FSproutFilmPiece& P = Pieces[I];
		const FVector F = FootOf(P);
		Out += FString::Printf(TEXT("%3d %-6s %s birth %6.2f move %6.2f end %6.2f size %5.0f h %5.0f r %4.0f into %3d at (%5.0f,%5.0f) near %d %s\n"),
			I, Roles[FMath::Clamp(int32(P.Role), 0, 4)], P.bCenter ? TEXT("C") : TEXT("-"), P.Birth, P.MoveStart > 1e8f ? -1.f : P.MoveStart,
			P.End, P.SizeCm, P.Height, P.Radius, P.MergedInto, F.X, F.Y, P.bNear ? 1 : 0, P.Mesh ? *P.Mesh->GetName() : TEXT("none"));
	}
	return Out;
}
