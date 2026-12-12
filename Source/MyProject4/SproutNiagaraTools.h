// SPROUT v4: editor helper that turns a copy of Niagara's "DirectionalBurstLightweight" template into the spore burst:
// plain spheres shot out in a wide upward cone, falling under gravity, shrinking away at the end of their life.
// The colour comes from the user parameter User.SporeColor (set per burst by ASproutBloomDirector).
// The Lightweight (stateless) emitter is a pure function of age, so seeking with the timeline is exact.
//
// 日本語: はじけた時の胞子（プレーンな丸）を Niagara で作るための道具です。セットアップスクリプトから一度だけ呼びます。
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SproutNiagaraTools.generated.h"

class UNiagaraSystem;
class UStaticMesh;
class UMaterialInterface;

UCLASS()
class MYPROJECT4_API USproutNiagaraTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Configures the system's lightweight emitter in place. Returns a short report ("OK ..." or "ERROR ..."). */
	UFUNCTION(BlueprintCallable, Category = "SPROUT v4")
	static FString ConfigureSporeBalls(UNiagaraSystem* System, UStaticMesh* Sphere, UMaterialInterface* Material,
		int32 Count, float SizeMinCm, float SizeMaxCm, float SpeedMin, float SpeedMax, float ConeAngleDeg,
		float Gravity, float Drag, float LifeMin, float LifeMax, float SpawnRadius);
};
