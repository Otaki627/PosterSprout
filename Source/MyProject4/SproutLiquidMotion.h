#pragma once

#include "CoreMinimal.h"
#include "SproutLiquidMotion.generated.h"

struct FSproutSwimSample
{
	float Progress;
	float Theta;
	float Strength;
	FVector Sideways;
	FVector RockAxis;
	float RockDegrees;

	float LandingProgress() const
	{
		return Progress + FMath::Square(Progress) * (1.f - Progress);
	}

	static float LandingEnvelope(float U)
	{
		return FMath::SmoothStep(0.f, 0.15f, U) * (1.f - FMath::SmoothStep(0.65f, 1.f, U));
	}
};

USTRUCT(BlueprintType)
struct FSproutLiquidRange
{
	GENERATED_BODY()

	FSproutLiquidRange() = default;
	FSproutLiquidRange(float InMin, float InMax) : Min(InMin), Max(InMax) {}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="最小", ClampMin="0"))
	float Min = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="最大", ClampMin="0"))
	float Max = 0.f;

	float Sample(FRandomStream& Stream, float Floor = 0.f) const
	{
		return Stream.FRandRange(FMath::Max(Floor, FMath::Min(Min, Max)), FMath::Max(Floor, FMath::Max(Min, Max)));
	}
};

USTRUCT(BlueprintType)
struct FSproutLiquidMotion
{
	GENERATED_BODY()

	static FSproutSwimSample SampleSwim(float Elapsed, float Duration, float UnitPhase,
		float Width, float PulsePeriod, float PulseStrength)
	{
		const float Period = FMath::Max(0.3f, PulsePeriod * (0.75f + 0.5f * UnitPhase));
		const float Omega = 2.f * PI / Period;
		const float Phase = UnitPhase * 2.f * PI;
		const float Theta = Omega * Elapsed + Phase;
		const float Strength = 0.9f * FMath::Clamp(PulseStrength, 0.f, 1.f);
		const float TotalTravel = Duration - Strength / Omega * (FMath::Sin(Omega * Duration + Phase) - FMath::Sin(Phase));
		const float Travel = Elapsed - Strength / Omega * (FMath::Sin(Theta) - FMath::Sin(Phase));
		return {
			Elapsed >= Duration ? 1.f : FMath::Clamp(Travel / FMath::Max(0.01f, TotalTravel), 0.f, 1.f),
			Theta, Strength,
			FVector(Width * FMath::Sin(Theta * 0.48f + Phase), Width * 0.65f * FMath::Cos(Theta * 0.39f + Phase), 0.f),
			FVector(FMath::Cos(Phase), FMath::Sin(Phase), 0.f),
			22.f * Strength * FMath::Sin(Theta * 0.5f)
		};
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="沈む速さ（cm/秒）"))
	FSproutLiquidRange SinkSpeed = {45.f, 105.f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="横に流される幅（cm）"))
	FSproutLiquidRange Lateral = {18.f, 75.f};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(DisplayName="回転の速さ（度/秒）"))
	FSproutLiquidRange TurnRate = {8.f, 32.f};

	static FVector Offset(float Width, float Progress, float Phase)
	{
		const float U = FMath::Clamp(Progress, 0.f, 1.f);
		const float Envelope = FMath::Square(FMath::Sin(PI * U));
		return Width * Envelope * FVector(0.68f + 0.32f * FMath::Sin(2.4f * U + Phase),
			0.48f * FMath::Sin(2.9f * U + Phase + 0.55f), 0.f);
	}
};
