// SPROUT v3 chain director: see SproutChain.h. Every pose is a closed-form function of time and of the plan.
// Names here are kept apart from SproutDirector.cpp / SproutFilm.cpp (unity builds put them in one translation unit).
#include "SproutChain.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogSproutChain, Log, All);

namespace SproutChainMath
{
	constexpr float Never = 1e9f;
	constexpr float DormantScale = 1e-4f;   // unborn pieces wait at this scale (kept visible so their shaders are ready)
	constexpr float CamHz = 60.f;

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

	struct FPop
	{
		float G = 0.f;
		float Q = 0.f;
		float TiltX = 0.f;
		float TiltY = 0.f;
		bool bSettled = false;
	};

	/** A springy pop out of the ground. G = size factor (0 -> Overshoot -> 1 with bounces), Q = stretch. */
	static FPop PopCurve(float Tau, float Duration, float Overshoot, float Phase, float Decay)
	{
		FPop S;
		if (Tau < 0.f) return S;
		const float D = FMath::Max(0.05f, Duration);
		const float Wob = 2.f * PI * Phase;
		if (Tau < D)
		{
			const float E = Tau / D;
			S.G = Overshoot * EaseOutCubic(E);
			S.Q = 0.18f * (1.f - E) * (1.f - E);         // a little taller first, then opening out
			S.TiltX = 3.f * FMath::Sin(Wob + 3.f * E) * (1.f - E);
			return S;
		}
		const float T2 = Tau - D;
		const float K = FMath::Exp(-Decay * T2);
		S.G = 1.f + (Overshoot - 1.f) * K * FMath::Cos(2.f * PI * 0.6f * T2);
		S.Q = -0.06f * FMath::Exp(-1.3f * Decay * T2) * FMath::Sin(2.f * PI * 0.8f * T2);
		S.TiltX = 3.f * K * FMath::Sin(2.f * PI * 0.5f * T2 + Wob);
		S.TiltY = 2.f * K * FMath::Sin(2.f * PI * 0.4f * T2 + 1.7f * Wob);
		if (K < 0.01f) { S.G = 1.f; S.Q = 0.f; S.TiltX = S.TiltY = 0.f; S.bSettled = true; }
		return S;
	}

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

	static FVector2D CatmullRom(const TArray<FVector2D>& P, float S, FVector2D* OutTangent)
	{
		const int32 N = P.Num();
		const float F = Clamp01(S) * float(N - 1);
		const int32 I = FMath::Clamp(FMath::FloorToInt(F), 0, N - 2);
		const float T = F - float(I);
		const FVector2D P0 = P[FMath::Max(I - 1, 0)], P1 = P[I], P2 = P[I + 1], P3 = P[FMath::Min(I + 2, N - 1)];
		const FVector2D A = 2.f * P1, B = P2 - P0, C = 2.f * P0 - 5.f * P1 + 4.f * P2 - P3, D = -P0 + 3.f * P1 - 3.f * P2 + P3;
		if (OutTangent) *OutTangent = 0.5f * (B + 2.f * C * T + 3.f * D * T * T);
		return 0.5f * (A + B * T + C * T * T + D * T * T * T);
	}
}

namespace SCM = SproutChainMath;

// ====================================================================== actor

ASproutChainDirector::ASproutChainDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;   // after Sequencer has written TimelineSeconds
	bAllowTickBeforeBeginPlay = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);
}

void ASproutChainDirector::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPlanBuilt = false;
}

void ASproutChainDirector::BeginPlay()
{
	Super::BeginPlay();
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutChainDirector::Destroyed()
{
	ClearComponents();
	Super::Destroyed();
}

#if WITH_EDITOR
void ASproutChainDirector::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetPropertyName();
	static const TSet<FName> TimeOnly = {
		GET_MEMBER_NAME_CHECKED(ASproutChainDirector, TimelineSeconds), GET_MEMBER_NAME_CHECKED(ASproutChainDirector, PreviewTime),
		GET_MEMBER_NAME_CHECKED(ASproutChainDirector, bUsePreviewTime) };
	if (!TimeOnly.Contains(Name)) bPlanBuilt = false;
	LastEvaluated = -1.f;
	Evaluate(EffectiveTime());
}
#endif

void ASproutChainDirector::SetTimelineSeconds(float NewSeconds)
{
	TimelineSeconds = NewSeconds;
	Evaluate(EffectiveTime());
}

float ASproutChainDirector::EffectiveTime() const
{
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	return (!bGame && bUsePreviewTime) ? PreviewTime : TimelineSeconds;
}

void ASproutChainDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float T = EffectiveTime();
	if (!bPlanBuilt || !FMath::IsNearlyEqual(T, LastEvaluated, 1e-5f)) Evaluate(T);
}

void ASproutChainDirector::RebuildPlan()
{
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutChainDirector::EvaluateAt(float Seconds)
{
	Evaluate(Seconds);
}

// ====================================================================== plan helpers

UStaticMesh* ASproutChainDirector::PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng, const UStaticMesh* AvoidA, const UStaticMesh* AvoidB) const
{
	TArray<UStaticMesh*> Valid;
	for (UStaticMesh* M : List) if (M && M != AvoidA && M != AvoidB) Valid.Add(M);
	if (Valid.Num() == 0) for (UStaticMesh* M : List) if (M) Valid.Add(M);
	if (Valid.Num() == 0 && HeroMesh) Valid.Add(HeroMesh);
	return Valid.Num() ? Valid[Rng.RandHelper(Valid.Num())] : nullptr;
}

void ASproutChainDirector::InitGeometry(FSproutChainPiece& P, UStaticMesh* Mesh, float SizeCm, float Yaw) const
{
	P.Mesh = Mesh;
	P.Materials.Reset();
	P.Yaw = Yaw;
	P.SizeCm = SizeCm;
	if (!Mesh) return;
	for (const FStaticMaterial& SM : Mesh->GetStaticMaterials()) P.Materials.Add(SM.MaterialInterface);
	const FBox Box = Mesh->GetBoundingBox();
	const FVector C = Box.GetCenter();
	P.LocalCenter = C;
	P.LocalPivot = FVector(C.X, C.Y, Box.Min.Z);
	P.Longest = FMath::Max(1.f, Box.GetSize().GetMax());
	const float Scale = SizeCm / P.Longest;
	const FVector E = Box.GetExtent();
	P.Radius = FMath::Max(E.X, E.Y) * Scale;
	P.Height = 2.f * E.Z * Scale;
}

bool ASproutChainDirector::SpawnFits(const FVector& Foot, float Radius, bool bGrass, float T) const
{
	for (const FSproutChainPiece& Q : Pieces)
	{
		const bool bGround = Q.Role == ESproutChainRole::Hero || Q.Role == ESproutChainRole::Chain;
		const bool bSpawn = Q.Role == ESproutChainRole::Spawn;
		if (!bGround && !bSpawn) continue;
		const float D = FVector::Dist2D(Foot, Q.Foot);
		if (bGround)
		{
			if (D < Radius + 1.05f * Q.Radius) return false;      // chain spots are kept free (also future ones)
			continue;
		}
		if (Q.End <= T) continue;
		const float K = (bGrass && Q.bGrass) ? 0.6f : 1.0f;
		if (D < K * (Radius + Q.Radius)) return false;
	}
	return true;
}

// ====================================================================== plan

void ASproutChainDirector::PlanHero(FRandomStream& Rng)
{
	FSproutChainPiece P;
	P.Role = ESproutChainRole::Hero;
	InitGeometry(P, HeroMesh ? HeroMesh.Get() : PickMesh(ChainMeshes, Rng), HeroSizeCm, Rng.FRandRange(-30.f, 30.f));
	P.Foot = FVector(0.f, 0.f, GroundZ);
	P.Birth = HeroTime;
	P.PopDuration = 2.0f;
	P.Overshoot = 1.06f;
	P.PopDecay = 1.2f;
	P.Phase = Rng.FRand();
	P.JellyAmp = JellyStrength;
	ChainOrder.Add(Pieces.Add(P));
}

void ASproutChainDirector::PlanChain(FRandomStream& Rng)
{
	const float Span = FMath::Max(0.5f, ChainEndTime - ChainStartTime);
	float T = ChainStartTime;
	bool bFirstEmitter = true;
	int32 I = 1;
	while (T <= ChainEndTime && Pieces.Num() < MaxPieces)
	{
		const FSproutChainPiece& Prev = Pieces[ChainOrder.Last()];
		const UStaticMesh* PrevMesh = Prev.Mesh;
		const UStaticMesh* PrevMesh2 = ChainOrder.Num() > 1 ? Pieces[ChainOrder[ChainOrder.Num() - 2]].Mesh : nullptr;
		const float PrevY = Prev.Foot.Y, PrevR = Prev.Radius;

		const float U = SCM::Clamp01((T - ChainStartTime) / Span);
		const float Size = ChainSizeStartCm * FMath::Pow(FMath::Max(1.f, ChainSizeEndCm) / FMath::Max(1.f, ChainSizeStartCm), U) * Rng.FRandRange(0.88f, 1.12f);
		FSproutChainPiece P;
		P.Role = ESproutChainRole::Chain;
		InitGeometry(P, PickMesh(ChainMeshes, Rng, PrevMesh, PrevMesh2), Size, Rng.FRandRange(-180.f, 180.f));
		const float Y = PrevY - ChainSpacing * (PrevR + P.Radius);
		P.Foot = FVector(Rng.FRandRange(-0.3f, 0.3f) * P.Radius, Y, GroundZ);
		P.Birth = T;
		P.PopDuration = FMath::Lerp(1.5f, 2.1f, U);
		P.Overshoot = 1.05f;
		P.PopDecay = 1.4f;
		P.Phase = Rng.FRand();
		P.JellyAmp = 0.07f;
		if (T >= SporeStartTime && T <= SporeEndTime && (bFirstEmitter || Rng.FRand() < SporeChance))
		{
			bFirstEmitter = false;
			P.Puffs.Add(T + 1.7f);
			if (Rng.FRand() < 0.45f && T + 3.6f < SporeEndTime) P.Puffs.Add(T + 3.6f);
			++EmitterCount;
		}
		ChainOrder.Add(Pieces.Add(P));
		T += FMath::Lerp(ChainIntervalStart, ChainIntervalEnd, U) * Rng.FRandRange(0.85f, 1.15f);
		++I;
	}
}

void ASproutChainDirector::PlanSpores(FRandomStream& Rng)
{
	const int32 Cap = FMath::Max(0, MaxPieces - 330);    // keep room for the wave and its spray
	for (int32 Idx = 0; Idx < Pieces.Num(); ++Idx)
	{
		// Copy what is needed: Pieces grows inside this loop.
		const FSproutChainPiece E = Pieces[Idx];
		if (E.Puffs.Num() == 0 || !E.Mesh) continue;
		for (const float Tp : E.Puffs)
		{
			// Light things that float up into the sky like feathers.
			const int32 NF = E.Generation == 0 ? FloatsPerPuff : FloatsPerPuff / 2;
			for (int32 f = 0; f < NF && Pieces.Num() + 1 < Cap; ++f)
			{
				FSproutChainPiece F;
				F.Role = ESproutChainRole::Float;
				InitGeometry(F, PickMesh(FloatMeshes.Num() ? FloatMeshes : SporeMeshes, Rng), FMath::Clamp(E.SizeCm * Rng.FRandRange(0.2f, 0.32f), 12.f, 140.f), Rng.FRandRange(-180.f, 180.f));
				const float Az = FMath::DegreesToRadians(Rng.FRandRange(-180.f, 180.f));
				const FVector2D Dir(FMath::Cos(Az), FMath::Sin(Az));
				F.Birth = Tp + 0.1f + 0.25f * f + Rng.FRandRange(0.f, 0.3f);
				F.Launch = E.Foot + FVector(Dir.X, Dir.Y, 0.f) * (0.2f * E.Radius) + FVector(0, 0, 0.9f * E.Height);
				F.Foot = F.Launch;
				const float Dh = E.SizeCm * Rng.FRandRange(0.5f, 1.2f);
				F.Velocity = FVector(Dir.X * Dh, Dir.Y * Dh, FMath::Max(25.f, E.SizeCm * FloatRiseSpeed * Rng.FRandRange(0.7f, 1.3f)));
				F.Gravity = E.SizeCm * Rng.FRandRange(0.3f, 0.6f);                 // the first burst upward (cm)
				F.Sway = FVector2D(-Dir.Y, Dir.X) * (E.SizeCm * Rng.FRandRange(0.15f, 0.3f));
				F.SpinRate = Rng.FRandRange(0.12f, 0.25f);                            // swing frequency (Hz)
				F.Phase = Rng.FRand();
				Pieces.Add(F);
				++FloatCount;
			}
			const int32 K = E.Generation == 0 ? SporesPerPuff + Rng.RandRange(-3, 3) : FMath::Max(3, SporesPerPuff / 2 + Rng.RandRange(-2, 1));
			for (int32 k = 0; k < K; ++k)
			{
				if (Pieces.Num() + 2 > Cap) return;
				const float Launch = Tp + 0.09f * k + Rng.FRandRange(0.f, 0.2f);
				if (Launch > SporeEndTime + 1.5f) break;

				// Direction: along the line seen from the side (mostly left, where the chain goes; some right; a few behind),
				// never toward the camera, so the side view stays clean.
				const float W = Rng.FRand();
				float Az;
				if (W < 0.55f)      Az = -90.f + Rng.FRandRange(-35.f, 35.f);
				else if (W < 0.8f)  Az = 90.f + Rng.FRandRange(-30.f, 30.f);
				else                Az = Rng.FRandRange(-60.f, 60.f) * 0.5f;
				const float AzR = FMath::DegreesToRadians(Az);
				const FVector2D Dir(FMath::Cos(AzR), FMath::Sin(AzR));
				float Range = E.SizeCm * Rng.FRandRange(0.9f, FMath::Max(1.f, SporeRange)) * (E.Generation > 0 ? 0.7f : 1.f);
				if (Dir.X < 0.f) Range *= 0.45f;                                    // toward the camera: not far

				FSproutChainPiece S;
				S.Role = ESproutChainRole::Spore;
				InitGeometry(S, PickMesh(SporeMeshes, Rng), FMath::Clamp(E.SizeCm * Rng.FRandRange(0.09f, 0.15f), 7.f, 90.f), Rng.FRandRange(-180.f, 180.f));
				const FVector From = E.Foot + FVector(Dir.X, Dir.Y, 0.f) * (0.3f * E.Radius) + FVector(0, 0, 0.85f * E.Height);
				const float LandZ = GroundZ + 0.5f * S.Height;
				const float H0 = FMath::Max(1.f, From.Z - LandZ);
				const float Theta = FMath::DegreesToRadians(Rng.FRandRange(38.f, 62.f));
				const float G = 110.f;                                              // light: drifts down slowly like a petal
				const float C = FMath::Cos(Theta);
				const float V = FMath::Sqrt(G * Range * Range / (2.f * C * C * (H0 + Range * FMath::Tan(Theta))));
				const float Flight = Range / FMath::Max(1.f, V * C);
				S.Launch = From;
				S.Foot = From;
				S.Velocity = FVector(Dir.X * V * C, Dir.Y * V * C, V * FMath::Sin(Theta));
				S.Gravity = G;
				S.Birth = Launch;
				S.Land = Launch + Flight;
				S.LandPos = FVector(From.X + Dir.X * Range, From.Y + Dir.Y * Range, LandZ);
				S.Sway = FVector2D(-Dir.Y, Dir.X) * (0.12f * Range) * (Rng.FRand() < 0.5f ? -1.f : 1.f);
				S.SpinAxis = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f)).GetSafeNormal(1e-3f, FVector::UpVector);
				S.SpinRate = Rng.FRandRange(30.f, 90.f);
				S.Phase = Rng.FRand();

				// What grows where it lands.
				FSproutChainPiece N;
				N.Role = ESproutChainRole::Spawn;
				N.bGrass = GrassMeshes.Num() > 0 && Rng.FRand() < GrassShare;
				const float NSize = N.bGrass ? FMath::Max(14.f, E.SizeCm * Rng.FRandRange(0.3f, 0.5f)) : FMath::Max(20.f, E.SizeCm * Rng.FRandRange(0.35f, 0.6f));
				InitGeometry(N, PickMesh(N.bGrass ? GrassMeshes : SpawnMeshes, Rng), NSize, Rng.FRandRange(-180.f, 180.f));
				N.Foot = FVector(S.LandPos.X, S.LandPos.Y, GroundZ);
				N.Birth = S.Land + Rng.FRandRange(0.3f, 0.9f);
				const bool bFits = N.Mesh && N.Birth < TotalDuration - 0.2f && SpawnFits(N.Foot, N.Radius, N.bGrass, N.Birth);
				if (bFits)
				{
					S.End = N.Birth + 0.1f;         // the spore melts into the ground while the new one grows
					S.EndSeconds = 0.9f;
					N.PopDuration = N.bGrass ? 1.6f : 1.3f;
					N.Overshoot = N.bGrass ? 1.03f : 1.05f;
					N.PopDecay = 1.5f;
					N.Phase = Rng.FRand();
					N.JellyAmp = N.bGrass ? 0.04f : 0.06f;
					N.Generation = E.Generation + 1;
					if (!N.bGrass && NSize >= 40.f && N.Birth + 1.8f < SporeEndTime && E.Generation < 1 && Rng.FRand() < SecondSporeChance)
					{
						N.Puffs.Add(N.Birth + 1.8f);
						++EmitterCount;
					}
				}
				else
				{
					S.End = S.Land + Rng.FRandRange(0.8f, 1.6f);
					S.EndSeconds = 0.9f;
				}
				Pieces.Add(S);
				++SporeCount;
				if (bFits)
				{
					Pieces.Add(N);
					++SpawnCount;
				}
			}
		}
	}
}

// ---------------------------------------------------------------------- the surge (the wave at the end)

float ASproutChainDirector::SurgeBaseAt(float T) const
{
	const float L = FMath::Max(0.5f, TotalDuration - WaveStartTime);
	const float U = SCM::Clamp01((T - WaveStartTime) / L);
	return SurgeBaseCm * FMath::Lerp(1.f, FMath::Max(1.f, SurgeSizeGrowth), U);
}

float ASproutChainDirector::SurgePaceYAt(float T) const
{
	// Speed = SurgeSpeed * base size, and the base size grows linearly: integrate in closed form.
	const float L = FMath::Max(0.5f, TotalDuration - WaveStartTime);
	const float Tau = FMath::Clamp(T - WaveStartTime, 0.f, L + 1.f);
	const float G = FMath::Max(1.f, SurgeSizeGrowth) - 1.f;
	return SurgeStartY - SurgeSpeed * SurgeBaseCm * (Tau + 0.5f * G * Tau * Tau / L);
}

float ASproutChainDirector::SurgeFrontYAt(float T) const
{
	if (SurgeFront.Num() == 0 || T <= WaveStartTime) return SurgePaceYAt(T);
	const float F = (T - WaveStartTime) * SCM::CamHz;
	const int32 I = FMath::Clamp(FMath::FloorToInt(F), 0, SurgeFront.Num() - 1);
	const int32 J = FMath::Min(I + 1, SurgeFront.Num() - 1);
	return FMath::Lerp(SurgeFront[I], SurgeFront[J], FMath::Clamp(F - I, 0.f, 1.f));
}

bool ASproutChainDirector::SimPose(const FSproutChainPiece& P, float T, FVector& OutMid, FQuat& OutRot, float& OutQ) const
{
	const int32 N = P.SimPos.Num();
	if (N == 0 || T < P.SimStart) return false;
	const float F = (T - P.SimStart) * SCM::CamHz;
	const int32 I = FMath::Clamp(FMath::FloorToInt(F), 0, N - 1);
	const int32 J = FMath::Min(I + 1, N - 1);
	const float U = FMath::Clamp(F - I, 0.f, 1.f);
	OutMid = FMath::Lerp(P.SimPos[I], P.SimPos[J], U);
	OutRot = FQuat::Slerp(P.SimRot[I], P.SimRot[J], U);
	OutQ = FMath::Lerp(P.SimQ[I], P.SimQ[J], U);
	return true;
}

namespace SproutChainSim
{
	struct FBody
	{
		int32 Piece = INDEX_NONE;
		FVector Pos = FVector::ZeroVector;     // the middle
		FVector Vel = FVector::ZeroVector;
		FVector W = FVector::ZeroVector;       // spin (rad/s)
		FQuat Rot = FQuat::Identity;
		float R = 10.f;
		float InvMass = 0.f;
		float Active = 0.f;                    // pinned (popping out of the ground) until this time
		float NextKick = 1e9f;
		float ImpactT = -10.f;
		float ImpactA = 0.f;
		bool bAwake = false;
	};
}

void ASproutChainDirector::PlanWave(FRandomStream& Rng)
{
	using SproutChainSim::FBody;
	const FSproutChainPiece& Front = Pieces[ChainOrder.Last()];
	SurgeBaseCm = FMath::Max(50.f, Front.SizeCm);
	SurgeStartY = Front.Foot.Y - 0.4f * Front.SizeCm;
	SurgeFront.Reset();

	auto BodyRadius = [](const FSproutChainPiece& P)
	{
		const float Base = P.SizeCm / P.Longest;
		const FVector E = P.Mesh ? P.Mesh->GetBoundingBox().GetExtent() * Base : FVector(P.SizeCm * 0.5f);
		return FMath::Max(5.f, (E.X + E.Y + E.Z) / 3.f);
	};
	auto MidOf = [](const FSproutChainPiece& P)
	{
		return P.Foot + FVector(0.f, 0.f, (P.LocalCenter.Z - P.LocalPivot.Z) * P.SizeCm / P.Longest);
	};

	TArray<FBody> Bodies;
	// What already stands near the front (and anything in the way ahead) takes part: the ones near the front get going
	// first, the ones further ahead only when something bumps into them.
	for (int32 Idx = 0; Idx < Pieces.Num(); ++Idx)
	{
		FSproutChainPiece& P = Pieces[Idx];
		const bool bGround = P.Role == ESproutChainRole::Chain || P.Role == ESproutChainRole::Spawn || P.Role == ESproutChainRole::Hero;
		if (!bGround || !P.Mesh || P.Birth > WaveStartTime - 0.3f || P.End < 1e8f) continue;
		const float Back = (P.Foot.Y - SurgeStartY) / SurgeBaseCm;
		if (Back > SurgeJoinBack || P.Foot.X < -1.5f * SurgeBaseCm || P.Foot.X > 3.5f * SurgeBaseCm) continue;
		FBody B;
		B.Piece = Idx;
		B.R = BodyRadius(P);
		B.Pos = MidOf(P);
		B.InvMass = 1.f / FMath::Max(1.f, B.R * B.R * B.R);
		B.Active = WaveStartTime;
		B.bAwake = Back >= -0.5f;
		B.NextKick = B.bAwake ? WaveStartTime + 0.35f * FMath::Max(0.f, Back) + Rng.FRandRange(0.f, 0.8f) : 1e9f;
		P.SimStart = WaveStartTime;
		Bodies.Add(B);
	}

	// New objects of random (small) sizes, sprouting with a pop just behind the front, through to the end.
	TArray<TObjectPtr<UStaticMesh>> Meshes = WaveMeshes;
	if (Meshes.Num() == 0) Meshes = ChainMeshes;
	TArray<float> Births;
	const float Span = FMath::Max(0.5f, TotalDuration - 0.6f - WaveStartTime);
	for (int32 K = 0; K < SurgeCount; ++K) Births.Add(WaveStartTime + Span * FMath::Pow((K + Rng.FRand()) / float(SurgeCount), 0.9f));
	int32 NextBirth = 0;

	const float Dt = 1.f / 120.f;
	const float Restitution = 0.25f;
	TArray<int32> Order;
	for (float T = WaveStartTime; T <= TotalDuration + 0.05f; T += Dt)
	{
		const float BaseNow = SurgeBaseAt(T);
		const float G = 480.f * FMath::Sqrt(FMath::Max(100.f, BaseNow) / 450.f);
		const float Pace = SurgePaceYAt(T);

		// 1. New ones pop out of the ground where there is room.
		while (NextBirth < Births.Num() && Births[NextBirth] <= T && Pieces.Num() < MaxPieces)
		{
			++NextBirth;
			FSproutChainPiece P;
			P.Role = ESproutChainRole::Wave;
			InitGeometry(P, PickMesh(Meshes, Rng), BaseNow * FMath::Lerp(0.3f, 0.95f, FMath::Pow(Rng.FRand(), 1.6f)), Rng.FRandRange(-180.f, 180.f));
			if (!P.Mesh) continue;
			const float R = BodyRadius(P);
			bool bFound = false;
			for (int32 Try = 0; Try < 14 && !bFound; ++Try)
			{
				P.Foot = FVector(Rng.FRandRange(0.1f, 0.9f) * BaseNow, Pace + Rng.FRandRange(0.3f, 3.5f) * BaseNow, GroundZ);
				const FVector Mid = MidOf(P);
				bFound = true;
				for (const FBody& O : Bodies) if (FVector::Dist(O.Pos, Mid) < O.R + R + 4.f) { bFound = false; break; }
			}
			if (!bFound) continue;
			P.Birth = T;
			P.PopDuration = 1.1f;
			P.Overshoot = 1.04f;
			P.PopDecay = 1.6f;
			P.Phase = Rng.FRand();
			P.JellyAmp = 0.04f;
			P.SimStart = T;
			FBody B;
			B.Piece = Pieces.Add(P);
			B.R = R;
			B.Pos = MidOf(Pieces[B.Piece]);
			B.InvMass = 1.f / FMath::Max(1.f, R * R * R);
			B.Active = T + 0.9f;
			B.bAwake = true;
			B.NextKick = T + Rng.FRandRange(1.1f, 1.6f);
			Bodies.Add(B);
			++WaveCount;
		}

		// 2. Move: a springy hop to the left whenever it is back on the ground; the ones behind the front jump
		//    harder and higher (they come over the others, like a wave rolling forward).
		for (FBody& B : Bodies)
		{
			if (T < B.Active) continue;
			const bool bOnGround = B.Pos.Z - B.R <= GroundZ + 1.f && FMath::Abs(B.Vel.Z) < 60.f;
			if (B.bAwake && bOnGround && T >= B.NextKick)
			{
				const float Behind = FMath::Clamp((B.Pos.Y - Pace) / (3.f * BaseNow), -1.f, 1.f);
				const float Size = 2.f * B.R;
				const float H = FMath::Max(20.f, (Size * SurgeHopHeight * Rng.FRandRange(0.6f, 1.4f) + 0.4f * BaseNow * Rng.FRand()) * (1.f + 2.2f * FMath::Max(0.f, Behind)));
				const float Vz = FMath::Sqrt(2.f * G * H);
				const float Flight = 2.f * Vz / G;
				const float Vy = SurgeSpeed * BaseNow * FMath::Max(0.25f, 1.f + 1.1f * Behind) * Rng.FRandRange(0.8f, 1.25f);
				B.Vel = FVector(Rng.FRandRange(-0.12f, 0.12f) * Vy, -Vy, Vz);
				B.W += FVector(-Vy / B.R, 0.f, 0.f) * Rng.FRandRange(0.3f, 0.8f) + FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f)) * 0.4f;
				B.NextKick = T + Flight + Rng.FRandRange(0.3f, 0.8f);
			}
			B.Vel.Z -= G * Dt;
			// Keep the surge a band (not spilling toward the camera or far away).
			const float Xc = FMath::Clamp(B.Pos.X, 0.f, 1.0f * BaseNow);
			B.Vel.X += (Xc - B.Pos.X) * 6.f * Dt;
			B.Pos += B.Vel * Dt;
			if (B.Pos.Z - B.R < GroundZ)
			{
				B.Pos.Z = GroundZ + B.R;
				if (B.Vel.Z < -80.f) { B.ImpactT = T; B.ImpactA = FMath::Clamp(-B.Vel.Z / 6000.f, 0.02f, 0.1f); }
				B.Vel.Z = B.Vel.Z < -150.f ? -B.Vel.Z * 0.35f : 0.f;
				B.Vel.X *= FMath::Exp(-2.5f * Dt);
				B.Vel.Y *= FMath::Exp(-2.5f * Dt);
				const FVector Roll = FVector::CrossProduct(FVector::UpVector, B.Vel) / B.R;   // rolling on the ground
				B.W = FMath::Lerp(B.W, Roll, 1.f - FMath::Exp(-4.f * Dt));
			}
			const float Ang = B.W.Size() * Dt;
			if (Ang > 1e-6f) B.Rot = (FQuat(B.W / B.W.Size(), Ang) * B.Rot).GetNormalized();
		}

		// 3. Collisions (sorted along Y, so only neighbours are compared): never inside each other, bounce off.
		Order.SetNum(Bodies.Num());
		for (int32 I = 0; I < Bodies.Num(); ++I) Order[I] = I;
		Order.Sort([&](int32 A, int32 B) { return Bodies[A].Pos.Y < Bodies[B].Pos.Y; });
		float MaxR = 0.f;
		for (const FBody& B : Bodies) MaxR = FMath::Max(MaxR, B.R);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 A = 0; A < Order.Num(); ++A)
			{
				FBody& Bi = Bodies[Order[A]];
				for (int32 C = A + 1; C < Order.Num(); ++C)
				{
					FBody& Bj = Bodies[Order[C]];
					if (Bj.Pos.Y - Bi.Pos.Y > Bi.R + MaxR) break;
					const FVector Dv = Bj.Pos - Bi.Pos;
					const float Dist = Dv.Size();
					const float Min = Bi.R + Bj.R;
					if (Dist >= Min || Dist < 1e-3f) continue;
					const float Wi = T < Bi.Active ? 0.f : Bi.InvMass;
					const float Wj = T < Bj.Active ? 0.f : Bj.InvMass;
					if (Wi + Wj <= 0.f) continue;
					const FVector N = Dv / Dist;
					const float Push = (Min - Dist) / (Wi + Wj);
					Bi.Pos -= N * Push * Wi;
					Bj.Pos += N * Push * Wj;
					const float Vn = FVector::DotProduct(Bj.Vel - Bi.Vel, N);
					if (Vn < 0.f)
					{
						const float J = -(1.f + Restitution) * Vn / (Wi + Wj);
						Bi.Vel -= N * J * Wi;
						Bj.Vel += N * J * Wj;
						// a little tumble from the glancing part of the hit
						const FVector Tang = (Bj.Vel - Bi.Vel) - N * FVector::DotProduct(Bj.Vel - Bi.Vel, N);
						Bi.W += FVector::CrossProduct(N, Tang) * (0.3f / Bi.R) * (Wi > 0.f ? 1.f : 0.f);
						Bj.W -= FVector::CrossProduct(N, Tang) * (0.3f / Bj.R) * (Wj > 0.f ? 1.f : 0.f);
					}
					// Something resting ahead gets knocked into the surge.
					if (Bi.bAwake != Bj.bAwake)
					{
						FBody& Sleeper = Bi.bAwake ? Bj : Bi;
						Sleeper.bAwake = true;
						Sleeper.NextKick = T + 0.6f;
					}
				}
			}
			for (FBody& B : Bodies) if (B.Pos.Z - B.R < GroundZ) B.Pos.Z = GroundZ + B.R;
		}

		// 4. Record 60 times a second (every other step), and where the front of the surge is.
		const int32 Step = FMath::RoundToInt((T - WaveStartTime) / Dt);
		if (Step % 2 == 0)
		{
			for (const FBody& B : Bodies)
			{
				FSproutChainPiece& P = Pieces[B.Piece];
				if (P.SimPos.Num() == 0) P.SimStart = T;
				const float S = T - B.ImpactT;
				float Q = S < 2.5f ? -B.ImpactA * FMath::Exp(-3.5f * S) * FMath::Cos(2.f * PI * 1.2f * S) : 0.f;
				if (B.Pos.Z - B.R > GroundZ + 2.f) Q += FMath::Clamp(B.Vel.Z / 8000.f, -0.04f, 0.06f);   // stretched in the air
				P.SimPos.Add(B.Pos);
				P.SimRot.Add(B.Rot);
				P.SimQ.Add(Q);
			}
			int32 Seen = 0;
			float FrontY = Pace;
			for (int32 Id : Order)
			{
				const FBody& B = Bodies[Id];
				if (!B.bAwake || T < B.Active) continue;
				FrontY = B.Pos.Y;
				if (++Seen >= 8) break;
			}
			SurgeFront.Add(FrontY);
		}
	}
	// The front only ever moves forward (to the left), smoothly.
	for (int32 I = 1; I < SurgeFront.Num(); ++I) SurgeFront[I] = FMath::Min(SurgeFront[I], SurgeFront[I - 1]);
}

void ASproutChainDirector::BuildPlan()
{
	ClearComponents();
	Pieces.Reset();
	ChainOrder.Reset();
	SporeCount = SpawnCount = EmitterCount = WaveCount = FloatCount = 0;
	FRandomStream Rng(RandomSeed);
	PlanHero(Rng);
	PlanChain(Rng);
	PlanSpores(Rng);
	PlanWave(Rng);

	PlanCamera();
	CreateComponents();
	bPlanBuilt = true;
	UE_LOG(LogSproutChain, Log, TEXT("SPROUT v3 plan: %d pieces (chain %d, emitters %d, spores %d, spawns %d, floats %d, wave %d)"),
		Pieces.Num(), ChainOrder.Num() - 1, EmitterCount, SporeCount, SpawnCount, FloatCount, WaveCount);
}

// ====================================================================== camera

void ASproutChainDirector::RawCamera(float T, FVector& Target, float& Dist, float& Pitch) const
{
	// What the camera follows: the newest object of the chain (eased from one to the next).
	// Out: Target = its foot, Dist = its size, Pitch = 0 for the first object (centred), 1 for the chain (lead room).
	const int32 N = ChainOrder.Num();
	auto KeyTime = [&](int32 K) { return K == 0 ? ChainStartTime - 0.35f : Pieces[ChainOrder[K]].Birth - 0.5f; };
	int32 K = 0;
	while (K + 1 < N && KeyTime(K + 1) <= T) ++K;
	const FSproutChainPiece& A = Pieces[ChainOrder[K]];
	Target = A.Foot;
	Dist = K == 0 ? A.Height : A.SizeCm;
	Pitch = K == 0 ? 0.f : 1.f;
	if (K + 1 < N)
	{
		const FSproutChainPiece& B = Pieces[ChainOrder[K + 1]];
		const float U = SCM::Smooth(KeyTime(K), KeyTime(K + 1), T);
		Target = FMath::Lerp(Target, B.Foot, U);
		Dist = FMath::Lerp(Dist, B.SizeCm, U);
		Pitch = FMath::Lerp(Pitch, 1.f, U);
	}
}

void ASproutChainDirector::PlanCamera()
{
	const int32 Num = FMath::CeilToInt(TotalDuration * SCM::CamHz) + 1;
	TArray<FVector> Tg;
	TArray<float> Ds, Ps;
	Tg.SetNum(Num);
	Ds.SetNum(Num);
	Ps.SetNum(Num);
	// The distance changes in steps: it holds while each new object comes out bigger than the last (so the growth
	// is visible), and only when the newest one would get too big for the frame does it pull back, well past it.
	float Held = CameraHeroDistance;
	for (int32 I = 0; I < Num; ++I)
	{
		const float T = I / SCM::CamHz;
		FVector Front;
		float Size = 0.f, Lead = 0.f;
		RawCamera(T, Front, Size, Lead);
		const float Need = FMath::Lerp(CameraHeroDistance, FMath::Max(CameraHeroDistance, CameraDistancePerSize * Size), Lead);
		if (Need > Held) Held = Need * 1.3f;
		const float W = 2.f * CameraTanHalfWidth * Held;
		FVector Target(Front.X, Front.Y + Lead * (0.5f - CameraFrontAt) * W, GroundZ + 0.5f * Size);
		float Dist = Held;
		float Pitch = CameraPitch;

		// The surge: follow its front, far enough back to see the bouncing mass behind it.
		const float Wt = SCM::Smoother((T - WaveStartTime) / 4.5f);
		if (Wt > 0.f)
		{
			const float B = SurgeBaseAt(T);
			const FVector WT(0.7f * B, SurgeFrontYAt(T) + 1.3f * B, GroundZ + 0.6f * B);
			Target = FMath::Lerp(Target, WT, Wt);
			Dist = FMath::Lerp(Dist, 3.1f * B, Wt);
			Pitch = FMath::Lerp(CameraPitch, -6.f, Wt);
		}
		Tg[I] = Target;
		Ds[I] = Dist;
		Ps[I] = Pitch;
	}
	for (int32 I = 1; I < Num; ++I) Ds[I] = FMath::Max(Ds[I], Ds[I - 1]);     // never moves in closer

	// Two box passes (close to a Gaussian): smooth, slightly anticipating motion. The distance steps ease over ~1.5 s.
	auto Blur = [&](auto& Arr, float Seconds)
	{
		using TElem = typename TDecay<decltype(Arr[0])>::Type;
		const int32 Half = FMath::Max(1, FMath::RoundToInt(Seconds * SCM::CamHz));
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			TArray<TElem> Out;
			Out.SetNum(Num);
			for (int32 I = 0; I < Num; ++I)
			{
				TElem Sum = TElem(0);
				int32 Cnt = 0;
				for (int32 J = FMath::Max(0, I - Half); J <= FMath::Min(Num - 1, I + Half); ++J) { Sum += Arr[J]; ++Cnt; }
				Out[I] = Sum / float(Cnt);
			}
			Arr = MoveTemp(Out);
		}
	};
	Blur(Tg, CameraSmoothSeconds);
	Blur(Ds, 2.0f);
	Blur(Ps, CameraSmoothSeconds);
	// Hold still on the first object until the chain starts.
	const int32 Hold = FMath::Clamp(FMath::RoundToInt((ChainStartTime - 0.35f) * SCM::CamHz), 0, Num - 1);
	for (int32 I = 0; I < Hold; ++I) { Tg[I] = Tg[Hold]; Ds[I] = Ds[Hold]; Ps[I] = Ps[Hold]; }
	CamTarget = MoveTemp(Tg);
	CamDist = MoveTemp(Ds);
	CamPitch = MoveTemp(Ps);
}

void ASproutChainDirector::GetCameraPoseAt(float Seconds, int32 Angle, FVector& OutLocation, FRotator& OutRotation)
{
	if (!bPlanBuilt) BuildPlan();
	OutLocation = FVector::ZeroVector;
	OutRotation = FRotator::ZeroRotator;
	if (CamTarget.Num() == 0) return;
	const float F = FMath::Clamp(Seconds, 0.f, TotalDuration) * SCM::CamHz;
	const int32 I = FMath::Clamp(FMath::FloorToInt(F), 0, CamTarget.Num() - 1);
	const int32 J = FMath::Min(I + 1, CamTarget.Num() - 1);
	const float U = F - float(I);
	const FVector Tg = FMath::Lerp(CamTarget[I], CamTarget[J], U);
	const float D = FMath::Lerp(CamDist[I], CamDist[J], U);
	const float P = FMath::Lerp(CamPitch[I], CamPitch[J], U);
	const float Wv = SCM::Smooth(WaveStartTime, WaveStartTime + 4.5f, Seconds);   // the surge
	// The same framing (what is in the middle, how far) seen from four directions.
	FVector Aim = Tg;
	float Dist = D;
	switch (Angle)
	{
	case 1:   // from above: the chain runs up the (tall) frame, the feathers rise toward the lens; tilts for the surge
		OutRotation = FRotator(FMath::Lerp(-82.f, -55.f, Wv), -90.f, 0.f);
		Aim.Z = GroundZ + 0.3f * (Tg.Z - GroundZ);
		Dist = FMath::Lerp(0.8f, 1.15f, SCM::Smooth(2.4f, 4.5f, Seconds)) * D;
		break;
	case 2:   // high diagonal, from the front right; lower for the surge
		OutRotation = FRotator(FMath::Lerp(-32.f, -20.f, Wv), 30.f, 0.f);
		Dist = 1.1f * D;
		break;
	case 3:   // low, close to the ground, looking up into the sky
		OutRotation = FRotator(12.f, 15.f, 0.f);
		Aim.Z = Tg.Z + 0.25f * (Tg.Z - GroundZ);
		Dist = FMath::Lerp(0.72f, 1.05f, Wv) * D;
		break;
	default:  // from the side, following the chain to the left
		OutRotation = FRotator(P, 0.f, 0.f);
		break;
	}
	OutLocation = Aim - OutRotation.Vector() * Dist;
	OutLocation.Z = FMath::Max(OutLocation.Z, GroundZ + 8.f);
}

// ====================================================================== components

static UStaticMeshComponent* SproutChainMakeMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Mats)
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

void ASproutChainDirector::ClearComponents()
{
	auto Kill = [](UActorComponent* C) { if (IsValid(C)) C->DestroyComponent(); };
	for (UStaticMeshComponent* C : PieceComps) Kill(C);
	PieceComps.Reset();
	PieceMids.Reset();
	Kill(FloorComp); FloorComp = nullptr;
	Kill(VoidComp); VoidComp = nullptr;
}

void ASproutChainDirector::CreateComponents()
{
	PieceComps.Reset();
	PieceMids.Reset();
	float MinY = 0.f, MaxY = 0.f;
	for (FSproutChainPiece& P : Pieces)
	{
		P.Mids.Reset();
		MinY = FMath::Min(MinY, P.Foot.Y);
		MaxY = FMath::Max(MaxY, P.Foot.Y);
		UStaticMeshComponent* C = SproutChainMakeMesh(this, Root, P.Mesh, P.Materials);
		P.Comp = PieceComps.Add(C);
		C->SetCastShadow(bCastShadows);
		if (P.Role == ESproutChainRole::Spore || P.Role == ESproutChainRole::Spray || P.Role == ESproutChainRole::Float)
		{
			C->SetCastShadow(bCastShadows && P.SizeCm > 25.f);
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
			M->SetScalarParameterValue(TEXT("BloomOpen"), bBudBloom ? 0.f : 1.f);
			M->SetScalarParameterValue(TEXT("BloomCurl"), BudCurl);
			C->SetMaterial(S, M);
			P.Mids.Add(PieceMids.Add(M));
		}
	}

	// Ground and the white void around everything (the whole run to the left is covered).
	const float MidY = 0.5f * (MinY + MaxY);
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		FloorComp = SproutChainMakeMesh(this, Root, Plane, { FloorMaterial.Get() });
		if (FloorMaterial)
		{
			UMaterialInstanceDynamic* FM = UMaterialInstanceDynamic::Create(FloorMaterial, this);
			FM->SetVectorParameterValue(TEXT("Color"), FloorColor);
			FloorComp->SetMaterial(0, FM);
		}
		FloorComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(0.f, MidY, GroundZ), FVector(3000.f, 3000.f, 1.f)));
		FloorComp->SetVisibility(true);
		FloorComp->SetCastShadow(false);
	}
	if (VoidMaterial)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			VoidComp = SproutChainMakeMesh(this, Root, Sphere, { VoidMaterial.Get() });
			VoidComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(0.f, MidY, 0.f), FVector(-4000.f, 4000.f, 4000.f)));
			VoidComp->SetCastShadow(false);
			VoidComp->SetVisibility(true);
		}
	}
}

// ====================================================================== evaluation

void ASproutChainDirector::Evaluate(float T)
{
	if (!bPlanBuilt) BuildPlan();
	T = FMath::Clamp(T, 0.f, TotalDuration);
	LastEvaluated = T;
	for (const FSproutChainPiece& P : Pieces)
	{
		UStaticMeshComponent* C = PieceComps.IsValidIndex(P.Comp) ? PieceComps[P.Comp].Get() : nullptr;
		if (!IsValid(C)) { bPlanBuilt = false; continue; }
		FTransform X;
		float JT = -1.f, JA = 0.f;
		const bool bShow = PiecePose(P, T, X, JT, JA);
		if (!bShow && P.Mesh && T < P.Birth)
		{
			// Not born yet: drawn at a sub-pixel size instead of hidden, so the renderer has its shaders ready.
			C->SetWorldTransform(FTransform(FQuat::Identity, P.Foot, FVector(SCM::DormantScale)));
			if (!C->IsVisible()) C->SetVisibility(true);
			continue;
		}
		if (bShow)
		{
			C->SetWorldTransform(X);
			// The bud: curled inward while it comes out, then unfurls like a flower.
			const float D0 = P.Birth + 0.3f * P.PopDuration;
			const float BO = bBudBloom ? SCM::Smooth(D0, D0 + BudOpenSeconds, T) : 1.f;
			for (int32 M : P.Mids)
			{
				if (UMaterialInstanceDynamic* Mid = PieceMids.IsValidIndex(M) ? PieceMids[M].Get() : nullptr)
				{
					Mid->SetScalarParameterValue(TEXT("JellyTime"), JT);
					Mid->SetScalarParameterValue(TEXT("JellyAmp"), JA);
					Mid->SetScalarParameterValue(TEXT("BloomOpen"), BO);
				}
			}
		}
		if (C->IsVisible() != bShow) C->SetVisibility(bShow);
	}
}

bool ASproutChainDirector::PiecePose(const FSproutChainPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const
{
	OutJellyTime = -1.f;
	OutJellyAmp = 0.f;
	if (!P.Mesh || T < P.Birth) return false;
	float Fade = 1.f;
	if (T >= P.End)
	{
		Fade = 1.f - (T - P.End) / FMath::Max(0.05f, P.EndSeconds);
		if (Fade <= 0.f) return false;
	}
	const float Base = P.SizeCm / P.Longest;
	const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(P.Yaw));

	if (P.Role == ESproutChainRole::Spore || P.Role == ESproutChainRole::Spray)
	{
		FVector At;
		FQuat Rot;
		FVector Mul(1.f);
		if (T < P.Land)
		{
			const float Tau = T - P.Birth;
			const float Flight = FMath::Max(0.05f, P.Land - P.Birth);
			const float E = Tau / Flight;
			At = P.Launch + P.Velocity * Tau + FVector(0, 0, -0.5f * P.Gravity * Tau * Tau);
			const float Sw = FMath::Sin(PI * E) * FMath::Sin(2.f * PI * (0.45f * Tau + P.Phase));
			At += FVector(P.Sway.X, P.Sway.Y, 0.f) * Sw;
			Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinRate * Tau)) * Yaw;
			Mul = FVector(SCM::EaseOutCubic(Tau / 0.5f));
		}
		else
		{
			const float S = T - P.Land;
			At = P.LandPos;
			Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinRate * (P.Land - P.Birth))) * Yaw;
			Mul = SCM::Squash(1.f, -0.08f * FMath::Exp(-3.f * S) * FMath::Cos(2.f * PI * 1.f * S));
		}
		Mul *= Fade;
		const FVector Scale = Base * Mul;
		if (Scale.GetMin() < 1e-4f) return false;
		Out = SCM::ComposeAt(P.LocalCenter, At, Rot, Scale);
		return true;
	}

	if (P.Role == ESproutChainRole::Float)
	{
		// Out of the top with a little burst, then rising slowly and swinging side to side like a feather.
		const float Tau = T - P.Birth;
		const float E = 1.f - FMath::Exp(-0.6f * Tau);
		const float Swing = 2.f * PI * (P.SpinRate * Tau + P.Phase);
		FVector At = P.Launch + FVector(P.Velocity.X * E, P.Velocity.Y * E, P.Gravity * (1.f - FMath::Exp(-1.f * Tau)) + P.Velocity.Z * Tau);
		At += FVector(P.Sway.X, P.Sway.Y, 0.f) * (FMath::Sin(Swing) * FMath::Min(1.f, Tau / 1.5f));
		At.Z += 0.08f * P.Velocity.Z * FMath::Cos(2.f * Swing);                 // dips at the ends of each swing
		const FQuat Rot(FRotator(12.f * FMath::Sin(Swing + 1.f), P.Yaw + 10.f * Tau, 35.f * FMath::Cos(Swing)));
		const FVector Scale = FVector(Base * SCM::EaseOutCubic(Tau / 0.8f) * Fade);
		if (Scale.GetMin() < 1e-4f) return false;
		Out = SCM::ComposeAt(P.LocalCenter, At, Rot, Scale);
		return true;
	}

	// Hero, chain, spawn and the surge: popping out of the ground (and, in the surge, bouncing along to the left).
	const SCM::FPop S = SCM::PopCurve(T - P.Birth, P.PopDuration, P.Overshoot, P.Phase, P.PopDecay);
	FVector Mul = SCM::Squash(S.G, S.Q);
	FQuat Rot = Yaw * FQuat(FRotator(S.TiltY, 0.f, S.TiltX));
	OutJellyTime = T - P.Birth;
	OutJellyAmp = P.JellyAmp;
	if (S.bSettled)
	{
		const float W = 2.f * PI * (0.5f * T + P.Phase);   // alive: a slow breath
		Mul.Z *= 1.f + 0.015f * FMath::Sin(W);
		Mul.X *= 1.f - 0.0075f * FMath::Sin(W);
		Mul.Y = Mul.X;
	}
	// Puffing spores: crouch, then stretch up as they burst out.
	for (const float Tp : P.Puffs)
	{
		const float Tau = T - Tp;
		if (Tau >= -0.6f && Tau < 0.f) Mul *= SCM::Squash(1.f, -0.08f * SCM::Smooth(-0.6f, 0.f, Tau));
		else if (Tau >= 0.f && Tau < 4.f) Mul *= SCM::Squash(1.f + 0.03f * FMath::Exp(-1.8f * Tau), 0.1f * FMath::Exp(-1.8f * Tau) * FMath::Cos(2.f * PI * 0.7f * Tau) - 0.08f * FMath::Exp(-6.f * Tau));
		if (Tau >= 0.f && Tau < 4.f) { OutJellyTime = Tau; OutJellyAmp = FMath::Max(OutJellyAmp, 0.06f); }
	}

	FVector SimMid;
	FQuat SimRot;
	float SimQ = 0.f;
	if (SimPose(P, T, SimMid, SimRot, SimQ))
	{
		// The surge: where the collision simulation put it, tumbling, stretched in the air, squashed on landing.
		Mul *= SCM::Squash(1.f, SimQ);
		const FVector Scale = Base * Mul;
		if (Scale.GetMin() < 1e-4f) return false;
		Out = SCM::ComposeAt(P.LocalCenter, SimMid, SimRot * Rot, Scale);
		if (SimQ < -0.01f) OutJellyAmp = FMath::Max(P.JellyAmp, 0.04f);
		return true;
	}

	FVector At = P.Foot;
	if (Fade < 1.f)
	{
		Mul *= Fade;
		At.Z -= (1.f - Fade) * 0.25f * P.Height;
	}
	const FVector Scale = Base * Mul;
	if (Scale.GetMin() < 1e-4f) return false;
	Out = SCM::ComposeAt(P.LocalPivot, At, Rot, Scale);
	return true;
}

// ====================================================================== queries for the setup script

TMap<FString, float> ASproutChainDirector::GetKeyEventTimes()
{
	if (!bPlanBuilt) BuildPlan();
	TMap<FString, float> Out;
	Out.Add(TEXT("Hero"), HeroTime);
	Out.Add(TEXT("Chain"), ChainStartTime);
	float FirstSpore = SCM::Never;
	for (const FSproutChainPiece& P : Pieces) if (P.Role == ESproutChainRole::Spore) FirstSpore = FMath::Min(FirstSpore, P.Birth);
	if (FirstSpore < SCM::Never) Out.Add(TEXT("Spores"), FirstSpore);
	Out.Add(TEXT("Wave"), WaveStartTime);
	return Out;
}

FString ASproutChainDirector::DumpPlan()
{
	if (!bPlanBuilt) BuildPlan();
	FString S = FString::Printf(TEXT("pieces %d: chain %d, emitters %d, spores %d, spawns %d, floats %d, surge %d, surge size %.0f, surge start Y %.0f\n"),
		Pieces.Num(), ChainOrder.Num() - 1, EmitterCount, SporeCount, SpawnCount, FloatCount, WaveCount, SurgeBaseCm, SurgeStartY);
	for (int32 K = 0; K < ChainOrder.Num(); ++K)
	{
		const FSproutChainPiece& P = Pieces[ChainOrder[K]];
		S += FString::Printf(TEXT("chain %2d t %5.2f size %4.0f y %7.0f r %4.0f %s%s end %.2f\n"), K, P.Birth, P.SizeCm, P.Foot.Y, P.Radius,
			P.Mesh ? *P.Mesh->GetName() : TEXT("-"), P.Puffs.Num() ? TEXT(" (spores)") : TEXT(""), P.End < SCM::Never ? P.End : -1.f);
	}
	for (float T = 0.f; T <= TotalDuration + 1e-3f; T += 1.f)
	{
		FVector L; FRotator R;
		GetCameraPoseAt(T, 0, L, R);
		int32 Alive = 0;
		for (const FSproutChainPiece& P : Pieces) if (T >= P.Birth && T < P.End + P.EndSeconds) ++Alive;
		S += FString::Printf(TEXT("t %4.1f camera (%7.0f %8.0f %6.0f) pitch %5.1f  alive %d\n"), T, L.X, L.Y, L.Z, R.Pitch, Alive);
	}
	return S;
}
