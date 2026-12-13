#include "SproutDriftDetails.h"

#if WITH_EDITOR

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Engine/World.h"
#include "IDetailCustomization.h"
#include "Modules/ModuleManager.h"
#include "PosterRain.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "SproutRoll.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogSproutDriftDetails, Log, All);

namespace
{
using FLabels = TMap<FName, const TCHAR*>;

const FLabels DirectorLabels = {
	{ "TimelineSeconds", TEXT("再生時刻（秒）") },
	{ "TotalDuration", TEXT("全体の長さ（秒）") },
	{ "FollowStart", TEXT("追従を始める時刻（秒）") },
	{ "Cut2Time", TEXT("追従へ切り替わる時刻（秒）") },
	{ "bUsePreviewTime", TEXT("静止確認用の時刻を使う") },
	{ "PreviewTime", TEXT("静止確認用の時刻（秒）") },
	{ "RandomSeed", TEXT("乱数シード") },
	{ "EarthItem", TEXT("地球のメッシュと配置") },
	{ "EarthSoftMaterial", TEXT("転がる地球のマテリアル") },
	{ "EarthPopTime", TEXT("地球が現れる時刻（秒）") },
	{ "RollStart", TEXT("転がり始める時刻（秒）") },
	{ "RollSpeed", TEXT("転がる速さ（cm/秒）") },
	{ "PathWiggleDeg", TEXT("小さなくねりの振れ幅（度）") },
	{ "PathWiggleCm", TEXT("小さなくねりの間隔（cm）") },
	{ "PathZigzag", TEXT("くねりのジグザグ感") },
	{ "PathSDeg", TEXT("大きなS字の曲がり角（度）") },
	{ "Bounces", TEXT("跳ねる設定（X: 時刻、Y: 高さ）") },
	{ "BounceGravity", TEXT("跳ねるときの重力（cm/秒²）") },
	{ "BounceKeep", TEXT("次に残る跳ねの高さの割合") },
	{ "BounceMin", TEXT("跳ねる高さの下限（cm）") },
	{ "SoftSquash", TEXT("着地でつぶれる強さ") },
	{ "SoftStretch", TEXT("空中で伸びる強さ") },
	{ "GroundZ", TEXT("床の高さ（cm）") },
	{ "TrailColors", TEXT("虹の帯の色") },
	{ "StripeWidth", TEXT("虹の線の幅（cm）") },
	{ "StripeGap", TEXT("虹の線のすき間（cm）") },
	{ "TrailMaterial", TEXT("虹の帯のマテリアル") },
	{ "TrailBrightness", TEXT("虹の帯の明るさ") },
	{ "TrailSaturation", TEXT("虹の帯の鮮やかさ") },
	{ "TrailFadeCm", TEXT("虹の帯の始点が白に溶ける距離（cm）") },
	{ "PosterItems", TEXT("ポスターの床にある物") },
	{ "SproutSpacing", TEXT("生える間隔（cm）") },
	{ "SproutSpread", TEXT("生える範囲の横幅（cm）") },
	{ "FillMax", TEXT("余白を埋める物の上限数") },
	{ "FillMaxSize", TEXT("余白を埋める物の最大寸法（cm）") },
	{ "FillStart", TEXT("余白を埋め始める時刻（秒）") },
	{ "FillBandReach", TEXT("余白を埋める物を帯に寄せる範囲（cm）") },
	{ "PaleMeshes", TEXT("淡色のため候補から外すメッシュ") },
	{ "SproutScale", TEXT("生える物の大きさの倍率") },
	{ "GrassScale", TEXT("草や茎の大きさの追加倍率") },
	{ "GrassShare", TEXT("草や茎が選ばれる割合") },
	{ "SproutSpacingRamp", TEXT("生える間隔の倍率（X: 序盤、Y: 終盤）") },
	{ "SproutDelay", TEXT("地球が通ってから生えるまでの遅れ（秒）") },
	{ "EmergeSeconds", TEXT("せり上がる時間（秒）") },
	{ "BudOpenSeconds", TEXT("つぼみが開く時間（秒）") },
	{ "BudCurl", TEXT("つぼみの巻き込みの強さ") },
	{ "SproutOvershoot", TEXT("出現直後に伸びる強さ") },
	{ "SproutSquash", TEXT("出現後につぶれる強さ") },
	{ "SproutJelly", TEXT("生える物の弾む揺れの強さ") },
	{ "WriggleDeg", TEXT("生えるときの傾きの幅（度）") },
	{ "SkyItems", TEXT("ポスターの空に浮かぶ物") },
	{ "RainCount", TEXT("地面に降る物の数") },
	{ "NearCount", TEXT("レンズの手前を降りる物の数") },
	{ "RainPopDelay", TEXT("着地からはじけるまでの時間（秒）") },
	{ "RainStart", TEXT("降り始める時刻（秒）") },
	{ "RainSettle", TEXT("着地手前で減速する時間（秒）") },
	{ "SporeSystem", TEXT("はじける粒のエフェクト") },
	{ "MainColors", TEXT("はじける粒の色（メッシュごと）") },
	{ "RainSpeed", TEXT("落下速度の範囲（cm/秒）") },
	{ "CrossTime", TEXT("レンズの前を横切り始める時刻（秒）") },
	{ "CrossSeconds", TEXT("レンズの前を横切る時間（秒）") },
	{ "CrossDistance", TEXT("横切る物とレンズの距離（cm）") },
	{ "CrossSize", TEXT("横切る物の大きさ（cm）") },
	{ "SkyFallSpeed", TEXT("本編のポスター画面で沈む速さ（cm/秒）") },
	{ "Cut1YawOffset", TEXT("導入カメラの左右角度（度）") },
	{ "LightYaw", TEXT("光が当たる向きの基準（度）") },
	{ "Cut1Distance", TEXT("導入カメラと地球の距離（cm）") },
	{ "Cut1Pitch", TEXT("導入カメラの見下ろし角（度）") },
	{ "Cut2Distance", TEXT("追従カメラと地球の距離（cm）") },
	{ "Cut2Pitch", TEXT("追従カメラの見下ろし角（度）") },
	{ "Cut2SideDeg", TEXT("追従カメラの左右角度（未使用）") },
	{ "PosterCamLocation", TEXT("ポスター画面のカメラ位置（cm）") },
	{ "PosterCamRotation", TEXT("ポスター画面のカメラの向き（度）") },
	{ "PosterFocal", TEXT("ポスター画面の焦点距離（mm）") },
	{ "PosterSensorOffset", TEXT("ポスター画面のセンサー縦ずれ（mm）") },
	{ "WhiteFadeStart", TEXT("白へのフェード開始（秒）") },
	{ "WhiteFadeEnd", TEXT("白へのフェード完了（秒）") },
	{ "LogoStartTime", TEXT("ロゴが現れる時刻（秒）") },
	{ "PosterCutTime", TEXT("ポスター画面への切り替え時刻（秒）") },
	{ "WhiteOutStart", TEXT("白から映像が見え始める時刻（秒）") },
	{ "WhiteOutSeconds", TEXT("白から映像が見えるまでの時間（秒）") },
	{ "WhiteBrightness", TEXT("白の明るさ") },
	{ "LogoText", TEXT("代替ロゴの文字") },
	{ "LogoColor", TEXT("代替ロゴの文字色") },
	{ "LogoTexture", TEXT("ロゴ画像") },
	{ "LogoWidth", TEXT("ロゴの横幅（画面に対する比率）") },
	{ "LogoFadeIn", TEXT("ロゴが現れる時間（秒）") },
	{ "LogoFadeOut", TEXT("ロゴが消える時間（秒）") },
	{ "TitleFadeIn", TEXT("タイトルが現れる時間（秒）") },
	{ "TitleTexture", TEXT("タイトル画像") },
	{ "TitleBrightness", TEXT("タイトルと画像ロゴの明るさ") },
	{ "TitleWidth", TEXT("タイトルの横幅（画面に対する比率）") },
	{ "TitleY", TEXT("タイトルの縦位置（上端が0）") },
	{ "RainbowFloor", TEXT("ポスター画面の虹の床") },
	{ "OverlayCamera", TEXT("白・ロゴ・タイトルを表示するカメラ") },
	{ "TextMaterial", TEXT("代替ロゴ文字のマテリアル") },
	{ "OverlayMaterial", TEXT("白・ロゴ・タイトルのマテリアル") },
	{ "JellyMaterialMap", TEXT("柔らかい変形用のマテリアル対応表") },
	{ "VoidMaterial", TEXT("背景のマテリアル") },
	{ "ColorUnifyMaterial", TEXT("色数をまとめるマテリアル") },
	{ "PostProcessSource", TEXT("見た目をコピーする参照カメラ") },
};

const FLabels PosterLabels = {
	{ "SpawnArea", TEXT("降らせる範囲") },
	{ "WalkArea", TEXT("床を歩く範囲") },
	{ "Globe", TEXT("地球のアクター") },
	{ "GlobeSpinAxis", TEXT("地球の回転軸") },
	{ "bSpinGlobeAroundBoundsCenter", TEXT("地球の形状の中心を軸に回す") },
	{ "FixedCamera", TEXT("固定カメラ") },
	{ "CameraNormalAperture", TEXT("カメラの基準絞り（F値）") },
	{ "bUseFixedCameraView", TEXT("固定カメラの視点を使う") },
	{ "Models", TEXT("降らせるモデルの設定") },
	{ "ModelFolder", TEXT("モデルを探すフォルダー") },
	{ "ModelNamePrefixes", TEXT("候補に含めるモデル名の先頭") },
	{ "ModelNameExcludes", TEXT("候補から外すモデル名") },
	{ "ItemClass", TEXT("降ってくる物のクラス") },
	{ "SpawnMode", TEXT("降らせ方") },
	{ "CountPerSpawn", TEXT("一度に降らせる数") },
	{ "StartDelay", TEXT("降らせ始めるまでの時間（秒）") },
	{ "BounceWeight", TEXT("弾む動きの選ばれやすさ") },
	{ "WalkWeight", TEXT("歩く動きの選ばれやすさ") },
	{ "FlutterWeight", TEXT("ひらひら舞う動きの選ばれやすさ") },
	{ "AutoSizeRange", TEXT("自動サイズの範囲（cm）") },
	{ "bUseFixedSeed", TEXT("乱数シードを固定する") },
	{ "RandomSeed", TEXT("乱数シード") },
	{ "bUseSizeSteps", TEXT("サイズを段階的に変更する") },
	{ "SizeSteps", TEXT("各段階のサイズ") },
	{ "HoldSecondsForStep", TEXT("各サイズを保つ時間（秒）") },
	{ "bUseSpawnPoints", TEXT("指定した出現地点を使う") },
	{ "SpawnPoints", TEXT("出現地点") },
	{ "bPhysicsBounce", TEXT("物理シミュレーションで弾ませる") },
	{ "SoftBodyClass", TEXT("柔体アクターのクラス") },
	{ "SoftPresetRules", TEXT("メッシュ名ごとの柔らかさ") },
	{ "DefaultSoftPreset", TEXT("既定の柔らかさ") },
	{ "SoftIntensityForOthers", TEXT("物理シミュレーション以外の揺れの強さ") },
	{ "PhysicsCollisionFit", TEXT("物理衝突の当たり判定サイズ") },
	{ "bInvisibleFloor", TEXT("見えない床を使う") },
	{ "bInvisibleWalls", TEXT("見えない壁を使う") },
	{ "InvisibleWallHeight", TEXT("見えない壁の高さ（cm）") },
	{ "bGlobeCollider", TEXT("地球に当たり判定を付ける") },
	{ "MaxActiveItems", TEXT("動いている物の上限数") },
	{ "bSpawnOnlyInCameraView", TEXT("カメラの画角内だけに出す") },
	{ "CameraViewMargin", TEXT("画角端の余白") },
	{ "GroundZ", TEXT("床の高さ（cm）") },
	{ "MaxGroundItems", TEXT("床に残る物の上限数") },
	{ "RemovalStyle", TEXT("物の消え方") },
	{ "WalkObstacles", TEXT("歩くときの障害物") },
	{ "ObstaclePadding", TEXT("障害物から取る余白（cm）") },
	{ "OriginalNamePrefixes", TEXT("入れ替え対象となる元の物の名前の先頭") },
	{ "OriginalRemovalsPerLanding", TEXT("着地するたびに消す元の物の数") },
	{ "bKeepFloorCount", TEXT("床の物の数を一定に保つ") },
	{ "FloorExcludes", TEXT("床の演出から除外する物の名前") },
	{ "bDropFloatingOriginals", TEXT("最初から浮いている物を降らせる") },
	{ "FloatingDropDelay", TEXT("浮いている物が沈み始めるまでの時間（秒）") },
	{ "AirDrag", TEXT("空気抵抗（1/秒）") },
	{ "FloatingMinHeight", TEXT("浮いていると判定する高さ（cm）") },
	{ "FloatingEdgeMargin", TEXT("床の外から降ろす範囲（cm）") },
	{ "bJiggleFloorOriginals", TEXT("床にある元の物を揺らす") },
	{ "LandingShakeRadius", TEXT("着地で周りの物が揺れる範囲（cm）") },
	{ "bAimAtVanishingSpots", TEXT("物が消えた場所を狙って降らせる") },
	{ "bGrassSway", TEXT("草を揺らす") },
	{ "GrassWindYaw", TEXT("草がなびく向き（度）") },
	{ "FadeMaterial", TEXT("消えるときのマテリアル") },
	{ "FadeSourceMaster", TEXT("フェードの元になる親マテリアル") },
	{ "PopParticleMesh", TEXT("はじける粒のメッシュ") },
	{ "PopParticleCount", TEXT("はじける粒の数") },
	{ "ColorUnifyMaterial", TEXT("色数をまとめるマテリアル") },
	{ "RainFog", TEXT("霞のアクター") },
	{ "FogBaseDensity", TEXT("霞の基準濃度") },
	{ "FogBaseMaxOpacity", TEXT("霞の基準の最大不透明度") },
};

const FLabels RollItemLabels = {
	{ "Mesh", TEXT("メッシュ") },
	{ "Transform", TEXT("位置・回転・大きさ") },
	{ "Materials", TEXT("マテリアル") },
};

const FLabels PosterModelLabels = {
	{ "StaticMesh", TEXT("スタティックメッシュ") },
	{ "SkeletalMesh", TEXT("骨格付きメッシュ") },
	{ "WalkAnimation", TEXT("歩行アニメーション") },
	{ "Scale", TEXT("大きさの倍率") },
	{ "GroundOffset", TEXT("接地高さの補正（cm）") },
	{ "ForwardYawOffset", TEXT("正面方向の補正（度）") },
	{ "Gait", TEXT("歩き方") },
	{ "bAllowBounce", TEXT("弾む動きを使う") },
	{ "bAllowWalk", TEXT("歩く動きを使う") },
	{ "bAllowFlutter", TEXT("ひらひら舞う動きを使う") },
	{ "bOverrideSoftPreset", TEXT("モデルごとに柔らかさを指定する") },
	{ "SoftPreset", TEXT("モデルの柔らかさ") },
};

const FLabels SoftPresetLabels = {
	{ "Prefix", TEXT("対象メッシュ名の先頭") },
	{ "Preset", TEXT("柔らかさ") },
};

const FLabels PosterCategories = {
	{ "Poster", TEXT("ポスター") },
	{ "Poster|Fog", TEXT("霞") },
	{ "Spawn", TEXT("出現") },
	{ "Spawn|Collect", TEXT("モデルの収集") },
	{ "Spawn|Size", TEXT("大きさの段階") },
	{ "Spawn|Points", TEXT("出現地点") },
	{ "SoftBody", TEXT("柔らかさと衝突") },
	{ "Ground", TEXT("地面") },
	{ "Originals", TEXT("最初からある物") },
	{ "Floor", TEXT("床と浮いている物") },
	{ "Effects", TEXT("演出素材") },
};

bool IsDriftActor(const TWeakObjectPtr<UObject>& Object)
{
	const AActor* Actor = Cast<AActor>(Object.Get());
	const UWorld* World = Actor ? Actor->GetWorld() : nullptr;
	return World && World->WorldType == EWorldType::Editor
		&& World->GetOutermost()->GetName().StartsWith(TEXT("/Game/Sprout/V5/Drift/"));
}

const FLabels* LabelsFor(const UStruct* Owner)
{
	if (Owner == ASproutRollDirector::StaticClass()) return &DirectorLabels;
	if (Owner == APosterRainManager::StaticClass()) return &PosterLabels;
	if (Owner == FSproutRollItem::StaticStruct()) return &RollItemLabels;
	if (Owner == FPosterModel::StaticStruct()) return &PosterModelLabels;
	if (Owner == FPosterSoftPresetRule::StaticStruct()) return &SoftPresetLabels;
	return nullptr;
}

void ApplyLabels(const TSharedRef<IPropertyHandle>& Handle)
{
	const FProperty* Property = Handle->GetProperty();
	if (!Property) return;
	if (const FLabels* Labels = LabelsFor(Property->GetOwnerStruct()))
	{
		if (const TCHAR* const* Label = Labels->Find(Property->GetFName()))
		{
			Handle->SetPropertyDisplayName(FText::FromString(*Label));
		}
	}
	// Leave engine control internals (X/Y, RGBA, asset browsers) to the editor's language settings.
	if (!CastField<FStructProperty>(Property) && !CastField<FArrayProperty>(Property) && !CastField<FMapProperty>(Property)) return;
	uint32 ChildCount = 0;
	Handle->GetNumChildren(ChildCount);
	for (uint32 Index = 0; Index < ChildCount; ++Index)
	{
		if (const TSharedPtr<IPropertyHandle> Child = Handle->GetChildHandle(Index)) ApplyLabels(Child.ToSharedRef());
	}
}

class FDriftDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FDriftDetails>();
	}

	void CustomizeDetails(IDetailLayoutBuilder& Layout) override
	{
		TArray<TWeakObjectPtr<UObject>> Objects;
		Layout.GetObjectsBeingCustomized(Objects);
		if (Objects.IsEmpty()) return;
		if (Objects[0]->IsA<ASproutRollDirector>() && Objects.ContainsByPredicate([](const TWeakObjectPtr<UObject>& Object)
		{
			const ASproutRollDirector* Director = Cast<ASproutRollDirector>(Object.Get());
			return !Director || !Director->IsFlybyLevel();
		}))
		{
			Layout.HideCategory(TEXT("SPROUT v5|エンディングの落下物"));
		}
		if (Objects.ContainsByPredicate([](const TWeakObjectPtr<UObject>& Object) { return !IsDriftActor(Object); }))
		{
			if (Objects[0]->IsA<ASproutRollDirector>())
			{
				Layout.HideProperty(GET_MEMBER_NAME_CHECKED(ASproutRollDirector, TransitionCard), ASproutRollDirector::StaticClass());
			}
			return;
		}

		const bool bDirector = Objects[0]->IsA<ASproutRollDirector>();
		const UClass* Owner = bDirector ? ASproutRollDirector::StaticClass() : APosterRainManager::StaticClass();
		for (TFieldIterator<FProperty> It(Owner, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_Edit)) continue;
			const TSharedRef<IPropertyHandle> Handle = Layout.GetProperty(It->GetFName(), Owner);
			if (Handle->IsValidHandle()) ApplyLabels(Handle);
		}
		const TSharedRef<IPropertyHandle> Example = Layout.GetProperty(bDirector ? "RollSpeed" : "AirDrag", Owner);
		UE_LOG(LogSproutDriftDetails, Verbose, TEXT("%s: %s"), *Objects[0]->GetPathName(),
			*Example->GetPropertyDisplayName().ToString());
		if (!bDirector)
		{
			TArray<FName> Categories;
			Layout.GetCategoryNames(Categories);
			for (FName Category : Categories)
			{
				if (const TCHAR* const* Label = PosterCategories.Find(Category))
				{
					Layout.EditCategory(Category).SetDisplayName(FText::FromString(*Label));
				}
			}
		}
	}
};
}

void RegisterSproutDriftDetails()
{
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	const FOnGetDetailCustomizationInstance Factory = FOnGetDetailCustomizationInstance::CreateStatic(&FDriftDetails::MakeInstance);
	Editor.RegisterCustomClassLayout(ASproutRollDirector::StaticClass()->GetFName(), Factory);
	Editor.RegisterCustomClassLayout(APosterRainManager::StaticClass()->GetFName(), Factory);
}

void UnregisterSproutDriftDetails()
{
	if (FPropertyEditorModule* Editor = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		Editor->UnregisterCustomClassLayout(ASproutRollDirector::StaticClass()->GetFName());
		Editor->UnregisterCustomClassLayout(APosterRainManager::StaticClass()->GetFName());
	}
}

#endif
