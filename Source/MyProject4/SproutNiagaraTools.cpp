// SPROUT v4 spore burst setup: see SproutNiagaraTools.h.
// The stateless emitter and its modules are engine-internal classes, so they are edited through reflection (by property
// name); the distribution structs are public and are filled with their exported Init* functions.
#include "SproutNiagaraTools.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "Stateless/NiagaraStatelessDistribution.h"
#include "UObject/UnrealType.h"

namespace SproutNiagaraTools
{
	static FProperty* Prop(const UStruct* S, const TCHAR* Name) { return S ? S->FindPropertyByName(FName(Name)) : nullptr; }

	template <typename T>
	static T* Field(void* Container, const UStruct* S, const TCHAR* Name, FString& Log)
	{
		FProperty* P = Prop(S, Name);
		if (!P) { Log += FString::Printf(TEXT(" [no %s.%s]"), *S->GetName(), Name); return nullptr; }
		return P->ContainerPtrToValuePtr<T>(Container);
	}

	static void SetEnum(void* Container, const UStruct* S, const TCHAR* Name, const TCHAR* Value, FString& Log)
	{
		FProperty* P = Prop(S, Name);
		if (FEnumProperty* EP = CastField<FEnumProperty>(P))
		{
			const int64 V = EP->GetEnum()->GetValueByNameString(Value);
			if (V == INDEX_NONE) { Log += FString::Printf(TEXT(" [no enum %s]"), Value); return; }
			EP->GetUnderlyingProperty()->SetIntPropertyValue(EP->ContainerPtrToValuePtr<void>(Container), V);
		}
		else if (FByteProperty* BP = CastField<FByteProperty>(P); BP && BP->Enum)
		{
			const int64 V = BP->Enum->GetValueByNameString(Value);
			if (V == INDEX_NONE) { Log += FString::Printf(TEXT(" [no enum %s]"), Value); return; }
			BP->SetIntPropertyValue(BP->ContainerPtrToValuePtr<void>(Container), V);
		}
		else Log += FString::Printf(TEXT(" [no enum field %s]"), Name);
	}

	static void SetBool(void* Container, const UStruct* S, const TCHAR* Name, bool bValue, FString& Log)
	{
		if (FBoolProperty* BP = CastField<FBoolProperty>(Prop(S, Name))) BP->SetPropertyValue_InContainer(Container, bValue);
		else Log += FString::Printf(TEXT(" [no bool %s]"), Name);
	}

	static void UniformRange(FNiagaraDistributionRangeVector3& D, float Lo, float Hi)
	{
		D.Mode = ENiagaraDistributionMode::UniformRange;
		D.Min = FVector3f(Lo);
		D.Max = FVector3f(Hi);
#if WITH_EDITORONLY_DATA
		D.ChannelConstantsAndRanges = TArray<float>({ Lo, Hi });
#endif
	}
}

FString USproutNiagaraTools::ConfigureSporeBalls(UNiagaraSystem* System, UStaticMesh* Sphere, UMaterialInterface* Material,
	int32 Count, float SizeMinCm, float SizeMaxCm, float SpeedMin, float SpeedMax, float ConeAngleDeg,
	float Gravity, float Drag, float LifeMin, float LifeMax, float SpawnRadius)
{
	using namespace SproutNiagaraTools;
	if (!System || !Sphere) return TEXT("ERROR no system or sphere");
	FString Log;

	// --- the lightweight (stateless) emitter of the first handle
	const UScriptStruct* HandleStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/Niagara.NiagaraEmitterHandle"));
	FObjectPropertyBase* SEProp = CastField<FObjectPropertyBase>(Prop(HandleStruct, TEXT("StatelessEmitter")));
	if (!SEProp || System->GetEmitterHandles().Num() == 0) return TEXT("ERROR no emitter handle");
	UObject* E = nullptr;
	for (FNiagaraEmitterHandle& H : System->GetEmitterHandles())
	{
		E = SEProp->GetObjectPropertyValue_InContainer(&H);
		if (E) break;
	}
	if (!E) return TEXT("ERROR the system has no lightweight emitter");
	E->Modify();
	const UClass* EC = E->GetClass();

	SetBool(E, EC, TEXT("bDeterministic"), true, Log);
	if (FBox* B = Field<FBox>(E, EC, TEXT("FixedBounds"), Log)) *B = FBox(FVector(-2000.f), FVector(2000.f));

	// Emitter state: play once.
	if (FStructProperty* SP = CastField<FStructProperty>(Prop(EC, TEXT("EmitterState"))))
	{
		void* St = SP->ContainerPtrToValuePtr<void>(E);
		SetEnum(St, SP->Struct, TEXT("LoopBehavior"), TEXT("Once"), Log);
		if (auto* D = Field<FNiagaraDistributionRangeFloat>(St, SP->Struct, TEXT("LoopDuration"), Log)) D->InitConstant(LifeMax + 0.5f);
	}

	// Spawn: one burst at age 0.
	if (FArrayProperty* AP = CastField<FArrayProperty>(Prop(EC, TEXT("SpawnInfos"))))
	{
		FScriptArrayHelper Arr(AP, AP->ContainerPtrToValuePtr<void>(E));
		if (Arr.Num() == 0) Arr.AddValue();
		while (Arr.Num() > 1) Arr.RemoveValues(Arr.Num() - 1, 1);
		const UStruct* SIS = CastField<FStructProperty>(AP->Inner)->Struct;
		void* SI = Arr.GetRawPtr(0);
		SetEnum(SI, SIS, TEXT("Type"), TEXT("Burst"), Log);
		if (float* T = Field<float>(SI, SIS, TEXT("SpawnTime"), Log)) *T = 0.f;
		if (auto* A = Field<FNiagaraDistributionRangeInt>(SI, SIS, TEXT("Amount"), Log)) A->InitConstant(Count);
		SetBool(SI, SIS, TEXT("bEnabled"), true, Log);
		SetBool(SI, SIS, TEXT("bSpawnProbabilityEnabled"), false, Log);
	}

	// Modules.
	const FNiagaraVariableBase ColorVar(FNiagaraTypeDefinition::GetColorDef(), FName(TEXT("User.SporeColor")));
	TSet<FString> Used;
	if (FArrayProperty* AP = CastField<FArrayProperty>(Prop(EC, TEXT("Modules"))))
	{
		FScriptArrayHelper Arr(AP, AP->ContainerPtrToValuePtr<void>(E));
		FObjectPropertyBase* Inner = CastField<FObjectPropertyBase>(AP->Inner);
		for (int32 I = 0; I < Arr.Num(); ++I)
		{
			UObject* M = Inner->GetObjectPropertyValue(Arr.GetRawPtr(I));
			if (!M) continue;
			M->Modify();
			const UClass* MC = M->GetClass();
			const FString N = MC->GetName().Replace(TEXT("NiagaraStatelessModule_"), TEXT(""));
			bool bOn = false;
			if (N == TEXT("InitializeParticle"))
			{
				bOn = true;
				if (auto* D = Field<FNiagaraDistributionRangeFloat>(M, MC, TEXT("LifetimeDistribution"), Log)) D->InitRange(LifeMin, LifeMax);
				if (auto* D = Field<FNiagaraDistributionRangeColor>(M, MC, TEXT("ColorDistribution"), Log))
				{
					D->InitConstant(FLinearColor::White);
					D->Mode = ENiagaraDistributionMode::Binding;
					D->ParameterBinding = ColorVar;
				}
				if (auto* D = Field<FNiagaraDistributionRangeVector3>(M, MC, TEXT("MeshScaleDistribution"), Log))
				{
					const float L = FMath::Max(1.f, Sphere->GetBoundingBox().GetSize().GetMax());
					UniformRange(*D, SizeMinCm / L, SizeMaxCm / L);
				}
			}
			else if (N == TEXT("ShapeLocation"))
			{
				bOn = true;
				SetEnum(M, MC, TEXT("ShapePrimitive"), TEXT("Sphere"), Log);
				if (auto* D = Field<FNiagaraDistributionRangeFloat>(M, MC, TEXT("SphereRadius"), Log)) D->InitRange(0.25f * SpawnRadius, SpawnRadius);
			}
			else if (N == TEXT("AddVelocity"))
			{
				bOn = true;
				SetEnum(M, MC, TEXT("VelocityType"), TEXT("InCone"), Log);
				if (auto* D = Field<FNiagaraDistributionRangeFloat>(M, MC, TEXT("ConeVelocityDistribution"), Log)) D->InitRange(SpeedMin, SpeedMax);
				if (FRotator* R = Field<FRotator>(M, MC, TEXT("ConeRotation"), Log)) *R = FRotator::ZeroRotator;
				if (float* A = Field<float>(M, MC, TEXT("ConeAngle"), Log)) *A = ConeAngleDeg;
				if (float* A = Field<float>(M, MC, TEXT("InnerCone"), Log)) *A = 0.f;
			}
			else if (N == TEXT("GravityForce"))
			{
				bOn = true;
				if (auto* D = Field<FNiagaraDistributionRangeVector3>(M, MC, TEXT("GravityDistribution"), Log)) D->InitConstant(FVector3f(0.f, 0.f, -Gravity));
			}
			else if (N == TEXT("Drag"))
			{
				bOn = true;
				if (auto* D = Field<FNiagaraDistributionRangeFloat>(M, MC, TEXT("DragDistribution"), Log)) D->InitConstant(Drag);
			}
			else if (N == TEXT("ScaleMeshSize"))
			{
				bOn = true;   // shrinks away over its (short) life
				if (auto* D = Field<FNiagaraDistributionVector3>(M, MC, TEXT("ScaleDistribution"), Log)) D->InitCurve({ 1.f, 0.94f, 0.87f, 0.8f, 0.71f, 0.61f, 0.5f, 0.35f, 0.f });   // sqrt(1 - age), as in Poster Rain
			}
			else if (N == TEXT("SolveVelocitiesAndForces") || N == TEXT("CalculateAccurateVelocity"))
			{
				bOn = true;
			}
			SetBool(M, MC, TEXT("bModuleEnabled"), bOn, Log);
			if (bOn) Used.Add(N);
		}
	}
	for (const TCHAR* Need : { TEXT("InitializeParticle"), TEXT("ShapeLocation"), TEXT("AddVelocity"), TEXT("GravityForce"), TEXT("Drag"), TEXT("ScaleMeshSize") })
		if (!Used.Contains(Need)) Log += FString::Printf(TEXT(" [module %s missing]"), Need);

	// Renderer: one mesh renderer drawing the sphere with the spore material (it reads the particle colour).
	UClass* RC = FindObject<UClass>(nullptr, TEXT("/Script/Niagara.NiagaraMeshRendererProperties"));
	FArrayProperty* RAP = CastField<FArrayProperty>(Prop(EC, TEXT("RendererProperties")));
	if (RC && RAP)
	{
		UObject* R = NewObject<UObject>(E, RC, NAME_None, RF_Transactional);
		if (FArrayProperty* MAP = CastField<FArrayProperty>(Prop(RC, TEXT("Meshes"))))
		{
			FScriptArrayHelper Arr(MAP, MAP->ContainerPtrToValuePtr<void>(R));
			Arr.EmptyValues();
			const int32 I = Arr.AddValue();
			const UStruct* MS = CastField<FStructProperty>(MAP->Inner)->Struct;
			if (FObjectPropertyBase* MP = CastField<FObjectPropertyBase>(Prop(MS, TEXT("Mesh")))) MP->SetObjectPropertyValue_InContainer(Arr.GetRawPtr(I), Sphere);
		}
		if (Material)
		{
			SetBool(R, RC, TEXT("bOverrideMaterials"), true, Log);
			if (FArrayProperty* OAP = CastField<FArrayProperty>(Prop(RC, TEXT("OverrideMaterials"))))
			{
				FScriptArrayHelper Arr(OAP, OAP->ContainerPtrToValuePtr<void>(R));
				Arr.EmptyValues();
				const int32 I = Arr.AddValue();
				const UStruct* OS = CastField<FStructProperty>(OAP->Inner)->Struct;
				if (FObjectPropertyBase* MP = CastField<FObjectPropertyBase>(Prop(OS, TEXT("ExplicitMat")))) MP->SetObjectPropertyValue_InContainer(Arr.GetRawPtr(I), Material);
			}
		}
		FScriptArrayHelper Arr(RAP, RAP->ContainerPtrToValuePtr<void>(E));
		Arr.EmptyValues();
		const int32 I = Arr.AddValue();
		CastField<FObjectPropertyBase>(RAP->Inner)->SetObjectPropertyValue(Arr.GetRawPtr(I), R);
	}
	else Log += TEXT(" [no mesh renderer]");

	// The colour parameter each burst sets.
	FNiagaraVariable UserColor(FNiagaraTypeDefinition::GetColorDef(), FName(TEXT("User.SporeColor")));
	UserColor.SetValue(FLinearColor::White);
	System->Modify();
	System->GetExposedParameters().AddParameter(UserColor, true, true);

#if WITH_EDITOR
	E->PostEditChange();
	System->RequestCompile(true);
	System->WaitForCompilationComplete(true, false);
#endif
	System->MarkPackageDirty();
	return FString::Printf(TEXT("OK emitter %s modules on: %s%s"), *E->GetName(), *FString::Join(Used.Array(), TEXT(",")), *Log);
}
