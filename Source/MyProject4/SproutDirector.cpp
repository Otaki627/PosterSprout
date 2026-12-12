// SPROUT director: see SproutDirector.h for the design. Every pose below is a closed-form function of time.
#include "SproutDirector.h"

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
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSprout, Log, All);

namespace SproutDirectorMath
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

	/** Sprout squash & stretch. G = overall size (0 -> overshoot -> 1), Q = stretch (+ taller, - squashed). */
	struct FSquash
	{
		float G = 0.f;
		float Q = 0.f;
		float TiltX = 0.f;
		float TiltY = 0.f;
		ESproutState State = ESproutState::Hidden;
	};

	static FSquash SproutCurve(float Tau, float Duration, float Overshoot, float Phase)
	{
		FSquash S;
		if (Tau < 0.f) return S;
		const float D = FMath::Max(0.05f, Duration);
		const float Wob = 2.f * PI * Phase;
		if (Tau < D)
		{
			// Emerging: pushed out of the ground, thin and tall first, swelling to the overshoot as it arrives.
			const float E = Tau / D;
			S.G = Overshoot * EaseOutCubic(E);
			S.Q = 0.65f * (1.f - E) * (1.f - E);
			S.TiltX = 4.f * FMath::Sin(Wob + 9.f * E) * (1.f - E);
			S.State = ESproutState::Emerging;
			return S;
		}
		// Overshoot -> a little shrink -> springy bounces -> rest.
		const float T2 = Tau - D;
		const float Decay = FMath::Exp(-4.2f * T2);
		S.G = 1.f + (Overshoot - 1.f) * Decay * FMath::Cos(2.f * PI * 1.9f * T2);
		S.Q = -0.32f * FMath::Exp(-5.5f * T2) * FMath::Sin(2.f * PI * 2.7f * T2);
		S.TiltX = 6.f * FMath::Exp(-4.f * T2) * FMath::Sin(2.f * PI * 1.6f * T2 + Wob);
		S.TiltY = 4.f * FMath::Exp(-4.f * T2) * FMath::Sin(2.f * PI * 1.3f * T2 + 1.7f * Wob);
		if (T2 < 0.2f) S.State = ESproutState::Overshoot;
		else if (T2 < 1.4f) S.State = ESproutState::Settling;
		else { S.State = ESproutState::Idle; S.G = 1.f; S.Q = 0.f; S.TiltX = S.TiltY = 0.f; }
		return S;
	}

	/** Volume-keeping scale from a size and a stretch. */
	static FVector SquashScale(float G, float Q)
	{
		const float Z = FMath::Max(0.f, G * (1.f + Q));
		const float XY = FMath::Max(0.f, G / FMath::Sqrt(FMath::Max(0.2f, 1.f + Q)));
		return FVector(XY, XY, Z);
	}

	/** Transformation out: a quick squash, then shrink to nothing. */
	static FVector TransformOutScale(float U)
	{
		U = Clamp01(U);
		const float M = (1.f - U) * (1.f - U) * (1.f + 0.8f * U);
		const float Bump = FMath::Sin(PI * FMath::Min(1.f, U * 1.6f));
		return FVector(M * (1.f + 0.25f * Bump), M * (1.f + 0.25f * Bump), M * (1.f - 0.35f * Bump));
	}

	static FTransform Compose(const FVector& AnchorLocal, const FVector& AnchorWorld, const FQuat& Rot, const FVector& Scale)
	{
		const FVector L = AnchorWorld - Rot.RotateVector(Scale * AnchorLocal);
		return FTransform(Rot, L, Scale);
	}

	static FVector Bezier(const FVector& A, const FVector& B, const FVector& C, float U)
	{
		const float V = 1.f - U;
		return V * V * A + 2.f * V * U * B + U * U * C;
	}

	/** Monotone cubic (Fritsch-Carlson) through sorted (x, y) keys. */
	static float MonotoneCubic(const TArray<FVector2D>& K, float X)
	{
		const int32 N = K.Num();
		if (N == 0) return 0.f;
		if (X <= K[0].X) return K[0].Y;
		if (X >= K[N - 1].X) return K[N - 1].Y;
		int32 I = 0;
		while (I < N - 2 && X > K[I + 1].X) ++I;
		auto Slope = [&](int32 J) -> float
		{
			const float D0 = J > 0 ? (K[J].Y - K[J - 1].Y) / (K[J].X - K[J - 1].X) : 0.f;
			const float D1 = J < N - 1 ? (K[J + 1].Y - K[J].Y) / (K[J + 1].X - K[J].X) : 0.f;
			if (J == 0) return D1;
			if (J == N - 1) return D0;
			if (D0 * D1 <= 0.f) return 0.f;
			return 2.f / (1.f / D0 + 1.f / D1);
		};
		const float H = K[I + 1].X - K[I].X;
		const float T = (X - K[I].X) / H;
		const float M0 = Slope(I) * H, M1 = Slope(I + 1) * H;
		const float T2 = T * T, T3 = T2 * T;
		return (2 * T3 - 3 * T2 + 1) * K[I].Y + (T3 - 2 * T2 + T) * M0 + (-2 * T3 + 3 * T2) * K[I + 1].Y + (T3 - T2) * M1;
	}
}

using namespace SproutDirectorMath;

// ====================================================================== rainbow field

bool FSproutRainbowField::WorldToCell(const FVector2D& W, int32& OutX, int32& OutY) const
{
	if (Res <= 0) return false;
	const float Rad = FMath::DegreesToRadians(YawDeg);
	const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
	const FVector2D D = W - Center;
	const float Lx = C * D.X + S * D.Y;    // inverse rotation
	const float Ly = -S * D.X + C * D.Y;
	const float U = Lx / Size + 0.5f, V = Ly / Size + 0.5f;
	OutX = FMath::FloorToInt(U * Res);
	OutY = FMath::FloorToInt(V * Res);
	return OutX >= 0 && OutY >= 0 && OutX < Res && OutY < Res;
}

FVector2D FSproutRainbowField::CellToWorld(int32 X, int32 Y) const
{
	const float U = (X + 0.5f) / Res, V = (Y + 0.5f) / Res;
	const float Lx = Size * (U - 0.5f), Ly = Size * (V - 0.5f);
	const float Rad = FMath::DegreesToRadians(YawDeg);
	const float C = FMath::Cos(Rad), S = FMath::Sin(Rad);
	return Center + FVector2D(C * Lx - S * Ly, S * Lx + C * Ly);
}

float FSproutRainbowField::DistanceAt(const FVector2D& W, int32 SearchCells) const
{
	if (!IsValid()) return -1.f;
	int32 X, Y;
	WorldToCell(W, X, Y);
	X = FMath::Clamp(X, 0, Res - 1);
	Y = FMath::Clamp(Y, 0, Res - 1);
	float Best = -1.f;
	float BestD2 = TNumericLimits<float>::Max();
	for (int32 R = 0; R <= SearchCells; ++R)
	{
		for (int32 Dy = -R; Dy <= R; ++Dy)
		{
			for (int32 Dx = -R; Dx <= R; ++Dx)
			{
				if (FMath::Max(FMath::Abs(Dx), FMath::Abs(Dy)) != R) continue;   // ring only
				const int32 Cx = X + Dx, Cy = Y + Dy;
				if (Cx < 0 || Cy < 0 || Cx >= Res || Cy >= Res) continue;
				const float V = Dist[Cy * Res + Cx];
				if (V < 0.f) continue;
				const float D2 = float(Dx * Dx + Dy * Dy);
				if (D2 < BestD2) { BestD2 = D2; Best = V; }
			}
		}
		if (Best >= 0.f) return Best;
	}
	return Best;
}

// ====================================================================== actor

ASproutDirector::ASproutDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;   // after Sequencer has written TimelineSeconds and the camera
	bAllowTickBeforeBeginPlay = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);

	// Default reveal keys: (normalised time 0..1 between RainbowStartTime and RainbowCompleteTime, fraction).
	RevealKeys = {
		FVector2D(0.f, 0.f), FVector2D(0.05f, 0.03f), FVector2D(0.12f, 0.09f), FVector2D(0.238f, 0.2f),
		FVector2D(0.357f, 0.35f), FVector2D(0.476f, 0.5f), FVector2D(0.595f, 0.63f), FVector2D(0.714f, 0.75f),
		FVector2D(0.857f, 0.9f), FVector2D(1.f, 1.f) };
}

void ASproutDirector::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPlanBuilt = false;
}

void ASproutDirector::BeginPlay()
{
	Super::BeginPlay();
	GameClock = 0.f;
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutDirector::Destroyed()
{
	ClearComponents();
	Super::Destroyed();
}

#if WITH_EDITOR
void ASproutDirector::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetPropertyName();
	static const TSet<FName> TimeOnly = {
		GET_MEMBER_NAME_CHECKED(ASproutDirector, TimelineSeconds), GET_MEMBER_NAME_CHECKED(ASproutDirector, PreviewTime),
		GET_MEMBER_NAME_CHECKED(ASproutDirector, bUsePreviewTime), GET_MEMBER_NAME_CHECKED(ASproutDirector, bShowDebugText),
		GET_MEMBER_NAME_CHECKED(ASproutDirector, bAutoPlayWithoutSequence) };
	if (!TimeOnly.Contains(Name)) bPlanBuilt = false;
	LastEvaluated = -1.f;
	Evaluate(EffectiveTime());
}
#endif

void ASproutDirector::SetTimelineSeconds(float NewSeconds)
{
	TimelineSeconds = NewSeconds;
	if (!bUsePreviewTime || (GetWorld() && GetWorld()->IsGameWorld())) Evaluate(EffectiveTime());
}

float ASproutDirector::EffectiveTime() const
{
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	if (bGame) return bAutoPlayWithoutSequence ? GameClock : TimelineSeconds;
	return bUsePreviewTime ? PreviewTime : TimelineSeconds;
}

void ASproutDirector::Tick(float DeltaSeconds)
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
	if (!bPlanBuilt || !FMath::IsNearlyEqual(T, LastEvaluated, 1e-5f)) Evaluate(T);
}

int32 ASproutDirector::GetCutAt(float Seconds) const
{
	const float Bounds[] = { 3.f, 8.f, FallStartTime, EarthStartTime, LogoStartTime, PosterTransitionTime };
	int32 Cut = 1;
	for (float B : Bounds) { if (Seconds >= B) ++Cut; }
	return FMath::Clamp(Cut, 1, 7);
}

void ASproutDirector::DebugPlayCut(int32 Cut)
{
	const float Starts[] = { 0.f, 0.f, 3.f, 8.f, FallStartTime, EarthStartTime, LogoStartTime, PosterTransitionTime, TotalDuration };
	Cut = FMath::Clamp(Cut, 0, 7);
	bUsePreviewTime = true;
	PreviewTime = Cut == 0 ? 0.f : Starts[Cut];
	PreviewPlayEnd = Cut == 0 ? TotalDuration : Starts[Cut + 1];
	bPreviewPlaying = true;
	Evaluate(PreviewTime);
}

void ASproutDirector::DebugResetToStart()
{
	bUsePreviewTime = true;
	bPreviewPlaying = false;
	PreviewTime = 0.f;
	bPlanBuilt = false;
	Evaluate(0.f);
}

void ASproutDirector::DebugPlayAll() { DebugPlayCut(0); }

void ASproutDirector::DebugStop()
{
	bPreviewPlaying = false;
}

void ASproutDirector::DebugShowFinal()
{
	bUsePreviewTime = true;
	bPreviewPlaying = false;
	PreviewTime = TotalDuration;
	Evaluate(PreviewTime);
}

void ASproutDirector::RebuildPlan()
{
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutDirector::EvaluateAt(float Seconds)
{
	Evaluate(Seconds);
}

// ====================================================================== plan

float ASproutDirector::RevealFraction(float T) const
{
	if (T < RainbowStartTime) return -1.f;
	const float Span = FMath::Max(0.5f, RainbowCompleteTime - RainbowStartTime);
	const float U = (T - RainbowStartTime) * RainbowGrowthSpeed / Span;
	return MonotoneCubic(RevealKeys, FMath::Clamp(U, 0.f, 1.f));
}

float ASproutDirector::RevealCm(float T) const
{
	const float F = RevealFraction(T);
	if (F < 0.f) return -10.f;
	if (F >= 0.9999f) return 1e6f;
	return F * RainbowDistMaxCm;
}

float ASproutDirector::TimeWhenRevealed(float DistCm) const
{
	if (DistCm < 0.f) return Never;
	if (DistCm <= 0.f) return RainbowStartTime;
	float Lo = RainbowStartTime, Hi = RainbowCompleteTime + 30.f;
	if (RevealCm(Hi) < DistCm) return Never;
	for (int32 I = 0; I < 40; ++I)
	{
		const float Mid = 0.5f * (Lo + Hi);
		if (RevealCm(Mid) >= DistCm) Hi = Mid; else Lo = Mid;
	}
	return Hi;
}

void ASproutDirector::LoadRainbowField()
{
	Field = FSproutRainbowField();
	Field.Res = 0;
	Field.Center = FVector2D(FloorItem.Transform.GetLocation());
	Field.YawDeg = FloorItem.Transform.Rotator().Yaw;
	Field.Size = 100.f * FloorItem.Transform.GetScale3D().X;
	if (Field.Size < 1.f) { Field.Center = FVector2D(290, -160); Field.YawDeg = 37.f; Field.Size = 900.f; }

	TArray<uint8> Bytes;
	const FString Path = FPaths::Combine(FPaths::ProjectContentDir(), RainbowDataFile);
	const int32 R = FMath::Max(1, RainbowDataRes);
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() != R * R * int32(sizeof(float)))
	{
		UE_LOG(LogSprout, Warning, TEXT("Rainbow data %s missing or wrong size (%d bytes); lines will not drive sprouting."), *Path, Bytes.Num());
		return;
	}
	Field.Res = R;
	Field.Dist.SetNumUninitialized(R * R);
	FMemory::Memcpy(Field.Dist.GetData(), Bytes.GetData(), Bytes.Num());
	for (int32 I = 0; I < Field.Dist.Num(); ++I)
	{
		if (Field.Dist[I] >= 0.f) Field.LineCells.Add(I);
	}
	Field.LineCells.Sort([this](int32 A, int32 B) { return Field.Dist[A] < Field.Dist[B]; });
}

UStaticMesh* ASproutDirector::PickMesh(const TArray<TObjectPtr<UStaticMesh>>& List, FRandomStream& Rng) const
{
	TArray<UStaticMesh*> Valid;
	for (UStaticMesh* M : List) if (M) Valid.Add(M);
	if (Valid.Num() == 0)
	{
		for (const FSproutPosterItem& It : PosterItems) if (It.Mesh) Valid.Add(It.Mesh);
	}
	return Valid.Num() ? Valid[Rng.RandHelper(Valid.Num())] : nullptr;
}

UStaticMesh* ASproutDirector::ResultMeshFor(UStaticMesh* A, UStaticMesh* B, FRandomStream& Rng) const
{
	for (const FSproutTransformRule& Rule : TransformRules)
	{
		if (!Rule.Result) continue;
		if ((Rule.MeshA == A && Rule.MeshB == B) || (Rule.MeshA == B && Rule.MeshB == A)) return Rule.Result;
	}
	UStaticMesh* M = PickMesh(TransformMeshes, Rng);
	for (int32 Try = 0; Try < 4 && (M == A || M == B); ++Try) M = PickMesh(TransformMeshes, Rng);
	return M;
}

float ASproutDirector::SizeToScale(UStaticMesh* Mesh, float SizeCm) const
{
	if (!Mesh) return 1.f;
	const FBox Box = Mesh->GetBoundingBox();
	const float Longest = FMath::Max(1.f, Box.GetSize().GetMax());
	return SizeCm / Longest;
}

void ASproutDirector::InitPieceGeometry(FSproutPiece& P, UStaticMesh* Mesh, const FTransform& Home) const
{
	P.Mesh = Mesh;
	P.Home = Home;
	if (!Mesh) return;
	const FBox Box = Mesh->GetBoundingBox();
	const FVector C = Box.GetCenter();
	P.LocalCenter = C;
	P.LocalPivot = FVector(C.X, C.Y, Box.Min.Z);
	const FVector S = Home.GetScale3D().GetAbs();
	const FVector E = Box.GetExtent();
	P.Radius = FMath::Max(E.X * S.X, E.Y * S.Y);
	P.Height = 2.f * E.Z * S.Z;
}

int32 ASproutDirector::AddPiece(const FSproutPiece& P)
{
	return Pieces.Add(P);
}

bool ASproutDirector::AliveAt(const FSproutPiece& P, float T) const
{
	if (T < P.Birth) return false;
	if (P.EndKind == 1 && T >= P.End + P.EndDuration) return false;
	if (P.EndKind == 2 && T >= P.AbsorbArrive) return false;
	return true;
}

bool ASproutDirector::IsFree(const FVector2D& Pt, float R, float From, float To, int32 Ignore) const
{
	// The Earth's spot is always taken (the proto-Earth lives there and the Earth grows there).
	const FVector2D EarthXY(EarthItem.Transform.GetLocation());
	if (EarthItem.Mesh && FVector2D::Distance(Pt, EarthXY) < R + 150.f) return false;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		if (I == Ignore) continue;
		const FSproutPiece& O = Pieces[I];
		if (O.Role == ESproutRole::PosterFloater) continue;
		const float OEnd = O.EndKind == 0 ? Never : (O.EndKind == 1 ? O.End + O.EndDuration : O.AbsorbArrive);
		const float OStart = O.Role == ESproutRole::Faller ? O.Land : O.Birth;
		if (OEnd < From || OStart > To) continue;
		const FVector2D OP(O.Home.TransformPosition(O.LocalPivot));
		const float Min = 0.85f * (R + O.Radius);
		if (FVector2D::DistSquared(Pt, OP) < Min * Min) return false;
	}
	return true;
}

void ASproutDirector::AddWave(float Time, const FVector2D& At, float Strength)
{
	const float D = Field.DistanceAt(At, 40);
	if (D < 0.f) return;
	FSproutWave W;
	W.Time = Time;
	W.CenterCm = D;
	W.Strength = Strength;
	Waves.Add(W);
}

void ASproutDirector::PlanPosterPieces(FRandomStream& Rng)
{
	// Floaters drop in during CUT 07, the highest first.
	TArray<int32> FloaterIdx;
	for (int32 I = 0; I < PosterItems.Num(); ++I)
	{
		const FSproutPosterItem& It = PosterItems[I];
		if (!It.Mesh) continue;
		FSproutPiece P;
		InitPieceGeometry(P, It.Mesh, It.Transform);
		for (UMaterialInterface* M : It.Materials) P.Materials.Add(M);
		P.Phase = Rng.FRand();
		P.bWobble = Rng.FRand() < IdleWobbleShare;
		P.Overshoot = SproutOvershoot;
		if (It.bFloating)
		{
			P.Role = ESproutRole::PosterFloater;
			FloaterIdx.Add(AddPiece(P));
			continue;
		}
		P.Role = ESproutRole::PosterGround;
		const FVector2D Foot(P.Home.TransformPosition(P.LocalPivot));
		P.DistOnLine = Field.DistanceAt(Foot, 60);
		float Birth = TimeWhenRevealed(P.DistOnLine);
		if (Birth >= Never * 0.5f) Birth = RainbowStartTime + 0.55f * (RainbowCompleteTime - RainbowStartTime) + Rng.FRand() * 6.f;
		Birth += SproutBehindTipSeconds + Rng.FRand() * 0.2f;
		P.Birth = FMath::Clamp(Birth, RainbowStartTime + 0.4f, RainbowCompleteTime - 0.6f);
		AddPiece(P);
	}
	FloaterIdx.Sort([this](int32 A, int32 B) { return Pieces[A].Home.GetLocation().Z > Pieces[B].Home.GetLocation().Z; });
	const float Span = FMath::Max(0.5f, PosterCompleteTime - PosterTransitionTime);
	for (int32 K = 0; K < FloaterIdx.Num(); ++K)
	{
		FSproutPiece& P = Pieces[FloaterIdx[K]];
		const float Stagger = FloaterIdx.Num() > 1 ? float(K) / (FloaterIdx.Num() - 1) : 0.f;
		P.Birth = PosterTransitionTime + 0.05f + Stagger * 0.35f * Span;
		P.Land = PosterCompleteTime - 0.1f - (1.f - Stagger) * 0.1f;
		P.Spin = (Rng.FRand() < 0.5f ? -1.f : 1.f) * Rng.FRandRange(25.f, 60.f);
	}
}

void ASproutDirector::PlanExtras(FRandomStream& Rng)
{
	// CUT 01: the first sprout at the line's starting dot.
	{
		UStaticMesh* M = FirstSproutMesh ? FirstSproutMesh.Get() : PickMesh(SproutMeshes, Rng);
		if (M)
		{
			FSproutPiece P;
			const float S = SizeToScale(M, FirstSproutSizeCm);
			InitPieceGeometry(P, M, FTransform(FRotator(0, -4.2f, 0), FVector::ZeroVector, FVector(S)));
			const FVector Foot(RainbowSeed.X, RainbowSeed.Y, GroundZ);
			P.Home.SetLocation(Foot - P.Home.GetRotation().RotateVector(P.LocalPivot * S));
			P.Role = ESproutRole::FirstSprout;
			P.Birth = FirstSproutTime;
			P.Overshoot = SproutOvershoot + 0.08f;
			P.Phase = 0.37f;
			P.bWobble = true;
			P.DistOnLine = 0.f;
			AddPiece(P);
		}
	}
	if (!Field.IsValid() || Field.LineCells.Num() == 0) return;

	const int32 Budget = FMath::Max(0, FMath::RoundToInt(MaxObjectCount * 0.62f));
	int32 Made = 0;
	const float Start = RainbowStartTime + 0.35f;
	const float Stop = FallEndTime - 0.6f;
	float T = Start;
	while (T < Stop && Made < Budget)
	{
		// The interval shrinks: 2x at the start, 1x by CUT 03, 0.6x during CUT 03, a little calmer while things fall.
		float Mul;
		if (T < 8.f) Mul = FMath::Lerp(2.f, 1.f, Smooth(Start, 8.f, T));
		else if (T < FallStartTime) Mul = FMath::Lerp(1.f, 0.6f, Smooth(8.f, FallStartTime, T));
		else Mul = 1.3f;
		T += SproutInterval * Mul * Rng.FRandRange(0.75f, 1.25f);

		// Cells the tip has just passed: [Reveal(T - 0.4), Reveal(T)].
		const float Hi = RevealCm(T - SproutBehindTipSeconds);
		const float Lo = FMath::Max(0.f, RevealCm(T - SproutBehindTipSeconds - 0.4f));
		if (Hi <= 0.f) continue;
		int32 A = 0, B = Field.LineCells.Num();
		{
			int32 L = 0, H = Field.LineCells.Num();
			while (L < H) { const int32 M = (L + H) / 2; if (Field.Dist[Field.LineCells[M]] < Lo) L = M + 1; else H = M; }
			A = L;
			L = A; H = Field.LineCells.Num();
			while (L < H) { const int32 M = (L + H) / 2; if (Field.Dist[Field.LineCells[M]] <= Hi) L = M + 1; else H = M; }
			B = L;
		}
		if (B <= A) continue;

		UStaticMesh* Mesh = PickMesh(SproutMeshes, Rng);
		if (!Mesh) break;
		const float Size = SproutBaseSizeCm * Rng.FRandRange(MinObjectScale, MaxObjectScale);
		const float S = SizeToScale(Mesh, Size);
		FSproutPiece P;
		InitPieceGeometry(P, Mesh, FTransform(FRotator(0, Rng.FRandRange(-180.f, 180.f), 0), FVector::ZeroVector, FVector(S)));
		bool bPlaced = false;
		for (int32 Try = 0; Try < 30 && !bPlaced; ++Try)
		{
			const int32 Cell = Field.LineCells[A + Rng.RandHelper(B - A)];
			const FVector2D W = Field.CellToWorld(Cell % Field.Res, Cell / Field.Res);
			const float Birth = TimeWhenRevealed(Field.Dist[Cell]) + SproutBehindTipSeconds + Rng.FRand() * 0.08f;
			if (!IsFree(W, P.Radius, Birth, Never)) continue;
			const FVector Foot(W.X, W.Y, GroundZ);
			P.Home.SetLocation(Foot - P.Home.GetRotation().RotateVector(P.LocalPivot * S));
			P.Birth = Birth;
			P.DistOnLine = Field.Dist[Cell];
			bPlaced = true;
		}
		if (!bPlaced) continue;
		P.Role = ESproutRole::Extra;
		P.Phase = Rng.FRand();
		P.bWobble = Rng.FRand() < IdleWobbleShare;
		P.Overshoot = SproutOvershoot + Rng.FRandRange(-0.05f, 0.08f);
		AddPiece(P);
		++Made;
	}
}

void ASproutDirector::PlanProtoEarth(FRandomStream& Rng)
{
	ProtoFinal = INDEX_NONE;
	if (!EarthItem.Mesh || ProtoEarthMeshes.Num() == 0 || !ProtoEarthMeshes[0]) return;
	UStaticMesh* M = ProtoEarthMeshes[0];
	const float S = SizeToScale(M, 40.f);
	FSproutPiece P;
	InitPieceGeometry(P, M, FTransform(FRotator(0, 20.f, 0), FVector::ZeroVector, FVector(S)));
	const FVector2D EarthXY(EarthItem.Transform.GetLocation());
	const FVector Foot(EarthXY.X, EarthXY.Y, GroundZ);
	P.Home.SetLocation(Foot - P.Home.GetRotation().RotateVector(P.LocalPivot * S));
	P.Role = ESproutRole::ProtoEarth;
	P.DistOnLine = Field.DistanceAt(EarthXY, 80);
	const float Reached = TimeWhenRevealed(P.DistOnLine);
	P.Birth = FMath::Clamp(Reached < Never * 0.5f ? Reached + SproutBehindTipSeconds : 9.5f, RainbowStartTime + 2.f, FallStartTime - 1.5f);
	P.Phase = Rng.FRand();
	P.Overshoot = SproutOvershoot + 0.1f;
	ProtoFinal = AddPiece(P);
}

void ASproutDirector::PlanFalls(FRandomStream& Rng)
{
	const float G = 980.f * 1.5f;   // a little snappier than real gravity, reads better on screen
	const int32 Budget = FMath::Max(0, MaxObjectCount - Pieces.FilterByPredicate([](const FSproutPiece& P)
		{ return P.Role == ESproutRole::Extra; }).Num());
	int32 Made = 0;

	// Two reserved hits grow the proto-Earth (it becomes the Earth at EarthStartTime).
	TArray<float> ProtoHits;
	if (ProtoFinal != INDEX_NONE && ProtoEarthMeshes.Num() > 1)
	{
		const int32 Hits = FMath::Min(ProtoEarthMeshes.Num() - 1, 2);
		for (int32 H = 0; H < Hits; ++H) ProtoHits.Add(FMath::Lerp(FallStartTime + 1.0f, FallEndTime - 1.2f, Hits > 1 ? float(H) / (Hits - 1) : 0.5f));
	}

	TSet<int32> Targeted;
	float Tl = FallStartTime + 0.35f;
	int32 ProtoStep = 0;
	while (Tl < FallEndTime - 0.25f && Made < Budget)
	{
		const bool bProto = ProtoStep < ProtoHits.Num() && Tl >= ProtoHits[ProtoStep];
		const float Land = bProto ? ProtoHits[ProtoStep] : Tl;

		// Target
		int32 Target = INDEX_NONE;
		if (bProto) Target = ProtoFinal;
		else if (Rng.FRand() >= FallMissShare)
		{
			TArray<int32> Cands;
			for (int32 I = 0; I < Pieces.Num(); ++I)
			{
				const FSproutPiece& O = Pieces[I];
				if (O.Role != ESproutRole::Extra && O.Role != ESproutRole::Result) continue;
				if (O.EndKind != 0 || Targeted.Contains(I) || O.Generation >= MaxTransformChain) continue;
				if (O.Birth > Land - 0.9f) continue;
				Cands.Add(I);
			}
			if (Cands.Num()) Target = Cands[Rng.RandHelper(Cands.Num())];
		}

		UStaticMesh* Mesh = PickMesh(FallingMeshes, Rng);
		if (!Mesh) break;
		const float Size = SproutBaseSizeCm * Rng.FRandRange(MinObjectScale, MaxObjectScale);
		const float S = SizeToScale(Mesh, Size);
		FSproutPiece F;
		InitPieceGeometry(F, Mesh, FTransform(FRotator(0, Rng.FRandRange(-180.f, 180.f), 0), FVector::ZeroVector, FVector(S)));
		F.Role = ESproutRole::Faller;
		F.Phase = Rng.FRand();
		F.FallHeight = FallHeight;
		F.Spin = (Rng.FRand() < 0.5f ? -1.f : 1.f) * Rng.FRandRange(120.f, 320.f);
		const float Ang = Rng.FRandRange(0.f, 2.f * PI);
		const FVector2D Dir(FMath::Cos(Ang), FMath::Sin(Ang));
		F.SwayDir = Dir;

		// Mode
		{
			const FVector W = FallModeWeights.ComponentMax(FVector::ZeroVector);
			const float Sum = FMath::Max(1e-3f, W.X + W.Y + W.Z);
			const float R = Rng.FRand() * Sum;
			F.FallMode = R < W.X ? ESproutFallMode::Gravity : (R < W.X + W.Y ? ESproutFallMode::Bounce : ESproutFallMode::Flutter);
			if (bProto) F.FallMode = ESproutFallMode::Gravity;
		}

		// Where it rests
		FVector2D Rest = FVector2D::ZeroVector;
		if (Target != INDEX_NONE)
		{
			const FSproutPiece& O = Pieces[Target];
			const FVector2D OP(O.Home.TransformPosition(O.LocalPivot));
			Rest = OP + Dir * 0.45f * (O.Radius + F.Radius);
		}
		else
		{
			bool bFound = false;
			const float Revealed = RevealCm(Land);
			for (int32 Try = 0; Try < 30 && !bFound && Field.LineCells.Num(); ++Try)
			{
				int32 Hi = Field.LineCells.Num();
				while (Hi > 1 && Field.Dist[Field.LineCells[Hi - 1]] > Revealed) --Hi;
				const int32 Cell = Field.LineCells[Rng.RandHelper(Hi)];
				const FVector2D W = Field.CellToWorld(Cell % Field.Res, Cell / Field.Res);
				if (!IsFree(W, F.Radius, Land, Never)) continue;
				Rest = W;
				bFound = true;
			}
			if (!bFound) { Tl += FallInterval; continue; }
		}
		const FVector Foot(Rest.X, Rest.Y, GroundZ);
		F.Home.SetLocation(Foot - F.Home.GetRotation().RotateVector(F.LocalPivot * S));

		// Timing (backwards from the moment of contact)
		const float FallTime = FMath::Sqrt(2.f * FallHeight / G);
		float Total = FallTime;
		if (F.FallMode == ESproutFallMode::Bounce)
		{
			const float H1 = 70.f, H2 = 22.f;
			Total += 2.f * FMath::Sqrt(2.f * H1 / G) + 2.f * FMath::Sqrt(2.f * H2 / G);
			F.FallFrom = Foot - FVector(Dir.X, Dir.Y, 0.f) * Rng.FRandRange(90.f, 140.f);
			F.FirstTouch = Land - (Total - FallTime);
		}
		else if (F.FallMode == ESproutFallMode::Flutter)
		{
			Total = FallTime * 2.3f;
			F.FirstTouch = Land;
		}
		else
		{
			F.FirstTouch = Land;
		}
		F.Land = Land;
		F.Birth = Land - Total;

		const int32 FIdx = AddPiece(F);
		++Made;
		if (Target != INDEX_NONE)
		{
			Targeted.Add(Target);
			FSproutPiece& O = Pieces[Target];
			O.End = Land;
			O.EndKind = 1;
			O.EndDuration = TransformDuration;
			Pieces[FIdx].End = Land;
			Pieces[FIdx].EndKind = 1;
			Pieces[FIdx].EndDuration = TransformDuration;
			Pieces[FIdx].Target = Target;

			// The result grows where the target stood.
			FSproutPiece R;
			UStaticMesh* RM = bProto ? ProtoEarthMeshes[FMath::Min(ProtoStep + 1, ProtoEarthMeshes.Num() - 1)].Get()
				: ResultMeshFor(O.Mesh, Mesh, Rng);
			if (RM)
			{
				const float BigOld = FMath::Max(FMath::Max(O.Radius, O.Height * 0.5f), FMath::Max(F.Radius, F.Height * 0.5f)) * 2.f;
				const float RSize = FMath::Min(BigOld * GrowthMultiplier, SproutBaseSizeCm * MaxObjectScale * (bProto ? 2.2f : 1.6f));
				const float RS = SizeToScale(RM, RSize);
				InitPieceGeometry(R, RM, FTransform(FRotator(0, Rng.FRandRange(-180.f, 180.f), 0), FVector::ZeroVector, FVector(RS)));
				const FVector2D OP(O.Home.TransformPosition(O.LocalPivot));
				const FVector RFoot(OP.X, OP.Y, GroundZ);
				R.Home.SetLocation(RFoot - R.Home.GetRotation().RotateVector(R.LocalPivot * RS));
				R.Role = bProto ? ESproutRole::ProtoEarth : ESproutRole::Result;
				R.Birth = Land + 0.12f;
				R.Generation = FMath::Max(O.Generation, 0) + 1;
				R.Overshoot = SproutOvershoot + 0.15f;
				R.Phase = Rng.FRand();
				R.bWobble = Rng.FRand() < IdleWobbleShare;
				R.DistOnLine = O.DistOnLine;
				const int32 RIdx = AddPiece(R);
				if (bProto) ProtoFinal = RIdx;
				++Made;
			}
			AddWave(Land, FVector2D(Foot), RainbowWaveStrength);
		}
		if (bProto) ++ProtoStep;
		else Tl += FallInterval * Rng.FRandRange(0.8f, 1.2f);
	}

	// The last proto turns into the Earth.
	if (ProtoFinal != INDEX_NONE)
	{
		FSproutPiece& P = Pieces[ProtoFinal];
		P.End = EarthStartTime;
		P.EndKind = 1;
		P.EndDuration = 0.35f;
	}
}

void ASproutDirector::PlanAbsorption(FRandomStream& Rng)
{
	AbsorbArrivals.Reset();
	if (!EarthItem.Mesh) return;
	const FVector2D EarthXY(EarthItem.Transform.GetLocation());
	const float Take = EarthStartTime + 0.25f;
	TArray<int32> Cands;
	for (int32 I = 0; I < Pieces.Num(); ++I)
	{
		const FSproutPiece& P = Pieces[I];
		const bool bKind = P.Role == ESproutRole::Extra || P.Role == ESproutRole::Result || P.Role == ESproutRole::Faller
			|| P.Role == ESproutRole::FirstSprout;
		if (!bKind || P.EndKind != 0) continue;
		Cands.Add(I);
	}
	Cands.Sort([&](int32 A, int32 B)
	{
		const float DA = FVector2D::DistSquared(FVector2D(Pieces[A].Home.GetLocation()), EarthXY);
		const float DB = FVector2D::DistSquared(FVector2D(Pieces[B].Home.GetLocation()), EarthXY);
		return DA < DB;
	});
	const float From = EarthStartTime + 0.6f;
	const float To = FMath::Max(From + 0.5f, EarthCompleteTime - 1.4f);
	for (int32 K = 0; K < Cands.Num(); ++K)
	{
		FSproutPiece& P = Pieces[Cands[K]];
		const float U = Cands.Num() > 1 ? float(K) / (Cands.Num() - 1) : 0.f;
		const float Arrive = FMath::Lerp(From, To, U) + Rng.FRandRange(-0.05f, 0.05f);
		const float Dist = FVector2D::Distance(FVector2D(P.Home.GetLocation()), EarthXY);
		const float Flight = AbsorbFlightSeconds * FMath::Clamp(0.75f + Dist / 900.f, 0.75f, 1.6f);
		P.EndKind = 2;
		P.AbsorbArrive = FMath::Max(Arrive, Take + Flight);
		P.End = FMath::Max(Take, P.AbsorbArrive - Flight);
		// Pieces born after the take still sprout first; they leave a moment later.
		if (P.Birth + 0.8f > P.End) { P.End = P.Birth + 0.8f; P.AbsorbArrive = P.End + Flight; }
		AbsorbArrivals.Add(P.AbsorbArrive);
	}
	AbsorbArrivals.Sort();
}

void ASproutDirector::BuildSpinTable()
{
	// angle(t) = -∫_t^Total rate(s) ds: at the last frame the Earth faces exactly as in the poster.
	const int32 N = FMath::Max(2, FMath::CeilToInt(TotalDuration * 100.f) + 1);
	SpinTable.SetNumZeroed(N);
	auto Rate = [this](float S)
	{
		const float Calm = Smooth(LogoStartTime - 0.2f, LogoStartTime + 0.3f, S) * (1.f - Smooth(LogoStartTime + 1.6f, LogoStartTime + 2.6f, S));
		return EarthRotationSpeed * (1.f - 0.65f * Calm);
	};
	SpinTable[N - 1] = 0.f;
	for (int32 I = N - 2; I >= 0; --I)
	{
		const float S0 = I * 0.01f, S1 = (I + 1) * 0.01f;
		SpinTable[I] = SpinTable[I + 1] - 0.5f * (Rate(S0) + Rate(S1)) * 0.01f;
	}
}

void ASproutDirector::BuildPlan()
{
	ClearComponents();
	Pieces.Reset();
	Waves.Reset();
	FRandomStream Rng(RandomSeed);
	LoadRainbowField();
	PlanPosterPieces(Rng);
	PlanExtras(Rng);
	PlanProtoEarth(Rng);
	PlanFalls(Rng);
	PlanAbsorption(Rng);
	BuildSpinTable();
	Waves.Sort([](const FSproutWave& A, const FSproutWave& B) { return A.Time < B.Time; });
	CreateComponents();
	bPlanBuilt = true;

	int32 Counts[7] = { 0 };
	for (const FSproutPiece& P : Pieces) ++Counts[int32(P.Role)];
	UE_LOG(LogSprout, Log, TEXT("SPROUT plan: %d pieces (first %d, poster ground %d, floaters %d, extras %d, fallers %d, results %d, proto %d), waves %d, absorbed %d, field %s"),
		Pieces.Num(), Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Counts[5], Counts[6], Waves.Num(), AbsorbArrivals.Num(),
		Field.IsValid() ? TEXT("ok") : TEXT("MISSING"));
}

// ====================================================================== components

void ASproutDirector::ClearComponents()
{
	auto Kill = [](UActorComponent* C) { if (IsValid(C)) C->DestroyComponent(); };
	for (UStaticMeshComponent* C : PieceComps) Kill(C);
	PieceComps.Reset();
	Kill(FloorComp); FloorComp = nullptr;
	Kill(EarthComp); EarthComp = nullptr;
	Kill(VoidComp); VoidComp = nullptr;
	Kill(LogoPlaneComp); LogoPlaneComp = nullptr;
	Kill(LogoTextComp); LogoTextComp = nullptr;
	Kill(SubtitleComp); SubtitleComp = nullptr;
	Kill(DebugTextComp); DebugTextComp = nullptr;
	FloorMID = EarthMID = LogoMID = SubtitleMID = LogoImageMID = nullptr;
}

static UStaticMeshComponent* SproutMakeMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Mats)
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

static UTextRenderComponent* SproutMakeText(AActor* Owner, USceneComponent* Parent, UMaterialInterface* Mat)
{
	UTextRenderComponent* T = NewObject<UTextRenderComponent>(Owner, NAME_None, RF_Transient);
	T->SetupAttachment(Parent);
	T->SetMobility(EComponentMobility::Movable);
	T->SetHorizontalAlignment(EHTA_Center);
	T->SetVerticalAlignment(EVRTA_TextCenter);
	T->SetWorldSize(10.f);
	if (Mat) T->SetTextMaterial(Mat);
	T->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	T->SetVisibility(false);
	T->RegisterComponent();
	return T;
}

void ASproutDirector::CreateComponents()
{
	PieceComps.Reset();
	for (FSproutPiece& P : Pieces)
	{
		P.Comp = PieceComps.Add(SproutMakeMesh(this, Root, P.Mesh, P.Materials));
	}

	// White all around: a huge sphere seen from inside.
	if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
	{
		VoidComp = SproutMakeMesh(this, Root, Sphere, { VoidMaterial.Get() });
		VoidComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(300, 0, 0), FVector(-600.f, 600.f, 600.f)));   // negative X: the inside faces render
		VoidComp->SetCastShadow(false);
		VoidComp->SetVisibility(VoidMaterial != nullptr);
	}

	if (FloorItem.Mesh)
	{
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : FloorItem.Materials) Mats.Add(M);
		FloorComp = SproutMakeMesh(this, Root, FloorItem.Mesh, Mats);
		FloorComp->SetWorldTransform(FloorItem.Transform);
		if (FloorRevealMaterial)
		{
			FloorMID = UMaterialInstanceDynamic::Create(FloorRevealMaterial, this);
			FloorComp->SetMaterial(0, FloorMID);
		}
		FloorComp->SetVisibility(true);
	}

	if (EarthItem.Mesh)
	{
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : EarthItem.Materials) Mats.Add(M);
		EarthComp = SproutMakeMesh(this, Root, EarthItem.Mesh, Mats);
		if (EarthGrowMaterial)
		{
			EarthMID = UMaterialInstanceDynamic::Create(EarthGrowMaterial, this);
			EarthComp->SetMaterial(0, EarthMID);
		}
	}


	USceneComponent* CamComp = FinalCamera ? FinalCamera->GetCineCameraComponent() : nullptr;
	if (CamComp)
	{
		if (TextMaterial)
		{
			LogoMID = UMaterialInstanceDynamic::Create(TextMaterial, this);
			SubtitleMID = UMaterialInstanceDynamic::Create(TextMaterial, this);
		}
		LogoTextComp = SproutMakeText(this, Root, LogoMID);
		SubtitleComp = SproutMakeText(this, Root, SubtitleMID);
		DebugTextComp = SproutMakeText(this, Root, TextMaterial ? UMaterialInstanceDynamic::Create(TextMaterial, this) : nullptr);
		for (UTextRenderComponent* T : { LogoTextComp.Get(), SubtitleComp.Get(), DebugTextComp.Get() })
		{
			T->AttachToComponent(CamComp, FAttachmentTransformRules::KeepRelativeTransform);
		}
		if (DebugTextComp)
		{
			DebugTextComp->SetHorizontalAlignment(EHTA_Left);
			if (UMaterialInstanceDynamic* DM = Cast<UMaterialInstanceDynamic>(DebugTextComp->TextMaterial))
			{
				DM->SetVectorParameterValue(TEXT("TextColor"), FLinearColor(0.f, 0.f, 0.f, 1.f));
			}
		}
		if (LogoTexture && LogoImageMaterial)
		{
			if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
			{
				LogoImageMID = UMaterialInstanceDynamic::Create(LogoImageMaterial, this);
				LogoImageMID->SetTextureParameterValue(TEXT("LogoTexture"), LogoTexture);
				LogoPlaneComp = SproutMakeMesh(this, Root, Plane, { LogoImageMID.Get() });
				LogoPlaneComp->SetUsingAbsoluteLocation(false);
				LogoPlaneComp->SetUsingAbsoluteRotation(false);
				LogoPlaneComp->SetUsingAbsoluteScale(false);
				LogoPlaneComp->AttachToComponent(CamComp, FAttachmentTransformRules::KeepRelativeTransform);
				LogoPlaneComp->SetCastShadow(false);
			}
		}
	}
}

// ====================================================================== evaluation

void ASproutDirector::Evaluate(float T)
{
	if (!bPlanBuilt) BuildPlan();
	T = FMath::Clamp(T, 0.f, TotalDuration);
	LastEvaluated = T;
	EvaluateFloor(T);
	EvaluateEarth(T);
	EvaluatePieces(T);
	EvaluateTexts(T);
}

bool ASproutDirector::PiecePose(const FSproutPiece& P, float T, FTransform& Out, ESproutState* OutState) const
{
	auto SetState = [&](ESproutState S) { if (OutState) *OutState = S; };
	SetState(ESproutState::Hidden);
	if (!P.Mesh || T < P.Birth) return false;
	if (P.EndKind == 1 && T >= P.End + P.EndDuration) return false;
	if (P.EndKind == 2 && T >= P.AbsorbArrive) { SetState(ESproutState::Absorbed); return false; }

	const FVector HomeScale = P.Home.GetScale3D();
	const FQuat HomeRot = P.Home.GetRotation();
	const FVector PivotW = P.Home.TransformPosition(P.LocalPivot);
	const FVector CenterW = P.Home.TransformPosition(P.LocalCenter);

	FVector Anchor = P.LocalPivot;
	FVector AnchorW = PivotW;
	FQuat Rot = HomeRot;
	FVector Mul(1.f);
	ESproutState State = ESproutState::Idle;

	if (P.Role == ESproutRole::Faller)
	{
		const float G = 980.f * 1.5f;
		if (T < P.FirstTouch)
		{
			// In the air: tumbling, stretched a little along the fall.
			const float FallDur = FMath::Max(0.05f, P.FirstTouch - P.Birth);
			const float E = Clamp01((T - P.Birth) / FallDur);
			FVector Base = P.FallMode == ESproutFallMode::Bounce ? P.FallFrom : PivotW;
			if (P.FallMode == ESproutFallMode::Bounce) Base += HomeRot.RotateVector((P.LocalCenter - P.LocalPivot) * HomeScale);
			else Base = CenterW;
			Anchor = P.LocalCenter;
			if (P.FallMode == ESproutFallMode::Flutter)
			{
				// Like a feather: swinging side to side, banking, slowing as it nears the ground.
				const float Tau = T - P.Birth;
				const float Z = P.FallHeight * FMath::Pow(1.f - E, 1.25f);
				const float Swing = FMath::Sin(2.f * PI * (0.75f * Tau + P.Phase));
				const FVector2D Side = P.SwayDir * 75.f * (1.f - E) * Swing;
				AnchorW = Base + FVector(Side.X, Side.Y, Z);
				const FVector Axis = FVector(-P.SwayDir.Y, P.SwayDir.X, 0.f);
				const float Bank = 28.f * (1.f - E) * FMath::Cos(2.f * PI * (0.75f * Tau + P.Phase));
				Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(P.Spin * 0.25f * (P.FirstTouch - T)))
					* FQuat(Axis, FMath::DegreesToRadians(Bank)) * HomeRot;
			}
			else
			{
				const float Z = P.FallHeight * (1.f - E * E);
				AnchorW = Base + FVector(0, 0, Z);
				const FVector Axis = FVector(P.SwayDir.X, P.SwayDir.Y, 0.6f).GetSafeNormal();
				Rot = FQuat(Axis, FMath::DegreesToRadians(P.Spin * (P.FirstTouch - T))) * HomeRot;
				Mul = SquashScale(1.f, 0.22f * E);
			}
			State = ESproutState::Falling;
		}
		else if (P.FallMode == ESproutFallMode::Bounce && T < P.Land)
		{
			// Bounces travelling from the first touch to the target.
			const float H1 = 70.f, H2 = 22.f;
			const float T1 = 2.f * FMath::Sqrt(2.f * H1 / G), T2 = 2.f * FMath::Sqrt(2.f * H2 / G);
			const float S = T - P.FirstTouch;
			const float Along = Clamp01(S / FMath::Max(0.01f, P.Land - P.FirstTouch));
			float Z, Since;
			if (S < T1) { const float U = S / T1; Z = 4.f * H1 * U * (1.f - U); Since = S; }
			else { const float U = Clamp01((S - T1) / T2); Z = 4.f * H2 * U * (1.f - U); Since = S - T1; }
			AnchorW = FMath::Lerp(P.FallFrom, PivotW, Along) + FVector(0, 0, Z);
			const FVector Axis = FVector(-P.SwayDir.Y, P.SwayDir.X, 0.f);
			Rot = FQuat(Axis, FMath::DegreesToRadians(-260.f * (1.f - Along))) * HomeRot;
			Mul = SquashScale(1.f, -0.34f * FMath::Exp(-16.f * Since) + 0.12f * FMath::Min(1.f, Since * 6.f) * (Z > 2.f ? 1.f : 0.f));
			State = ESproutState::Falling;
		}
		else
		{
			// Landed: a springy squash, then rest (or transform away).
			const float S = T - P.Land;
			const float Amp = P.FallMode == ESproutFallMode::Flutter ? 0.14f : 0.36f;
			Mul = SquashScale(1.f, -Amp * FMath::Exp(-5.f * S) * FMath::Cos(2.f * PI * 2.4f * S));
			State = S < 1.2f ? ESproutState::Settling : ESproutState::Idle;
		}
	}
	else if (P.Role == ESproutRole::PosterFloater)
	{
		// Drops in from above and stops in its poster place, still "in the air".
		const float E = Clamp01((T - P.Birth) / FMath::Max(0.05f, P.Land - P.Birth));
		const float Off = FloaterDropCm * FMath::Pow(1.f - E, 3.f);
		Anchor = P.LocalCenter;
		AnchorW = CenterW + FVector(0, 0, Off);
		Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(P.Spin * (1.f - E) * (1.f - E))) * HomeRot;
		if (T >= P.Land && P.bWobble)
		{
			const float S = T - P.Land;
			AnchorW.Z += 1.6f * FMath::Sin(2.f * PI * 0.32f * S) * Smooth(0.f, 0.8f, S);
		}
		State = E < 1.f ? ESproutState::Falling : ESproutState::Idle;
	}
	else
	{
		// Sprouting from the ground.
		const float Dur = SproutDuration * (P.Role == ESproutRole::FirstSprout ? 1.6f : 1.f);
		const FSquash S = SproutCurve(T - P.Birth, Dur, P.Overshoot, P.Phase);
		Mul = SquashScale(S.G, S.Q);
		Rot = HomeRot * FQuat(FRotator(S.TiltY, 0.f, S.TiltX));
		State = S.State;
		if (State == ESproutState::Idle && P.bWobble)
		{
			const float W = 2.f * PI * (0.55f * T + P.Phase);
			Mul.Z *= 1.f + 0.018f * FMath::Sin(W);
			Mul.X *= 1.f - 0.009f * FMath::Sin(W);
			Mul.Y = Mul.X;
		}
	}

	// Endings
	if (P.EndKind == 1 && T >= P.End)
	{
		const FVector Out3 = TransformOutScale((T - P.End) / FMath::Max(0.05f, P.EndDuration));
		Mul *= Out3;
		State = ESproutState::Transforming;
	}
	else if (P.EndKind == 2 && T >= P.End)
	{
		const float U = Clamp01((T - P.End) / FMath::Max(0.05f, P.AbsorbArrive - P.End));
		const float Ease = U * U * (3.f - 2.f * U);
		const FVector Target = EarthCenterAt(P.AbsorbArrive);
		const FVector Mid = 0.5f * (CenterW + Target) + FVector(0, 0, 120.f + 0.25f * FVector::Dist(CenterW, Target));
		Anchor = P.LocalCenter;
		AnchorW = Bezier(CenterW, Mid, Target, Ease);
		const float Shrink = 1.f - 0.9f * FMath::Pow(U, 1.3f);
		Mul = SquashScale(Shrink, 0.3f * FMath::Sin(PI * U));
		Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(420.f * U * U)) * HomeRot;
		State = ESproutState::Absorbed;
	}

	SetState(State);
	const FVector Scale = HomeScale * Mul;
	if (Scale.GetMin() < 1e-3f) return false;
	Out = Compose(Anchor, AnchorW, Rot, Scale);
	return true;
}

ESproutState ASproutDirector::GetPieceState(int32 Index, float Seconds) const
{
	if (!Pieces.IsValidIndex(Index)) return ESproutState::Hidden;
	FTransform Dummy;
	ESproutState S = ESproutState::Hidden;
	PiecePose(Pieces[Index], Seconds, Dummy, &S);
	return S;
}

void ASproutDirector::EvaluatePieces(float T)
{
	for (const FSproutPiece& P : Pieces)
	{
		UStaticMeshComponent* C = PieceComps.IsValidIndex(P.Comp) ? PieceComps[P.Comp].Get() : nullptr;
		if (!IsValid(C)) { bPlanBuilt = false; continue; }
		FTransform X;
		const bool bShow = PiecePose(P, T, X);
		if (bShow) C->SetWorldTransform(X);
		if (C->IsVisible() != bShow) C->SetVisibility(bShow);
	}
}

void ASproutDirector::EvaluateFloor(float T)
{
	if (!FloorMID || !FloorComp) return;
	// The reveal material is a copy of the poster's floor material: fully revealed it looks the same, so it is
	// never swapped (a swap in the middle of a render can show one frame of the default grey material).
	FloorMID->SetScalarParameterValue(TEXT("DistMaxCm"), RainbowDistMaxCm);
	FloorMID->SetScalarParameterValue(TEXT("RevealDistanceCm"), RevealCm(T));
	const float Glow = T < RainbowStartTime ? 0.f : RainbowTipGlow * (1.f - Smooth(RainbowCompleteTime - 1.5f, RainbowCompleteTime, T));
	FloorMID->SetScalarParameterValue(TEXT("FrontGlowStrength"), Glow);
	FloorMID->SetScalarParameterValue(TEXT("FrontGlowWidthCm"), RainbowTipWidthCm);
	FloorMID->SetScalarParameterValue(TEXT("WaveSpeedCm"), RainbowWaveSpeedCm);

	// The four most recent waves that are still alive.
	const float Life = 2.5f;
	int32 Slot = 0;
	for (int32 I = Waves.Num() - 1; I >= 0 && Slot < 4; --I)
	{
		const float Age = T - Waves[I].Time;
		if (Age < 0.f || Age > Life) continue;
		FloorMID->SetVectorParameterValue(*FString::Printf(TEXT("Wave%d"), Slot), FLinearColor(Waves[I].CenterCm, Age, Waves[I].Strength, 0.f));
		++Slot;
	}
	for (; Slot < 4; ++Slot) FloorMID->SetVectorParameterValue(*FString::Printf(TEXT("Wave%d"), Slot), FLinearColor(0, -1, 0, 0));
}

float ASproutDirector::EarthScaleAt(float T) const
{
	if (T < EarthStartTime) return 0.f;
	auto Hero = [this](float S) -> float
	{
		const FSquash Pop = SproutCurve(S - EarthStartTime, 0.4f, 1.25f, 0.2f);
		float K = EarthBirthScale * Pop.G;
		const int32 N = AbsorbArrivals.Num();
		if (N > 0)
		{
			const float Step = (EarthAbsorbedScale - EarthBirthScale) / N;
			for (float A : AbsorbArrivals)
			{
				const float D = S - A;
				if (D < 0.f) break;
				K += Step * (1.f - FMath::Exp(-7.f * D) * FMath::Cos(2.f * PI * 2.2f * D));
			}
		}
		else
		{
			K += (EarthAbsorbedScale - EarthBirthScale) * Smoother((S - EarthStartTime - 0.6f) / 1.6f);
		}
		const float GrowStart = EarthCompleteTime - 1.3f;
		const float U = (S - GrowStart) / 1.3f;
		K += (EarthMaxScale - EarthAbsorbedScale) * Smoother(U);
		if (U > 1.f)
		{
			const float D = S - EarthCompleteTime;
			K += (EarthMaxScale - EarthAbsorbedScale) * 0.05f * FMath::Exp(-3.f * D) * FMath::Sin(2.f * PI * 1.2f * D);
		}
		return K;
	};
	if (T <= PosterTransitionTime) return Hero(T);
	const float K0 = Hero(PosterTransitionTime);
	const float U = Smoother((T - PosterTransitionTime) / FMath::Max(0.1f, PosterCompleteTime - PosterTransitionTime));
	return FMath::Lerp(K0, 1.f, U);
}

float ASproutDirector::EarthLiftAt(float T) const
{
	const float Up = EarthHeroLiftCm * Smoother((T - (EarthStartTime + 0.8f)) / 2.6f);
	if (T <= PosterTransitionTime) return Up;
	const float U = Smoother((T - PosterTransitionTime) / FMath::Max(0.1f, PosterCompleteTime - PosterTransitionTime));
	return FMath::Lerp(EarthHeroLiftCm * Smoother((PosterTransitionTime - (EarthStartTime + 0.8f)) / 2.6f), 0.f, U);
}

float ASproutDirector::EarthSpinAt(float T) const
{
	if (SpinTable.Num() < 2) return 0.f;
	const float X = FMath::Clamp(T * 100.f, 0.f, float(SpinTable.Num() - 1));
	const int32 I = FMath::Min(FMath::FloorToInt(X), SpinTable.Num() - 2);
	const float Angle = FMath::Lerp(SpinTable[I], SpinTable[I + 1], X - I);
	// The last rendered frame (one frame before TotalDuration) is the one that faces exactly as in the poster.
	const float LastFrame = FMath::Max(0.f, TotalDuration - 1.f / 30.f) * 100.f;
	const int32 J = FMath::Clamp(FMath::FloorToInt(LastFrame), 0, SpinTable.Num() - 2);
	return Angle - FMath::Lerp(SpinTable[J], SpinTable[J + 1], LastFrame - J);
}

FTransform ASproutDirector::EarthTransformAt(float T) const
{
	const FTransform& H = EarthItem.Transform;
	const float K = FMath::Max(EarthScaleAt(T), 1e-4f);
	const FQuat Spin(FVector::UpVector, FMath::DegreesToRadians(EarthSpinAt(T)));
	return FTransform(Spin * H.GetRotation(), H.GetLocation() + FVector(0, 0, EarthLiftAt(T)), H.GetScale3D() * K);
}

FVector ASproutDirector::EarthCenterAt(float T) const
{
	if (!EarthItem.Mesh) return EarthItem.Transform.GetLocation();
	const FTransform X = EarthTransformAt(T);
	return X.TransformPosition(EarthItem.Mesh->GetBoundingBox().GetCenter());
}

void ASproutDirector::GetEarthSphereAt(float Seconds, FVector& OutCenter, float& OutRadius)
{
	if (!bPlanBuilt) BuildPlan();
	OutCenter = EarthCenterAt(Seconds);
	OutRadius = 0.f;
	if (EarthItem.Mesh)
	{
		const FVector E = EarthItem.Mesh->GetBoundingBox().GetExtent();
		OutRadius = E.GetMax() * EarthItem.Transform.GetScale3D().GetMax() * EarthScaleAt(Seconds);
	}
}

void ASproutDirector::EvaluateEarth(float T)
{
	if (!EarthComp) return;
	const float K = EarthScaleAt(T);
	const bool bShow = T >= EarthStartTime && K > 1e-3f;
	if (EarthComp->IsVisible() != bShow) EarthComp->SetVisibility(bShow);
	if (!bShow) return;
	EarthComp->SetWorldTransform(EarthTransformAt(T));
	// MI_SproutEarth with Ocean = Land = Rise = 1 and Glow = 0 is the poster's Earth material, so no swap is needed.
	if (EarthMID)
	{
		const float Ocean = Smooth(EarthStartTime + 1.0f, EarthStartTime + 2.1f, T);
		const float Land = Smooth(EarthStartTime + 1.9f, EarthStartTime + 3.0f, T);
		const float Rise = Smooth(EarthStartTime + 2.0f, EarthStartTime + 3.3f, T);
		float Glow = 0.f;
		for (float A : AbsorbArrivals) Glow += 0.45f * FMath::Exp(-FMath::Square((T - A) / 0.09f));
		Glow += 0.6f * FMath::Exp(-FMath::Square((T - EarthStartTime) / 0.15f));
		EarthMID->SetScalarParameterValue(TEXT("SproutOcean"), Ocean);
		EarthMID->SetScalarParameterValue(TEXT("SproutLand"), Land);
		EarthMID->SetScalarParameterValue(TEXT("SproutLandRise"), Rise);
		EarthMID->SetScalarParameterValue(TEXT("SproutGlow"), FMath::Min(Glow, 1.2f));
	}
}

void ASproutDirector::EvaluateTexts(float T)
{
	UCineCameraComponent* Cam = FinalCamera ? FinalCamera->GetCineCameraComponent() : nullptr;
	if (!Cam) return;
	const float Focal = FMath::Max(1.f, Cam->CurrentFocalLength);
	const float TanH = 0.5f * Cam->Filmback.SensorWidth / Focal;
	const float TanV = 0.5f * Cam->Filmback.SensorHeight / Focal;
	const float D = 60.f;                        // cm in front of the lens
	const float FrameW = 2.f * D * TanH, FrameH = 2.f * D * TanV;
	const FRotator Facing(0.f, 180.f, 0.f);      // text renders toward +X: turn it to face the lens

	auto Place = [&](USceneComponent* C, float WidthFrac, float YFrac, float LocalW, float LocalH)
	{
		const float Scale = (WidthFrac * FrameW) / FMath::Max(1e-3f, LocalW);
		C->SetRelativeLocationAndRotation(FVector(D, 0.f, (0.5f - YFrac) * FrameH), Facing);
		C->SetRelativeScale3D(FVector(Scale));
		return LocalH * Scale / FrameH;            // height as a share of the frame
	};

	// Logo: pops in at LogoStartTime over the Earth, then moves to the top in CUT 07.
	const float Since = T - LogoStartTime;
	const bool bLogo = Since >= 0.f;
	const FSquash Pop = SproutCurve(Since, 0.35f, 1.15f, 0.1f);
	const float Move = Smoother((T - PosterTransitionTime) / FMath::Max(0.1f, PosterCompleteTime - PosterTransitionTime));
	const float Width = FMath::Lerp(LogoHeroWidth, LogoFinalWidth, Move) * FMath::Max(Pop.G, 0.f);
	const float Y = FMath::Lerp(0.42f, LogoFinalY, Move);
	const float Alpha = Smooth(0.f, 0.18f, Since);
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
			LogoPlaneComp->SetRelativeLocationAndRotation(FVector(D, 0.f, (0.5f - Y) * FrameH), FRotator(90.f, 0.f, 90.f));
			LogoPlaneComp->SetRelativeScale3D(FVector(WCm / Aspect / 100.f, WCm / 100.f, 1.f));
			LogoHFrac = (WCm / Aspect) / FrameH;
			if (LogoImageMID) LogoImageMID->SetScalarParameterValue(TEXT("LogoOpacity"), Alpha);
		}
		if (LogoPlaneComp->IsVisible() != bShow) LogoPlaneComp->SetVisibility(bShow);
	}

	// Subtitle under the logo once it has moved up.
	if (SubtitleComp)
	{
		const float SA = Smooth(PosterTransitionTime + 1.0f, PosterTransitionTime + 1.8f, T);
		const bool bShow = SA > 0.f && !SubtitleText.IsEmpty();
		if (bShow)
		{
			SubtitleComp->SetText(FText::FromString(SubtitleText));
			SubtitleComp->SetWorldSize(10.f);
			const FVector Local = SubtitleComp->GetTextLocalSize();
			const float SubY = LogoFinalY + 0.5f * LogoHFrac + 0.035f;
			Place(SubtitleComp, SubtitleWidth, SubY, FMath::Max(Local.Y, Local.X), Local.Z);
			if (SubtitleMID)
			{
				SubtitleMID->SetVectorParameterValue(TEXT("TextColor"), SubtitleColor);
				SubtitleMID->SetScalarParameterValue(TEXT("TextOpacity"), SA);
			}
		}
		if (SubtitleComp->IsVisible() != bShow) SubtitleComp->SetVisibility(bShow);
	}

	// Debug text: time, cut and what is alive.
	if (DebugTextComp)
	{
		if (bShowDebugText)
		{
			int32 Alive = 0, Falling = 0;
			for (const FSproutPiece& P : Pieces)
			{
				ESproutState S;
				FTransform X;
				if (PiecePose(P, T, X, &S)) { ++Alive; if (S == ESproutState::Falling) ++Falling; }
			}
			DebugTextComp->SetText(FText::FromString(FString::Printf(TEXT("t=%.2fs  CUT%02d  frame %d  objects %d  falling %d  line %.0f%%"),
				T, GetCutAt(T), FMath::RoundToInt(T * 30.f), Alive, Falling, 100.f * FMath::Max(0.f, RevealFraction(T)))));
			DebugTextComp->SetWorldSize(1.6f);
			DebugTextComp->SetRelativeLocationAndRotation(FVector(D, 0.46f * FrameW, 0.47f * FrameH), Facing);
			DebugTextComp->SetRelativeScale3D(FVector(1.f));
		}
		if (DebugTextComp->IsVisible() != bShowDebugText) DebugTextComp->SetVisibility(bShowDebugText);
	}
}

TMap<FString, float> ASproutDirector::GetKeyEventTimes()
{
	if (!bPlanBuilt) BuildPlan();
	TMap<FString, float> Out;
	Out.Add(TEXT("CUT01 最初の発芽"), FirstSproutTime);
	Out.Add(TEXT("CUT02 虹の線が伸び始める"), RainbowStartTime);
	Out.Add(TEXT("CUT03 カメラが傾き始める"), 8.f);
	Out.Add(TEXT("CUT04 落下開始"), FallStartTime);
	Out.Add(TEXT("CUT05 地球の誕生"), EarthStartTime);
	Out.Add(TEXT("地球の海"), EarthStartTime + 1.0f);
	Out.Add(TEXT("地球の大陸"), EarthStartTime + 1.9f);
	Out.Add(TEXT("地球の完成"), EarthCompleteTime);
	Out.Add(TEXT("CUT06 ロゴ"), LogoStartTime);
	Out.Add(TEXT("CUT07 ポスターへ"), PosterTransitionTime);
	Out.Add(TEXT("ポスター完成"), PosterCompleteTime);
	int32 N = 0;
	for (const FSproutPiece& P : Pieces)
	{
		if (P.Role == ESproutRole::Faller && P.Target != INDEX_NONE) Out.Add(FString::Printf(TEXT("接触 %02d"), ++N), P.Land);
	}
	return Out;
}
