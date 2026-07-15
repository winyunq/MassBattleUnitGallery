#include "MassBattleUnitGallerySubsystem.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "MassBattleUnitGallerySettings.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogMassBattleUnitGalleryCatalog, Log, All);

namespace
{
	int32 CountAdditionalActions(const FAnimData& Data)
	{
		int32 Count = 0;
		Count += Data.Anim0.X >= 0.0f ? 1 : 0;
		Count += Data.Anim1.X >= 0.0f ? 1 : 0;
		Count += Data.Anim2.X >= 0.0f ? 1 : 0;
		Count += Data.Anim3.X >= 0.0f ? 1 : 0;
		Count += Data.Anim4.X >= 0.0f ? 1 : 0;
		return Count;
	}

	bool IsInternalAssetPath(const FString& Path)
	{
		return Path.Contains(TEXT("/Test/"), ESearchCase::IgnoreCase)
			|| Path.Contains(TEXT("/Validation/"), ESearchCase::IgnoreCase)
			|| Path.Contains(TEXT("/_Trash"), ESearchCase::IgnoreCase);
	}

}

void UMassBattleUnitGallerySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	// In standalone editor-game runs the game instance can be created just before
	// the editor starts its normal asynchronous SearchAllAssets pass. Start that pass
	// synchronously here so the gallery never publishes a transient empty catalog.
	// In PIE and cooked games SearchAllAssets has normally already been performed,
	// making this branch a no-op.
	if (!AssetRegistry.IsSearchAllAssets())
	{
		AssetRegistry.SearchAllAssets(true);
	}

	if (AssetRegistry.IsGathering())
	{
		AssetRegistryFilesLoadedHandle = AssetRegistry.OnFilesLoaded().AddUObject(
			this, &UMassBattleUnitGallerySubsystem::HandleAssetRegistryFilesLoaded);
	}
	else
	{
		RefreshCatalog(true);
	}
}

void UMassBattleUnitGallerySubsystem::Deinitialize()
{
	if (AssetRegistryFilesLoadedHandle.IsValid())
	{
		if (FAssetRegistryModule* AssetRegistryModule = FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry")))
		{
			AssetRegistryModule->Get().OnFilesLoaded().Remove(AssetRegistryFilesLoadedHandle);
		}
		AssetRegistryFilesLoadedHandle.Reset();
	}

	Super::Deinitialize();
}

void UMassBattleUnitGallerySubsystem::HandleAssetRegistryFilesLoaded()
{
	if (AssetRegistryFilesLoadedHandle.IsValid())
	{
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"))
			.Get().OnFilesLoaded().Remove(AssetRegistryFilesLoadedHandle);
		AssetRegistryFilesLoadedHandle.Reset();
	}
	RefreshCatalog(true);
}

void UMassBattleUnitGallerySubsystem::RefreshCatalog(const bool bForce)
{
	if (bCatalogInitialized && !bForce)
	{
		return;
	}

	FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
	if (!AssetRegistry.IsSearchAllAssets())
	{
		AssetRegistry.SearchAllAssets(true);
	}
	if (AssetRegistry.IsGathering())
	{
		bCatalogInitialized = false;
		return;
	}

	Catalog.Reset();

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	FARFilter Filter;
	Filter.ClassPaths.Add(UMassBattleAgentConfigDataAsset::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	Filter.bRecursivePaths = true;
	for (const FString& Root : Settings->UnitSearchRoots)
	{
		if (!Root.IsEmpty())
		{
			Filter.PackagePaths.Add(FName(*Root));
		}
	}

	TArray<FAssetData> Assets;
	AssetRegistry.GetAssets(Filter, Assets);

	for (const FAssetData& Asset : Assets)
	{
		UMassBattleAgentConfigDataAsset* Unit = Cast<UMassBattleAgentConfigDataAsset>(Asset.GetAsset());
		if (!Unit)
		{
			continue;
		}

		const bool bRenderable = Unit->Visualize.bEnable
			&& (!Unit->Visualize.RendererClass.IsNull() || !Unit->Visualize.SoftBindingActorClass.IsNull());
		if (!Settings->bIncludeNonRenderableUnits && !bRenderable)
		{
			continue;
		}

		FMassBattleGalleryUnitEntry& Entry = Catalog.AddDefaulted_GetRef();
		Entry.DisplayName = GetMassBattleGalleryUnitDisplayName(Unit);
		Entry.ObjectPath = Asset.GetObjectPathString();
		Entry.GroupPath = Asset.PackagePath.ToString();
		Entry.Unit = TSoftObjectPtr<UMassBattleAgentConfigDataAsset>(FSoftObjectPath(Entry.ObjectPath));
		Entry.AttackRange = Unit->Attack.Range;
		Entry.MoveSpeed = Unit->Move.XY.MoveSpeed;
		Entry.bRenderable = bRenderable;
		Entry.bCanAttack = Unit->Attack.bEnable;
		Entry.bCanMove = Unit->Move.bEnable;
		Entry.bInternalTestAsset = IsInternalAssetPath(Entry.ObjectPath);
		Entry.AdditionalActionCount = CountAdditionalActions(Unit->AnimShared.AnimData.OtherAnimData);
	}

	Catalog.Sort([](const FMassBattleGalleryUnitEntry& A, const FMassBattleGalleryUnitEntry& B)
	{
		if (A.bInternalTestAsset != B.bInternalTestAsset)
		{
			return !A.bInternalTestAsset;
		}
		const int32 NameCompare = A.DisplayName.ToString().Compare(B.DisplayName.ToString(), ESearchCase::IgnoreCase);
		return NameCompare == 0 ? A.ObjectPath < B.ObjectPath : NameCompare < 0;
	});

	bCatalogInitialized = true;
	if (FParse::Param(FCommandLine::Get(), TEXT("MassBattleGalleryDiagnostics")))
	{
		UE_LOG(LogMassBattleUnitGalleryCatalog, Display,
			TEXT("Auto catalog ready: %d MassBattle AgentConfig units."),
			Catalog.Num());
	}
}

int32 UMassBattleUnitGallerySubsystem::FindUnitIndexByPath(const FString& ObjectPath) const
{
	return Catalog.IndexOfByPredicate([&ObjectPath](const FMassBattleGalleryUnitEntry& Entry)
	{
		return Entry.ObjectPath.Equals(ObjectPath, ESearchCase::IgnoreCase);
	});
}
