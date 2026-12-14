// SPROUT v5 FeatherFlutter (2026-12-13): the rain of objects drifting down like feathers or petals. See SproutRoll.h,
// "10. 落ち方". The original rain (FallMode Original) is untouched.
//
// Each piece falls straight down the world's vertical (never the camera's): slowly at first, then faster, settling on
// a steady speed (air drag), now and then held back by the air, swaying in small S curves (several waves, its own
// frequencies), leaning into its sway, turning slowly (at a varying speed), thin ones now and then turning right over.
// Near the floor the sway and the turn settle, it touches down softly, rocks a little and pops as the original rain does.
// The falling speed is worked out once in the plan (a table per piece); the pose is a closed-form function of the time,
// so any frame renders the same, at any frame rate.
//
// 日本語:
//   落ちる向きはいつも真下（世界の上下）。カメラが振り返っても変わりません。揺れ・回転・速さは物ごとに違い、形が薄い物ほど
//   ひらひらします。手前・中間・奥に分けて、使っているカメラのまわりに降らせます（レンズにぶつからない所だけ）。
#include "SproutRoll.h"

#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace SproutFlutterMath
{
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
	static FVector HorizontalUnit(FRandomStream& Rng)
	{
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		return FVector(FMath::Cos(A), FMath::Sin(A), 0.f);
	}
	/** the sway (cm, in the floor's plane) Tau seconds after its birth, and its speed */
	static FVector2D Sway(const FSproutFlutterMotion& M, float Tau, FVector2D* OutVel = nullptr)
	{
		const float A1 = M.W.X * Tau + M.Ph.X, A2 = M.W.Y * Tau + M.Ph.Y, B1 = M.W.Z * Tau + M.Ph.Z, B2 = M.W.W * Tau + M.Ph.W;
		const float Sa = M.AmpA * (FMath::Sin(A1) + 0.45f * FMath::Sin(A2));
		const float Sb = M.AmpB * (FMath::Sin(B1) + 0.35f * FMath::Sin(B2));
		if (OutVel)
		{
			const float Va = M.AmpA * (M.W.X * FMath::Cos(A1) + 0.45f * M.W.Y * FMath::Cos(A2));
			const float Vb = M.AmpB * (M.W.Z * FMath::Cos(B1) + 0.35f * M.W.W * FMath::Cos(B2));
			*OutVel = M.AxisA * Va + M.AxisB * Vb;
		}
		return M.AxisA * Sa + M.AxisB * Sb;
	}
	/** its own clock for the sway, drift and turn: runs at the normal rate in the air, then slows smoothly to a stop over
	 *  the last Calm seconds (rate = Smooth(0, Calm, time left)), so they calm down and never speed up before landing */
	static float EaseTime(const FSproutFlutterMotion& M, float Tau)
	{
		const float Calm = FMath::Max(0.05f, M.Calm);
		const float X = FMath::Max(0.f, M.Dur - FMath::Min(Tau, M.Dur)) / Calm;
		if (X <= 1.f) return M.Dur - Calm * (X * X * X - 0.5f * X * X * X * X);
		return Tau + 0.5f * Calm;
	}
	/** how high its bottom still is above the floor (cm) */
	static float DropAt(const FSproutFlutterMotion& M, float Tau)
	{
		const int32 N = M.Drop.Num();
		if (N < 2 || Tau >= M.Dur) return 0.f;
		const float X = Clamp01(Tau / FMath::Max(0.01f, M.Dur)) * (N - 1);
		const int32 I = FMath::Min(FMath::FloorToInt(X), N - 2);
		const float T = X - I;
		const float P0 = M.Drop[FMath::Max(0, I - 1)], P1 = M.Drop[I], P2 = M.Drop[I + 1], P3 = M.Drop[FMath::Min(N - 1, I + 2)];
		const float H = 0.5f * ((2.f * P1) + (-P0 + P2) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T * T + (-P0 + 3.f * P1 - 3.f * P2 + P3) * T * T * T);
		return FMath::Max(0.f, H);
	}
	/** its turn: round the vertical, leaning into its sway, the slow turnovers, and the little rock as it lands.
	 *  S = seconds since it landed (negative before). All settle to nothing at the landing, so it lands in its plan pose. */
	static FQuat Turn(const FSproutFlutterMotion& M, float Tau, float S)
	{
		const float C = Smooth(0.f, M.Calm, M.Dur - Tau);        // 1 in the air, 0 at the touch
		const float Te = EaseTime(M, Tau);
		auto Psi = [&M](float X) { return M.Spin * (X - (0.45f / FMath::Max(0.05f, M.SpinW)) * (FMath::Cos(M.SpinW * X + M.SpinPh) - FMath::Cos(M.SpinPh))); };
		const float Yaw = Psi(Te) - Psi(M.Dur);
		FVector2D V;
		Sway(M, Te, &V);
		const FVector Lean = FVector::CrossProduct(FVector::UpVector, FVector(V.X, V.Y, 0.f)) * (M.TiltK * C);
		float Over = 0.f;
		for (const float Tf : { M.Flip1, M.Flip2 })
			if (Tf > 0.f) Over += 2.f * PI * Smoother((Tau - (Tf - 0.45f)) / 0.9f);
		const float Rock = FMath::DegreesToRadians(M.Rock) * FMath::Exp(-6.f * FMath::Max(0.f, S)) * FMath::Sin(2.f * PI * 2.2f * S) * Smooth(-0.35f, 0.f, S);
		return FQuat(FVector::UpVector, FMath::DegreesToRadians(Yaw)) * FQuat::MakeFromRotationVector(Lean) * FQuat(M.FlipAxis, Over) * FQuat(M.RockAxis, Rock);
	}
	/** how far the centre is above the lowest corner (so a leaning piece never goes into the floor) */
	static float Lift(const FSproutFlutterMotion& M, const FVector& LocalCenter, const FQuat& R, const FVector& Scale)
	{
		float MinZ = 0.f;
		for (int32 K = 0; K < 8; ++K)
		{
			const FVector C((K & 1) ? M.BoxMax.X : M.BoxMin.X, (K & 2) ? M.BoxMax.Y : M.BoxMin.Y, (K & 4) ? M.BoxMax.Z : M.BoxMin.Z);
			MinZ = FMath::Min(MinZ, static_cast<float>(R.RotateVector(Scale * (C - LocalCenter)).Z));
		}
		return -MinZ;
	}
	/** a piece from a poster item (as the director's own helper does) */
	static void InitPiece(FSproutRollPiece& P, const FSproutRollItem& It)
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
			UMaterialInterface* Mat = (It.Materials.IsValidIndex(I) && It.Materials[I]) ? It.Materials[I].Get() : SM[I].MaterialInterface.Get();
			P.Materials.Add(Mat);
		}
		const FBox Box = P.Mesh->GetBoundingBox();
		P.LocalCenter = Box.GetCenter();
		P.LocalBottom = FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
		P.Height = Box.GetSize().Z * P.BaseScale.Z;
		P.Size = (Box.GetSize() * P.BaseScale).GetMax();
	}
}
namespace SFM = SproutFlutterMath;

bool ASproutRollDirector::FlutterPose(const FSproutRollPiece& P, float T, FTransform& Out, float& OutJellyTime, float& OutJellyAmp) const
{
	OutJellyTime = -1.f;
	OutJellyAmp = 0.f;
	const FSproutFlutterMotion& M = P.Flutter;
	const float Tau = T - P.Birth;
	if (Tau < 0.f || !P.Mesh) return false;
	// pops in (as the original rain), high up
	const float G = 1.08f * SFM::EaseOutCubic(Tau / 0.45f) - 0.08f * SFM::Smooth(0.45f, 0.8f, Tau);
	if (G < 1e-3f) return false;
	const float S = T - P.Land;
	float Gb = 1.f, Q = 0.f;
	if (S >= 0.f)
	{
		// down: a small soft squash, then the pop (as the original rain)
		Q = -0.1f * FMath::Exp(-4.5f * S) * FMath::Sin(2.f * PI * 2.4f * S);
		const float B = T - P.Burst;
		if (B >= 0.f)
		{
			if (B < 0.165f) { const float U = B / 0.165f; Gb = 1.f + 0.3f * FMath::Sin(0.5f * PI * U); Q += -0.08f * U; }
			else if (B < 0.3f) { const float K = (B - 0.165f) / 0.135f; Gb = 1.3f * FMath::Square(1.f - K); Q += -0.08f; }
			else return false;
		}
		OutJellyTime = S;
		OutJellyAmp = 0.04f + 0.18f * FMath::Exp(-1.6f * S);
	}
	else
	{
		OutJellyTime = Tau;
		OutJellyAmp = 0.05f;
	}
	if (G * Gb < 1e-3f) return false;
	const FQuat R = SFM::Turn(M, Tau, S) * P.BaseRot;
	const FVector Scale = P.BaseScale * SFM::Squash(G * Gb, Q);
	// sways and drifts about the spot it lands on; the sway settles (to nothing) before it touches down
	const float C = SFM::Smooth(0.f, M.Calm, M.Dur - Tau);
	const float Tw = SFM::EaseTime(M, Tau);
	const FVector2D Off = SFM::Sway(M, Tw) * C + M.Drift * (Tw - M.Dur);
	const float Hop = (S > 0.f && S < 0.28f) ? M.Hop * FMath::Sin(PI * S / 0.28f) : 0.f;
	// high up it falls about its centre (no bobbing as it turns over); near the floor it is lifted so no corner goes in
	const float Drop = SFM::DropAt(M, Tau);
	const float LiftRest = SFM::Lift(M, P.LocalCenter, P.BaseRot, Scale);
	const float LiftNow = SFM::Lift(M, P.LocalCenter, R, Scale);
	const float Lift = FMath::Lerp(LiftRest, LiftNow, 1.f - SFM::Smooth(0.f, FMath::Max(20.f, P.Size), Drop));
	const FVector Center(P.Foot.X + Off.X, P.Foot.Y + Off.Y, GroundZ + Drop + Hop + Lift);
	Out = SFM::ComposeAt(P.LocalCenter, Center, R, Scale);
	return true;
}

FVector ASproutRollDirector::RainCenterAt(const FSproutRollPiece& P, float T) const
{
	FTransform X;
	float J1, J2;
	if (P.bFlutter && FlutterPose(P, T, X, J1, J2)) return X.TransformPosition(P.LocalCenter);
	return P.Foot + FVector(0.f, 0.f, 0.5f * P.Height);
}

void ASproutRollDirector::BuildFlutterRain(const TArray<int32>& SkyPool)
{
	const FSproutFlutterSettings& F = Flutter;
	if (SkyPool.Num() == 0) return;
	FRandomStream Rng(F.RandomSeed);

	// the camera in use, every 0.1 s (the rain is laid out round it; it never comes into the lens)
	constexpr float Dt = 0.1f;
	const int32 NC = FMath::CeilToInt(PosterCutTime / Dt) + 2;
	TArray<FVector> CL;
	TArray<FQuat> CQ;
	TArray<float> CF;
	{
		TGuardValue<bool> Real(bPlanningCamera, false);
		for (int32 K = 0; K < NC; ++K)
		{
			const float Tc = FMath::Min(K * Dt, PosterCutTime - 0.01f);
			FVector L, Fo;
			FQuat Q;
			CameraPose(Tc, L, Q, Fo);
			CL.Add(L);
			CQ.Add(Q);
			CF.Add(ActiveFocal(Tc));
		}
	}
	auto Cam = [&](float Tc, FVector& L, FQuat& Q, float& Fo)
	{
		const float X = FMath::Clamp(Tc / Dt, 0.f, float(NC - 1) - 1e-3f);
		const int32 I = FMath::FloorToInt(X);
		const float A = X - I;
		L = FMath::Lerp(CL[I], CL[I + 1], A);
		Q = FQuat::Slerp(CQ[I], CQ[I + 1], A);
		Fo = FMath::Lerp(CF[I], CF[I + 1], A);
	};
	const UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	const float SensorW = Cine ? Cine->Filmback.SensorWidth : 24.f, SensorH = Cine ? Cine->Filmback.SensorHeight : 42.67f;
	const bool bHideFill = CamHidesFill();

	// one falling piece of its own (mesh, size, motion, times from its birth Tb); the stream's draws in the order they
	// always were
	TArray<int32> Recent;
	auto MakePiece = [&](FRandomStream& Rs, const FVector2D& SizeR, float Tb, FSproutRollPiece& P, int32& Pick) -> bool
	{
			Pick = SkyPool[Rs.RandHelper(SkyPool.Num())];
			for (int32 K = 0; K < 6 && Recent.Contains(Pick); ++K) Pick = SkyPool[Rs.RandHelper(SkyPool.Num())];

			SFM::InitPiece(P, SkyItems[Pick]);
			if (!P.Mesh) return false;
			const float Target = Rs.FRandRange(SizeR.X, SizeR.Y);
			P.BaseScale *= Target / FMath::Max(1.f, P.Size);
			P.Height *= Target / FMath::Max(1.f, P.Size);
			P.Size = Target;
			const FVector* MSp = F.MeshScale.Find(P.Mesh);
			const FVector MS = MSp ? *MSp : FVector(1.f);

			// its own motion
			FSproutFlutterMotion M;
			const FBox Box = P.Mesh->GetBoundingBox();
			M.BoxMin = Box.Min;
			M.BoxMax = Box.Max;
			{
				FVector E = (Box.GetSize() * P.BaseScale).GetAbs();
				float Dm[3] = { (float)E.X, (float)E.Y, (float)E.Z };
				if (Dm[0] > Dm[1]) Swap(Dm[0], Dm[1]);
				if (Dm[1] > Dm[2]) Swap(Dm[1], Dm[2]);
				if (Dm[0] > Dm[1]) Swap(Dm[0], Dm[1]);
				M.Flat = FMath::Clamp(1.25f * (1.f - Dm[0] / FMath::Max(1.f, Dm[1])), 0.f, 1.f);
			}
			const float Shape = 0.45f + 0.55f * M.Flat;              // round or thick ones sway and turn less
			M.Dur = Rs.FRandRange(F.FallSeconds.X, FMath::Max(F.FallSeconds.X, F.FallSeconds.Y));
			const float Vt = FMath::Max(5.f, Rs.FRandRange(F.FallSpeedMin, FMath::Max(F.FallSpeedMin, F.FallSpeedMax)) * MS.X * (1.1f - 0.25f * M.Flat));
			const FVector Ax = SFM::HorizontalUnit(Rs);
			M.AxisA = FVector2D(Ax.X, Ax.Y);
			M.AxisB = FVector2D(-Ax.Y, Ax.X);
			M.AmpA = F.FlutterAmplitude * MS.Y * Shape * Rs.FRandRange(0.7f, 1.3f);
			M.AmpB = M.AmpA * Rs.FRandRange(0.35f, 0.75f);
			const float W0 = 2.f * PI * FMath::Max(0.02f, F.FlutterFrequency) * Rs.FRandRange(0.7f, 1.3f);
			M.W = FVector4f(W0, W0 * Rs.FRandRange(1.8f, 2.6f), W0 * Rs.FRandRange(0.55f, 0.85f), W0 * Rs.FRandRange(1.5f, 2.2f));
			M.Ph = FVector4f(Rs.FRandRange(0.f, 2.f * PI), Rs.FRandRange(0.f, 2.f * PI), Rs.FRandRange(0.f, 2.f * PI), Rs.FRandRange(0.f, 2.f * PI));
			const FVector Dv = SFM::HorizontalUnit(Rs) * (F.DriftStrength * Rs.FRandRange(0.3f, 1.f));
			M.Drift = FVector2D(Dv.X, Dv.Y);
			M.Spin = Rs.FRandRange(F.RotationSpeedMin, FMath::Max(F.RotationSpeedMin, F.RotationSpeedMax)) * MS.Z * (0.5f + 0.5f * Shape) * (Rs.FRand() < 0.5f ? -1.f : 1.f);
			M.SpinW = 2.f * PI * Rs.FRandRange(0.15f, 0.35f);
			M.SpinPh = Rs.FRandRange(0.f, 2.f * PI);
			const float VRef = FMath::Max(1.f, M.AmpA * W0);
			const float VTop = FMath::Max(1.f, FMath::Sqrt(FMath::Square(M.AmpA * (M.W.X + 0.45f * M.W.Y)) + FMath::Square(M.AmpB * (M.W.Z + 0.35f * M.W.W))));
			M.TiltK = FMath::DegreesToRadians(F.TiltAmplitude) * (0.3f + 0.7f * M.Flat) / VTop;      // (at most TiltAmplitude)
			M.Calm = 0.6f + 1.2f * FMath::Clamp(F.RotationDamping, 0.f, 2.f);
			M.FlipAxis = SFM::HorizontalUnit(Rs);
			M.RockAxis = SFM::HorizontalUnit(Rs);
			if (M.Flat > 0.45f && M.Dur > M.Calm + 2.2f && Rs.FRand() < 0.8f)
			{
				M.Flip1 = Rs.FRandRange(0.9f, M.Dur - M.Calm - 0.8f);
				if (Rs.FRand() < 0.3f)
				{
					const float F2 = Rs.FRandRange(0.9f, M.Dur - M.Calm - 0.8f);
					if (FMath::Abs(F2 - M.Flip1) > 1.4f) M.Flip2 = F2;
				}
			}
			M.Rock = 10.f * FMath::Clamp(F.BounceStrength, 0.f, 1.f) * (0.4f + 0.6f * M.Flat);
			M.Hop = 5.f * FMath::Clamp(F.BounceStrength, 0.f, 1.f);
			// the falling speed: from rest up to its own steady speed (drag), held back now and then by the air, a little
			// faster while it leans hard (edge on), and softly slower over the last second or so before the floor
			{
				const float G1 = Rs.FRandRange(0.5f, 1.1f), G2 = Rs.FRandRange(1.3f, 2.4f), GP1 = Rs.FRandRange(0.f, 2.f * PI), GP2 = Rs.FRandRange(0.f, 2.f * PI);
				const float Drag = FMath::Max(0.05f, F.AirResistance), Land = FMath::Clamp(F.LandingDamping, 0.f, 0.98f), Noise = FMath::Clamp(F.NoiseStrength, 0.f, 0.9f);
				auto Speed = [&](float X)
				{
					float V = Vt * (1.f - FMath::Exp(-X * Drag));
					V *= 1.f - Land * FMath::Exp(-(M.Dur - X) / 0.7f);
					const float Gm = 0.5f + 0.5f * (0.6f * FMath::Sin(G1 * X + GP1) + 0.4f * FMath::Sin(G2 * X + GP2));
					V *= 1.f - Noise * Gm * Gm * Gm;
					FVector2D Sv;
					SFM::Sway(M, X, &Sv);
					V *= 1.f + 0.25f * M.Flat * (FMath::Clamp(Sv.Size() / VRef, 0.f, 1.5f) - 0.5f);
					return FMath::Min(V, FMath::Max(5.f, F.TerminalVelocity));
				};
				constexpr int32 N = 97, Sub = 16;
				M.Drop.SetNum(N);
				M.Drop[N - 1] = 0.f;
				const float H = M.Dur / (N - 1);
				for (int32 K = N - 2; K >= 0; --K)
				{
					float Sum = 0.f;
					for (int32 J = 0; J < Sub; ++J) Sum += Speed(H * (K + (J + 0.5f) / Sub));
					M.Drop[K] = M.Drop[K + 1] + Sum * H / Sub;
				}
			}

			P.Role = ESproutRollRole::Rain;
			P.bFlutter = true;
			P.Flutter = M;
			P.FallSpeed = Vt;
			P.Phase = Rs.FRand();
			P.BaseRot = FQuat(FVector::UpVector, Rs.FRandRange(0.f, 2.f * PI));       // (upright, as the original rain)
			P.Birth = Tb;
			P.Land = Tb + M.Dur;
			P.Burst = P.Land + F.PopDelay * Rs.FRandRange(0.8f, 1.3f);
			if (const FLinearColor* Col = MainColors.Find(P.Mesh)) P.Color = *Col;
		return true;
	};

	// room for it all through its life (from the lens, the Earth, the sprouts and the other falling pieces)
	auto Room = [&](const FSproutRollPiece& P, const FVector2D& XY) -> bool
	{
			// room all through its life: from the lens (so the camera never has to dodge it), the Earth, the sprouts,
			// and the rain already placed; and never over the Earth for long
			bool bOk = true;
			float Cover = 0.f;
			const float TEnd = FMath::Min(P.Burst + 0.3f, PosterCutTime - 0.01f);
			for (float Tc = P.Birth; Tc <= TEnd && bOk; Tc += 0.1f)
			{
				const FVector C = RainCenterAt(P, Tc);
				FVector Lc;
				FQuat Qc;
				float Fc;
				Cam(Tc, Lc, Qc, Fc);
				if (FVector::Dist(C, Lc) < 0.55f * P.Size + 45.f + 30.f) { bOk = false; break; }
				if (Tc >= CrossTime - 0.15f && Tc <= CrossTime + CrossSeconds + 0.15f)
				{
					FVector Dx = C - (Lc + Qc.GetForwardVector() * CrossDistance);
					Dx -= Qc.GetUpVector() * FVector::DotProduct(Dx, Qc.GetUpVector());       // (it sweeps up and down the frame)
					if (Dx.Size() < 0.5f * (CrossSize + P.Size) + 25.f) { bOk = false; break; }
				}
				const FVector E = EarthCenterAt(Tc, true);
				if (FVector::Dist(C, E) < EarthRadius + 0.5f * P.Size + 25.f) { bOk = false; break; }
				if (Tc < WhiteFadeStart)
				{
					const FVector Vo = C - Lc, Ve = E - Lc;
					const float Do = Vo.Size(), De = Ve.Size();
					if (Do < De && Do > 1.f && De > 1.f)
					{
						const float Ang = FMath::Acos(FMath::Clamp(FVector::DotProduct(Vo / Do, Ve / De), -1.f, 1.f));
						if (Ang < FMath::Atan(0.5f * P.Size / Do) + 0.7f * FMath::Atan(EarthRadius / De)) Cover += 0.1f;
					}
				}
				for (const FSproutRollPiece& O : Pieces)
				{
					if (O.Role == ESproutRollRole::Sprout && !(O.bFill && bHideFill) && O.Birth < Tc)
					{
						if (FVector::Dist(C, O.Foot + FVector(0.f, 0.f, 0.5f * O.Height)) < 0.5f * (P.Size + 0.8f * O.Size)) { bOk = false; break; }
					}
				}
			}
			if (!bOk || Cover > F.MaxCoverSeconds) return false;
			for (const FSproutRollPiece& O : Pieces)
			{
				if (O.Role != ESproutRollRole::Sprout && O.Role != ESproutRollRole::Rain) continue;
				if (O.Role == ESproutRollRole::Rain && (O.Burst + 0.5f < P.Land || P.Burst + 0.5f < O.Land)) continue;     // not down at the same time
				if (FVector2D::Distance(FVector2D(O.Foot.X, O.Foot.Y), XY) < 0.5f * (P.Size + O.Size) + 12.f) { bOk = false; break; }
			}
			return bOk;
	};

	float Tb = F.StartTime;
	int32 Made = 0, Dropped = 0;
	while (Tb < F.EndTime && Made < 200)
	{
		bool bPlaced = false;
		for (int32 Try = 0; Try < 30 && !bPlaced; ++Try)
		{
			// near, middle or far from the lens (each its own size)
			const float Band = Rng.FRand();
			const int32 Kind = Band < F.NearShare ? 0 : (Band > 1.f - F.FarShare ? 2 : 1);
			const FVector2D DistR = Kind == 0 ? F.NearDistance : (Kind == 2 ? F.FarDistance : F.MidDistance);
			const FVector2D SizeR = Kind == 0 ? F.NearSize : (Kind == 2 ? F.FarSize : F.MidSize);
			FSproutRollPiece P;
			int32 Pick = INDEX_NONE;
			if (!MakePiece(Rng, SizeR, Tb, P, Pick)) continue;

			// where: in the frame (some way into its fall), at that distance from the lens, landing straight below
			const float Tm = FMath::Min(P.Birth + P.Flutter.Dur * Rng.FRandRange(0.3f, 0.65f), FMath::Max(P.Birth + 0.5f, WhiteFadeStart - 0.4f));
			FVector L;
			FQuat Q;
			float Fo;
			Cam(Tm, L, Q, Fo);
			const FVector Fw = Q.GetForwardVector();
			FVector2D Fh(Fw.X, Fw.Y);
			if (Fh.Size() < 0.15f) Fh = SFM::YawDir(Q.Rotator().Yaw);
			Fh.Normalize();
			const float Dd = Rng.FRandRange(DistR.X, DistR.Y);
			const float U = Rng.FRandRange(-0.85f, 0.85f);
			const FVector2D XY = FVector2D(L.X, L.Y) + Fh * Dd + FVector2D(-Fh.Y, Fh.X) * (U * Dd * 0.5f * SensorW / FMath::Max(1.f, Fo));
			P.Foot = FVector(XY.X, XY.Y, GroundZ);

			// on screen at that moment?
			{
				const FVector V = RainCenterAt(P, Tm) - L;
				const float X = FVector::DotProduct(V, Q.GetForwardVector());
				if (X < 60.f) continue;
				const float Uu = FVector::DotProduct(V, Q.GetRightVector()) / X / (0.5f * SensorW / Fo);
				const float Vv = FVector::DotProduct(V, Q.GetUpVector()) / X / (0.5f * SensorH / Fo);
				if (FMath::Abs(Uu) > 0.95f || FMath::Abs(Vv) > 0.95f) continue;
			}
			if (!Room(P, XY)) continue;
			Pieces.Add(P);
			Recent.Add(Pick);
			if (Recent.Num() > 3) Recent.RemoveAt(0);
			++Made;
			bPlaced = true;
		}
		if (!bPlaced) ++Dropped;
		// sparse at first, more and more
		const float Ramp = FMath::Lerp(F.DensityRamp.X, F.DensityRamp.Y, SFM::Smooth(F.StartTime, F.EndTime, Tb));
		Tb += FMath::Max(0.05f, F.SpawnInterval * FMath::Max(0.05f, Ramp) * (1.f + FMath::Clamp(F.SpawnIntervalRandomness, 0.f, 0.95f) * Rng.FRandRange(-1.f, 1.f)));
	}
	// 15 Flythrough: a few drift down right beside the lens while it surges (they fall slowly; the lens rushes past)
	int32 NearMade = 0;
	const int32 NearN = IsFlyCam() ? FMath::Clamp(ArcSettings().NearFallCount, 0, 12) : 0;
	if (NearN > 0)
	{
		const FSproutArcCamSettings& A = ArcSettings();
		float S0, S1;
		FlySurgeWindow(S0, S1);
		FRandomStream Rn(F.RandomSeed + 4049);
		for (int32 I = 0; I < NearN; ++I)
		{
			for (int32 Try = 0; Try < 40; ++Try)
			{
				const float Tp = FMath::Lerp(S0, S1, (I + Rn.FRandRange(0.15f, 0.85f)) / NearN);
				FVector L0, L1, L;
				FQuat Qx, Q;
				float Fx, Fo;
				Cam(Tp - 0.05f, L0, Qx, Fx);
				Cam(Tp + 0.05f, L1, Qx, Fx);
				Cam(Tp, L, Q, Fo);
				FVector2D Vh(L1 - L0);
				if (Vh.Size() < 1.f) Vh = FVector2D(Q.GetForwardVector());
				Vh.Normalize();
				const FVector2D Rt(-Vh.Y, Vh.X);
				FSproutRollPiece P;
				int32 Pick = INDEX_NONE;
				if (!MakePiece(Rn, F.NearSize, 0.f, P, Pick)) continue;
				const float Sd = ((I + Try) % 2) ? 1.f : -1.f;
				const FVector2D XY = FVector2D(L) + Rt * (Sd * Rn.FRandRange(A.NearFallLateral.X, FMath::Max(A.NearFallLateral.X, A.NearFallLateral.Y))) + Vh * Rn.FRandRange(-30.f, 30.f);
				P.Foot = FVector(XY.X, XY.Y, GroundZ);
				// born so that it is about at the lens's height (a little lower: the lens looks down) as the lens goes by
				const float Want = L.Z - Rn.FRandRange(10.f, 70.f);
				const float Dur = P.Land - P.Birth, PopAfter = P.Burst - P.Land;
				float BestB = Tp - 0.5f * Dur, BestErr = 1e9f;
				for (float Fr = 0.08f; Fr <= 0.92f; Fr += 0.02f)
				{
					P.Birth = Tp - Fr * Dur;
					P.Land = P.Birth + Dur;
					const float Err = FMath::Abs(RainCenterAt(P, Tp).Z - Want);
					if (Err < BestErr) { BestErr = Err; BestB = P.Birth; }
				}
				P.Birth = BestB;
				P.Land = BestB + Dur;
				P.Burst = P.Land + PopAfter;
				if (BestErr > 40.f || P.Birth < 0.3f) continue;
				if (!Room(P, XY)) continue;
				Pieces.Add(P);
				++NearMade;
				break;
			}
		}
	}
	UE_LOG(LogTemp, Log, TEXT("SPROUT v5 FeatherFlutter: %d pieces (%d spots with no room), %d of %d beside the lens"), Made, Dropped, NearMade, NearN);
}
