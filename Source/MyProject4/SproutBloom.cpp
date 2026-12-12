// SPROUT v4 bloom director: see SproutBloom.h. Every pose is a closed-form function of time and of the plan.
// Names here are kept apart from the other Sprout files (unity builds put them in one translation unit).
#include "SproutBloom.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

namespace SproutBloomMath
{
	constexpr float Dormant = 1e-4f;    // unborn pieces wait at this scale (kept visible so their shaders are ready)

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
}
namespace SBM = SproutBloomMath;

static UStaticMeshComponent* SproutBloomMakeMesh(AActor* Owner, USceneComponent* Parent, UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Mats)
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

// ====================================================================== actor

ASproutBloomDirector::ASproutBloomDirector()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	bAllowTickBeforeBeginPlay = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Root->SetMobility(EComponentMobility::Movable);
}

void ASproutBloomDirector::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	bPlanBuilt = false;
}

void ASproutBloomDirector::BeginPlay()
{
	Super::BeginPlay();
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutBloomDirector::Destroyed()
{
	ClearComponents();
	Super::Destroyed();
}

#if WITH_EDITOR
void ASproutBloomDirector::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Name = Event.GetPropertyName();
	static const TSet<FName> TimeOnly = {
		GET_MEMBER_NAME_CHECKED(ASproutBloomDirector, TimelineSeconds), GET_MEMBER_NAME_CHECKED(ASproutBloomDirector, PreviewTime),
		GET_MEMBER_NAME_CHECKED(ASproutBloomDirector, bUsePreviewTime) };
	if (!TimeOnly.Contains(Name)) bPlanBuilt = false;
	LastEvaluated = -1.f;
	Evaluate(EffectiveTime());
}
#endif

void ASproutBloomDirector::SetTimelineSeconds(float NewSeconds)
{
	TimelineSeconds = NewSeconds;
	Evaluate(EffectiveTime());
}

float ASproutBloomDirector::EffectiveTime() const
{
	const UWorld* World = GetWorld();
	const bool bGame = World && World->IsGameWorld();
	return (!bGame && bUsePreviewTime) ? PreviewTime : TimelineSeconds;
}

void ASproutBloomDirector::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float T = EffectiveTime();
	if (!bPlanBuilt || !FMath::IsNearlyEqual(T, LastEvaluated, 1e-5f)) Evaluate(T);
}

void ASproutBloomDirector::RebuildPlan()
{
	bPlanBuilt = false;
	Evaluate(EffectiveTime());
}

void ASproutBloomDirector::EvaluateAt(float Seconds)
{
	Evaluate(Seconds);
}

// ====================================================================== plan

void ASproutBloomDirector::InitPiece(FSproutBloomPiece& P, UStaticMesh* Mesh, const TArray<UMaterialInterface*>* Mats, const FVector& Scale) const
{
	P.Mesh = Mesh;
	P.Materials.Reset();
	P.BaseScale = Scale;
	if (!Mesh) return;
	const TArray<FStaticMaterial>& SM = Mesh->GetStaticMaterials();
	for (int32 I = 0; I < SM.Num(); ++I)
	{
		UMaterialInterface* M = (Mats && Mats->IsValidIndex(I) && (*Mats)[I]) ? (*Mats)[I] : SM[I].MaterialInterface.Get();
		P.Materials.Add(M);
	}
	const FBox Box = Mesh->GetBoundingBox();
	P.LocalCenter = Box.GetCenter();
	P.LocalPivot = FVector(P.LocalCenter.X, P.LocalCenter.Y, Box.Min.Z);
	P.Height = Box.GetSize().Z * Scale.Z;
	P.Size = (Box.GetSize() * Scale).GetMax();
}

void ASproutBloomDirector::AddSpores(const FSproutBloomPiece& From, int32 Count, FRandomStream& Rng)
{
	TArray<UStaticMesh*> List;
	for (UStaticMesh* M : SporeMeshes) if (M) List.Add(M);
	if (List.Num() == 0) return;
	const FVector Center = From.Foot + FVector(0.f, 0.f, 0.45f * From.Height);
	for (int32 K = 0; K < Count; ++K)
	{
		FSproutBloomPiece S;
		S.Role = ESproutBloomRole::Spore;
		UStaticMesh* Mesh = List[Rng.RandHelper(List.Num())];
		const float Longest = FMath::Max(1.f, Mesh->GetBoundingBox().GetSize().GetMax());
		const float Size = FMath::Max(6.f, From.Size * Rng.FRandRange(0.08f, 0.17f));
		InitPiece(S, Mesh, nullptr, FVector(Size / Longest));
		S.BaseRot = FQuat(FVector::UpVector, Rng.FRandRange(0.f, 2.f * PI));
		const float Az = Rng.FRandRange(0.f, 2.f * PI);
		const FVector2D Dir(FMath::Cos(Az), FMath::Sin(Az));
		const float Range = From.Size * Rng.FRandRange(0.9f, 3.6f);
		const float LandZ = From.Foot.Z + 0.5f * S.Height;
		const float H0 = FMath::Max(1.f, Center.Z - LandZ);
		const float Theta = FMath::DegreesToRadians(Rng.FRandRange(30.f, 68.f));
		const float G = 260.f;                       // light: slow, floaty arcs
		const float C = FMath::Cos(Theta);
		const float V = FMath::Sqrt(G * Range * Range / (2.f * C * C * (H0 + Range * FMath::Tan(Theta))));
		S.Launch = Center + FVector(Dir.X, Dir.Y, 0.f) * (0.25f * From.Size);
		S.Velocity = FVector(Dir.X * V * C, Dir.Y * V * C, V * FMath::Sin(Theta));
		S.Gravity = G;
		S.Birth = From.Burst + 0.2f + Rng.FRandRange(0.f, 0.06f);
		S.Land = S.Birth + Range / FMath::Max(1.f, V * C);
		S.Foot = FVector(S.Launch.X + Dir.X * Range, S.Launch.Y + Dir.Y * Range, From.Foot.Z);
		S.SpinAxis = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f)).GetSafeNormal(1e-3f, FVector::UpVector);
		S.SpinDeg = Rng.FRandRange(60.f, 200.f);
		S.SwayAmp = FVector2D(-Dir.Y, Dir.X) * (0.1f * Range);
		S.Phase = Rng.FRand();
		S.End = Shot3Start;
		Pieces.Add(S);
	}
}

void ASproutBloomDirector::BuildPlan()
{
	ClearComponents();
	Pieces.Reset();
	HeroIndex = INDEX_NONE;
	Featured.Reset();
	FRandomStream Rng(RandomSeed);

	// --- 1/2: the fallers. The hero lands at HeroLandXY at HeroLandTime; the others around it, at other times.
	TArray<UStaticMesh*> Fall;
	for (UStaticMesh* M : FallMeshes) if (M) Fall.Add(M);
	const int32 NF = FMath::Max(1, FallCount);
	for (int32 I = 0; I < NF; ++I)
	{
		const bool bHero = I == 0;
		UStaticMesh* Mesh = bHero && HeroMesh ? HeroMesh.Get() : (Fall.Num() ? Fall[Rng.RandHelper(Fall.Num())] : HeroMesh.Get());
		if (!Mesh) continue;
		FSproutBloomPiece P;
		P.Role = bHero ? ESproutBloomRole::Hero : ESproutBloomRole::Faller;
		const float Longest = FMath::Max(1.f, Mesh->GetBoundingBox().GetSize().GetMax());
		const float Size = bHero ? HeroSizeCm : Rng.FRandRange(FallSizeMinCm, FallSizeMaxCm);
		InitPiece(P, Mesh, nullptr, FVector(Size / Longest));
		P.BaseRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(bHero ? 20.f : Rng.FRandRange(-180.f, 180.f)));
		P.Phase = Rng.FRand();
		if (bHero)
		{
			P.Foot = FVector(HeroLandXY.X, HeroLandXY.Y, GroundZ);
			P.Land = HeroLandTime;
			P.FallSpeed = FallSpeed;
			P.Burst = P.Land + BurstDelay;
		}
		else
		{
			// In front of the shot-1 camera (it lies at -X of the hero looking up toward +X), never on top of the hero.
			FVector2D D;
			do { D = FVector2D(Rng.FRandRange(-160.f, 620.f), Rng.FRandRange(-380.f, 360.f)); } while (D.Size() < 170.f);
			P.Foot = FVector(HeroLandXY.X + D.X, HeroLandXY.Y + D.Y, GroundZ);
			P.Land = Rng.FRandRange(FMath::Max(0.8f, Shot2Start - 1.5f), Shot3Start - 2.2f);
			P.FallSpeed = FallSpeed * Rng.FRandRange(0.8f, 1.2f);
			P.Burst = P.Land + BurstDelay * Rng.FRandRange(0.8f, 1.3f);
		}
		P.SwayAmp = FVector2D(Rng.FRandRange(0.4f, 0.9f), Rng.FRandRange(0.3f, 0.7f)) * Size;
		P.SwayHz = Rng.FRandRange(0.12f, 0.22f);
		P.SpinAxis = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-0.3f, 0.3f)).GetSafeNormal(1e-3f, FVector::ForwardVector);
		P.SpinDeg = Rng.FRandRange(10.f, 24.f);       // degrees per second while falling
		if (const FLinearColor* C = MainColors.Find(Mesh)) P.Color = *C;
		const int32 Idx = Pieces.Add(P);
		if (bHero) HeroIndex = Idx;
	}
	const int32 NumFallers = Pieces.Num();
	for (int32 I = 0; I < NumFallers; ++I)
	{
		const FSproutBloomPiece F = Pieces[I];
		if (!SporeSystem && F.Burst < Shot3Start - 0.3f) AddSpores(F, F.Role == ESproutBloomRole::Hero ? HeroSporeCount : 9, Rng);
	}

	// --- 3: the poster's ground objects, in a random order at a steady rhythm.
	TArray<int32> Order;
	for (int32 I = 0; I < PosterItems.Num(); ++I) if (PosterItems[I].Mesh) Order.Add(I);
	for (int32 I = Order.Num() - 1; I > 0; --I) Order.Swap(I, Rng.RandHelper(I + 1));
	TArray<int32> FeaturedSlots;
	// The close-up at the start of shot 3 looks at the first one: a mid-sized object the poster camera sees, with its two
	// nearest neighbours right after it (so a few open inside the close-up).
	{
		const FVector2D PcLoc(PosterCamLocation.X, PosterCamLocation.Y);
		const float PcYaw = FMath::DegreesToRadians(PosterCamRotation.Yaw);
		const FVector2D PcDir(FMath::Cos(PcYaw), FMath::Sin(PcYaw));
		int32 First = INDEX_NONE;
		float BestScore = 0.f;
		for (int32 K = 0; K < Order.Num(); ++K)
		{
			const FSproutBloomItem& It = PosterItems[Order[K]];
			const FVector Bs = It.Mesh->GetBoundingBox().GetSize() * It.Transform.GetScale3D();
			const float Sz = Bs.GetMax();
			const FVector2D V = FVector2D(It.Transform.GetLocation()) - PcLoc;
			const float Fwd = FVector2D::DotProduct(V, PcDir), Side = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
			// Chunky from above (a wide footprint), mid-sized, well inside the poster's view.
			const float Score = FMath::Min(Bs.X, Bs.Y);
			if (Sz > 45.f && Sz < 160.f && Fwd > 0.f && Side < 0.25f * Fwd && Score > BestScore) { BestScore = Score; First = K; }
		}
		if (First != INDEX_NONE) FeaturedSlots.Add(0);
		if (First != INDEX_NONE)
		{
			Order.Swap(0, First);
			// The camera follows one sprouting object after another: every FollowEvery-th slot gets the nearest
			// not-yet-scheduled object (at least a little away, mid-sized, inside the poster's view) to the previous one.
			FVector2D Prev(PosterItems[Order[0]].Transform.GetLocation());
			// Big objects (the Earth) are never visited, and the camera never passes over them: it would be far too close.
			TArray<FVector> Big;   // XY + radius
			for (const FSproutBloomItem& It : PosterItems)
			{
				const FVector Bs = It.Mesh->GetBoundingBox().GetSize() * It.Transform.GetScale3D();
				if (Bs.GetMax() > 150.f || It.Mesh->GetName().Contains(TEXT("Earth"))) Big.Add(FVector(It.Transform.GetLocation().X, It.Transform.GetLocation().Y, 0.5f * FMath::Max(Bs.X, Bs.Y)));
			}
			auto Clear = [&](const FVector2D& A, const FVector2D& B)
			{
				for (const FVector& G : Big)
				{
					const FVector2D C(G.X, G.Y), AB = B - A;
					const float U = FMath::Clamp(FVector2D::DotProduct(C - A, AB) / FMath::Max(1.f, AB.SizeSquared()), 0.f, 1.f);
					if (FVector2D::Distance(A + U * AB, C) < G.Z + 150.f) return false;
					// and no big one just ahead of a stop (it would fill the view while the camera is there)
					{
						const FVector2D V = C - B;
						const float Ahead = FVector2D::DotProduct(V, PcDir), Lat = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
						if (Ahead > -G.Z && Ahead < G.Z + 250.f && Lat < G.Z + 80.f) return false;
					}
					// the camera follows from behind (looking the poster's way): keep its path clear too
					const FVector2D A2 = A - 200.f * PcDir;
					const float U2 = FMath::Clamp(FVector2D::DotProduct(C - A2, AB) / FMath::Max(1.f, AB.SizeSquared()), 0.f, 1.f);
					if (FVector2D::Distance(A2 + U2 * AB, C) < G.Z + 160.f) return false;
				}
				return true;
			};
			// Pick the route first (nearest next object each time, never across a big one), then spread the stops
			// evenly over the birth order, so the camera keeps moving until the white.
			TArray<int32> Route;   // indices into PosterItems
			TSet<int32> Used;
			Used.Add(Order[0]);
			const int32 MaxStops = FMath::Max(2, Order.Num() / FMath::Max(2, FollowEvery));
			while (Route.Num() < MaxStops)
			{
				int32 Best = INDEX_NONE;
				float BestD = 1e9f;
				for (int32 Pass = 0; Pass < 2 && Best == INDEX_NONE; ++Pass)   // pass 1 also looks a little outside the poster view
				for (int32 K = 1; K < Order.Num(); ++K)
				{
					if (Used.Contains(Order[K])) continue;
					const FSproutBloomItem& It = PosterItems[Order[K]];
					const float Sz = (It.Mesh->GetBoundingBox().GetSize() * It.Transform.GetScale3D()).GetMax();
					const FVector2D Q(It.Transform.GetLocation());
					const FVector2D V = Q - PcLoc;
					const float Fwd = FVector2D::DotProduct(V, PcDir), Side = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
					const float D = FVector2D::Distance(Q, Prev);
					const FString MN = It.Mesh->GetName();
					const bool bGrass = MN.Contains(TEXT("Grass")) || MN.Contains(TEXT("Stem")) || MN.Contains(TEXT("Sprout"));
					if (bGrass || Sz < 35.f || Sz > 150.f || !Clear(Prev, Q) || Fwd <= 0.f || Side > (Pass == 0 ? 0.3f : 0.6f) * Fwd || D < (Pass == 0 ? 80.f : 50.f)) continue;
					if (D < BestD) { BestD = D; Best = Order[K]; }
				}
				if (Best == INDEX_NONE) break;
				Used.Add(Best);
				Route.Add(Best);
				Prev = FVector2D(PosterItems[Best].Transform.GetLocation());
			}
			// The last stop pops: it must be a chunky, easy-to-read object, so thin ones at the end are dropped.
			auto Chunk = [&](int32 Idx) { const FVector Bx = PosterItems[Idx].Mesh->GetBoundingBox().GetSize() * PosterItems[Idx].Transform.GetScale3D(); return FMath::Min3(Bx.X, Bx.Y, Bx.Z); };
			if (Route.Num() > 0 && Chunk(Route.Last()) < 30.f)
			{
				int32 Best = INDEX_NONE;
				float BestD = 1e9f;
				for (int32 K = 1; K < Order.Num(); ++K)
				{
					const int32 Idx = Order[K];
					if (Used.Contains(Idx) || Chunk(Idx) < 30.f) continue;
					const FSproutBloomItem& It = PosterItems[Idx];
					const FVector2D Q(It.Transform.GetLocation());
					const float Sz = (It.Mesh->GetBoundingBox().GetSize() * It.Transform.GetScale3D()).GetMax();
					const float D = FVector2D::Distance(Q, Prev);
					if (Sz > 150.f || D < 50.f || !Clear(Prev, Q)) continue;
					// nothing big between the camera (behind it, the poster's way) and it
					bool bOpen = true;
					for (const FSproutBloomItem& O : PosterItems)
					{
						if (&O == &It) continue;
						const FVector Ob = O.Mesh->GetBoundingBox().GetSize() * O.Transform.GetScale3D();
						if (FMath::Max(Ob.X, Ob.Y) < 45.f) continue;
						const FVector2D V = FVector2D(O.Transform.GetLocation()) - Q;
						const float Back = -FVector2D::DotProduct(V, PcDir), Lat = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
						if (Back > 0.f && Back < 320.f && Lat < 0.5f * FMath::Max(Ob.X, Ob.Y) + 60.f) { bOpen = false; break; }
					}
					if (!bOpen) continue;
					if (D < BestD) { BestD = D; Best = Idx; }
				}
				if (Best != INDEX_NONE) { if (Route.Num() >= MaxStops) Route.Pop(); Route.Add(Best); }
			}
			for (int32 R = 0; R < Route.Num(); ++R)
			{
				const int32 Slot = FMath::RoundToInt(float(R + 1) * 0.97f * float(Order.Num() - 1) / float(Route.Num()));   // the last one has time to open before it pops
				const int32 At = Order.Find(Route[R]);
				if (At != INDEX_NONE && At != Slot) Order.Swap(At, Slot);
				FeaturedSlots.Add(Slot);
			}
		}
	}
	const float Step = Order.Num() > 1 ? (BloomEndTime - BloomStartTime) / float(Order.Num() - 1) : 0.f;
	for (int32 K = 0; K < Order.Num(); ++K)
	{
		const FSproutBloomItem& It = PosterItems[Order[K]];
		FSproutBloomPiece P;
		P.Role = ESproutBloomRole::Item;
		TArray<UMaterialInterface*> Mats;
		for (UMaterialInterface* M : It.Materials) Mats.Add(M);
		InitPiece(P, It.Mesh, &Mats, It.Transform.GetScale3D());
		P.BaseRot = It.Transform.GetRotation();
		P.Foot = It.Transform.GetLocation();
		P.Birth = BloomStartTime + Step * K;
		if (const FLinearColor* C = MainColors.Find(It.Mesh)) P.Color = *C;
		P.Phase = Rng.FRand();
		const int32 PieceIdx = Pieces.Add(P);
		if (FeaturedSlots.Contains(K)) Featured.Add(PieceIdx);
	}
	// The last object the camera follows pops just before the white (it is back, whole, in the poster composition).
	if (Featured.Num() > 0) Pieces[Featured.Last()].Burst = WhiteFadeStart - FinalPopLead;
	for (int32 F : Featured) UE_LOG(LogTemp, Display, TEXT("##SPROUT featured %s birth %.2f"), *Pieces[F].Mesh->GetName(), Pieces[F].Birth);
	CreateComponents();
	bPlanBuilt = true;
}

void ASproutBloomDirector::ClearComponents()
{
	auto Kill = [](UActorComponent* C) { if (IsValid(C)) C->DestroyComponent(); };
	for (UStaticMeshComponent* C : PieceComps) Kill(C);
	for (UNiagaraComponent* C : FxComps) Kill(C);
	FxComps.Reset();
	PieceComps.Reset();
	PieceMids.Reset();
	Kill(FloorComp); FloorComp = nullptr;
	Kill(VoidComp); VoidComp = nullptr;
	Kill(WhiteComp); WhiteComp = nullptr;
	Kill(RainbowComp); RainbowComp = nullptr;
	Kill(LogoPlaneComp); LogoPlaneComp = nullptr;
	LogoImageMID = nullptr;
	if (OverlayCamera && ColorUnifyMID) OverlayCamera->GetCineCameraComponent()->PostProcessSettings.RemoveBlendable(ColorUnifyMID.Get());
	ColorUnifyMID = nullptr;
	Kill(LogoTextComp); LogoTextComp = nullptr;
	WhiteMID = LogoMID = nullptr;
	OverlayParent = nullptr;
}

void ASproutBloomDirector::CreateComponents()
{
	FxComps.Reset();
	PieceComps.Reset();
	PieceMids.Reset();
	FVector Mid(HeroLandXY.X, HeroLandXY.Y, GroundZ);
	for (FSproutBloomPiece& P : Pieces)
	{
		P.Mids.Reset();
		UStaticMeshComponent* C = SproutBloomMakeMesh(this, Root, P.Mesh, P.Materials);
		C->SetCastShadow(bCastShadows);
		P.Comp = PieceComps.Add(C);
		if (SporeSystem && (((P.Role == ESproutBloomRole::Hero || P.Role == ESproutBloomRole::Faller) && P.Burst < Shot3Start - 0.3f) || (P.Role == ESproutBloomRole::Item && P.Burst < PosterCutTime)))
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
			// The whole burst is scaled with the object (the hero = 1).
			const float S = FMath::Max(0.3f, P.Size / FMath::Max(1.f, HeroSizeCm));
			N->SetWorldTransform(FTransform(FQuat::Identity, P.Foot + FVector(0.f, 0.f, 0.45f * P.Height), FVector(S)));
			N->SetVariableLinearColor(FName(TEXT("User.SporeColor")), P.Color);
			P.Fx = FxComps.Add(N);
		}
		if (P.Role == ESproutBloomRole::Spore) continue;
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
			M->SetScalarParameterValue(TEXT("BloomOpen"), P.Role == ESproutBloomRole::Item ? 0.f : 1.f);
			M->SetScalarParameterValue(TEXT("BloomCurl"), BudCurl);
			C->SetMaterial(S, M);
			P.Mids.Add(PieceMids.Add(M));
		}
	}
	if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
	{
		FloorComp = SproutBloomMakeMesh(this, Root, Plane, { FloorMaterial.Get() });
		if (FloorMaterial)
		{
			UMaterialInstanceDynamic* FM = UMaterialInstanceDynamic::Create(FloorMaterial, this);
			FM->SetVectorParameterValue(TEXT("Color"), FloorColor);
			FloorComp->SetMaterial(0, FM);
		}
		FloorComp->SetAffectDynamicIndirectLighting(false);           // its glow must not wash out the objects
		FloorComp->SetAffectDistanceFieldLighting(false);
		FloorComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(Mid.X, Mid.Y, GroundZ - 1.5f), FVector(3000.f, 3000.f, 1.f)));
		FloorComp->SetCastShadow(false);
		FloorComp->SetVisibility(true);
	}
	if (VoidMaterial)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			VoidComp = SproutBloomMakeMesh(this, Root, Sphere, { VoidMaterial.Get() });
			VoidComp->SetWorldTransform(FTransform(FRotator::ZeroRotator, FVector(Mid.X, Mid.Y, 0.f), FVector(-4000.f, 4000.f, 4000.f)));
			VoidComp->SetCastShadow(false);
			VoidComp->SetVisibility(true);
		}
	}

	if (RainbowFloor.Mesh)
	{
		TArray<UMaterialInterface*> RM;
		for (UMaterialInterface* M : RainbowFloor.Materials) RM.Add(M);
		RainbowComp = SproutBloomMakeMesh(this, Root, RainbowFloor.Mesh, RM);
		RainbowComp->SetWorldTransform(RainbowFloor.Transform);
		RainbowComp->SetCastShadow(false);
		RainbowComp->SetVisibility(false);
	}

	// White and the logo: drawn on planes held in front of the overlay camera (as in v2).
	if (OverlayMaterial)
	{
		if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
		{
			WhiteMID = UMaterialInstanceDynamic::Create(OverlayMaterial, this);
			WhiteComp = SproutBloomMakeMesh(this, Root, Plane, { WhiteMID.Get() });
			WhiteComp->SetUsingAbsoluteLocation(false);
			WhiteComp->SetUsingAbsoluteRotation(false);
			WhiteComp->SetUsingAbsoluteScale(false);
			WhiteComp->SetCastShadow(false);
			if (LogoTexture)
			{
				LogoImageMID = UMaterialInstanceDynamic::Create(OverlayMaterial, this);
				LogoImageMID->SetTextureParameterValue(TEXT("LogoTexture"), LogoTexture);
				LogoPlaneComp = SproutBloomMakeMesh(this, Root, Plane, { LogoImageMID.Get() });
				LogoPlaneComp->SetUsingAbsoluteLocation(false);
				LogoPlaneComp->SetUsingAbsoluteRotation(false);
				LogoPlaneComp->SetUsingAbsoluteScale(false);
				LogoPlaneComp->SetCastShadow(false);
				LogoPlaneComp->SetTranslucentSortPriority(10);   // in front of the white
			}
		}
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

FVector ASproutBloomDirector::FallerMid(const FSproutBloomPiece& P, float T, bool bWithSway) const
{
	const FVector CenterOffset = P.BaseRot.RotateVector(P.BaseScale * (P.LocalCenter - P.LocalPivot));
	const float Left = FMath::Max(0.f, P.Land - T);
	FVector M = P.Foot + CenterOffset + FVector(0.f, 0.f, P.FallSpeed * Left);
	if (bWithSway)
	{
		const float W = 2.f * PI * (P.SwayHz * T + P.Phase);
		const float Fade = FMath::Min(1.f, Left / 1.8f);    // settles straight down onto its spot
		M += FVector(P.SwayAmp.X * FMath::Sin(W), P.SwayAmp.Y * FMath::Cos(0.8f * W + 1.3f), 0.f) * Fade;
	}
	return M;
}

bool ASproutBloomDirector::PiecePose(const FSproutBloomPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp, float& OutBloom) const
{
	OutJellyTime = -1.f;
	OutJellyAmp = 0.f;
	OutBloom = 1.f;
	if (!P.Mesh) return false;

	if (P.Role == ESproutBloomRole::Spore)
	{
		if (T < P.Birth || T >= P.End) return false;
		FVector At;
		FQuat Rot;
		FVector Mul(1.f);
		if (T < P.Land)
		{
			const float Tau = T - P.Birth;
			const float E = Tau / FMath::Max(0.05f, P.Land - P.Birth);
			At = P.Launch + P.Velocity * Tau + FVector(0.f, 0.f, -0.5f * P.Gravity * Tau * Tau);
			At += FVector(P.SwayAmp.X, P.SwayAmp.Y, 0.f) * (FMath::Sin(PI * E) * FMath::Sin(2.f * PI * (0.6f * Tau + P.Phase)));
			Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * Tau)) * P.BaseRot;
			Mul = FVector(SBM::EaseOutCubic(Tau / 0.25f));
		}
		else
		{
			const float S = T - P.Land;
			At = P.Foot + FVector(0.f, 0.f, 0.5f * P.Height);
			Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(P.SpinDeg * (P.Land - P.Birth))) * P.BaseRot;
			Mul = SBM::Squash(1.f, -0.15f * FMath::Exp(-4.f * S) * FMath::Cos(2.f * PI * 1.6f * S));
		}
		Out = SBM::ComposeAt(P.LocalCenter, At, Rot, P.BaseScale * Mul);
		return true;
	}

	if (P.Role == ESproutBloomRole::Item)
	{
		const float Tau = T - P.Birth;
		if (Tau < 0.f) return false;
		const float D = FMath::Max(0.1f, GrowSeconds);
		const float E = Tau / D;
		float G, Q;
		if (E < 1.f)
		{
			G = (1.f + SproutOvershoot) * SBM::EaseOutCubic(E);
			Q = 0.3f * (1.f - E) * (1.f - E);                      // taller while it pushes up
		}
		else
		{
			const float S = Tau - D;
			// プルン: a soft, springy settle (size and squash both ring out)
			G = 1.f + SproutOvershoot * FMath::Exp(-2.4f * S) * FMath::Cos(2.f * PI * 1.5f * S);
			Q = -SproutSquash * FMath::Exp(-2.4f * S) * FMath::Sin(2.f * PI * 1.5f * S);
		}
		const float B = T - P.Burst;
		if (B >= 0.f && T < PosterCutTime)
		{
			// The same pop as the fallers (Poster Rain): a quick swell, then gone.
			if (B < 0.165f) { const float U = B / 0.165f; G *= 1.f + 0.3f * FMath::Sin(0.5f * PI * U); Q -= 0.08f * U; }
			else if (B < 0.3f) { const float K = (B - 0.165f) / 0.135f; G *= 1.3f * FMath::Square(1.f - K); Q -= 0.08f; }
			else return false;
		}
		if (G < 1e-3f) return false;
		Out = FTransform(P.BaseRot, P.Foot, P.BaseScale * SBM::Squash(G, Q));
		OutBloom = SBM::Smooth(0.12f * D, 0.12f * D + BudOpenSeconds, Tau);
		OutJellyTime = Tau;
		OutJellyAmp = 0.04f + SproutJelly * FMath::Exp(-1.6f * Tau);
		return true;
	}

	// Fallers and the hero.
	if (T >= Shot3Start) return false;
	if (T < P.Land)
	{
		const float Left = P.Land - T;
		const float Ang = P.SpinDeg * Left * FMath::Min(1.f, Left / 2.5f);   // tumbles slowly, comes upright to land
		const FQuat Rot = FQuat(P.SpinAxis, FMath::DegreesToRadians(Ang)) * P.BaseRot;
		Out = SBM::ComposeAt(P.LocalCenter, FallerMid(P, T, true), Rot, P.BaseScale);
		return true;
	}
	const float S = T - P.Land;
	// Landing: a soft, heavy wobble ("ぶるん").
	const float W = P.Role == ESproutBloomRole::Hero ? LandWobble : 0.75f * LandWobble;
	float Q = -W * FMath::Exp(-1.9f * S) * FMath::Cos(2.f * PI * 1.2f * S);
	float G = 1.f;
	const float B = T - P.Burst;
	if (B >= 0.f)
	{
		// Bursting: swells for a moment, then pops.
		// As in Poster Rain: 0.3 s in all, a quick swell to 1.3x, then it pops.
		if (B < 0.165f) { const float U = B / 0.165f; G = 1.f + 0.3f * FMath::Sin(0.5f * PI * U); Q += -0.08f * U; }
		else if (B < 0.3f) { const float K = (B - 0.165f) / 0.135f; G = 1.3f * FMath::Square(1.f - K); Q += -0.08f; }
		else return false;
	}
	if (G < 1e-3f) return false;
	Out = SBM::ComposeAt(P.LocalPivot, P.Foot, P.BaseRot, P.BaseScale * SBM::Squash(G, Q));
	OutJellyTime = S;
	OutJellyAmp = P.Role == ESproutBloomRole::Hero ? 0.28f : 0.2f;
	return true;
}

void ASproutBloomDirector::Evaluate(float T)
{
	if (!bPlanBuilt) BuildPlan();
	T = FMath::Clamp(T, 0.f, TotalDuration);
	LastEvaluated = T;
	for (const FSproutBloomPiece& P : Pieces)
	{
		UStaticMeshComponent* C = PieceComps.IsValidIndex(P.Comp) ? PieceComps[P.Comp].Get() : nullptr;
		if (!IsValid(C)) { bPlanBuilt = false; continue; }
		FTransform X;
		float JT = -1.f, JA = 0.f, BO = 1.f;
		const bool bShow = PiecePose(P, T, X, JT, JA, BO);
		const bool bUnborn = (P.Role == ESproutBloomRole::Item || P.Role == ESproutBloomRole::Spore) && T < P.Birth;
		if (!bShow && bUnborn)
		{
			C->SetWorldTransform(FTransform(FQuat::Identity, P.Foot, FVector(SBM::Dormant)));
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
					Mid->SetScalarParameterValue(TEXT("BloomOpen"), BO);
				}
			}
		}
		if (C->IsVisible() != bShow) C->SetVisibility(bShow);
	}
	// Niagara spore bursts: the lightweight emitter is a pure function of its age, so it simply follows the timeline.
	for (const FSproutBloomPiece& P : Pieces)
	{
		UNiagaraComponent* N = FxComps.IsValidIndex(P.Fx) ? FxComps[P.Fx].Get() : nullptr;
		if (!IsValid(N)) continue;
		const float Age = T - (P.Burst + 0.165f);
		if (Age >= 0.f && T < (P.Role == ESproutBloomRole::Item ? PosterCutTime : Shot3Start))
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
	const bool bPoster = T >= PosterCutTime && RainbowComp != nullptr;
	if (RainbowComp && RainbowComp->IsVisible() != bPoster) RainbowComp->SetVisibility(bPoster);
	if (FloorComp && FloorComp->IsVisible() == bPoster) FloorComp->SetVisibility(!bPoster);
	ApplyColorGrade();
	EvaluateOverlay(T);
}

// ====================================================================== camera

void ASproutBloomDirector::ShotThreeKeys(FVector& CloseTarget, float& CloseSize, FVector2D& Ctr, FVector2D& Ext) const
{
	// The framed area: only what the poster camera itself shows (some ground objects stand far off to its sides).
	FBox2D Box(ForceInit);
	const FVector2D PcLoc(PosterCamLocation.X, PosterCamLocation.Y);
	const float PcYaw = FMath::DegreesToRadians(PosterCamRotation.Yaw);
	const FVector2D PcDir(FMath::Cos(PcYaw), FMath::Sin(PcYaw));
	const FSproutBloomPiece* First = nullptr;
	for (const FSproutBloomPiece& P : Pieces)
	{
		if (P.Role != ESproutBloomRole::Item) continue;
		if (!First || P.Birth < First->Birth) First = &P;
		const FVector2D V = FVector2D(P.Foot.X, P.Foot.Y) - PcLoc;
		const float Fwd = FVector2D::DotProduct(V, PcDir);
		const float Side = FMath::Abs(FVector2D::CrossProduct(PcDir, V));
		if (Fwd > 0.f && Side < 0.36f * Fwd) Box += FVector2D(P.Foot.X, P.Foot.Y);
	}
	const FVector2D Land(HeroLandXY);
	if (!Box.bIsValid) Box = FBox2D(Land - FVector2D(500.f), Land + FVector2D(500.f));
	Ctr = Box.GetCenter();
	Ext = Box.GetExtent() + FVector2D(50.f);
	if (First && First->Mesh)
	{
		const FVector Bs = First->Mesh->GetBoundingBox().GetSize() * First->BaseScale;
		CloseSize = FMath::Max(25.f, FMath::Max(Bs.X, Bs.Y));   // its footprint seen from above
	}
	else CloseSize = 80.f;
	CloseTarget = First ? First->Foot + FVector(0.f, 0.f, 0.45f * First->Height) : FVector(Ctr, GroundZ);
}

namespace SproutBloomMath
{
	static FVector CatmullRom3(const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, float T)
	{
		const float T2 = T * T, T3 = T2 * T;
		return 0.5f * ((2.f * P1) + (-P0 + P2) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T2 + (-P0 + 3.f * P1 - 3.f * P2 + P3) * T3);
	}
}

void ASproutBloomDirector::CameraPose(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const
{
	const FVector Land(HeroLandXY.X, HeroLandXY.Y, GroundZ);
	if (T < Shot2Start)
	{
		// 1 (off by default): lying on the ground, looking up into the sky; a slow drift. Focus: the hero, high above.
		const float U = T / FMath::Max(0.1f, Shot2Start);
		OutLoc = Land + FVector(-420.f + 60.f * U, -90.f, 22.f);
		OutRot = FRotator(FMath::Lerp(60.f, 64.f, U), FMath::Lerp(6.f, 12.f, U), 0.f).Quaternion();
		OutFocus = Pieces.IsValidIndex(HeroIndex) ? FallerMid(Pieces[HeroIndex], T, true) : OutLoc + OutRot.GetForwardVector() * 800.f;
		return;
	}
	if (T < Shot3Start && Pieces.IsValidIndex(HeroIndex))
	{
		// 2: close beside the hero, following it down; it pops the moment it lands, and the camera eases back a little.
		const FSproutBloomPiece& H = Pieces[HeroIndex];
		const FVector CenterOffset = H.BaseRot.RotateVector(H.BaseScale * (H.LocalCenter - H.LocalPivot));
		const float V = H.FallSpeed;
		const float Left = FMath::Max(0.f, H.Land - T);
		const float C = 0.7f * V;
		const float Hs = FMath::Sqrt(Left * V * Left * V + C * C) - C;         // eases to a stop at the ground
		FVector Target = H.Foot + CenterOffset + FVector(0.f, 0.f, Hs);
		const FVector Sway = FallerMid(H, T, true) - FallerMid(H, T, false);
		Target += 0.35f * Sway;
		const float Pull = SBM::Smooth(H.Burst - 0.3f, H.Burst + 1.2f, T);
		const float Dist = H.Size * FMath::Lerp(2.2f, 3.2f, Pull);         // close beside it
		const float Pitch = FMath::Lerp(-4.f, -14.f, SBM::Smooth(H.Land - 1.5f, H.Burst + 1.f, T));
		const FRotator R(Pitch, 0.f, 0.f);
		OutRot = R.Quaternion();
		OutLoc = Target - R.Vector() * Dist;
		OutLoc.Z = FMath::Max(OutLoc.Z, GroundZ + 12.f);
		OutFocus = Target;
		return;
	}

	const FVector PcFwd = PosterCamRotation.Vector();
	if (T >= PosterCutTime)
	{
		// The poster composition (cut under full white); a very slow push in.
		FVector2D Ctr, Ext; FVector CT; float CS;
		ShotThreeKeys(CT, CS, Ctr, Ext);
		const FVector Field(Ctr.X, Ctr.Y, GroundZ + 40.f);
		const float PosterFocus = FMath::Max(300.f, FVector::DotProduct(Field - PosterCamLocation, PcFwd));
		OutLoc = PosterCamLocation + PcFwd * (30.f * SBM::Smooth(PosterCutTime, TotalDuration + 2.f, T));
		OutRot = PosterCamRotation.Quaternion();
		OutFocus = OutLoc + PcFwd * PosterFocus;
		return;
	}

	// 3: always looking straight down; the camera glides from one sprouting object to the next (Featured), staying close
	//    and widening only a little. It starts tight on the first bud and eases back as it opens.
	struct FKey { float Time; FVector Pos; float H; };
	TArray<FKey> Keys;
	for (int32 N = 0; N < Featured.Num(); ++N)
	{
		const FSproutBloomPiece& P = Pieces[Featured[N]];
		const FVector Bs = P.Mesh ? P.Mesh->GetBoundingBox().GetSize() * P.BaseScale : FVector(60.f);
		const float Foot = FMath::Max(25.f, FMath::Max(Bs.X, Bs.Y));
		const FVector At = P.Foot + FVector(0.f, 0.f, 0.45f * P.Height);
		if (N == 0) Keys.Add({ Shot3Start, At, FMath::Max(1.0f * Foot + 55.f, 0.55f * P.Height + 0.8f * Foot + 60.f) });     // starts close on the first bud
		else Keys.Add({ P.Birth + 0.9f, At, FMath::Max(1.25f * Foot + 70.f, 0.55f * P.Height + 0.8f * Foot + 60.f) });
	}
	if (Keys.Num() == 0) Keys.Add({ Shot3Start, Land, 200.f });
	if (Keys.Num() == 1) Keys.Add({ Keys[0].Time + 3.f, Keys[0].Pos + FVector(60.f, 0.f, 0.f), Keys[0].H });
	// Phantom keys on both ends, so the camera is already moving at the start and keeps drifting after the last one.
	{
		const FKey A = Keys[0], B = Keys[1];
		const FKey Y = Keys[Keys.Num() - 2], Z = Keys.Last();
		Keys.Insert({ A.Time - (B.Time - A.Time), A.Pos - (B.Pos - A.Pos), A.H }, 0);
		Keys.Add({ Z.Time + (Z.Time - Y.Time), Z.Pos + 0.15f * (Z.Pos - Y.Pos), Z.H });   // eases to a slow drift on the last one
	}
	auto KeyAt = [&](int32 J) -> const FKey& { return Keys[FMath::Clamp(J, 0, Keys.Num() - 1)]; };
	int32 I = 0;
	while (I < Keys.Num() - 2 && T >= Keys[I + 1].Time) ++I;
	// Never stops: a Catmull-Rom spline through the objects with a steady parameter (no easing at the keys).
	const float S = SBM::Clamp01((T - Keys[I].Time) / FMath::Max(0.05f, Keys[I + 1].Time - Keys[I].Time));
	FVector Target = SBM::CatmullRom3(KeyAt(I - 1).Pos, KeyAt(I).Pos, KeyAt(I + 1).Pos, KeyAt(I + 2).Pos, S);
	const FVector Hs = SBM::CatmullRom3(FVector(KeyAt(I - 1).H), FVector(KeyAt(I).H), FVector(KeyAt(I + 1).H), FVector(KeyAt(I + 2).H), S);
	float H = FMath::Max(40.f, Hs.X);
	H *= 1.f + 0.3f * SBM::Smooth(Shot3Start + 2.f, WhiteFadeEnd, T);        // widens just a little over the shot
	const float Yaw = PosterCamRotation.Yaw + 12.f * (1.f - SBM::Smooth(Shot3Start, WhiteFadeEnd, T));   // the poster's side of the objects, a slow turn
	const FRotator R(Shot3Pitch, Yaw, 0.f);                                     // from diagonally above
	OutRot = R.Quaternion();
	float Dist = 1.15f * H;
	// Never too close to any other grown object on the way: back away along the view until there is room.
	for (int32 Iter = 0; Iter < 3; ++Iter)
	{
		const FVector L = Target - R.Vector() * Dist;
		float Need = 0.f;
		for (const FSproutBloomPiece& P : Pieces)
		{
			if (P.Role != ESproutBloomRole::Item || T < P.Birth || !P.Mesh) continue;
			const FVector C = P.Foot + FVector(0.f, 0.f, 0.5f * P.Height);
			const float Room = SBM::Clamp01((T - P.Birth) / FMath::Max(0.1f, GrowSeconds)) * (0.9f * FMath::Max(P.Size, P.Height) + 40.f);
			const float D = FVector::Dist(L, C);
			if (D < Room) Need = FMath::Max(Need, Room - D);
		}
		if (Need <= 0.f) break;
		Dist += Need;
	}
	OutLoc = Target - R.Vector() * Dist;
	OutLoc.Z = FMath::Max(OutLoc.Z, GroundZ + 25.f);
	OutFocus = Target;
}

void ASproutBloomDirector::GetCameraPoseAt(float Seconds, FVector& OutLocation, FRotator& OutRotation)
{
	if (!bPlanBuilt) BuildPlan();
	FQuat Q; FVector F;
	CameraPose(FMath::Clamp(Seconds, 0.f, TotalDuration), OutLocation, Q, F);
	OutRotation = Q.Rotator();
}

void ASproutBloomDirector::GetFocusAt(float Seconds, float& OutDistance, float& OutAperture)
{
	if (!bPlanBuilt) BuildPlan();
	const float T = FMath::Clamp(Seconds, 0.f, TotalDuration);
	FVector L; FQuat Q; FVector F;
	CameraPose(T, L, Q, F);
	OutDistance = FMath::Max(20.f, FVector::DotProduct(F - L, Q.GetForwardVector()));
	if (T < Shot3Start) { OutAperture = 2.2f; return; }
	if (T >= PosterCutTime) { OutAperture = 8.f; return; }                    // the poster: (almost) all sharp
	// Shot 3: the focus is pulled onto the first bud just after the cut, shallow, so far things blur.
	const float Pull = SBM::Smooth(Shot3Start + 0.05f, Shot3Start + 0.7f, T);
	OutDistance *= FMath::Lerp(2.2f, 1.f, Pull);
	OutAperture = FMath::Lerp(2.0f, 2.8f, SBM::Smooth(Shot3Start, WhiteFadeStart, T));
}

void ASproutBloomDirector::GetLensAt(float Seconds, float& OutFocal, float& OutSensorOffset)
{
	const bool bPoster = Seconds >= PosterCutTime;
	OutFocal = bPoster ? PosterFocal : 30.f;
	OutSensorOffset = bPoster ? PosterSensorOffset : 0.f;
}

void ASproutBloomDirector::EvaluateOverlay(float T)
{
	UCineCameraComponent* Cam = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	if (!Cam) return;
	if (OverlayParent != Cam)
	{
		for (USceneComponent* C : { (USceneComponent*)WhiteComp.Get(), (USceneComponent*)LogoTextComp.Get(), (USceneComponent*)LogoPlaneComp.Get() })
			if (C) C->AttachToComponent(Cam, FAttachmentTransformRules::KeepRelativeTransform);
		OverlayParent = Cam;
	}
	const float Focal = FMath::Max(1.f, Cam->CurrentFocalLength);
	const float TanH = 0.5f * Cam->Filmback.SensorWidth / Focal;
	const float TanV = 0.5f * Cam->Filmback.SensorHeight / Focal;
	const float OffV = Cam->Filmback.SensorVerticalOffset / Focal;
	const FRotator Facing(0.f, 180.f, 0.f);          // text renders toward +X: turn it to face the lens
	const FRotator PlaneFacing(90.f, 0.f, 0.f);      // the plane's face (+Z) turned toward the lens
	auto FrameAt = [&](float D, float& W, float& Hh, float& Mid) { W = 2.f * D * TanH; Hh = 2.f * D * TanV; Mid = D * OffV; };

	// White: in at the end of shot 3, out over the poster composition. Shaped so the fade looks even although the
	// white is much brighter than the scene.
	if (WhiteComp)
	{
		const float Dn = T < WhiteOutStart ? SBM::Smooth(WhiteFadeStart, WhiteFadeEnd, T) : 1.f - SBM::Smooth(WhiteOutStart, WhiteOutStart + WhiteOutSeconds, T);
		const float E = FMath::Max(1.f, WhiteBrightness);
		const float Alpha = Dn <= 0.f ? 0.f : (Dn >= 1.f ? 1.f : Dn / (E * (1.f - Dn) + Dn));
		const bool bShow = Alpha > 1e-4f;
		if (bShow)
		{
			const float D = 6.f;                      // just past the near clip: nothing can come in front of it
			float W, Hh, Mid;
			FrameAt(D, W, Hh, Mid);
			WhiteComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid), PlaneFacing);
			WhiteComp->SetRelativeScale3D(FVector(1.5f * Hh / 100.f, 1.5f * W / 100.f, 1.f));
			if (WhiteMID)
			{
				WhiteMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(E, E, E, 1.f));
				WhiteMID->SetScalarParameterValue(TEXT("LogoOpacity"), Alpha);
			}
		}
		if (WhiteComp->IsVisible() != bShow) WhiteComp->SetVisibility(bShow);
	}

	// Logo: pops at the centre on the white, then moves to the top and stays there over the poster composition.
	// The image (the poster's logo block) is used when there is one; otherwise the placeholder text.
	{
		const float Since = T - LogoStartTime;
		const float Pop = Since < 0.f ? 0.f : (Since < 0.35f ? 1.12f * SBM::EaseOutCubic(Since / 0.35f) : 1.f + 0.12f * FMath::Exp(-6.f * (Since - 0.35f)) * FMath::Cos(2.f * PI * 1.4f * (Since - 0.35f)));
		const float Move = SBM::Smoother((T - LogoMoveTime) / 0.8f);
		const float Width = FMath::Lerp(LogoHeroWidth, LogoFinalWidth, Move) * Pop;
		const float Y = FMath::Lerp(0.45f, LogoFinalY, Move);
		const float Opacity = SBM::Smooth(0.f, 0.18f, Since);
		const bool bImage = LogoPlaneComp != nullptr && LogoTexture != nullptr;
		const float D = 4.5f;
		float FrameW, FrameH, Mid;
		FrameAt(D, FrameW, FrameH, Mid);
		if (LogoPlaneComp)
		{
			const bool bShow = bImage && Since >= 0.f && Width > 1e-3f;
			if (bShow)
			{
				const float Aspect = LogoTexture->GetSizeY() > 0 ? float(LogoTexture->GetSizeX()) / LogoTexture->GetSizeY() : 2.56f;
				const float WCm = Width * FrameW;
				LogoPlaneComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - Y) * FrameH), (PlaneFacing.Quaternion() * FQuat(FVector::UpVector, FMath::DegreesToRadians(LogoImageSpin))).Rotator());
				LogoPlaneComp->SetRelativeScale3D(FVector(-WCm / 100.f, -WCm / Aspect / 100.f, 1.f));   // width across, height up (the plane's V runs down)
				if (LogoImageMID)
				{
					const float B = FMath::Max(0.f, LogoImageBrightness);
					LogoImageMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(B, B, B, 1.f));
					LogoImageMID->SetScalarParameterValue(TEXT("LogoOpacity"), Opacity);
				}
			}
			if (LogoPlaneComp->IsVisible() != bShow) LogoPlaneComp->SetVisibility(bShow);
		}
		if (LogoTextComp)
		{
			const bool bShow = !bImage && Since >= 0.f && Width > 1e-3f;
			if (bShow)
			{
				LogoTextComp->SetText(FText::FromString(LogoText));
				LogoTextComp->SetWorldSize(10.f);
				const FVector Local = LogoTextComp->GetTextLocalSize();
				const float Scale = (Width * FrameW) / FMath::Max(1e-3f, FMath::Max(Local.Y, Local.X));
				LogoTextComp->SetRelativeLocationAndRotation(FVector(D, 0.f, Mid + (0.5f - Y) * FrameH), Facing);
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
}

TMap<FString, float> ASproutBloomDirector::GetKeyEventTimes()
{
	if (!bPlanBuilt) BuildPlan();
	TMap<FString, float> Out;
	Out.Add(TEXT("2 Follow"), Shot2Start);
	Out.Add(TEXT("Land"), HeroLandTime);
	Out.Add(TEXT("Burst"), HeroLandTime + BurstDelay);
	Out.Add(TEXT("3 Bloom"), Shot3Start);
	Out.Add(TEXT("White"), WhiteFadeStart);
	Out.Add(TEXT("Logo"), LogoStartTime);
	Out.Add(TEXT("Poster"), WhiteOutStart);
	return Out;
}

FString ASproutBloomDirector::DumpPlan()
{
	if (!bPlanBuilt) BuildPlan();
	int32 NF = 0, NS = 0, NI = 0, NJ = 0;
	for (const FSproutBloomPiece& P : Pieces)
	{
		if (P.Role == ESproutBloomRole::Spore) ++NS;
		else if (P.Role == ESproutBloomRole::Item) { ++NI; if (P.Mids.Num()) ++NJ; }
		else ++NF;
	}
	FString S = FString::Printf(TEXT("pieces %d: fallers %d, spores %d, poster items %d (%d with bud material)\n"), Pieces.Num(), NF, NS, NI, NJ);
	for (const FSproutBloomPiece& P : Pieces)
	{
		if (P.Role == ESproutBloomRole::Spore) continue;
		S += FString::Printf(TEXT("%s %s foot (%.0f, %.0f, %.0f) size %.0f land %.2f burst %.2f birth %.2f mids %d\n"),
			P.Role == ESproutBloomRole::Hero ? TEXT("HERO") : P.Role == ESproutBloomRole::Item ? TEXT("item") : TEXT("fall"),
			P.Mesh ? *P.Mesh->GetName() : TEXT("-"), P.Foot.X, P.Foot.Y, P.Foot.Z, P.Size, P.Land, P.Burst, P.Birth, P.Mids.Num());
	}
	return S;
}

// ====================================================================== colour (as in Poster Rain's 「色味」 settings)
void ASproutBloomDirector::ApplyColorGrade()
{
	UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	if (!Cine) return;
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

	// Fewer colours: a post-process material nudges each hue toward the nearest of a few hues. Only while playing or
	// rendering, so a runtime material instance is never saved into the level's camera.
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
