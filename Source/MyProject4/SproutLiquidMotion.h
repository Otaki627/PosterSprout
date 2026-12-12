#pragma once

#include "CoreMinimal.h"
#include "SproutLiquidMotion.generated.h"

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
