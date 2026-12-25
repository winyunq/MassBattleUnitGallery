#include "MassBattleUnitGallerySubsystem.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "DataAssets/MassBattleAgentConfigDataAsset.h"
#include "MassBattleUnitGallerySettings.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "RTSInputPanelSettings.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"

DEFINE_LOG_CATEGORY_STATIC(LogMassBattleUnitGalleryCatalog, Log, All);

namespace
{
	int32 CountAdditionalActions(const FAnimData& Data)
	{
		int32 Count = 0;
		for (int32 Slot = 0; Slot < AnimationHelpers::SlotsPerBucket; ++Slot)
		{
			const FVector4f Clip = AnimationHelpers::GetDataFromIndex(Data, Slot);
			Count += Clip.X >= 0.0f && Clip.X < AnimationHelpers::INVALID_ANIM_INDEX && Clip.W > Clip.Z ? 1 : 0;
		}
		return Count;
	}

	bool IsInternalAssetPath(const FString& Path)
	{
		return Path.Contains(TEXT("/Test/"), ESearchCase::IgnoreCase)
			|| Path.Contains(TEXT("/Validation/"), ESearchCase::IgnoreCase)
			|| Path.Contains(TEXT("/_Trash"), ESearchCase::IgnoreCase);
	}

	FString GetCatalogDirectory(const FString& ObjectPath)
	{
		if (ObjectPath.Contains(TEXT("/Japan/"), ESearchCase::IgnoreCase)) return TEXT("日本单位");
		if (ObjectPath.Contains(TEXT("/Germany/"), ESearchCase::IgnoreCase)) return TEXT("德国单位");
		if (ObjectPath.Contains(TEXT("/UnitedStates/"), ESearchCase::IgnoreCase)) return TEXT("美国单位");
		if (ObjectPath.Contains(TEXT("/Britain/"), ESearchCase::IgnoreCase)) return TEXT("英国单位");
		if (ObjectPath.Contains(TEXT("/Soviet/"), ESearchCase::IgnoreCase)) return TEXT("苏联单位");
		if (ObjectPath.Contains(TEXT("/China/"), ESearchCase::IgnoreCase)) return TEXT("中国单位");
		if (ObjectPath.Contains(TEXT("/France/"), ESearchCase::IgnoreCase)) return TEXT("法国单位");
		if (ObjectPath.Contains(TEXT("/Italy/"), ESearchCase::IgnoreCase)) return TEXT("意大利单位");
		return TEXT("通用单位");
	}

	bool TryGetCanonicalUnitPath(const FAssetData& Asset, FString& OutCanonicalPath)
	{
		const FString AssetName = Asset.AssetName.ToString();
		const FString PackagePath = Asset.PackagePath.ToString();
		static const FString ArticulatedFolder = TEXT("/Articulated");
		if (!PackagePath.EndsWith(ArticulatedFolder, ESearchCase::IgnoreCase))
		{
			return false;
		}

		FString CanonicalName = AssetName;
		if (!CanonicalName.RemoveFromEnd(TEXT("_Articulated_AgentConfig"), ESearchCase::IgnoreCase)
			&& !CanonicalName.RemoveFromEnd(TEXT("_ArticulatedCandidate_AgentConfig"), ESearchCase::IgnoreCase))
		{
			return false;
		}

		const FString ParentPath = PackagePath.LeftChop(ArticulatedFolder.Len());
		OutCanonicalPath = FString::Printf(TEXT("%s/%s.%s"), *ParentPath, *CanonicalName, *CanonicalName);
		return true;
	}

}

void UMassBattleUnitGallerySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// The gallery catalog is intentionally lazy. The gallery widget/stage calls
	// RefreshCatalog when the gallery is actually opened; front-end GameInstance
	// creation must never scan /Game or synchronously load every unit asset.
}

void UMassBattleUnitGallerySubsystem::Deinitialize()
{
	Super::Deinitialize();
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
	CatalogPathAliases.Reset( );
	
		const UStringTable* UnitTexts = LoadObject<UStringTable>(nullptr,
			TEXT("/Game/UI/HeadUpDisplay/UnitGallery/ST_UnitDescriptions.ST_UnitDescriptions") );

	const UMassBattleUnitGallerySettings* Settings = GetDefault<UMassBattleUnitGallerySettings>();
	const URTSInputPanelSettings* ProtocolSettings = RTSUnitTypeProtocol::GetSettings();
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
	TSet<FString> AvailableObjectPaths;
	AvailableObjectPaths.Reserve(Assets.Num());
	for (const FAssetData& Asset : Assets)
	{
		AvailableObjectPaths.Add(Asset.GetObjectPathString().ToLower());
	}

	for (const FAssetData& Asset : Assets)
	{
		if (Settings->ExcludedUnitPaths.Contains(Asset.GetObjectPathString()))
		{
			continue;
		}
		
		FString CanonicalObjectPath;
		const bool bHasCanonicalUnit = TryGetCanonicalUnitPath(Asset, CanonicalObjectPath)
			&& AvailableObjectPaths.Contains(CanonicalObjectPath.ToLower());
		if (bHasCanonicalUnit)
		{
			CatalogPathAliases.Add(Asset.GetObjectPathString().ToLower(), CanonicalObjectPath);
			if (!Settings->bIncludeAuthoringIntermediateUnits)
			{
				continue;
			}
		}

		// Only canonical 4-level units (/Game/Unit/<L1_Country>/<L2_Building>/<L3_Category>/<L4_Unit>/Unit)
		// belong in the Gallery. Exclude legacy /Game/Unit/Actor/... duplicates, stress tests, and uncategorized assets.
		{
			TArray<FString> PathSegs;
			Asset.PackagePath.ToString().ParseIntoArray(PathSegs, TEXT("/"), true);
			const bool bCanonical4Level =
				PathSegs.Num() == 6
				&& PathSegs[0].Equals(TEXT("Game"), ESearchCase::IgnoreCase)
				&& PathSegs[1].Equals(TEXT("Unit"), ESearchCase::IgnoreCase)
				&& Asset.AssetName.IsEqual(TEXT("Unit"), ENameCase::IgnoreCase)
				&& (PathSegs[3].Equals(TEXT("Barracks"), ESearchCase::IgnoreCase)
					|| PathSegs[3].Equals(TEXT("TankFactory"), ESearchCase::IgnoreCase)
					|| PathSegs[3].Equals(TEXT("VehicleFactory"), ESearchCase::IgnoreCase)
					|| PathSegs[3].Equals(TEXT("Airfield"), ESearchCase::IgnoreCase)
					|| PathSegs[3].Equals(TEXT("Shipyard"), ESearchCase::IgnoreCase));
			if (!bCanonical4Level)
			{
				continue;
			}
		}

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

		const FString ObjectPath = Asset.GetObjectPathString();
		const bool bIsSkin = ObjectPath.Contains(TEXT("/Skins/"), ESearchCase::IgnoreCase);
		const FRTSMassUnitTypeProtocol* UnitProtocol = RTSUnitTypeProtocol::FindByNetworkKeyOrSubType(
			ProtocolSettings,
			FName(*ObjectPath),
			bIsSkin ? INDEX_NONE : Unit->SubType.Index);
		if (bIsSkin && !UnitProtocol)
		{
			UE_LOG(LogMassBattleUnitGalleryCatalog, Warning,
				TEXT("Skin has no unit protocol for its asset path: %s"), *ObjectPath);
			continue;
		}

		FMassBattleGalleryUnitEntry& Entry = Catalog.AddDefaulted_GetRef();
		Entry.DisplayName = GetMassBattleGalleryUnitDisplayName(Unit);
		 const FString NameKey = TEXT("Name.") + Unit->GetName();
				if (UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(NameKey)).IsValid())
				{
					Entry.DisplayName = FText::FromStringTable(UnitTexts->GetStringTableId(), NameKey);
				}
		Entry.ObjectPath = ObjectPath;
		// The browser is a player-facing catalog, not an asset browser.  Only a
		// faction is a useful directory distinction; all implementation folders
		// collapse into the single generic-unit directory.
		Entry.GroupPath = GetCatalogDirectory(Entry.ObjectPath);
		Entry.FactionId = FName(*Entry.GroupPath);
		Entry.FactionName = FText::FromString(Entry.GroupPath);
		 const FString FactionKey = TEXT("Faction.") + Entry.GroupPath;
				if (UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(FactionKey)).IsValid())
				{
					Entry.FactionName = FText::FromStringTable(UnitTexts->GetStringTableId(), FactionKey);
				}
		// Single source of truth: 4-level /Game/Unit/<L1_Country>/<L2_Building>/<L3_Category>/<L4_Unit>/Unit
		TArray<FString> Segs;
		Asset.PackagePath.ToString().ParseIntoArray(Segs, TEXT("/"), true);
		const FString& L2 = Segs[3];
		const FString& L3 = Segs[4];
		const FString& L4 = Segs[5];

		static const TMap<FString, FName> L2ToBuilding = {
			{ TEXT("Barracks"), FName(TEXT("RTS.Production.Barracks")) },
			{ TEXT("TankFactory"), FName(TEXT("RTS.Production.TankFactory")) },
			{ TEXT("VehicleFactory"), FName(TEXT("RTS.Production.VehicleFactory")) },
			{ TEXT("Airfield"), FName(TEXT("RTS.Production.Airfield")) },
			{ TEXT("Shipyard"), FName(TEXT("RTS.Production.Shipyard")) },
		};
		static const TSet<FString> TankFactoryCategories = {
			TEXT("MediumTank"), TEXT("HeavyTank"), TEXT("LightTank"),
			TEXT("MainBattleTank"), TEXT("TankDestroyer"), TEXT("AssaultGun"),
		};
		Entry.TechnologyId = TankFactoryCategories.Contains(L3)
			? FName(TEXT("RTS.Production.TankFactory"))
			: L2ToBuilding.FindRef(L2);

		// L3 -> Technology Line (row 3)
		static const TMap<FString, FString> L3ToLine = {
						{ TEXT("Officer"), TEXT("指挥与工程") },
						{ TEXT("Infantry"), TEXT("步兵") },
						{ TEXT("MachineGunner"), TEXT("步兵") },
						{ TEXT("AntiTankInfantry"), TEXT("步兵") },
						{ TEXT("SpecialInfantry"), TEXT("步兵") },
						{ TEXT("MediumTank"), TEXT("中型坦克") },
						{ TEXT("LightTank"), TEXT("中型坦克") },
						{ TEXT("MainBattleTank"), TEXT("中型坦克") },
						{ TEXT("HeavyTank"), TEXT("重型坦克") },
						{ TEXT("TankDestroyer"), TEXT("坦克歼击车") },
						{ TEXT("AssaultGun"), TEXT("坦克歼击车") },
						{ TEXT("AntiTankGun"), TEXT("反坦克炮") },
						{ TEXT("AntiAirVehicle"), TEXT("防空车") },
						{ TEXT("ArmoredCar"), TEXT("装甲侦察车") },
						{ TEXT("SelfPropelledArtillery"), TEXT("自行火炮") },
						{ TEXT("RocketArtillery"), TEXT("火箭炮") },
						{ TEXT("ArmoredPersonnelCarrier"), TEXT("运输战车") },
						{ TEXT("AmphibiousVehicle"), TEXT("运输战车") },
						{ TEXT("Halftrack"), TEXT("运输战车") },
						{ TEXT("Fighter"), TEXT("战斗机") },
						{ TEXT("AttackAircraft"), TEXT("强击机") },
						{ TEXT("TacticalBomber"), TEXT("轰炸机") },
						{ TEXT("StrategicBomber"), TEXT("轰炸机") },
						{ TEXT("TorpedoBomber"), TEXT("轰炸机") },
						{ TEXT("TransportAircraft"), TEXT("运输机") },
					};
					if (L2.Equals(TEXT("Shipyard"), ESearchCase::IgnoreCase))
					{
						Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "NavalLine", "海军");
					}
					else if (const FString* Line = L3ToLine.Find(L3))
					{
						Entry.TechnologyName = FText::FromString(*Line);
					}

					// L4 -> Canonical Unit Row (shared across countries so Common is default & countries are skins)
					static const TMap<FString, FString> L4ToFamily = {
						{ TEXT("EarlyInfantry"), TEXT("早期步枪") },
						{ TEXT("ImprovedInfantry"), TEXT("改进步枪") },
						{ TEXT("AdvancedInfantry"), TEXT("先进步枪") },
						{ TEXT("EarlyMachineGunner"), TEXT("早期机枪兵") },
						{ TEXT("ImprovedMachineGunner"), TEXT("改进机枪兵") },
						{ TEXT("AdvancedMachineGunner"), TEXT("先进机枪兵") },
						{ TEXT("EarlyAntiTankInfantry"), TEXT("早期反坦克兵") },
						{ TEXT("ImprovedAntiTankInfantry"), TEXT("改进反坦克兵") },
						{ TEXT("AdvancedAntiTankInfantry"), TEXT("先进反坦克兵") },
						{ TEXT("MortarSquad"), TEXT("迫击炮班") },
						{ TEXT("EarlyMediumTank"), TEXT("早期中型坦克") },
						{ TEXT("ImprovedMediumTank"), TEXT("改进中型坦克") },
						{ TEXT("AdvancedMediumTank"), TEXT("先进中型坦克") },
						{ TEXT("CommonMainBattleTank"), TEXT("主战坦克") },
						{ TEXT("LegacyTank"), TEXT("老式坦克") },
						{ TEXT("MachineGunTank"), TEXT("机枪坦克") },
						{ TEXT("EarlyHeavyTank"), TEXT("早期重型坦克") },
						{ TEXT("ImprovedHeavyTank"), TEXT("改进重型坦克") },
						{ TEXT("AdvancedHeavyTank"), TEXT("先进重型坦克") },
						{ TEXT("SuperHeavyTank"), TEXT("超重型坦克") },
						{ TEXT("CommonAssaultGun"), TEXT("突击炮") },
						{ TEXT("EarlyTankDestroyer"), TEXT("早期坦克歼击车") },
						{ TEXT("ImprovedTankDestroyer"), TEXT("改进坦克歼击车") },
						{ TEXT("AdvancedTankDestroyer"), TEXT("先进坦克歼击车") },
						{ TEXT("EarlyAntiTankGun"), TEXT("早期反坦克炮") },
						{ TEXT("ImprovedAntiTankGun"), TEXT("改进反坦克炮") },
						{ TEXT("AdvancedAntiTankGun"), TEXT("先进反坦克炮") },
						{ TEXT("EarlyAntiAirVehicle"), TEXT("早期防空车") },
						{ TEXT("ImprovedAntiAirVehicle"), TEXT("改进防空车") },
						{ TEXT("AdvancedAntiAirVehicle"), TEXT("先进防空车") },
						{ TEXT("EarlySelfPropelledArtillery"), TEXT("早期自行火炮") },
						{ TEXT("ImprovedSelfPropelledArtillery"), TEXT("改进自行火炮") },
						{ TEXT("AdvancedSelfPropelledArtillery"), TEXT("先进自行火炮") },
						{ TEXT("CommonArmoredCar"), TEXT("装甲侦察车") },
						{ TEXT("ImprovedRocketArtillery"), TEXT("改进火箭炮") },
						{ TEXT("AdvancedRocketArtillery"), TEXT("先进火箭炮") },
						{ TEXT("CommonArmoredPersonnelCarrier"), TEXT("装甲运兵车") },
						{ TEXT("CommonAmphibiousVehicle"), TEXT("登陆车") },
						{ TEXT("EarlyFighter"), TEXT("早期战斗机") },
						{ TEXT("ImprovedFighter"), TEXT("改进战斗机") },
						{ TEXT("AdvancedFighter"), TEXT("先进战斗机") },
						{ TEXT("JetFighter"), TEXT("喷气战斗机") },
						{ TEXT("DiveBomber"), TEXT("俯冲轰炸机") },
						{ TEXT("ArmoredAttackAircraft"), TEXT("装甲强击机") },
						{ TEXT("EarlyTacticalBomber"), TEXT("早期战术轰炸机") },
						{ TEXT("ImprovedTacticalBomber"), TEXT("改进战术轰炸机") },
						{ TEXT("HeavyStrategicBomber"), TEXT("重型战略轰炸机") },
						{ TEXT("AdvancedStrategicBomber"), TEXT("先进战略轰炸机") },
						{ TEXT("CommonTorpedoBomber"), TEXT("鱼雷轰炸机") },
						{ TEXT("CommonTransportAircraft"), TEXT("运输机") },
						{ TEXT("CommonSubmarine"), TEXT("潜艇") },
						{ TEXT("CommonFrigate"), TEXT("护卫舰") },
						{ TEXT("CommonDestroyer"), TEXT("驱逐舰") },
						{ TEXT("CommonCruiser"), TEXT("巡洋舰") },
						{ TEXT("CommonBattlecruiser"), TEXT("战列巡洋舰") },
						{ TEXT("CommonBattleship"), TEXT("战列舰") },
						{ TEXT("CommonAircraftCarrier"), TEXT("航空母舰") },
						{ TEXT("CommonLandingTransport"), TEXT("登陆运输舰") },
						{ TEXT("jagdtiger"), TEXT("先进坦克歼击车") },
					};
					static const TMap<FString, FString> L3DefaultFamily = {
						{ TEXT("Infantry"), TEXT("早期步枪") },
						{ TEXT("MachineGunner"), TEXT("改进机枪兵") },
						{ TEXT("AntiTankInfantry"), TEXT("反坦克兵") },
						{ TEXT("SpecialInfantry"), TEXT("迫击炮班") },
						{ TEXT("AntiTankGun"), TEXT("反坦克炮") },
					};
					const FString* Mapped = L4ToFamily.Find(L4);
					if (!Mapped)
					{
						Mapped = L3DefaultFamily.Find(L3);
					}
					const FString FamilyLabel = Mapped
						? *Mapped
						: (Entry.DisplayName.IsEmpty() ? L4 : Entry.DisplayName.ToString());
					Entry.FamilyId = FName(*FamilyLabel);
					if (Entry.FactionId == FName(TEXT("通用单位")) && (Mapped || Entry.DisplayName.IsEmpty()))
					{
						Entry.DisplayName = FText::FromString(FamilyLabel);
					}
		if (Entry.TechnologyName.IsEmpty())
		{
			Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "OtherLine", "其他");
		}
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
		static const TArray<FName> ProductionOrder = {
			FName(TEXT("RTS.Production.Barracks")),
			FName(TEXT("RTS.Production.TankFactory")),
			FName(TEXT("RTS.Production.VehicleFactory")),
			FName(TEXT("RTS.Production.Airfield")),
			FName(TEXT("RTS.Production.Shipyard")),
		};
		const int32 ProducerA = ProductionOrder.IndexOfByKey(A.TechnologyId);
		const int32 ProducerB = ProductionOrder.IndexOfByKey(B.TechnologyId);
		if (ProducerA != ProducerB)
		{
			return ProducerB == INDEX_NONE || (ProducerA != INDEX_NONE && ProducerA < ProducerB);
		}
		const int32 LineOrder = A.TechnologyName.CompareTo(B.TechnologyName);
		if (LineOrder != 0)
		{
			return LineOrder < 0;
		}

		const FString FamilyA = A.FamilyId.ToString();
		const FString FamilyB = B.FamilyId.ToString();
		const auto GetTechnologyStage = [](const FString& Family)
		{
			if (Family.StartsWith(TEXT("老式")) || Family.StartsWith(TEXT("机枪坦克"))
				|| Family.StartsWith(TEXT("突击炮")))
			{
				return 0;
			}
			if (Family.StartsWith(TEXT("改进"))) return 2;
			if (Family.StartsWith(TEXT("先进"))) return 3;
			if (Family.StartsWith(TEXT("主战坦克")) || Family.StartsWith(TEXT("超重型坦克"))
				|| Family.StartsWith(TEXT("喷气战斗机")))
			{
				return 4;
			}
			return 1;
		};
		const int32 StageA = GetTechnologyStage(FamilyA);
		const int32 StageB = GetTechnologyStage(FamilyB);
		if (StageA != StageB)
		{
			return StageA < StageB;
		}
		const int32 FamilyCompare = FamilyA.Compare(FamilyB, ESearchCase::IgnoreCase);
		if (FamilyCompare != 0)
		{
			return FamilyCompare < 0;
		}
		const bool bASkin = A.ObjectPath.Contains(TEXT("/Skins/"), ESearchCase::IgnoreCase);
		const bool bBSkin = B.ObjectPath.Contains(TEXT("/Skins/"), ESearchCase::IgnoreCase);
		if (bASkin != bBSkin)
		{
			return !bASkin;
		}
		const bool bAGeneric = A.FactionId == FName(TEXT("通用单位"));
		const bool bBGeneric = B.FactionId == FName(TEXT("通用单位"));
		if (bAGeneric != bBGeneric)
		{
			return bAGeneric;
		}
		const int32 NameCompare = A.DisplayName.ToString().Compare(B.DisplayName.ToString(), ESearchCase::IgnoreCase);
		return NameCompare == 0 ? A.ObjectPath < B.ObjectPath : NameCompare < 0;
	});

	// Build lookup keys only after the final sort. Changing a filter never changes
	// which asset a catalog index addresses or which row belongs to a family.
	CatalogIndexByPath.Reset();
	FamilyMembers.Reset();
	LargestFamilySize = 0;
	TMap<FString, int32> UnitRows;
	TMap<FString, int32> TechnologyLines;
	for (int32 Index = 0; Index < Catalog.Num(); ++Index)
	{
		FMassBattleGalleryUnitEntry& Entry = Catalog[Index];
		CatalogIndexByPath.Add(FName(*Entry.ObjectPath), Index);
		const FString Family = Entry.FamilyId.IsNone() ? FString() : Entry.FamilyId.ToString();
		if (!Family.Split(TEXT("|"), &Entry.FamilyName, &Entry.ModelName))
		{
			Entry.FamilyName = Family;
			Entry.ModelName = Entry.DisplayName.ToString();
		}
		TArray<int32>& Members = FamilyMembers.FindOrAdd(Entry.FamilyName);
		Members.Add(Index);
		LargestFamilySize = FMath::Max(LargestFamilySize, Members.Num());

		Entry.bGenericCategory = !Entry.FamilyName.IsEmpty() && !Entry.FamilyName.StartsWith(TEXT("RTS.UnitClass."));
		const FString Key = TEXT("Category.") + Entry.FamilyName;
		const FText Category = UnitTexts && UnitTexts->GetStringTable()->FindEntry(FTextKey(Key)).IsValid()
			? FText::FromStringTable(UnitTexts->GetStringTableId(), Key) : FText::FromString(Entry.FamilyName);
		Entry.RowLabel = Entry.bGenericCategory ? Category : Entry.DisplayName;
		Entry.LineLabel = Entry.TechnologyName.IsEmpty() ? Category : Entry.TechnologyName;
		const FString RowKey = Entry.bGenericCategory
			? Entry.FamilyName : Entry.FactionId.ToString() + TEXT("|") + Entry.ModelName;
		Entry.RowSlot = UnitRows.FindOrAdd(RowKey, UnitRows.Num());
		// Slot zero is the permanent "all lines" button.
		Entry.LineSlot = TechnologyLines.FindOrAdd(Entry.LineLabel.ToString(), TechnologyLines.Num() + 1);
		const TCHAR* Capability = Entry.bCanAttack ? TEXT("ATK") : (Entry.bCanMove ? TEXT("MOVE") : TEXT("UNIT"));
		Entry.SearchText = FString::Printf(TEXT("%s %s %s %s %s %s Range %.0f Move %.0f"),
			*Entry.FamilyName, *Entry.ModelName, *Entry.DisplayName.ToString(), *Entry.RowLabel.ToString(),
			*Entry.ObjectPath, Capability, Entry.AttackRange, Entry.MoveSpeed);
	}
	++CatalogRevision;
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
	const int32* Index = CatalogIndexByPath.Find(FName(*ObjectPath, FNAME_Find));
	return Index ? *Index : INDEX_NONE;
}

FString UMassBattleUnitGallerySubsystem::ResolveCatalogObjectPath(const FString& ObjectPath) const
{
	if (const FString* CanonicalPath = CatalogPathAliases.Find(ObjectPath.ToLower()))
	{
		return *CanonicalPath;
	}
	return ObjectPath;
}
