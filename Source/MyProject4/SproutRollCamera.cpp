// SPROUT v5 camera work (2026-12-13): eleven camera modes (00 = the original camera), four combined sequences, and
// preview keys while playing. See SproutRoll.h, "9. カメラワーク".
//
// The camera is still a closed-form function of the timeline (as everything in the director): it only reads the
// Earth's path, the plan and these settings, so a Level Sequence can bake it and Movie Render Queue renders exactly
// what the editor shows, at any frame rate. Nothing here moves the Earth, the band or the objects: the plan is always
// laid out for the original camera (CameraPoseOriginal), whatever camera is used.
//
// 日本語:
//   カメラの位置と見る点は、地球の位置・進む向き・速さ・道の曲がり・地球の大きさ・時刻・モードから毎フレーム計算します。
//   地球のメッシュの回転にはついていきません。モードの切り替わりは、地球のまわりを回るように滑らかにつなぎます。
#include "SproutRoll.h"

#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "Components/InputComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Misc/CommandLine.h"
#include "UObject/UObjectHash.h"
#include "InputCoreTypes.h"

namespace SproutCamMath
{
	constexpr float SensorW = 24.f;
	constexpr float SensorH = 24.f * 16.f / 9.f;
	constexpr float NoDofAperture = 16.f;     // depth of field off: deep focus (the exposure follows the aperture)

	static float Clamp01(float X) { return FMath::Clamp(X, 0.f, 1.f); }
	static float Smoother(float T)
	{
		T = Clamp01(T);
		return T * T * T * (T * (6.f * T - 15.f) + 10.f);
	}
	static float Smooth(float A, float B, float X)
	{
		const float T = Clamp01((X - A) / FMath::Max(1e-4f, B - A));
		return T * T * (3.f - 2.f * T);
	}
	static FVector2D YawDir(float YawDeg)
	{
		const float R = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(R), FMath::Sin(R));
	}
	static FVector Dir3(float YawDeg, float ElevDeg)
	{
		const float Y = FMath::DegreesToRadians(YawDeg), E = FMath::DegreesToRadians(ElevDeg);
		return FVector(FMath::Cos(E) * FMath::Cos(Y), FMath::Cos(E) * FMath::Sin(Y), FMath::Sin(E));
	}
	static float AngleLerp(float A, float B, float W) { return A + FMath::FindDeltaAngleDegrees(A, B) * W; }
	static float TanH(float Focal) { return 0.5f * SensorW / FMath::Max(1.f, Focal); }
	static float TanV(float Focal) { return 0.5f * SensorH / FMath::Max(1.f, Focal); }
	/** a cycle that fits the window a whole number of times (or the whole window when it is short or 0) */
	static float EffCycle(float Window, float Cycle)
	{
		if (Cycle < 0.1f || Window < 1.5f * Cycle) return Window;
		return Window / FMath::Max(1.f, FMath::RoundToFloat(Window / Cycle));
	}
	static float CatmullRom(const float* K, int32 N, float X)
	{
		X = FMath::Clamp(X, 0.f, float(N - 1));
		const int32 I = FMath::Min(FMath::FloorToInt(X), N - 2);
		const float T = X - I;
		const float P0 = K[FMath::Max(0, I - 1)], P1 = K[I], P2 = K[I + 1], P3 = K[FMath::Min(N - 1, I + 2)];
		return 0.5f * ((2.f * P1) + (-P0 + P2) * T + (2.f * P0 - 5.f * P1 + 4.f * P2 - P3) * T * T + (-P0 + 3.f * P1 - 3.f * P2 + P3) * T * T * T);
	}
	/** 1 = looks (almost) straight down, 0 = an ordinary view (pitch above about -60 deg) */
	static float Steep(const FSproutCamPose& P)
	{
		const FVector F = (P.Aim - P.Loc).GetSafeNormal();
		return F.IsZero() ? 0.f : 1.f - Smooth(0.05f, 0.5f, F.Size2D());
	}
	static float AngleAround(const FVector& Loc, const FVector& Around) { return FMath::RadiansToDegrees(FMath::Atan2(Loc.Y - Around.Y, Loc.X - Around.X)); }
	/** the turn from A to B (degrees), taken the same way round as RefTurn (so it never flips to the other side mid-blend) */
	static float TurnNear(float A, float B, float RefTurn) { return RefTurn + FMath::FindDeltaAngleDegrees(RefTurn, FMath::FindDeltaAngleDegrees(A, B)); }
	/** two camera states mixed: the place goes round the Earth (radius, angle, height), not through it. RefTurn/RefYawTurn:
	 *  which way round, fixed for the whole blend (worked out at its start) */
	static FSproutCamPose Blend(const FSproutCamPose& A, const FSproutCamPose& B, float W, const FVector& Around, float RefTurn, float RefYawTurn)
	{
		if (W <= 0.f) return A;
		if (W >= 1.f) return B;
		FSproutCamPose P;
		const FVector OA = A.Loc - Around, OB = B.Loc - Around;
		const float RA = OA.Size2D(), RB = OB.Size2D();
		const float AA = AngleAround(A.Loc, Around), AB = AngleAround(B.Loc, Around);
		const float R = FMath::Lerp(RA, RB, W);
		const float Ang = FMath::DegreesToRadians(AA + TurnNear(AA, AB, RefTurn) * W);
		P.Loc = Around + FVector(R * FMath::Cos(Ang), R * FMath::Sin(Ang), FMath::Lerp(OA.Z, OB.Z, W));
		P.Aim = FMath::Lerp(A.Aim, B.Aim, W);
		P.Focus = FMath::Lerp(A.Focus, B.Focus, W);
		P.Roll = FMath::Lerp(A.Roll, B.Roll, W);
		P.Focal = FMath::Lerp(A.Focal, B.Focal, W);
		P.Aperture = FMath::Exp(FMath::Lerp(FMath::Loge(FMath::Max(0.5f, A.Aperture)), FMath::Loge(FMath::Max(0.5f, B.Aperture)), W));
		P.YawHint = A.YawHint + TurnNear(A.YawHint, B.YawHint, RefYawTurn) * W;
		P.Clamp = FMath::Lerp(A.Clamp, B.Clamp, W);
		// the frame's top is mixed directly: working it out from the mixed aim spins the
		// picture when one of the two looks almost straight down
		// (A/B.ShownUp: the top each shot shows, OwnUp: the plain top of its view; set by CamPrepUp)
		if (!A.ShownUp.IsZero() && !B.ShownUp.IsZero())
		{
			P.Up = (A.ShownUp * (1.f - W) + B.ShownUp * W).GetSafeNormal();
			if (P.Up.IsZero()) P.Up = A.ShownUp;
			P.UpDev = (A.ShownUp - A.OwnUp) * (1.f - W) + (B.ShownUp - B.OwnUp) * W;
			// the mixed top only where a side looks steeply down; two ordinary shots keep the level horizon (as before)
			P.UpWeight = FMath::Max(Steep(A), Steep(B));
		}
		return P;
	}
	/** the way round from A to B for Blend at time T: the shortest way at the blend's start Ts, then followed in small fixed
	 *  steps up to T (so a pose that sweeps far round the Earth during the blend never wraps to the other side).
	 *  PoseA/PoseB/Around: functions of time. Closed form in T (fixed steps), so it stays the same in every render. */
	template <typename FA, typename FB, typename FC>
	static void BlendRefs(const FA& PoseA, const FB& PoseB, const FC& Around, float Ts, float T, float& OutTurn, float& OutYawTurn)
	{
		FSproutCamPose A = PoseA(Ts), B = PoseB(Ts);
		FVector C = Around(Ts);
		float AngA = AngleAround(A.Loc, C), AngB = AngleAround(B.Loc, C);
		OutTurn = FMath::FindDeltaAngleDegrees(AngA, AngB);
		OutYawTurn = FMath::FindDeltaAngleDegrees(A.YawHint, B.YawHint);
		if (T <= Ts) return;
		constexpr int32 Steps = 8;
		for (int32 I = 1; I <= Steps; ++I)
		{
			const float Ti = FMath::Lerp(Ts, T, float(I) / Steps);
			const FSproutCamPose A2 = PoseA(Ti), B2 = PoseB(Ti);
			C = Around(Ti);
			const float AngA2 = AngleAround(A2.Loc, C), AngB2 = AngleAround(B2.Loc, C);
			OutTurn += FMath::FindDeltaAngleDegrees(AngB, AngB2) - FMath::FindDeltaAngleDegrees(AngA, AngA2);
			OutYawTurn += FMath::FindDeltaAngleDegrees(B.YawHint, B2.YawHint) - FMath::FindDeltaAngleDegrees(A.YawHint, A2.YawHint);
			AngA = AngA2; AngB = AngB2; A = A2; B = B2;
		}
	}
}
namespace SRCM = SproutCamMath;

// ====================================================================== defaults

void ASproutRollDirector::SetupCameraDefaults()
{
	// (the scene's haze starts at 9 m and is thick: whatever the camera looks at stays within about 10.5 m of it;
	//  wide views come from a wider lens instead of more distance)
	auto M = [](float Dist, float Pitch, float YawOff, float Focal, float Lag, float Ahead)
	{
		FSproutCamModeSettings S;
		S.CameraDistance = Dist;
		S.CameraPitch = Pitch;
		S.CameraYawOffset = YawOff;
		S.FocalLength = Focal;
		S.FollowLag = Lag;
		S.LookAheadDistance = Ahead;
		S.EndPitch = Pitch;
		return S;
	};
	// 01 behind, a little to the lit side; the Earth a little above the middle, the new band spread out in front of it
	Cam01_RearFollow = M(900.f, -26.f, 20.f, 35.f, 0.5f, 300.f);
	Cam01_RearFollow.TargetScreenPosition = FVector2D(0.f, 0.22f);
	// 02 beside it, low; room ahead of it in the frame
	Cam02_SideTracking = M(1000.f, -8.f, 90.f, 35.f, 0.f, 0.f);
	Cam02_SideTracking.TargetScreenPosition = FVector2D(0.3f, -0.05f);
	// 03 stands still while the Earth crosses the frame, then moves on to the next place
	Cam03_FixedObservation = M(950.f, -30.f, 100.f, 32.f, 0.f, 0.f);
	Cam03_FixedObservation.CycleSeconds = 4.5f;
	Cam03_FixedObservation.AllowOffscreen = true;
	// 04 from the side round to behind it
	Cam04_Orbit = M(850.f, -24.f, 90.f, 35.f, 0.35f, 150.f);
	Cam04_Orbit.OrbitAngle = 135.f;
	// 05 rises and looks down on the whole band
	Cam05_WorldReveal = M(900.f, -30.f, 25.f, 24.f, 0.4f, 0.f);
	Cam05_WorldReveal.EndDistance = 1250.f;
	Cam05_WorldReveal.EndPitch = -85.f;
	Cam05_WorldReveal.CycleSeconds = 6.f;
	Cam05_WorldReveal.AllowOffscreen = true;
	// 06 low among the objects, weaving a little
	Cam06_ForegroundFlythrough = M(650.f, -5.f, 45.f, 30.f, 0.35f, 120.f);
	Cam06_ForegroundFlythrough.WeaveDeg = 25.f;
	Cam06_ForegroundFlythrough.CycleSeconds = 5.f;
	// 07 ahead of it, backing off less and less: the Earth rolls up to the lens (big, never the whole frame)
	Cam07_FrontApproach = M(950.f, -16.f, 165.f, 35.f, 0.3f, 0.f);
	Cam07_FrontApproach.EndDistance = 450.f;
	Cam07_FrontApproach.CycleSeconds = 6.f;
	// 08 falls behind and catches up
	Cam08_DelayedFollow = M(950.f, -32.f, 140.f, 35.f, 1.4f, 0.f);
	Cam08_DelayedFollow.CycleSeconds = 6.f;
	Cam08_DelayedFollow.AllowOffscreen = true;
	// 09 looks back along the band and returns to the Earth
	Cam09_TrailFocus = M(1050.f, -50.f, 110.f, 28.f, 0.3f, 0.f);
	Cam09_TrailFocus.TrailDistance = 1000.f;
	Cam09_TrailFocus.AllowOffscreen = true;
	// 10 high, down close, low alongside, up wide, back in (CameraPitch = highest, EndPitch = lowest)
	Cam10_VerticalWave = M(750.f, -65.f, 140.f, 30.f, 0.4f, 100.f);
	Cam10_VerticalWave.EndPitch = -8.f;
	Cam10_VerticalWave.CycleSeconds = 7.f;
	// 11 (sequence B) high behind it
	Cam11_HighFollow = M(1050.f, -60.f, 15.f, 28.f, 0.5f, 300.f);
	Cam11_HighFollow.TargetScreenPosition = FVector2D(0.f, 0.1f);
	// 12 (sequences B, C) comes back in, toward the original camera's view
	Cam12_Approach = M(1050.f, -28.f, 150.f, 30.f, 0.4f, 0.f);
	Cam12_Approach.EndDistance = 850.f;
	Cam12_Approach.EndPitch = -30.f;

	using E = ESproutCamMode;
	auto Shots = [](std::initializer_list<TPair<E, float>> L)
	{
		TArray<FSproutCamShot> Out;
		for (const TPair<E, float>& P : L) { FSproutCamShot S; S.Mode = P.Key; S.StartTime = P.Value; Out.Add(S); }
		return Out;
	};
	SequenceA = Shots({ {E::Original, 0.f}, {E::RearFollow, 3.f}, {E::SideTracking, 6.f}, {E::Orbit, 10.f}, {E::WorldReveal, 13.f}, {E::ForegroundFlythrough, 16.f}, {E::FrontApproach, 19.f} });
	SequenceB = Shots({ {E::Original, 0.f}, {E::HighFollow, 3.f}, {E::FixedObservation, 7.f}, {E::TrailFocus, 10.f}, {E::WorldReveal, 14.f}, {E::Approach, 17.f}, {E::Original, 19.f} });
	SequenceC = Shots({ {E::Original, 0.f}, {E::DelayedFollow, 3.f}, {E::VerticalWave, 8.f}, {E::Orbit, 13.f}, {E::Approach, 16.f}, {E::Original, 19.f} });
	SequenceD = Shots({ {E::Original, 0.f}, {E::RearFollow, 3.f}, {E::SideTracking, 6.f}, {E::DelayedFollow, 9.f}, {E::ForegroundFlythrough, 15.f}, {E::FrontApproach, 19.f} });

	// 13 Arc Pass-Through presets (the struct's own defaults are the middle; the seconds are first guesses)
	// A Soft Organic: a longer hold and a softer, longer turn; everything follows late and settles slowly
	Arc_A_SoftOrganic = FSproutArcCamSettings();
	Arc_A_SoftOrganic.ReactionDelay = 0.25f;
	Arc_A_SoftOrganic.TurnDuration = 1.4f;
	Arc_A_SoftOrganic.TurnEaseSkew = 1.2f;
	Arc_A_SoftOrganic.FollowStartDelay = 0.35f;
	Arc_A_SoftOrganic.FollowAccelerationDuration = 1.2f;
	Arc_A_SoftOrganic.FollowSpeedMultiplier = 0.35f;
	Arc_A_SoftOrganic.FollowDriftSeconds = 3.f;
	Arc_A_SoftOrganic.LookAtLag = 0.35f;
	Arc_A_SoftOrganic.PitchLag = 0.6f;
	Arc_A_SoftOrganic.CameraInertia = 0.45f;
	Arc_A_SoftOrganic.HeightStartDelay = 0.6f;
	Arc_A_SoftOrganic.HeightDuration = 10.f;
	Arc_A_SoftOrganic.EndHeight = 550.f;
	// B Rhythmic: a short hold, then a quick, sharp turn; a clear push forward and a clear stop
	Arc_B_Rhythmic = FSproutArcCamSettings();
	Arc_B_Rhythmic.ReactionDelay = 0.1f;
	Arc_B_Rhythmic.TurnDuration = 0.75f;
	Arc_B_Rhythmic.TurnEaseSkew = 1.6f;
	Arc_B_Rhythmic.FollowStartDelay = 0.15f;
	Arc_B_Rhythmic.FollowAccelerationDuration = 0.5f;
	Arc_B_Rhythmic.FollowSpeedMultiplier = 0.6f;
	Arc_B_Rhythmic.FollowDriftSeconds = 1.6f;
	Arc_B_Rhythmic.LookAtLag = 0.18f;
	Arc_B_Rhythmic.PitchLag = 0.3f;
	Arc_B_Rhythmic.CameraInertia = 0.2f;
	Arc_B_Rhythmic.HeightDuration = 7.f;
	// C Dreamy: after the turn a slow, high rise; farther from the Earth and wider, so more of the band and the rain
	Arc_C_Dreamy = FSproutArcCamSettings();
	Arc_C_Dreamy.PassSideDistance = 320.f;
	Arc_C_Dreamy.ReactionDelay = 0.2f;
	Arc_C_Dreamy.TurnDuration = 1.3f;
	Arc_C_Dreamy.FollowStartDelay = 0.3f;
	Arc_C_Dreamy.FollowSpeedMultiplier = 0.25f;
	Arc_C_Dreamy.HeightStartDelay = 0.3f;
	Arc_C_Dreamy.HeightDuration = 11.f;
	Arc_C_Dreamy.EndHeight = 750.f;
	Arc_C_Dreamy.FocalStart = 28.f;
	Arc_C_Dreamy.FocalLength = 30.f;
	Arc_C_Dreamy.FocalEnd = 33.f;
	Arc_C_Dreamy.LookAtLag = 0.3f;
	Arc_C_Dreamy.CameraInertia = 0.4f;
	// D Playful: two pushes forward and a soft rise and fall of the height
	Arc_D_Playful = FSproutArcCamSettings();
	Arc_D_Playful.ReactionDelay = 0.15f;
	Arc_D_Playful.TurnDuration = 0.9f;
	Arc_D_Playful.TurnEaseSkew = 1.45f;
	Arc_D_Playful.FollowSpeedMultiplier = 0.55f;
	Arc_D_Playful.FollowAccelerationDuration = 0.6f;
	Arc_D_Playful.FollowDriftSeconds = 1.4f;
	Arc_D_Playful.DriftPulseDelay = 3.2f;
	Arc_D_Playful.DriftPulseAmount = 0.45f;
	Arc_D_Playful.ArcStrength = 140.f;
	Arc_D_Playful.HeightWaveAmount = 90.f;
	Arc_D_Playful.HeightWaveSeconds = 4.5f;
	Arc_D_Playful.LookAtLag = 0.22f;

	// the Earth's pace with the Arc camera (2026-12-13: "the Earth may be fast"; the pass at 1.0 + 0.8 = 1.8 s as the spec)
	// steady: up to speed in under half a second, then the same speed all the way
	EarthPaceSteady = { FVector2D(0.4f, 0.f), FVector2D(0.8f, 330.f) };
	// varied: a quick run in, held back right beside the camera, away again after the turn, slowing to a crawl far off
	EarthPaceVaried = { FVector2D(0.4f, 0.f), FVector2D(0.85f, 470.f), FVector2D(1.35f, 430.f), FVector2D(1.85f, 105.f),
		FVector2D(2.6f, 85.f), FVector2D(3.5f, 280.f), FVector2D(4.8f, 330.f), FVector2D(7.5f, 210.f), FVector2D(11.5f, 85.f),
		FVector2D(16.f, 35.f), FVector2D(21.5f, 18.f) };

	// 14 Reference Flight (2026-12-13, after a reference film: a camera flying through the space). The Earth: always
	// the steady pace (passes at ArcSteadyPassTime). After the settle it hands over to the original camera.
	auto Ref = [](float Roll, float Turn, float Focal)
	{
		FSproutArcCamSettings R;
		R.ReactionDelay = 0.15f;                         // the spec's AnticipationDuration
		R.TurnDuration = Turn;
		R.TurnProgressKeys = { FVector2D(0.f, 0.f), FVector2D(0.15f, 0.02f), FVector2D(0.3f, 0.12f), FVector2D(0.45f, 0.45f),
			FVector2D(0.6f, 0.76f), FVector2D(0.8f, 0.94f), FVector2D(1.f, 1.f) };
		R.PitchDelay = 0.12f;
		R.TurnArc = 60.f;                                // the place swings out on a small arc as it turns
		R.RollMax = Roll;
		R.RollDelay = 0.08f;
		R.RollRecoveryDuration = 0.8f;
		R.FollowStartDelay = 0.2f;
		R.FollowAccelerationDuration = 0.7f;
		R.FollowSpeedMultiplier = 0.45f;
		R.ArcStrength = 120.f;
		R.ChaseAmount = 0.85f;                           // chases (curving, a little behind and to the inside of the bend)
		R.bChaseInsideCurve = true;
		R.bChaseRises = true;
		R.FollowDistance = 5.f;
		R.FollowHeight = 1.6f;
		R.FollowSideOffset = 0.9f;
		R.FollowLag = 0.3f;
		R.DirectionLag = 0.35f;
		R.LookAtLag = 0.25f;
		R.PitchLag = 0.35f;
		R.HeightStartDelay = 0.4f;
		R.StartHeight = 170.f;
		R.EndHeight = 320.f;
		R.HeightDuration = 3.5f;
		R.ScreenPathSeconds = 3.f;
		R.FocalStart = Focal;
		R.FocalLength = Focal;
		R.FocalEnd = Focal + 4.f;
		R.FocalEndDelay = 1.5f;
		R.FocalEndSeconds = 4.f;
		R.CameraInertia = 0.3f;
		R.SettleDistanceScale = 1.35f;
		R.HandoffAfterPass = 5.f;                        // pass 3.5 s -> settle to about 8.5 s, then over to the original camera
		R.HandoffSeconds = 6.f;                          // (it goes round the Earth to the original camera's side: slowly)
		R.ForegroundCount = 6;
		return R;
	};
	// Soft: gentle; a longer hold and longer settle
	Ref_Soft = Ref(3.f, 1.3f, 35.f);
	Ref_Soft.ReactionDelay = 0.25f;
	Ref_Soft.CameraInertia = 0.45f;
	Ref_Soft.ChaseAmount = 0.7f;
	Ref_Soft.FollowStartDelay = 0.35f;
	Ref_Soft.FollowAccelerationDuration = 1.f;
	Ref_Soft.LookAtLag = 0.35f;
	Ref_Soft.RollRecoveryDuration = 1.1f;
	Ref_Soft.ForegroundCount = 4;
	Ref_Soft.HandoffAfterPass = 5.3f;
	Ref_Soft.HandoffSeconds = 7.f;
	// Dynamic: a short hold, a big fast sweep, wide lens, more things right past the lens
	Ref_Dynamic = Ref(7.f, 0.8f, 24.f);
	Ref_Dynamic.ReactionDelay = 0.08f;
	Ref_Dynamic.CameraInertia = 0.2f;
	Ref_Dynamic.TurnArc = 90.f;
	Ref_Dynamic.ChaseAmount = 0.95f;
	Ref_Dynamic.FollowAccelerationDuration = 0.5f;
	Ref_Dynamic.FollowDistance = 4.2f;
	Ref_Dynamic.LookAtLag = 0.18f;
	Ref_Dynamic.ForegroundCount = 9;
	Ref_Dynamic.ForegroundRange = FVector4(220.f, 450.f, 60.f, 130.f);
	Ref_Dynamic.HandoffSeconds = 5.f;
	// Organic: the middle; turn, chase and rise each start a little apart, the arcs stressed
	Ref_Organic = Ref(5.f, 1.f, 28.f);
	Ref_Organic.ArcStrength = 160.f;
	Ref_Organic.HeightStartDelay = 0.55f;

	// 15 Flythrough (2026-12-13, the user's spec "疾走感のあるカメラワーク"): 14 Reference's hold, pass, sweeping turn
	// and inside-the-curve chase, then a surge: the chase distance shrinks fast (the camera overtakes the Earth's speed)
	// and the camera dips low among the sprouts, things pass right beside the lens, and it slows down long and soft
	// (settle & reveal) before the hand-over. The Earth: the steady pace (passes at 3.5 s; the spec's beats about
	// 2.7 s later). Times: hold ~3.6-3.8 s, turn ~3.8-4.7, chase ~4.9, surge ~5.9-7.2, settle to ~8.8, hand-over.
	auto Fly = [&](float Roll, float Turn, float Focal)
	{
		FSproutArcCamSettings R = Ref(Roll, Turn, Focal);
		R.FocalEnd = Focal;                              // the reveal stays wide
		R.FollowDistance = 5.f;                          // the spec's FollowDistance: 5 x the Earth's radius
		R.FollowHeight = 1.2f;
		R.SurgeDelay = 1.f;                              // chase 1.2 s (spec 2.4-3.6), then the flythrough
		R.SurgeDuration = 1.1f;
		R.CameraTravelKeys = { FVector2D(0.f, 0.f), FVector2D(0.2f, 0.05f), FVector2D(0.4f, 0.32f), FVector2D(0.6f, 0.74f),
			FVector2D(0.8f, 0.94f), FVector2D(1.f, 1.f) };
		R.SurgeDistance = 3.f;
		R.SurgeHeight = 0.15f;                           // low: skims over the sprouts
		R.SurgeHold = 0.1f;
		R.SurgeRelease = 1.7f;
		R.HeightStartDelay = 1.45f;                      // the rise: a little after the surge starts
		R.HeightDuration = 3.f;
		R.EndHeight = 340.f;
		R.SettleDistanceScale = 1.3f;
		R.HandoffAfterPass = 5.4f;                       // settle to about 8.9 s, then over to the original camera
		R.HandoffSeconds = 6.f;
		R.ForegroundCount = 4;
		R.PassByCount = 6;
		R.NearFallCount = 3;
		return R;
	};
	// C Rhythmic: a clear hold, then the turn snaps round; its speed peak and the surge's are well apart
	Fly_C_Rhythmic = Fly(5.f, 0.9f, 28.f);
	Fly_C_Rhythmic.TurnProgressKeys = { FVector2D(0.f, 0.f), FVector2D(0.18f, 0.02f), FVector2D(0.32f, 0.1f), FVector2D(0.45f, 0.5f),
		FVector2D(0.58f, 0.82f), FVector2D(0.78f, 0.96f), FVector2D(1.f, 1.f) };
	Fly_C_Rhythmic.CameraTravelKeys = { FVector2D(0.f, 0.f), FVector2D(0.25f, 0.04f), FVector2D(0.42f, 0.36f), FVector2D(0.58f, 0.8f),
		FVector2D(0.8f, 0.96f), FVector2D(1.f, 1.f) };
	Fly_C_Rhythmic.SurgeDelay = 1.1f;
	// A Dynamic: wide, a short hold, a fast big sweep, the deepest surge, more things past the lens
	Fly_A_Dynamic = Fly(7.f, 0.75f, 24.f);
	Fly_A_Dynamic.ReactionDelay = 0.08f;
	Fly_A_Dynamic.CameraInertia = 0.2f;
	Fly_A_Dynamic.TurnArc = 90.f;
	Fly_A_Dynamic.ChaseAmount = 0.95f;
	Fly_A_Dynamic.FollowAccelerationDuration = 0.5f;
	Fly_A_Dynamic.LookAtLag = 0.18f;
	Fly_A_Dynamic.SurgeDelay = 0.8f;
	Fly_A_Dynamic.SurgeDuration = 0.95f;
	Fly_A_Dynamic.SurgeDistance = 2.6f;
	Fly_A_Dynamic.SurgeHeight = 0.f;
	Fly_A_Dynamic.HeightStartDelay = 1.2f;
	Fly_A_Dynamic.HandoffSeconds = 5.f;
	Fly_A_Dynamic.PassByCount = 9;
	Fly_A_Dynamic.NearFallCount = 4;
	// B Organic: soft; a longer turn, long smooth arcs, a gentle surge with a long slow-down
	Fly_B_Organic = Fly(4.f, 1.1f, 32.f);
	Fly_B_Organic.ReactionDelay = 0.2f;
	Fly_B_Organic.CameraInertia = 0.4f;
	Fly_B_Organic.ArcStrength = 170.f;
	Fly_B_Organic.LookAtLag = 0.32f;
	Fly_B_Organic.RollRecoveryDuration = 1.1f;
	Fly_B_Organic.SurgeDuration = 1.5f;
	Fly_B_Organic.CameraTravelKeys = { FVector2D(0.f, 0.f), FVector2D(0.25f, 0.12f), FVector2D(0.5f, 0.52f), FVector2D(0.75f, 0.88f), FVector2D(1.f, 1.f) };
	Fly_B_Organic.SurgeDistance = 3.4f;
	Fly_B_Organic.SurgeHeight = 0.35f;
	Fly_B_Organic.SurgeRelease = 2.4f;
	Fly_B_Organic.HeightStartDelay = 1.6f;
	Fly_B_Organic.HandoffAfterPass = 5.8f;
	Fly_B_Organic.HandoffSeconds = 7.f;
	Fly_B_Organic.PassByCount = 5;
	Fly_B_Organic.NearFallCount = 2;
}

const FSproutCamModeSettings& ASproutRollDirector::CamSettings(ESproutCamMode Mode) const
{
	switch (Mode)
	{
	case ESproutCamMode::RearFollow: return Cam01_RearFollow;
	case ESproutCamMode::SideTracking: return Cam02_SideTracking;
	case ESproutCamMode::FixedObservation: return Cam03_FixedObservation;
	case ESproutCamMode::Orbit: return Cam04_Orbit;
	case ESproutCamMode::WorldReveal: return Cam05_WorldReveal;
	case ESproutCamMode::ForegroundFlythrough: return Cam06_ForegroundFlythrough;
	case ESproutCamMode::FrontApproach: return Cam07_FrontApproach;
	case ESproutCamMode::DelayedFollow: return Cam08_DelayedFollow;
	case ESproutCamMode::TrailFocus: return Cam09_TrailFocus;
	case ESproutCamMode::VerticalWave: return Cam10_VerticalWave;
	case ESproutCamMode::HighFollow: return Cam11_HighFollow;
	case ESproutCamMode::Approach: return Cam12_Approach;
	default: return Cam01_RearFollow;
	}
}

FString ASproutRollDirector::CamModeName(ESproutCamMode Mode) const
{
	return StaticEnum<ESproutCamMode>()->GetDisplayNameTextByValue((int64)Mode).ToString();
}

// ====================================================================== which shots, when

void ASproutRollDirector::CamShots(TArray<FSproutCamShot>& Out) const
{
	Out.Reset();
	ESproutCamSequence Seq = CameraSequence;
	ESproutCamMode Mode = CameraMode;
	if (CameraPresetKey > -0.5f)          // set by a camera Level Sequence
	{
		const int32 Preset = FMath::RoundToInt(CameraPresetKey);
		if (Preset >= 20 && Preset <= 23) Seq = (ESproutCamSequence)(Preset - 19);
		else if (Preset >= 30 && Preset <= 33) { Seq = ESproutCamSequence::None; Mode = ESproutCamMode::ArcPassThroughRearFollow; }
		else if (Preset == (int32)ESproutCamMode::ArcPassThroughRearFollow) { Seq = ESproutCamSequence::None; Mode = ESproutCamMode::ArcPassThroughRearFollow; }
		else if (Preset == (int32)ESproutCamMode::ReferenceFlight || (Preset >= 40 && Preset <= 42)) { Seq = ESproutCamSequence::None; Mode = ESproutCamMode::ReferenceFlight; }
		else if (Preset == (int32)ESproutCamMode::Flythrough || (Preset >= 50 && Preset <= 52)) { Seq = ESproutCamSequence::None; Mode = ESproutCamMode::Flythrough; }
		else { Seq = ESproutCamSequence::None; Mode = (ESproutCamMode)FMath::Clamp(Preset, 0, (int32)ESproutCamMode::Approach); }      // (as before)
	}
	else if (!bLiveCam || bLiveOriginal)
	{
		// no key (the original LS_Sprout_v5, the editor): always the original camera, whatever is saved in Details
		Seq = ESproutCamSequence::None;
		Mode = ESproutCamMode::Original;
	}
	auto Add = [&Out](ESproutCamMode M, float S) { FSproutCamShot X; X.Mode = M; X.StartTime = S; Out.Add(X); };
	if (Seq != ESproutCamSequence::None)
	{
		const TArray<FSproutCamShot>* L = Seq == ESproutCamSequence::A_Cinematic ? &SequenceA : Seq == ESproutCamSequence::B_Graphic ? &SequenceB
			: Seq == ESproutCamSequence::C_Organic ? &SequenceC : &SequenceD;
		Out = *L;
		for (FSproutCamShot& Sh : Out)
			if (Sh.Mode == ESproutCamMode::ArcPassThroughRearFollow || Sh.Mode == ESproutCamMode::ReferenceFlight || Sh.Mode == ESproutCamMode::Flythrough) Sh.Mode = ESproutCamMode::Original;     // (a whole shot of its own, timed from 0)
		Out.StableSort([](const FSproutCamShot& A, const FSproutCamShot& B) { return A.StartTime < B.StartTime; });
		if (Out.Num() == 0 || Out[0].StartTime > 0.01f) Out.Insert(FSproutCamShot(), 0);
		Out[0].StartTime = 0.f;
		return;
	}
	if (Mode == ESproutCamMode::ArcPassThroughRearFollow) { Add(Mode, 0.f); return; }      // one shot, from the start into the white
	if (Mode == ESproutCamMode::ReferenceFlight || Mode == ESproutCamMode::Flythrough)
	{
		// one shot from the start, handed over to the original camera after it settles (its blend centred half way in)
		Add(Mode, 0.f);
		const float H = RefHandoffTime();
		if (H < WhiteFadeStart) Add(ESproutCamMode::Original, H + 0.5f * FMath::Max(0.f, ArcSettings().HandoffSeconds));
		return;
	}
	Add(ESproutCamMode::Original, 0.f);
	if (Mode == ESproutCamMode::Original) return;
	Add(Mode, FMath::Max(0.1f, SingleModeStart));
	if (Mode != ESproutCamMode::FrontApproach)       // the closing move runs into the white
		Add(ESproutCamMode::Original, FMath::Max(SingleModeEnd, SingleModeStart + 0.5f));
}

void ASproutRollDirector::CamSpans(float T, TArray<FSproutCamSpan>& Out) const
{
	Out.Reset();
	TArray<FSproutCamShot> S;
	CamShots(S);
	const int32 N = S.Num();
	// half the transition at each start (never more than half the room on either side)
	TArray<float> Half;
	Half.Init(0.f, N);
	for (int32 B = 1; B < N; ++B)
	{
		const float Next = B + 1 < N ? S[B + 1].StartTime : TotalDuration + 10.f;
		// (14 Reference hands over with its own blend time)
		const float Tr = (S[B - 1].Mode == ESproutCamMode::ReferenceFlight || S[B - 1].Mode == ESproutCamMode::Flythrough) ? FMath::Max(0.f, ArcSettings().HandoffSeconds) : TransitionDuration;
		Half[B] = 0.5f * FMath::Max(0.f, FMath::Min3(Tr, S[B].StartTime - S[B - 1].StartTime, Next - S[B].StartTime));
	}
	auto Span = [&](int32 I, float W)
	{
		FSproutCamSpan X;
		X.Mode = S[I].Mode;
		X.T0 = I == 0 ? -10.f : S[I].StartTime - Half[I];
		X.T1 = FMath::Min(I + 1 < N ? S[I + 1].StartTime + Half[I + 1] : TotalDuration, WhiteFadeEnd);
		X.T1 = FMath::Max(X.T1, X.T0 + 0.5f);
		X.W = W;
		Out.Add(X);
	};
	int32 I = 0;
	while (I + 1 < N && S[I + 1].StartTime <= T) ++I;
	if (I > 0 && Half[I] > 0.f && T < S[I].StartTime + Half[I])
	{
		const float W = SRCM::Smoother((T - (S[I].StartTime - Half[I])) / (2.f * Half[I]));
		Span(I - 1, 1.f - W);
		Span(I, W);
		return;
	}
	if (I + 1 < N && Half[I + 1] > 0.f && T > S[I + 1].StartTime - Half[I + 1])
	{
		const float W = SRCM::Smoother((T - (S[I + 1].StartTime - Half[I + 1])) / (2.f * Half[I + 1]));
		Span(I, 1.f - W);
		Span(I + 1, W);
		return;
	}
	Span(I, 1.f);
}

// ====================================================================== what the camera follows

FVector ASproutRollDirector::CamEarth(float T, float Lag) const
{
	// the Earth a little while ago, softened (PositionSmoothSpeed): the camera never snaps to the ball
	const float Tc = T - FMath::Max(0.f, Lag);
	const float Tau = 1.f / FMath::Max(0.05f, PositionSmoothSpeed);
	if (Tau < 0.02f) return EarthCenterAt(FMath::Max(0.f, Tc), false);
	constexpr int32 N = 12;
	FVector Sum(0.f);
	float WSum = 0.f;
	for (int32 K = 0; K < N; ++K)
	{
		const float X = 3.f * K / (N - 1);
		const float W = FMath::Exp(-X);
		Sum += W * EarthCenterAt(FMath::Max(0.f, Tc - X * Tau), false);
		WSum += W;
	}
	return Sum / WSum;
}

float ASproutRollDirector::CamHeading(float T, float Lag) const
{
	// which way it is going (the path's heading, never the ball's spin), softened by RotationSmoothSpeed. Before it
	// rolls (or if it ever stops) this is the last heading it had: the path always has one.
	const float Tc = T - FMath::Max(0.f, Lag);
	const float Tau = 1.f / FMath::Max(0.05f, RotationSmoothSpeed);
	constexpr int32 N = 12;
	FVector2D Sum(0.f);
	for (int32 K = 0; K < N; ++K)
	{
		const float X = 3.f * K / (N - 1);
		FVector2D XY;
		float Yaw;
		FQuat R;
		PathAt(RollDistance(FMath::Max(0.f, Tc - X * Tau)), XY, Yaw, R);
		Sum += FMath::Exp(-X) * SRCM::YawDir(Yaw);
	}
	return FMath::RadiansToDegrees(FMath::Atan2(Sum.Y, Sum.X));
}

float ASproutRollDirector::CamLitSign(float T) const
{
	// the side of the path the main light comes from (the camera stays on the Earth's lit side, as the original does)
	const FVector2D Right = SRCM::YawDir(CamHeading(T, 0.f) - 90.f);
	return FVector2D::DotProduct(Right, -SRCM::YawDir(LightYaw)) >= 0.f ? 1.f : -1.f;
}

void ASproutRollDirector::CamPrepUp(FSproutCamPose& P) const
{
	// what Blend mixes: the top this shot shows (before its roll) and the plain top of its view
	FSproutCamPose Q = P;
	Q.Roll = 0.f;
	P.ShownUp = CamRotation(Q).GetUpVector();
	P.OwnUp = CamRotation(Q, true).GetUpVector();
}

FQuat ASproutRollDirector::CamRotation(const FSproutCamPose& P, bool bPlainTop) const
{
	FVector F = P.Aim - P.Loc;
	if (F.IsNearlyZero()) F = FVector::ForwardVector;
	F.Normalize();
	const bool bMixedUp = !bPlainTop && !P.Up.IsZero();
	// the frame's top: the sky for an ordinary view. Looking steeply down the view's own heading gets unsteady (it spins
	// with every small move of the aim), so there the top eases over to YawHint, which only moves smoothly.
	// (pitch above about -60 deg: exactly the old rotation)
	FVector Up = FVector::UpVector;
	const float S = SRCM::Smooth(0.05f, 0.5f, F.Size2D());
	if (S < 1.f)
	{
		const FVector2D H = SRCM::YawDir(P.YawHint);
		Up = FVector::UpVector * S + FVector(H.X, H.Y, 0.f) * ((F.Z <= 0.f ? 1.f : -1.f) * (1.f - S));
	}
	if (bMixedUp)
	{
		// a blend: the plain top moved by how far the two shots' tops were from theirs (exactly each shot's top at the ends),
		// and where a shot looks steeply down, the two tops mixed directly (no fast spin)
		const FVector Own = FRotationMatrix::MakeFromXZ(F, Up).ToQuat().GetUpVector();
		const FVector Mixed = ((Own + P.UpDev) * (1.f - P.UpWeight) + P.Up * P.UpWeight).GetSafeNormal();
		if (!Mixed.IsZero() && FMath::Abs(FVector::DotProduct(Mixed, F)) < 0.97f) Up = Mixed;
	}
	FQuat Q = FRotationMatrix::MakeFromXZ(F, Up).ToQuat();
	if (!FMath::IsNearlyZero(P.Roll)) Q = Q * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(P.Roll));
	return Q;
}

// ====================================================================== the modes

FSproutCamPose ASproutRollDirector::CamModePose(ESproutCamMode Mode, float T, float T0, float T1) const
{
	if (Mode == ESproutCamMode::Original) return CamOriginal(T);
	if (Mode == ESproutCamMode::ArcPassThroughRearFollow || Mode == ESproutCamMode::ReferenceFlight || Mode == ESproutCamMode::Flythrough) return CamArcPose(T);
	const FSproutCamModeSettings& St = CamSettings(Mode);
	const float U = CamUnit();
	const float Lit = CamLitSign(FMath::Max(0.f, T0));
	const float Win = FMath::Max(0.5f, T1 - T0);
	const float Local = FMath::Max(0.f, T - T0);
	const FVector EarthNow = EarthCenterAt(T, false);

	// the follow camera: Dist from Tgt, Pitch down, YawOff from straight behind (toward the lit side), then the Earth
	// placed at (Sx, Sy) on the screen
	auto Place = [&](const FVector& Tgt, float Head, float YawOff, float Pitch, float Dist, float Sx, float Sy)
	{
		FSproutCamPose P;
		P.Focal = FMath::Max(8.f, St.FocalLength);
		P.Roll = St.CameraRoll;
		P.Clamp = St.AllowOffscreen ? 0.f : 1.f;
		P.Aperture = EnableDepthOfField ? CamOriginalAperture(T) : SRCM::NoDofAperture;
		const float El = FMath::Clamp(-Pitch, -10.f, 88.f);
		const float Yaw = Head + 180.f + Lit * YawOff;
		const float D = St.TargetScreenSize > 0.01f ? EarthRadius / (St.TargetScreenSize * SRCM::TanV(P.Focal)) : Dist;
		P.Loc = Tgt + SRCM::Dir3(Yaw, El) * D + FVector(0.f, 0.f, St.CameraHeight * U);
		const FVector2D F2 = SRCM::YawDir(Head), R2 = SRCM::YawDir(Head + 90.f);
		const FVector Fw(F2.X, F2.Y, 0.f), Rt(R2.X, R2.Y, 0.f);
		P.Aim = Tgt + Fw * (St.LookAheadDistance * U) + Fw * St.LookAtOffset.X + Rt * St.LookAtOffset.Y + FVector(0.f, 0.f, St.LookAtOffset.Z);
		if (!FMath::IsNearlyZero(Sx) || !FMath::IsNearlyZero(Sy))
		{
			// look a little beside the target, so the target sits at (Sx, Sy)
			const FQuat Q = FRotationMatrix::MakeFromXZ(P.Aim - P.Loc, FVector::UpVector).ToQuat();
			const float Da = FVector::Dist(P.Aim, P.Loc);
			P.Aim -= (Q.GetRightVector() * (Sx * SRCM::TanH(P.Focal)) + Q.GetUpVector() * (Sy * SRCM::TanV(P.Focal))) * Da;
		}
		P.Focus = EarthNow;
		P.YawHint = Yaw + 180.f;
		return P;
	};
	const FVector2D Scr = St.TargetScreenPosition;
	const float Dist = St.CameraDistance * U;
	const float EndDist = (St.EndDistance > 0.f ? St.EndDistance : St.CameraDistance) * U;

	switch (Mode)
	{
	case ESproutCamMode::RearFollow:
	case ESproutCamMode::HighFollow:
	{
		return Place(CamEarth(T, St.FollowLag), CamHeading(T, St.FollowLag), St.CameraYawOffset, St.CameraPitch, Dist, Scr.X, Scr.Y);
	}

	case ESproutCamMode::SideTracking:
	{
		const float Head = CamHeading(T, St.FollowLag);
		FSproutCamPose P = Place(CamEarth(T, St.FollowLag), Head, St.CameraYawOffset, St.CameraPitch, Dist, 0.f, 0.f);
		// room ahead: the Earth goes to the side of the frame it comes from
		const FVector2D F2 = SRCM::YawDir(Head);
		const FVector Right = FRotationMatrix::MakeFromXZ(P.Aim - P.Loc, FVector::UpVector).GetUnitAxis(EAxis::Y);
		const float Toward = FVector::DotProduct(FVector(F2.X, F2.Y, 0.f), Right) >= 0.f ? 1.f : -1.f;
		return Place(CamEarth(T, St.FollowLag), Head, St.CameraYawOffset, St.CameraPitch, Dist, -Toward * FMath::Abs(Scr.X), Scr.Y);
	}

	case ESproutCamMode::FixedObservation:
	{
		// one still place per cycle, set up for the stretch the Earth rolls in that cycle; a glide to the next place
		const float Cyc = SRCM::EffCycle(Win, St.CycleSeconds);
		const int32 K = FMath::Max(0, FMath::FloorToInt(Local / Cyc));
		auto Anchor = [&](int32 Kk)
		{
			const float Ta = FMath::Max(0.f, T0 + Kk * Cyc), Tb = T0 + (Kk + 1) * Cyc;
			const FVector A = EarthCenterAt(Ta, false), B = EarthCenterAt(Tb, false);
			const FVector Mid = 0.5f * (A + B);
			const FVector2D Ch(B - A);
			const float Head = Ch.Size() > 10.f ? FMath::RadiansToDegrees(FMath::Atan2(Ch.Y, Ch.X)) : CamHeading(Ta, 0.f);
			return Place(Mid, Head, St.CameraYawOffset, St.CameraPitch, Dist, Scr.X, Scr.Y);     // still: nothing in it moves with the Earth
		};
		FSproutCamPose P = Anchor(K);
		const float D = FMath::Min(TransitionDuration, 0.45f * Cyc);
		const float Te = T0 + (K + 1) * Cyc;
		if (T > Te - D && Te < T1 - 0.05f)
		{
			const FSproutCamPose Next = Anchor(K + 1);
			float Turn, YawTurn;
			SRCM::BlendRefs([&P](float) { return P; }, [&Next](float) { return Next; }, [this](float X) { return EarthCenterAt(X, false); },
				Te - D, T, Turn, YawTurn);
			FSproutCamPose Nx = Next;
			CamPrepUp(P);
			CamPrepUp(Nx);
			P = SRCM::Blend(P, Nx, SRCM::Smoother((T - (Te - D)) / FMath::Max(0.05f, D)), EarthNow, Turn, YawTurn);
		}
		return P;
	}

	case ESproutCamMode::Orbit:
	{
		// side round to behind (OrbitAngle), easing in and out (and back again if the window holds more than one)
		const float Cyc = St.OrbitDuration > 0.1f ? SRCM::EffCycle(Win, St.OrbitDuration) : Win;
		const float Prog = 0.5f * (1.f - FMath::Cos(PI * Local / Cyc));
		return Place(CamEarth(T, St.FollowLag), CamHeading(T, St.FollowLag), St.CameraYawOffset - St.OrbitAngle * Prog, St.CameraPitch, Dist, Scr.X, Scr.Y);
	}

	case ESproutCamMode::WorldReveal:
	{
		// up and back, looking down more and more, over to the middle of all the band laid so far
		const float Cyc = St.CycleSeconds > 0.1f ? FMath::Min(St.CycleSeconds, Win) : Win;
		const float Uu = SRCM::Smoother(Local / Cyc);
		const float SNow = RollDistance(T);
		FVector Mid(0.f);
		constexpr int32 NS = 24;
		for (int32 I = 0; I < NS; ++I)
		{
			FVector2D XY;
			float Yw;
			FQuat R;
			PathAt(SNow * (I + 0.5f) / NS, XY, Yw, R);
			Mid += FVector(XY.X, XY.Y, GroundZ);
		}
		Mid /= NS;
		const FVector Tgt = FMath::Lerp(CamEarth(T, St.FollowLag), Mid, Uu);
		const float Head = SRCM::AngleLerp(CamHeading(T, St.FollowLag), CamHeading(FMath::Max(0.f, T0) + Cyc, 0.5f * Cyc), Uu);
		FSproutCamPose P = Place(Tgt, Head, St.CameraYawOffset, FMath::Lerp(St.CameraPitch, St.EndPitch, Uu), FMath::Lerp(Dist, EndDist, FMath::Pow(Uu, 1.3f)), Scr.X * (1.f - Uu), Scr.Y * (1.f - Uu));
		return P;
	}

	case ESproutCamMode::ForegroundFlythrough:
	{
		// low and close beside the band, weaving, so the objects slide past in front of the lens
		const float Cyc = SRCM::EffCycle(Win, St.CycleSeconds);
		const float Weave = St.WeaveDeg * FMath::Sin(2.f * PI * Local / Cyc);
		return Place(CamEarth(T, St.FollowLag), CamHeading(T, St.FollowLag), St.CameraYawOffset + Weave, St.CameraPitch, Dist, Scr.X, Scr.Y);
	}

	case ESproutCamMode::FrontApproach:
	case ESproutCamMode::Approach:
	{
		// ahead of it; the distance closes (slowly, faster, then settling) over the last CycleSeconds of the window
		const float Cyc = St.CycleSeconds > 0.1f ? FMath::Min(St.CycleSeconds, Win) : Win;
		const float Uu = SRCM::Smoother((T - (T1 - Cyc)) / Cyc);
		return Place(CamEarth(T, St.FollowLag), CamHeading(T, St.FollowLag), St.CameraYawOffset, FMath::Lerp(St.CameraPitch, St.EndPitch, Uu), FMath::Lerp(Dist, EndDist, Uu), Scr.X, Scr.Y);
	}

	case ESproutCamMode::DelayedFollow:
	{
		// falls behind (the Earth runs off toward the frame's edge), then speeds up and catches it, easing in
		const float Cyc = SRCM::EffCycle(Win, St.CycleSeconds);
		const float Ph = FMath::Frac(Local / Cyc);
		const float Bump = Ph < 0.55f ? SRCM::Smoother(Ph / 0.55f) : 1.f - SRCM::Smoother((Ph - 0.55f) / 0.45f);
		const float MaxLag = FMath::Min(St.FollowLag, 0.75f * 0.55f * Cyc / 1.875f);    // never so fast that the camera stops or backs up
		const float Lag = MaxLag * Bump;
		return Place(CamEarth(T, Lag), CamHeading(T, Lag), St.CameraYawOffset, St.CameraPitch, Dist, Scr.X, Scr.Y);
	}

	case ESproutCamMode::TrailFocus:
	{
		// the look goes back along the band (its S bend) and comes back to the Earth; the camera rides along beside it
		const float Cyc = SRCM::EffCycle(Win, St.CycleSeconds);
		const float Bump = 0.5f * (1.f - FMath::Cos(2.f * PI * Local / Cyc));
		const float SA = FMath::Max(0.f, RollDistance(T) - St.TrailDistance * U * Bump);
		FVector2D XY;
		float Yw;
		FQuat R;
		PathAt(SA, XY, Yw, R);
		const FVector Tgt(XY.X, XY.Y, FMath::Lerp(EarthNow.Z, GroundZ + 30.f, Bump));
		FSproutCamPose P = Place(Tgt, Yw, St.CameraYawOffset, St.CameraPitch, Dist, Scr.X, Scr.Y);
		P.Focus = Tgt;
		return P;
	}

	case ESproutCamMode::VerticalWave:
	{
		// one shot, five states joined by a smooth curve: high, down close, low alongside, up wide, back in
		const float Hi = St.CameraPitch, Lo = St.EndPitch;
		const float KPitch[5] = { Hi, 0.5f * (Hi + Lo), Lo, 0.8f * Hi + 0.2f * Lo, 0.5f * (Hi + Lo) };
		const float KDist[5] = { 1.4f, 0.9f, 0.8f, 1.45f, 1.f };
		const float KYaw[5] = { 0.f, -25.f, -55.f, -25.f, 0.f };
		const float Cyc = SRCM::EffCycle(Win, St.CycleSeconds);
		const float Nn = Local / Cyc;
		const int32 K = FMath::FloorToInt(Nn);
		const float Tri = (K % 2 == 0) ? Nn - K : 1.f - (Nn - K);          // there and back (no jump between cycles)
		const float X = 4.f * 0.5f * (1.f - FMath::Cos(PI * Tri));
		return Place(CamEarth(T, St.FollowLag), CamHeading(T, St.FollowLag), St.CameraYawOffset + SRCM::CatmullRom(KYaw, 5, X),
			SRCM::CatmullRom(KPitch, 5, X), Dist * SRCM::CatmullRom(KDist, 5, X), Scr.X, Scr.Y);
	}

	default:
		return CamOriginal(T);
	}
}

// ====================================================================== 13 Arc Pass-Through (2026-12-13)
//
// One shot from the start into the white. The Earth's own roll is not changed (the music is cut to it), so the beats
// are timed from it: (1) the camera waits ahead of the Earth, a little to one side of its way, and lets it roll up;
// (2) it rolls past close beside the lens; (3) a short hold (the camera is left behind); (4) the camera turns round on
// the spot, slowly, then fast, easing out into (5) a gentle drift its momentum carries on (it does not chase), and
// (6) a slow rise to a high oblique view, while (7) the look follows the Earth late, putting it on a screen path that
// ends at the upper left; (8) the lens lengthens late. Each of these has its own start and its own curve.
// Everything is a closed-form function of the time (fixed sample counts), so any frame renders the same.

namespace SproutArcMath
{
	static float Curve01(const UCurveFloat* C, float X, float Skew)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		if (C)
		{
			// from its value at 0 to its value at 1, whatever they are (so the move always starts and ends where it should)
			const float C0 = C->GetFloatValue(0.f), C1 = C->GetFloatValue(1.f);
			if (FMath::Abs(C1 - C0) < 1e-3f) return X;
			return FMath::Clamp((C->GetFloatValue(X) - C0) / (C1 - C0), -0.5f, 1.5f);
		}
		return SRCM::Smoother(FMath::Pow(X, FMath::Max(0.2f, Skew)));
	}
	/** a soft upper limit (no corner where it starts to hold) */
	static float SoftCap(float X, float Cap, float K = 3.f) { return Cap - K * FMath::Loge(1.f + FMath::Exp(FMath::Min(60.f, (Cap - X) / K))); }
	/** the points (X = 0..1 time, Y = 0..1 progress) joined smoothly without overshoot (monotone cubic, Fritsch-Carlson),
	 *  starting and ending at no speed when the end points ask for it; scaled so it goes from exactly 0 to exactly 1 */
	static float Pchip01(const TArray<FVector2D>& In, float X)
	{
		X = FMath::Clamp(X, 0.f, 1.f);
		TArray<FVector2D, TInlineAllocator<16>> K;
		{
			TArray<FVector2D, TInlineAllocator<16>> S(In);
			S.Sort([](const FVector2D& L, const FVector2D& R) { return L.X < R.X; });
			for (const FVector2D& P : S) if (K.Num() == 0 || P.X - K.Last().X > 1e-4) K.Add(P);      // (one key per time)
		}
		const int32 N = K.Num();
		if (N < 2) return X;
		auto Slope = [&](int32 I) -> float { return float((K[I + 1].Y - K[I].Y) / FMath::Max(1e-4, K[I + 1].X - K[I].X)); };
		auto Hs = [&](int32 I) -> float { return float(K[I + 1].X - K[I].X); };
		auto Tan = [&](int32 I) -> float
		{
			if (I == 0 || I == N - 1)
			{
				// the three-point end slope, kept the same way as its neighbour (0 when it would turn back)
				if (N < 3) return Slope(I == 0 ? 0 : N - 2);
				const int32 Ia = I == 0 ? 0 : N - 2, Ib = I == 0 ? 1 : N - 3;
				const float H0 = Hs(Ia), H1 = Hs(Ib), S0 = Slope(Ia), S1 = Slope(Ib);
				float D = ((2.f * H0 + H1) * S0 - H0 * S1) / FMath::Max(1e-4f, H0 + H1);
				if (D * S0 <= 0.f) D = 0.f;
				else if (S0 * S1 <= 0.f && FMath::Abs(D) > 3.f * FMath::Abs(S0)) D = 3.f * S0;
				return D;
			}
			const float A = Slope(I - 1), B = Slope(I);
			if (A * B <= 0.f) return 0.f;
			const float Wa = 2.f * Hs(I) + Hs(I - 1), Wb = Hs(I) + 2.f * Hs(I - 1);
			return (Wa + Wb) / (Wa / A + Wb / B);
		};
		auto Raw = [&](float Xr) -> float
		{
			if (Xr <= K[0].X) return float(K[0].Y);
			if (Xr >= K[N - 1].X) return float(K[N - 1].Y);
			int32 I = 0;
			while (I < N - 2 && Xr >= K[I + 1].X) ++I;
			const float Hx = FMath::Max(1e-4f, Hs(I)), U = (Xr - float(K[I].X)) / Hx;
			const float H00 = (1.f + 2.f * U) * (1.f - U) * (1.f - U), H10 = U * (1.f - U) * (1.f - U), H01 = U * U * (3.f - 2.f * U), H11 = U * U * (U - 1.f);
			return H00 * float(K[I].Y) + H10 * Hx * Tan(I) + H01 * float(K[I + 1].Y) + H11 * Hx * Tan(I + 1);
		};
		const float Y0 = Raw(0.f), Y1 = Raw(1.f);
		if (FMath::Abs(Y1 - Y0) < 1e-3f) return X;
		return (Raw(X) - Y0) / (Y1 - Y0);
	}
	/** X kept within -Cap..Cap, softly (odd and smooth: about X well inside, about +-Cap far outside) */
	static float SoftPlus(float Y, float K) { return Y / K > 30.f ? Y : K * FMath::Loge(1.f + FMath::Exp(Y / K)); }
	static float SoftClampSym(float X, float Cap, float K)
	{
		K = FMath::Max(1e-3f, K);
		return X - SoftPlus(X - Cap, K) + SoftPlus(-X - Cap, K);
	}
	/** the distance a drift covers in X seconds: speed V rising (Smoother) over Acc, then dying away over Dec */
	static float DriftArea(float X, float V, float Acc, float Dec)
	{
		if (X <= 0.f || V <= 0.f) return 0.f;
		Acc = FMath::Max(0.05f, Acc);
		Dec = FMath::Max(0.05f, Dec);
		if (X <= Acc)
		{
			const float U = X / Acc;
			return V * Acc * (U * U * U * U * (U * U - 3.f * U + 2.5f));
		}
		return V * (0.5f * Acc + Dec * (1.f - FMath::Exp(-(X - Acc) / Dec)));
	}
	static FVector2D RightOf(const FVector2D& D) { return FVector2D(-D.Y, D.X); }
	/** a value seen with a lag of about Tau: the recent past, weighted towards now (fixed samples) */
	template <typename TV, typename FN>
	static TV Lagged(float Tau, const FN& F)
	{
		if (Tau < 0.01f) return F(0.f);
		constexpr int32 N = 8;
		TV Sum = F(0.f) * 0.f;
		float WSum = 0.f;
		for (int32 K = 0; K < N; ++K)
		{
			const float X = 3.f * K / (N - 1);
			const float W = FMath::Exp(-X);
			Sum += F(X * Tau) * W;
			WSum += W;
		}
		return Sum / WSum;
	}
}
namespace SAM = SproutArcMath;

const FSproutArcCamSettings& ASproutRollDirector::ArcSettings() const
{
	if (IsFlyCam())
	{
		switch (ArcPresetIndex())
		{
		case 0: return Fly_A_Dynamic;
		case 1: return Fly_B_Organic;
		default: return Fly_C_Rhythmic;
		}
	}
	if (IsRefCam())
	{
		switch (ArcPresetIndex())
		{
		case 0: return Ref_Soft;
		case 1: return Ref_Dynamic;
		default: return Ref_Organic;
		}
	}
	switch (ArcPresetIndex())
	{
	case 1: return Arc_B_Rhythmic;
	case 2: return Arc_C_Dreamy;
	case 3: return Arc_D_Playful;
	default: return Arc_A_SoftOrganic;
	}
}

int32 ASproutRollDirector::ArcPresetIndex() const
{
	const int32 Id = CamPresetId();
	if (Id >= 30 && Id <= 33) return Id - 30;
	if (Id >= 40 && Id <= 42) return Id - 40;
	if (Id >= 50 && Id <= 52) return Id - 50;
	if (Id == 15) return FMath::Clamp((int32)FlyPreset, 0, 2);
	if (Id == 14) return FMath::Clamp((int32)RefPreset, 0, 2);
	return FMath::Clamp((int32)ArcPreset, 0, 3);
}

bool ASproutRollDirector::IsRefCam() const
{
	const int32 Id = CamPresetId();
	return Id == 14 || (Id >= 40 && Id <= 42) || IsFlyCam();      // (15 Flythrough: 14's Earth, sprouts, close-up and hand-over too)
}

bool ASproutRollDirector::IsFlyCam() const
{
	const int32 Id = CamPresetId();
	return Id == 15 || (Id >= 50 && Id <= 52);
}

int32 ASproutRollDirector::ArcCacheKey() const
{
	return ArcPresetIndex() + (IsFlyCam() ? 20 : IsRefCam() ? 10 : 0);
}

void ASproutRollDirector::FlySurgeWindow(float& OutStart, float& OutEnd) const
{
	// as CamArcPose times it: the turn from when the Earth has left the waiting frame (cached per preset)
	const FSproutArcCamSettings& A = ArcSettings();
	const float* Ex = ArcExitCache.Find(ArcCacheKey());
	if (!Ex) { CamArcPose(0.f); Ex = ArcExitCache.Find(ArcCacheKey()); }
	const float Exit = Ex ? *Ex : ArcPassTime();
	const float Tf = Exit + FMath::Max(0.f, A.ReactionDelay) + FMath::Max(0.2f, A.TurnDuration) + FMath::Max(0.f, A.FollowStartDelay);
	OutStart = Tf + FMath::Max(0.f, A.SurgeDelay);
	OutEnd = OutStart + FMath::Max(0.f, A.SurgeDuration) + FMath::Max(0.f, A.SurgeHold) + 0.5f * FMath::Max(0.f, A.SurgeRelease);
}

float ASproutRollDirector::ArcPassTime() const
{
	const FSproutArcCamSettings& A = ArcSettings();
	return FMath::Max(0.3f, (EarthPaceIndex() == 0 && ArcSteadyPassTime > 0.f) ? ArcSteadyPassTime : A.ApproachDuration + A.PassDuration);
}

float ASproutRollDirector::RefCloseUpWeight(float T) const
{
	// 14 Reference: in to the Earth before the green one falls past the lens (from RefCloseUpLead before it)
	if (!IsRefCam() || RefCloseUpLead <= 0.f || T >= PosterCutTime) return 0.f;
	const float T0 = CrossTime - RefCloseUpLead;
	return SRCM::Smoother((T - T0) / FMath::Max(0.1f, FMath::Min(RefCloseUpSeconds, RefCloseUpLead)));
}

float ASproutRollDirector::RefHandoffTime() const
{
	if (!IsRefCam()) return 1e9f;
	const FSproutArcCamSettings& A = ArcSettings();
	return A.HandoffAfterPass > 0.f ? ArcPassTime() + A.HandoffAfterPass : 1e9f;
}

FSproutCamPose ASproutRollDirector::CamArcPose(float T) const
{
	const FSproutArcCamSettings& A = ArcSettings();
	const float Sig = A.ArcDirection == ESproutArcDirection::Left ? 1.f : -1.f;
	// the beats (each delay counts from the beat named in its setting)
	// the Earth right beside the lens (steady pace: its own time, the Earth starting small far off)
	const float Tab = ArcPassTime();
	const float TurnDur = FMath::Max(0.2f, A.TurnDuration);
	// the turn starts ReactionDelay after the Earth has gone out of the frame (found below, once per preset); until
	// then, for the camera's way (the sprout search), as if it left at the pass
	float Ts = Tab + FMath::Max(0.f, A.ReactionDelay), Te = 0.f, Tf = 0.f, Th = 0.f;
	auto SetBeats = [&](float TurnStart)
	{
		Ts = TurnStart;                                                              // the turn starts
		Te = Ts + TurnDur;                                                           // the turn ends
		Tf = Te + FMath::Max(0.f, A.FollowStartDelay);                              // the drift starts
		Th = Tf + FMath::Max(0.f, A.HeightStartDelay);                              // the rise starts
	};
	SetBeats(Ts);
	FVector2D XYab;
	float Yab;
	FQuat Rq;
	PathAt(RollDistance(Tab), XYab, Yab, Rq);
	const FVector2D D = SRCM::YawDir(Yab), Rr = SRCM::YawDir(Yab + 90.f);
	const FVector E0 = EarthCenterAt(0.f, false);
	const float VRef = ArcDriftRefSpeed();                  // the Earth's own speed after the pass (RollSpeed for the usual roll)
	const float Vmax = FMath::Max(0.f, A.FollowSpeedMultiplier) * VRef;
	const float Acc = FMath::Max(0.05f, A.FollowAccelerationDuration), Dec = FMath::Max(0.05f, A.FollowDriftSeconds);
	const float VPulse = FMath::Max(0.f, A.DriftPulseAmount) * VRef;
	auto DriftDist = [&](float X) -> float
	{
		if (X <= 0.f) return 0.f;
		if (A.FollowSpeedCurve)
		{
			// the curve: speed against seconds (fixed steps, Simpson)
			X = FMath::Min(X, 40.f);
			constexpr int32 N = 48;
			const float H = X / N;
			float Sum = 0.f;
			for (int32 I = 0; I <= N; ++I)
				Sum += ((I == 0 || I == N) ? 1.f : (I % 2 ? 4.f : 2.f)) * FMath::Max(0.f, A.FollowSpeedCurve->GetFloatValue(I * H)) * VRef;
			return Sum * H / 3.f;
		}
		return SAM::DriftArea(X, Vmax, Acc, Dec) + SAM::DriftArea(X - A.DriftPulseDelay, VPulse, Acc, Dec);
	};
	const float DriftTotal = FMath::Max(1.f, DriftDist(40.f));

	// where the camera is (before its inertia), standing Side cm beside the Earth's way at the pass
	auto LocRaw = [&](float Side, float t) -> FVector
	{
		const FVector2D A0 = XYab - Rr * (Sig * Side);
		FVector2D XY = A0 + D * (A.ApproachCreep * SRCM::Smooth(0.f, Tab, t));
		// the turn: on the spot, a small arc (out and round)
		const float Wt = SRCM::Smoother((t - Ts) / TurnDur);
		XY += D * (A.TurnArc * Wt) - Rr * (Sig * 0.5f * A.TurnArc * FMath::Sin(PI * Wt));
		// the drift: towards where the Earth was when it started, bowing to one side, coming to rest
		FVector2D Dd = (FVector2D(EarthCenterAt(Tf, false)) - A0).GetSafeNormal();
		if (Dd.IsNearlyZero()) Dd = D;
		const float Dist = DriftDist(t - Tf);
		XY += Dd * Dist - SAM::RightOf(Dd) * (Sig * A.ArcStrength * SRCM::Smoother(Dist / DriftTotal));
		const float Hu = SAM::Curve01(A.HeightCurve, (t - Th) / FMath::Max(0.5f, A.HeightDuration), 1.f);
		float Z = GroundZ + A.StartHeight + (A.EndHeight - A.StartHeight) * Hu;
		if (A.HeightWaveAmount != 0.f)
			Z += A.HeightWaveAmount * FMath::Sin(2.f * PI * FMath::Max(0.f, t - Th) / FMath::Max(1.f, A.HeightWaveSeconds)) * SRCM::Smooth(Th, Th + 1.5f, t);
		FVector L(XY.X, XY.Y, Z);
		if (A.ChaseAmount > 0.f)
		{
			// following behind as the spec's formula (off by default: the camera sees the Earth off)
			const FVector EL = SAM::Lagged<FVector>(A.FollowLag, [&](float X) { return EarthCenterAt(FMath::Max(0.f, t - X), false); });
			const FVector2D Fs = SAM::Lagged<FVector2D>(A.DirectionLag, [&](float X)
			{
				FVector2D Q;
				float Yw;
				FQuat Rot;
				PathAt(RollDistance(FMath::Max(0.f, t - X)), Q, Yw, Rot);
				return SRCM::YawDir(Yw);
			}).GetSafeNormal();
			const FVector2D Rs = SAM::RightOf(Fs);
			// (Reference) to the inside of the way's bend: the side follows which way the path turns just here
			float SideSign = 1.f;
			if (A.bChaseInsideCurve)
			{
				const float Sn = RollDistance(FMath::Max(0.f, t - A.FollowLag));
				FVector2D Q0, Q1;
				float Y0, Y1;
				FQuat R0, R1;
				PathAt(FMath::Max(0.f, Sn - 150.f), Q0, Y0, R0);
				PathAt(Sn + 150.f, Q1, Y1, R1);
				SideSign = FMath::Tanh(FMath::FindDeltaAngleDegrees(Y0, Y1) / 6.f);      // + = bends right (the inside is on the right)
			}
			// (Reference) settling: a little farther back just before the hand-over to the original camera
			const float Hand = RefHandoffTime();
			const float Far = FMath::Lerp(1.f, FMath::Max(0.3f, A.SettleDistanceScale), SRCM::Smoother((t - (Hand - 1.5f)) / 1.5f));
			// (15 Flythrough) the surge: the distance to the Earth shrinks fast along CameraTravelKeys (the camera runs
			// faster than the Earth) and the camera dips low, then a long, soft slow-down back (slower than the Earth)
			float Near = 0.f;
			if (A.SurgeDuration > 0.f)
			{
				const float T0s = Tf + FMath::Max(0.f, A.SurgeDelay);
				const float Ui = (t - T0s) / A.SurgeDuration;
				const float In = A.CameraTravelKeys.Num() >= 2 ? SAM::Pchip01(A.CameraTravelKeys, Ui) : SRCM::Smoother(Ui);
				const float Out = SRCM::Smoother((t - (T0s + A.SurgeDuration + FMath::Max(0.f, A.SurgeHold))) / FMath::Max(0.2f, A.SurgeRelease));
				Near = In * (1.f - Out);
			}
			const float Dch = FMath::Lerp(A.FollowDistance, FMath::Clamp(A.SurgeDistance, 0.5f, A.FollowDistance), Near);
			const float Hch = FMath::Lerp(A.FollowHeight, A.SurgeHeight, Near);
			const FVector Target = EL - FVector(Fs.X, Fs.Y, 0.f) * (Dch * EarthRadius * Far)
				+ FVector(0.f, 0.f, Hch * EarthRadius + (A.bChaseRises ? (A.EndHeight - A.StartHeight) * Hu : 0.f))
				+ FVector(Rs.X, Rs.Y, 0.f) * (A.FollowSideOffset * EarthRadius * SideSign);
			L = FMath::Lerp(L, Target, FMath::Clamp(A.ChaseAmount, 0.f, 1.f) * SRCM::Smoother((t - Tf) / (Acc + 1.f)));
		}
		return L;
	};

	// how far beside the way (found below with the turn's timing, once per preset)
	float Side = FMath::Max(1.15f * EarthRadius + 60.f, A.PassSideDistance);
	const int32 CacheKey = ArcCacheKey();
	auto Loc = [&](float t) { return SAM::Lagged<FVector>(A.CameraInertia, [&](float X) { return LocRaw(Side, t - X); }); };

	auto FocalAt = [&](float t)
	{
		const float F = FMath::Lerp(A.FocalStart, A.FocalLength, SRCM::Smoother((t - Ts) / (TurnDur + 0.8f)));
		return FMath::Max(8.f, FMath::Lerp(F, A.FocalEnd, SRCM::Smoother((t - (Tf + A.FocalEndDelay)) / FMath::Max(0.5f, A.FocalEndSeconds))));
	};
	auto EarthAim = [&](float t) { return SAM::Lagged<FVector>(A.LookAtLag, [&](float X) { return EarthCenterAt(FMath::Max(0.f, t - X), false); }); };
	auto YawPitch = [](const FVector& From, const FVector& To, float& Y, float& P)
	{
		const FVector V = To - From;
		Y = FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X));
		P = FMath::RadiansToDegrees(FMath::Atan2(V.Z, FMath::Max(1.f, V.Size2D())));
	};
	// (1)-(3) the look while it waits: on the Earth's starting place, drawn a little after the Earth (it is left behind)
	auto LookA = [&](float t, const FVector& L, float& Y, float& P)
	{
		const float K = 0.3f * SRCM::Smooth(EarthPopTime, Tab, t) + 0.12f * SRCM::Smooth(Tab - 0.3f, Tab + 0.5f, t);
		YawPitch(L, FMath::Lerp(E0, EarthAim(t), K), Y, P);
	};
	// (7) the screen path the Earth follows after the turn (0,0 = top left .. 1,1 = bottom right), as -1..1 (x right, y up)
	auto Guide = [&](float t)
	{
		const float Kx[4] = { A.ScreenPathStart.X, A.ScreenPathMid.X, A.ScreenPathCurve.X, A.TargetScreenPosition.X };
		const float Ky[4] = { A.ScreenPathStart.Y, A.ScreenPathMid.Y, A.ScreenPathCurve.Y, A.TargetScreenPosition.Y };
		const float X = 3.f * SRCM::Smoother((t - Te) / FMath::Max(0.5f, A.ScreenPathSeconds));
		return FVector2D(2.f * SRCM::CatmullRom(Kx, 4, X) - 1.f, 1.f - 2.f * SRCM::CatmullRom(Ky, 4, X));
	};
	auto LookB = [&](float t, const FVector& L, float& Y, float& P)
	{
		float Y0, P0;
		YawPitch(L, EarthAim(t), Y0, P0);
		const FVector2D G = Guide(t);
		const float F = FocalAt(t);
		Y = Y0 - FMath::RadiansToDegrees(FMath::Atan(G.X * SRCM::TanH(F)));
		P = SAM::SoftCap(P0 - FMath::RadiansToDegrees(FMath::Atan(G.Y * SRCM::TanV(F))), A.MaxPitchUp);
	};
	// the up/down look comes a little later than the turn (its own lag)
	auto PitchB = [&](float t)
	{
		return SAM::Lagged<float>(A.PitchLag, [&](float X)
		{
			float Y, P;
			LookB(t - X, Loc(t - X), Y, P);
			return P;
		});
	};

	// how far beside the way: the asked distance, moved out (in steps) until no sprout comes near the camera's path
	auto FindSide = [&](float Base)
	{
		const bool bHideFill = CamHidesFill();
		float Best = Base, BestClear = -1e9f;
		for (int32 I = 0; I < 6; ++I)
		{
			const float Sd = Base + 35.f * I;
			float Clear = 1e9f;
			for (float t = 0.f; t < WhiteFadeStart; t += 0.2f)
			{
				const FVector L = LocRaw(Sd, t);
				for (const FSproutRollPiece& O : Pieces)
				{
					if (O.Role != ESproutRollRole::Sprout || (O.bFill && bHideFill) || O.bForeground) continue;
					const float G = SRCM::Smooth(O.Birth, O.Birth + FMath::Max(0.3f, EmergeSeconds), t);
					if (G > 0.f) Clear = FMath::Min(Clear, FVector::Dist(L, O.Foot + FVector(0.f, 0.f, 0.5f * O.Height)) - G * (0.55f * O.Size + 45.f));
				}
			}
			if (Clear > BestClear) { BestClear = Clear; Best = Sd; }
			if (Clear >= 40.f) { Best = Sd; break; }
		}
		return Best;
	};
	// when the whole Earth has gone past the edge of the waiting frame (on its side); the turn is timed from that
	auto FindExit = [&]()
	{
		SetBeats(1e5f);                                      // (the waiting camera only, no turn yet)
		for (float t = FMath::Min(EarthPopTime + 1.f, 0.5f * (EarthPopTime + Tab)); t < Tab + 1.5f; t += 0.02f)
		{
			const FVector L = Loc(t);
			float Y, P;
			LookA(t, L, Y, P);
			const FRotator R(P, Y, 0.f);
			const FVector V = EarthCenterAt(t, false) - L;
			const float Dv = FMath::Max(1.f, V.Size());
			const float Ang = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(V, FRotationMatrix(R).GetUnitAxis(EAxis::Y)), FVector::DotProduct(V, R.Vector())));
			const float Half = FMath::RadiansToDegrees(FMath::Atan(SRCM::TanH(FocalAt(t)))) + FMath::RadiansToDegrees(FMath::Asin(FMath::Min(1.f, EarthRadius / Dv)));
			if (-Sig * Ang > Half) return t;
		}
		return Tab;
	};
	{
		const float* CSide = ArcSideCache.Find(CacheKey);
		const float* CExit = ArcExitCache.Find(CacheKey);
		float Exit = Tab;
		if (CSide && CExit) { Side = *CSide; Exit = *CExit; }
		else
		{
			// first with the turn timed from the pass, then again with the turn timed from the exit found
			const float Base = Side;
			Side = FindSide(Base);
			Exit = FindExit();
			SetBeats(Exit + FMath::Max(0.f, A.ReactionDelay));
			Side = FindSide(Base);
			Exit = FindExit();
			if (Pieces.Num() > 0)
			{
				ArcSideCache.Add(CacheKey, Side);
				ArcExitCache.Add(CacheKey, Exit);
			}
		}
		SetBeats(Exit + FMath::Max(0.f, A.ReactionDelay));
	}

	auto LookAc = LookA;
	// the turn from the waiting look to the following look, the asked way round (Left = to the left), unwrapped in
	// fixed steps from its start so it never takes the other way: the change of yaw by time Tu
	auto TurnDelta = [&](float Tu)
	{
		float YAp, PAp, YBp, PBp;
		const FVector Lp = Loc(Ts);
		LookAc(Ts, Lp, YAp, PAp);
		LookB(Ts, Lp, YBp, PBp);
		float Dl = FMath::FindDeltaAngleDegrees(YAp, YBp);
		if (Sig * Dl > 30.f) Dl -= Sig * 360.f;   // Left turns the yaw down (to the left), Right up
		constexpr int32 Steps = 8;
		for (int32 I = 1; I <= Steps; ++I)
		{
			const float Ti = FMath::Lerp(Ts, Tu, float(I) / Steps);
			const FVector Li = Loc(Ti);
			float YAi, PAi, YBi, PBi;
			LookAc(Ti, Li, YAi, PAi);
			LookB(Ti, Li, YBi, PBi);
			Dl += FMath::FindDeltaAngleDegrees(YBp, YBi) - FMath::FindDeltaAngleDegrees(YAp, YAi);
			YAp = YAi;
			YBp = YBi;
		}
		return Dl;
	};
	// a turn asked for by angle: it turns that far (more or less than the following look), then settles onto the
	// following look over about the turn's own time (a little overshoot / catch-up at the end)
	float Cr = 0.f;
	if (A.TurnAngle > 1.f) Cr = -Sig * A.TurnAngle - TurnDelta(Te);

	const FVector LocT = Loc(T);
	float YA, PA, YB, PB;
	LookAc(T, LocT, YA, PA);
	LookB(T, LocT, YB, PB);
	PB = PitchB(T);

	// (4) the turn: the look goes from the waiting look over to the following look, the asked way round (Left = to the
	// left), unwrapped in fixed steps from its start so it never takes the other way; at the end it simply is the
	// following look (turning at the same speed: no stop)
	const float Wy = A.TurnProgressKeys.Num() >= 2 ? SAM::Pchip01(A.TurnProgressKeys, (T - Ts) / TurnDur) : SAM::Curve01(A.TurnSpeedCurve, (T - Ts) / TurnDur, A.TurnEaseSkew);
	const float Wp = SAM::Curve01(A.TurnSpeedCurve, (T - Ts - A.PitchDelay) / (1.25f * TurnDur), A.TurnEaseSkew);
	float Yaw = YA;
	if (T >= Te) Yaw = YB + Cr * (1.f - SRCM::Smoother((T - Te) / TurnDur));
	else if (T > Ts) Yaw = YA + (TurnDelta(T) + Cr) * Wy;
	float Pitch = FMath::Lerp(PA, PB, Wp);
	const FVector Ec = EarthCenterAt(T, true);

	// (Reference) a lean into the turn: follows how fast the turn goes (a little later), and comes back to level with
	// some weight after it (left turn = the left side down)
	float RollNow = 0.f;
	if (A.RollMax != 0.f)
	{
		// the turn's speed (0..1 of its fastest), RollDelay later
		auto W = [&](float X) { return A.TurnProgressKeys.Num() >= 2 ? SAM::Pchip01(A.TurnProgressKeys, X) : SAM::Curve01(A.TurnSpeedCurve, X, A.TurnEaseSkew); };
		constexpr float H = 0.01f;
		float Peak = 1e-3f;
		for (int32 I = 1; I < 40; ++I) Peak = FMath::Max(Peak, (W(I / 40.f + H) - W(I / 40.f - H)) / (2.f * H));
		auto Rate = [&](float Local)
		{
			const float U = (Local - A.RollDelay) / TurnDur;
			if (U <= 0.f || U >= 1.f) return 0.f;
			return FMath::Clamp((W(U + H) - W(U - H)) / (2.f * H) / Peak, 0.f, 1.f);
		};
		// with weight: an average over the last RollRecoveryDuration (so it leans in a little late and comes back slowly)
		const float Tau = FMath::Max(0.f, A.RollRecoveryDuration) / 3.f;
		auto Lean = [&](float Local) { return SAM::Lagged<float>(Tau, [&](float X) { return Rate(Local - X); }); };
		// scaled so that its deepest is RollMax
		float LeanPeak = 1e-3f;
		const float Span = A.RollDelay + TurnDur + 3.f * Tau;
		for (int32 I = 1; I < 32; ++I) LeanPeak = FMath::Max(LeanPeak, Lean(Span * I / 32.f));
		// Sig = the way round (+ = Left: the yaw goes down), and a left turn leans the left side down (measured:
		// the camera's right side then goes up)
		RollNow = Sig * A.RollMax * FMath::Min(1.f, Lean(T - Ts) / LeanPeak);
	}
	// the Earth always in the picture (2026-12-13): its centre is kept inside the frame (Limit of the half width / height
	// from the middle), softly: the look is left as it is well inside, and near the edge it is drawn round after the
	// Earth (so at least about half of it shows: the edge may cut it, it never leaves)
	if (bArcKeepEarthInFrame && FVector::DistSquared2D(Ec, LocT) > 1.f)
	{
		const float F = FocalAt(T);
		float Lim = FMath::Clamp(ArcEarthFrameLimit, 0.3f, 1.f);
		const float TanHf = SRCM::TanH(F), TanVf = SRCM::TanV(F);
		// (Reference) the lean turns the picture about its middle: the limit is made smaller by as much as the lean
		// can carry a point outward (the worst corner of a tall frame), so the centre stays inside after it
		if (RollNow != 0.f)
		{
			const float R = FMath::DegreesToRadians(FMath::Min(FMath::Abs(RollNow), 45.f));
			const float Asp = FMath::Max(TanVf / TanHf, TanHf / TanVf);
			Lim /= FMath::Cos(R) + Asp * FMath::Sin(R);
		}
		const FVector V = Ec - LocT;
		const FVector Dn = V.GetSafeNormal();
		const float YawE = FMath::RadiansToDegrees(FMath::Atan2(V.Y, V.X));
		const float PitchE = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Dn.Z, -1.f, 1.f)));
		// (1) roughly, by angles, with room to spare: brings the Earth in front of the lens from anywhere (behind, beside)
		{
			const float Hh = FMath::RadiansToDegrees(FMath::Atan(1.5f * TanHf / FMath::Max(0.3f, FMath::Cos(FMath::DegreesToRadians(Pitch)))));
			const float Hv = FMath::RadiansToDegrees(FMath::Atan(1.5f * TanVf));
			const float RelY = FMath::FindDeltaAngleDegrees(Yaw, YawE);
			Yaw += RelY - SAM::SoftClampSym(RelY, Hh, 0.18f * Hh);      // (kept unwrapped: the turn's way round)
			Pitch = PitchE - SAM::SoftClampSym(PitchE - Pitch, Hv, 0.18f * Hv);
		}
		// (2) exactly, on the screen: where the Earth's centre is in the frame (-1..1), kept within Lim softly, and the
		// look turned (yaw and pitch, no roll) so that it is exactly there
		{
			const FRotationMatrix M(FRotator(Pitch, Yaw, 0.f));
			const float X = FVector::DotProduct(Dn, M.GetUnitAxis(EAxis::X));
			if (X > 0.05f)
			{
				const float U = FVector::DotProduct(Dn, M.GetUnitAxis(EAxis::Y)) / (X * TanHf);
				const float W = FVector::DotProduct(Dn, M.GetUnitAxis(EAxis::Z)) / (X * TanVf);
				const float U2 = SAM::SoftClampSym(U, Lim, 0.12f), W2 = SAM::SoftClampSym(W, Lim, 0.12f);
				if (FMath::Abs(U2 - U) + FMath::Abs(W2 - W) > 1e-6f)
				{
					// the ray through (U2, W2) in the camera's own axes (x ahead, y right, z up)
					const FVector Rc = FVector(1.f, U2 * TanHf, W2 * TanVf).GetSafeNormal();
					// pitch: the ray's height after pitching must be the Earth's: Rc.X sin P + Rc.Z cos P = Dn.Z
					const float RcLen = FMath::Max(1e-4f, FMath::Sqrt(Rc.X * Rc.X + Rc.Z * Rc.Z));
					const float Phi = FMath::Atan2(Rc.Z, Rc.X);
					const float As = FMath::Asin(FMath::Clamp(Dn.Z / RcLen, -1.f, 1.f));
					const float P1 = FMath::RadiansToDegrees(As - Phi), P2 = FMath::RadiansToDegrees(PI - As - Phi);
					const float Pn = FMath::Abs(FMath::FindDeltaAngleDegrees(Pitch, P1)) <= FMath::Abs(FMath::FindDeltaAngleDegrees(Pitch, P2)) ? P1 : P2;
					const float Pr = FMath::DegreesToRadians(Pn);
					// yaw: the Earth's heading less the ray's own heading after the pitch
					const float Alpha = FMath::RadiansToDegrees(FMath::Atan2(Rc.Y, Rc.X * FMath::Cos(Pr) - Rc.Z * FMath::Sin(Pr)));
					Yaw += FMath::FindDeltaAngleDegrees(Yaw, YawE - Alpha);
					Pitch = Pitch + FMath::FindDeltaAngleDegrees(Pitch, Pn);
				}
			}
		}
	}

	FSproutCamPose P;
	P.Loc = LocT;
	P.Aim = LocT + FRotator(Pitch, Yaw, 0.f).Vector() * FMath::Max(200.f, FVector::Dist(LocT, Ec));
	P.Focus = Ec;
	P.Focal = FocalAt(T);
	P.Aperture = EnableDepthOfField ? CamOriginalAperture(T) : SRCM::NoDofAperture;
	P.YawHint = Yaw;
	P.Clamp = A.AllowOffscreen ? 0.f : 1.f;
	P.Roll = RollNow;
	return P;
}

// ====================================================================== which camera / fall is in use, and the plan

int32 ASproutRollDirector::CamPresetId() const
{
	if (CameraPresetKey > -0.5f) return FMath::RoundToInt(CameraPresetKey);
	if (!bLiveCam || bLiveOriginal) return -1;
	if (CameraSequence != ESproutCamSequence::None) return 19 + (int32)CameraSequence;
	if (CameraMode == ESproutCamMode::ArcPassThroughRearFollow) return 30 + (int32)ArcPreset;
	if (CameraMode == ESproutCamMode::ReferenceFlight) return 40 + FMath::Clamp((int32)RefPreset, 0, 2);
	if (CameraMode == ESproutCamMode::Flythrough) return 50 + FMath::Clamp((int32)FlyPreset, 0, 2);
	return (int32)CameraMode;
}

bool ASproutRollDirector::CamHidesFill() const
{
	return bHideFillWithCameraWork && CamPresetId() > 0;        // -1 (no key) and 0 (00 Original) keep them
}

ESproutRollFallMode ASproutRollDirector::EffectiveFallMode() const
{
	if (FallModeKey > -0.5f)
		return FallModeKey >= 1.5f ? ESproutRollFallMode::None : FallModeKey >= 0.5f ? ESproutRollFallMode::FeatherFlutter : ESproutRollFallMode::Original;
	return (bLiveCam && !bLiveOriginal) ? FallMode : ESproutRollFallMode::Original;
}

int32 ASproutRollDirector::PlanSignature() const
{
	// the original fall never depends on the camera; FeatherFlutter's rain is laid out round the camera in use
	// the Arc camera's Earth pace changes the Earth's way and timing (the usual roll: -1, nothing added)
	const int32 Pace = EarthPaceIndex();
	const ESproutRollFallMode Fall = EffectiveFallMode();
	// (14 Reference lays out its own sprouts: smaller, more, level with the Earth, and its own beside its way)
	const int32 Ref = IsRefCam() ? 3000 + CamPresetId() : 0;
	return (Fall == ESproutRollFallMode::FeatherFlutter ? 1001 + CamPresetId() : Fall == ESproutRollFallMode::None ? 500 : 0)
		+ (Pace >= 0 ? 100000 * (Pace + 1) : 0) + 10 * Ref;
}

void ASproutRollDirector::EnsurePlan()
{
	if (!bPlanBuilt || BuiltSignature != PlanSignature()) BuildPlan();
}

// ====================================================================== the camera in use

FSproutCamPose ASproutRollDirector::CamFinal(float T, float* OutNonOriginal) const
{
	if (OutNonOriginal) *OutNonOriginal = 0.f;
	if (T >= PosterCutTime) return CamOriginal(T);      // the main visual is always the poster framing
	TArray<FSproutCamSpan> Sp;
	CamSpans(T, Sp);
	float NonOrig = 0.f;
	for (const FSproutCamSpan& S : Sp) if (S.Mode != ESproutCamMode::Original) NonOrig += S.W;
	const float Wc = RefCloseUpWeight(T);
	if (NonOrig <= 0.f && Wc <= 0.f) return CamOriginal(T);
	const FVector EarthNow = EarthCenterAt(T, false);
	FSproutCamPose P = CamModePose(Sp[0].Mode, T, Sp[0].T0, Sp[0].T1);
	if (Sp.Num() > 1)
	{
		// which way round the Earth: the shortest at the start of this blend, then followed (never flips to the other side)
		const FSproutCamSpan S0 = Sp[0], S1 = Sp[1];
		float Turn, YawTurn;
		SRCM::BlendRefs([this, &S0](float X) { return CamModePose(S0.Mode, X, S0.T0, S0.T1); },
			[this, &S1](float X) { return CamModePose(S1.Mode, X, S1.T0, S1.T1); },
			[this](float X) { return EarthCenterAt(X, false); }, FMath::Max(0.f, S1.T0), T, Turn, YawTurn);
		FSproutCamPose B = CamModePose(S1.Mode, T, S1.T0, S1.T1);
		CamPrepUp(P);
		CamPrepUp(B);
		P = SRCM::Blend(P, B, S1.W, EarthNow, Turn, YawTurn);
	}
	if (Wc > 0.f)
	{
		// 14 Reference: moves in along its own line to the Earth until the Earth is RefCloseUpWidth of the frame's
		// width, and looks at it (the same lens, so only the distance changes)
		const FVector V = P.Loc - EarthNow;
		const float Dn = V.Size();
		const float Want = EarthRadius / (FMath::Clamp(RefCloseUpWidth, 0.1f, 1.5f) * SRCM::TanH(P.Focal));
		if (Dn > 1.f && Want < Dn) P.Loc = EarthNow + V / Dn * FMath::Lerp(Dn, Want, Wc);
		P.Aim = FMath::Lerp(P.Aim, EarthNow, Wc);
		P.Focus = EarthNow;
		NonOrig = FMath::Max(NonOrig, Wc);
	}
	if (OutNonOriginal) *OutNonOriginal = NonOrig;

	// a gentle hand-held sway (off by default)
	if (EnableCameraShake && ShakeAmount > 0.f)
	{
		const float A = ShakeAmount * NonOrig;
		auto W = [T](float F, float Ph) { return FMath::Sin(2.f * PI * F * T + Ph); };
		P.Loc += A * FVector(3.f * W(0.31f, 0.f) + 1.2f * W(0.83f, 1.f), 3.f * W(0.37f, 2.f) + 1.2f * W(0.97f, 3.f), 2.f * W(0.43f, 4.f));
		P.Aim += A * FVector(6.f * W(0.27f, 5.f), 6.f * W(0.33f, 6.f), 4.f * W(0.39f, 0.5f));
	}

	// never inside the Earth, an object or the floor (pushed out softly as things grow; the original camera is never touched)
	if (EnableCameraCollision)
	{
		FVector L = P.Loc;
		const FVector E = EarthCenterAt(T, true);
		for (int32 It = 0; It < 2; ++It)
		{
			auto PushOut = [&L](const FVector& C, float Need)
			{
				const FVector V = L - C;
				const float D = V.Size();
				if (D < Need) L = C + (D > 1.f ? V / D : FVector::UpVector) * Need;
			};
			PushOut(E, 1.45f * EarthRadius);
			const bool bHideFill = CamHidesFill();
			for (const FSproutRollPiece& O : Pieces)
			{
				if (O.Role == ESproutRollRole::Sprout && !(O.bFill && bHideFill))
				{
					const float G = SRCM::Smooth(O.Birth, O.Birth + FMath::Max(0.3f, EmergeSeconds), T);
					if (G > 0.f) PushOut(O.Foot + FVector(0.f, 0.f, 0.5f * O.Height), G * (0.55f * O.Size + 45.f));
				}
				else if (O.Role == ESproutRollRole::Rain && T > O.Birth && T < O.Burst + 0.3f)
				{
					// grows in as it appears and shrinks away as it pops (no step)
					const float G = SRCM::Smooth(O.Birth, O.Birth + 0.5f, T) * (1.f - SRCM::Smooth(O.Burst - 0.1f, O.Burst + 0.3f, T));
					if (G > 0.f) PushOut(O.bFlutter ? RainCenterAt(O, T) : O.Foot + FVector(0.f, 0.f, 0.5f * O.Height + RainHeight(O.FallSpeed, FMath::Max(0.f, O.Land - T))), G * (0.55f * O.Size + 45.f));
				}
			}
			L.Z = FMath::Max(L.Z, GroundZ + 45.f);
		}
		P.Loc = FMath::Lerp(P.Loc, L, NonOrig);
	}

	// keep the Earth in the frame where the mode asks for it
	if (P.Clamp > 0.f)
	{
		const FVector E = EarthCenterAt(T, true);
		for (int32 It = 0; It < 2; ++It)
		{
			const FQuat Q = CamRotation(P);
			const FVector Fw = Q.GetForwardVector(), Rt = Q.GetRightVector(), Up = Q.GetUpVector();
			const FVector V = E - P.Loc;
			const float X = FVector::DotProduct(V, Fw);
			if (X < 50.f) break;
			const float Uu = FVector::DotProduct(V, Rt) / X / SRCM::TanH(P.Focal), Vv = FVector::DotProduct(V, Up) / X / SRCM::TanV(P.Focal);
			constexpr float Lim = 0.78f;
			const float Cu = FMath::Clamp(Uu, -Lim, Lim), Cv = FMath::Clamp(Vv, -Lim, Lim);
			if (FMath::IsNearlyEqual(Cu, Uu) && FMath::IsNearlyEqual(Cv, Vv)) break;
			const float Da = FVector::Dist(P.Aim, P.Loc);
			P.Aim += (Rt * ((Uu - Cu) * SRCM::TanH(P.Focal)) + Up * ((Vv - Cv) * SRCM::TanV(P.Focal))) * Da * P.Clamp;
		}
	}
	return P;
}

void ASproutRollDirector::CameraPose(float T, FVector& OutLoc, FQuat& OutRot, FVector& OutFocus) const
{
	if (bPlanningCamera) { CameraPoseOriginal(T, OutLoc, OutRot, OutFocus); return; }
	float NonOrig = 0.f;
	const FSproutCamPose P = T < PosterCutTime ? CamFinal(T, &NonOrig) : FSproutCamPose();
	if (NonOrig <= 0.f)
	{
		CameraPoseOriginal(T, OutLoc, OutRot, OutFocus);      // exactly as before
		return;
	}
	OutLoc = P.Loc;
	OutRot = CamRotation(P);
	OutFocus = P.Focus;
}

float ASproutRollDirector::ActiveFocal(float T) const
{
	if (T >= PosterCutTime) return PosterFocal;
	if (bPlanningCamera) return 30.f;
	return CamFinal(T).Focal;
}

// ====================================================================== info

TMap<FString, float> ASproutRollDirector::GetCameraShotTimes()
{
	TArray<FSproutCamShot> S;
	CamShots(S);
	TMap<FString, float> Out;
	for (int32 I = 0; I < S.Num(); ++I)
		Out.Add(FString::Printf(TEXT("Cam %d %s"), I, *CamModeName(S[I].Mode)), S[I].StartTime);
	return Out;
}

FVector ASproutRollDirector::GetEarthCenterAtTime(float Seconds)
{
	EnsurePlan();
	return EarthCenterAt(FMath::Clamp(Seconds, 0.f, TotalDuration), true);
}

FString ASproutRollDirector::DescribeCameraAt(float Seconds)
{
	EnsurePlan();
	const float T = FMath::Clamp(Seconds, 0.f, TotalDuration);
	TArray<FSproutCamSpan> Sp;
	CamSpans(T, Sp);
	ESproutCamMode Main = ESproutCamMode::Original;
	float Best = -1.f;
	for (const FSproutCamSpan& S : Sp) if (S.W > Best) { Best = S.W; Main = S.Mode; }
	if (T >= PosterCutTime) Main = ESproutCamMode::Original;
	FVector L, F;
	FQuat Q;
	CameraPose(T, L, Q, F);
	const FRotator R = Q.Rotator();
	const TCHAR* Look = Main == ESproutCamMode::TrailFocus ? TEXT("虹の道 (trail)") : Main == ESproutCamMode::FixedObservation ? TEXT("固定点 (fixed point)")
		: Main == ESproutCamMode::WorldReveal ? TEXT("道の全体 (whole band)") : T >= PosterCutTime ? TEXT("ポスター (poster)") : TEXT("地球 (Earth)");
	ESproutCamSequence Seq = CameraSequence;
	if (CameraPresetKey > -0.5f) { const int32 K = FMath::RoundToInt(CameraPresetKey); Seq = (K >= 20 && K <= 23) ? (ESproutCamSequence)(K - 19) : ESproutCamSequence::None; }
	else if (!bLiveCam || bLiveOriginal) Seq = ESproutCamSequence::None;
	const FString Arc = (Main == ESproutCamMode::ArcPassThroughRearFollow || Main == ESproutCamMode::ReferenceFlight || Main == ESproutCamMode::Flythrough)
		? TEXT(" | preset ") + (IsFlyCam() ? StaticEnum<ESproutFlyPreset>()->GetDisplayNameTextByValue((int64)ArcPresetIndex()).ToString()
			: IsRefCam() ? StaticEnum<ESproutRefPreset>()->GetDisplayNameTextByValue((int64)ArcPresetIndex()).ToString()
			: StaticEnum<ESproutArcPreset>()->GetDisplayNameTextByValue((int64)ArcPresetIndex()).ToString())
			+ TEXT(" | Earth ") + (EarthPaceIndex() == 1 ? TEXT("緩急あり") : EarthPaceIndex() == 0 ? TEXT("緩急なし") : TEXT("いつもの速さ")) : FString();
	return FString::Printf(TEXT("%.2f s | %s%s | sequence %s | fall %s | height %.0f cm | distance %.0f cm | %.1f mm | pitch %.1f yaw %.1f roll %.1f | looks at %s%s"),
		T, *CamModeName(Main), *Arc, *StaticEnum<ESproutCamSequence>()->GetDisplayNameTextByValue((int64)Seq).ToString(),
		*StaticEnum<ESproutRollFallMode>()->GetDisplayNameTextByValue((int64)EffectiveFallMode()).ToString(),
		L.Z - GroundZ, FVector::Dist(L, EarthCenterAt(T, true)), ActiveFocal(T), R.Pitch, R.Yaw, R.Roll, Look,
		Sp.Num() > 1 ? TEXT(" | (切り替え中)") : TEXT(""));
}

// ====================================================================== preview keys while playing

/** a Movie Render Queue render is running (in the editor or from the command line): the preview keys stay off */
static bool SproutMovieRenderRunning()
{
	const TCHAR* Cmd = FCommandLine::Get();
	if (FCString::Strifind(Cmd, TEXT("-MoviePipeline")) || FCString::Strifind(Cmd, TEXT("-LevelSequence="))) return true;
	static UClass* PipelineClass = nullptr;
	if (!PipelineClass) PipelineClass = FindObject<UClass>(nullptr, TEXT("/Script/MovieRenderPipelineCore.MoviePipelineBase"));
	if (!PipelineClass) return false;
	TArray<UObject*> Found;
	GetObjectsOfClass(PipelineClass, Found, true);
	for (const UObject* O : Found) if (IsValid(O) && !O->IsTemplate()) return true;
	return false;
}

void ASproutRollDirector::CamPreviewBind()
{
	UWorld* World = GetWorld();
	if (bKeysBound || !bPreviewKeys || !World || !World->IsGameWorld()) return;
	if (SproutMovieRenderRunning()) { bKeysBound = true; return; }     // a render: never bound
	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC) return;
	EnableInput(PC);
	if (!InputComponent) return;
	const FKey Keys[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight,
		EKeys::Nine, EKeys::V, EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::Y, EKeys::U, EKeys::I, EKeys::O, EKeys::J, EKeys::K, EKeys::L, EKeys::Z, EKeys::X, EKeys::N, EKeys::F, EKeys::G, EKeys::R, EKeys::P, EKeys::H };
	for (const FKey& K : Keys)
	{
		FInputKeyBinding& B = InputComponent->BindKey(K, IE_Pressed, this, &ASproutRollDirector::CamPreviewOnKey);
		B.bConsumeInput = false;
		B.bExecuteWhenPaused = true;
	}
	bKeysBound = true;
}

void ASproutRollDirector::CamPreviewOnKey(FKey Key)
{
	static const TMap<FKey, int32> Ids = {
		{ EKeys::Zero, 0 }, { EKeys::One, 1 }, { EKeys::Two, 2 }, { EKeys::Three, 3 }, { EKeys::Four, 4 }, { EKeys::Five, 5 },
		{ EKeys::Six, 6 }, { EKeys::Seven, 7 }, { EKeys::Eight, 8 }, { EKeys::Nine, 9 }, { EKeys::V, 10 },
		{ EKeys::A, 20 }, { EKeys::B, 21 }, { EKeys::C, 22 }, { EKeys::D, 23 }, { EKeys::Y, 30 }, { EKeys::U, 31 }, { EKeys::I, 32 }, { EKeys::O, 33 }, { EKeys::J, 40 }, { EKeys::K, 41 }, { EKeys::L, 42 },
		{ EKeys::Z, 50 }, { EKeys::X, 51 }, { EKeys::N, 52 },
		{ EKeys::F, 103 }, { EKeys::G, 104 }, { EKeys::R, 100 }, { EKeys::P, 101 }, { EKeys::H, 102 } };
	if (SproutMovieRenderRunning()) return;
	if (const int32* Id = Ids.Find(Key)) CamPreviewKey(*Id);
}

void ASproutRollDirector::CamPreviewKey(int32 Preset)
{
	auto Start = [this]()
	{
		if (bLiveCam) return;
		bLiveCam = true;
		if (const UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr)
		{
			// the camera's own values as saved in the level (a playing sequence may have changed the live ones already)
			LiveBias0 = CamSavedAperture > 0.f ? CamSavedExposureBias : Cine->PostProcessSettings.AutoExposureBias;
			LiveAperture0 = FMath::Max(0.5f, CamSavedAperture > 0.f ? CamSavedAperture : Cine->CurrentAperture);
		}
	};
	if (Preset <= 23 || (Preset >= 30 && Preset <= 33) || (Preset >= 40 && Preset <= 42) || (Preset >= 50 && Preset <= 52))
	{
		CameraPresetKey = -1.f;
		FallModeKey = -1.f;
		EarthPaceKey = -1.f;
		if (Preset >= 50)
		{
			// (the user's choice: things float down as feathers / petals with this camera)
			CameraSequence = ESproutCamSequence::None;
			CameraMode = ESproutCamMode::Flythrough;
			FlyPreset = (ESproutFlyPreset)(Preset - 50);
			FallModeKey = 1.f;                           // (only while this camera is shown; the next camera key clears it)
		}
		else if (Preset >= 40) { CameraSequence = ESproutCamSequence::None; CameraMode = ESproutCamMode::ReferenceFlight; RefPreset = (ESproutRefPreset)(Preset - 40); }
		else if (Preset >= 30) { CameraSequence = ESproutCamSequence::None; CameraMode = ESproutCamMode::ArcPassThroughRearFollow; ArcPreset = (ESproutArcPreset)(Preset - 30); }
		else if (Preset >= 20) CameraSequence = (ESproutCamSequence)(Preset - 19);
		else { CameraSequence = ESproutCamSequence::None; CameraMode = (ESproutCamMode)Preset; }
		Start();
		bLiveOriginal = false;
		LiveTime = 0.f;
		bLivePaused = false;
	}
	else if (Preset == 100) { Start(); bLiveOriginal = false; LiveTime = 0.f; bLivePaused = false; }
	else if (Preset == 101)
	{
		// the first P stops the picture where it is (same camera); after that P pauses / resumes
		if (!bLiveCam) { Start(); bLiveOriginal = true; LiveTime = TimelineSeconds; bLivePaused = true; }
		else bLivePaused = !bLivePaused;
	}
	else if (Preset == 102) bLiveHud = !bLiveHud;
	else if (Preset == 104)
	{
		// the Earth's pace with the Arc camera: steady <-> varied (the plan is laid out again), from the start
		EarthPaceKey = -1.f;
		ArcEarthPace = ArcEarthPace == ESproutEarthPace::Varied ? ESproutEarthPace::Steady : ESproutEarthPace::Varied;
		Start();
		bLiveOriginal = false;
		LiveTime = 0.f;
		bLivePaused = false;
	}
	else if (Preset == 103)
	{
		// the fall mode: Original <-> FeatherFlutter (the plan is laid out again), from the start
		// (Original -> FeatherFlutter -> none -> Original, from the one on screen)
		const ESproutRollFallMode Cur = EffectiveFallMode();
		FallModeKey = -1.f;
		FallMode = Cur == ESproutRollFallMode::Original ? ESproutRollFallMode::FeatherFlutter
			: Cur == ESproutRollFallMode::FeatherFlutter ? ESproutRollFallMode::None : ESproutRollFallMode::Original;
		Start();
		bLiveOriginal = false;
		LiveTime = 0.f;
		bLivePaused = false;
	}
}

void ASproutRollDirector::CamPreviewTick(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld()) return;
	if (!bKeysBound) CamPreviewBind();
	if (!bLiveCam) return;        // nothing changes until a key is pressed (keys are off in renders)
	if (SproutMovieRenderRunning()) { bLiveCam = false; return; }
	if (!bLivePaused) LiveTime = FMath::Min(LiveTime + DeltaSeconds, TotalDuration);
	TimelineSeconds = LiveTime;
	EnsurePlan();
	UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr;
	if (!Cine) return;
	// the same values the camera sequences key (lens, focus, aperture, the exposure that follows the aperture)
	FVector L, F;
	FQuat Q;
	CameraPose(LiveTime, L, Q, F);
	OverlayCamera->SetActorLocationAndRotation(L, Q);
	float Focal = 30.f, Offset = 0.f, Dist = 1000.f, Ap = 4.f;
	GetLensAt(LiveTime, Focal, Offset);
	GetFocusAt(LiveTime, Dist, Ap);
	Cine->SetCurrentFocalLength(Focal);
	Cine->Filmback.SensorVerticalOffset = Offset;
	Cine->FocusSettings.FocusMethod = ECameraFocusMethod::Manual;
	Cine->FocusSettings.ManualFocusDistance = Dist;
	Cine->CurrentAperture = Ap;
	Cine->PostProcessSettings.bOverride_AutoExposureBias = true;
	Cine->PostProcessSettings.AutoExposureBias = LiveBias0 + 0.35f + 2.f * FMath::Log2(Ap / LiveAperture0);    // as setup_sprout_v5.py (EXPOSURE_LIFT 0.35)
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (PC->GetViewTarget() != OverlayCamera) PC->SetViewTarget(OverlayCamera);
		// this runs after the player camera was updated for this frame: update it again so the view is this frame's, not the last one's
		if (PC->PlayerCameraManager) PC->PlayerCameraManager->UpdateCamera(0.f);
	}
	if (bLiveHud && GEngine)
	{
		const float Show = DeltaSeconds + 0.1f;
		const FColor C(40, 40, 40);
		GEngine->AddOnScreenDebugMessage((uint64)0x53505231, Show, C, TEXT("0-9 / V = camera mode, A-D = sequence A-D, Y U I O = 13 Arc A-D, J K L = 14 Reference Soft/Dynamic/Organic, F = fall mode, G = Earth pace (Arc), R = restart, P = pause, H = hide this"));
		GEngine->AddOnScreenDebugMessage((uint64)0x53505232, Show, C, DescribeCameraAt(LiveTime) + (bLivePaused ? TEXT("  [PAUSED]") : TEXT("")));
	}
}

void ASproutRollDirector::PostLoad()
{
	Super::PostLoad();
	// the camera as saved in the level: the base the live preview's exposure is worked out from (as setup_sprout_v5.py does)
	if (const UCineCameraComponent* Cine = OverlayCamera ? OverlayCamera->GetCineCameraComponent() : nullptr)
	{
		CamSavedExposureBias = Cine->PostProcessSettings.AutoExposureBias;
		CamSavedAperture = FMath::Max(0.5f, Cine->CurrentAperture);
	}
}
