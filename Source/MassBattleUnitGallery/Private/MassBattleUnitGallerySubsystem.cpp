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
		const TMap<FName, FName> GalleryTaxonomyByTypeKey = {
				{ FName(TEXT("Mass.China.Structure.Defense.MachineGunBunker")), FName(TEXT("机枪碉堡")) },
								{ FName(TEXT("Mass.China.Structure.Defense.AntiTankBunker")), FName(TEXT("反坦克碉堡")) },
								{ FName(TEXT("Mass.Common.Armor.Common_Tank_TwinMachineGun_Handpainted")), FName(TEXT("机枪坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_Tank_EarlyModel_Handpainted")), FName(TEXT("早期中型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_Tank_ImprovedModel_Handpainted")), FName(TEXT("改进中型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_Tank_AdvancedModel_Handpainted")), FName(TEXT("先进中型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_MainBattleTank_UniversalModel_Handpainted")), FName(TEXT("主战坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_Tank_EarlyRivetModel_Handpainted")), FName(TEXT("老式坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_HeavyTank_EarlyModel_Handpainted")), FName(TEXT("早期重型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_HeavyTank_ImprovedModel_Handpainted")), FName(TEXT("改进重型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_HeavyTank_AdvancedModel_Handpainted")), FName(TEXT("先进重型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_SuperHeavyTank_UniversalModel_Handpainted")), FName(TEXT("超重型坦克")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AssaultGun_CasemateModel_Handpainted")), FName(TEXT("突击炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_TankDestroyer_EarlyCasemate_Handpainted")), FName(TEXT("早期坦克歼击车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_TankDestroyer_ImprovedCasemate_Handpainted")), FName(TEXT("改进坦克歼击车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_TankDestroyer_AdvancedCasemate_Handpainted")), FName(TEXT("先进坦克歼击车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AntiAirVehicle_LightHalftrack_Handpainted")), FName(TEXT("早期防空车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AntiAirVehicle_BarrageTracked_Handpainted")), FName(TEXT("改进防空车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_MissileVehicle_UniversalLauncher_Handpainted")), FName(TEXT("先进防空车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AntiTankGun_LightTowed_Handpainted")), FName(TEXT("早期反坦克炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AntiTankGun_MediumTowed_Handpainted")), FName(TEXT("改进反坦克炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AntiTankGun_HeavyTowed_Handpainted")), FName(TEXT("先进反坦克炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_SelfPropelledArtillery_LightOpenMount_Handpainted")), FName(TEXT("早期自行火炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_SelfPropelledArtillery_MediumOpenMount_Handpainted")), FName(TEXT("改进自行火炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_SelfPropelledArtillery_HeavyOpenMount_Handpainted")), FName(TEXT("先进自行火炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_ArmoredCar_SixWheel_Handpainted")), FName(TEXT("装甲侦察车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_RocketArtillery_RailLauncher_Handpainted")), FName(TEXT("改进火箭炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_RocketArtillery_TubeLauncher_Handpainted")), FName(TEXT("先进火箭炮")) },
				{ FName(TEXT("Mass.Common.Armor.Common_ArmoredPersonnelCarrier_Halftrack_Handpainted")), FName(TEXT("装甲运兵车")) },
				{ FName(TEXT("Mass.Common.Armor.Common_AmphibiousVehicle_TrackedLanding_Handpainted")), FName(TEXT("登陆车")) },
				{ FName(TEXT("Mass.Common.Air.Common_Fighter_Biplane_Handpainted")), FName(TEXT("早期战斗机")) },
				{ FName(TEXT("Mass.Common.Air.Common_Fighter_RadialMonoplane_Handpainted")), FName(TEXT("改进战斗机")) },
				{ FName(TEXT("Mass.Common.Air.Common_Fighter_BubbleCanopy_Handpainted")), FName(TEXT("先进战斗机")) },
				{ FName(TEXT("Mass.Common.Air.Common_JetFighter_TwinJet_Handpainted")), FName(TEXT("喷气战斗机")) },
				{ FName(TEXT("Mass.Common.Air.Common_MediumBomber_SingleTail_Handpainted")), FName(TEXT("早期战术轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_MediumBomber_TwinTail_Handpainted")), FName(TEXT("改进战术轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_HeavyBomber_FourEngine_Handpainted")), FName(TEXT("重型战略轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_HeavyBomber_GlazedNose_Handpainted")), FName(TEXT("先进战略轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_DiveBomber_GullWing_Handpainted")), FName(TEXT("俯冲轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_GroundAttackAircraft_Armored_Handpainted")), FName(TEXT("装甲强击机")) },
				{ FName(TEXT("Mass.Common.Air.Common_TorpedoBomber_ThreeSeat_Handpainted")), FName(TEXT("鱼雷轰炸机")) },
				{ FName(TEXT("Mass.Common.Air.Common_TransportAircraft_TwinEngine_Handpainted")), FName(TEXT("运输机")) },
				{ FName(TEXT("Mass.Germany.Air.Fighter.Bf109G6")), FName(TEXT("先进战斗机")) },
				{ FName(TEXT("Mass.Germany.Air.Fighter.Fw190A5")), FName(TEXT("改进战斗机")) },
				{ FName(TEXT("Mass.Germany.Air.DiveBomber.Ju87B2")), FName(TEXT("俯冲轰炸机")) },
				{ FName(TEXT("Mass.Soviet.Air.Fighter.Yak3")), FName(TEXT("先进战斗机")) },
				{ FName(TEXT("Mass.Soviet.Air.Fighter.La5")), FName(TEXT("改进战斗机")) },
				{ FName(TEXT("Mass.Soviet.Air.GroundAttack.Il2")), FName(TEXT("装甲强击机")) },
				{ FName(TEXT("Mass.Britain.Air.Fighter.SpitfireMkIIa")), FName(TEXT("早期战斗机")) },
				{ FName(TEXT("Mass.Britain.Air.HeavyFighter.Beaufighter")), FName(TEXT("改进战斗机")) },
				{ FName(TEXT("Mass.Britain.Air.HeavyBomber.AvroLancaster")), FName(TEXT("重型战略轰炸机")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.ChurchillMkIV")), FName(TEXT("早期重型坦克|ChurchillMkIV")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.ChurchillMkVII")), FName(TEXT("改进重型坦克|ChurchillMkVII")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.CometA34")), FName(TEXT("先进中型坦克|CometA34")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.Cromwell")), FName(TEXT("改进中型坦克|Cromwell")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.CrusaderMkII")), FName(TEXT("早期中型坦克|CrusaderMkII")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.M3Grant")), FName(TEXT("早期中型坦克|M3Grant")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.ShermanFirefly")), FName(TEXT("先进中型坦克|ShermanFirefly")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.TetrarchMkVII")), FName(TEXT("轻型坦克|TetrarchMkVII")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.Vickers6TonGun")), FName(TEXT("老式坦克|Vickers6Ton")) },
				{ FName(TEXT("Mass.Britain.Armor.Tank.Vickers6TonMG")), FName(TEXT("老式坦克|Vickers6Ton")) },
				{ FName(TEXT("Mass.France.Armor.Tank.AMC35")), FName(TEXT("早期中型坦克|AMC35")) },
				{ FName(TEXT("Mass.France.Armor.Tank.CharB1Bis")), FName(TEXT("改进重型坦克|CharB1Bis")) },
				{ FName(TEXT("Mass.France.Armor.Tank.HotchkissH35")), FName(TEXT("轻型坦克|HotchkissH35")) },
				{ FName(TEXT("Mass.France.Armor.Tank.HotchkissH39")), FName(TEXT("轻型坦克|HotchkissH39")) },
				{ FName(TEXT("Mass.France.Armor.Tank.PanhardAMD178")), FName(TEXT("装甲侦察车|PanhardAMD178")) },
				{ FName(TEXT("Mass.France.Armor.Tank.PanhardAMD17847mm")), FName(TEXT("装甲侦察车|PanhardAMD178")) },
				{ FName(TEXT("Mass.France.Armor.Tank.RenaultFT17Gun")), FName(TEXT("老式坦克|RenaultFT17")) },
				{ FName(TEXT("Mass.France.Armor.Tank.RenaultFT17MG")), FName(TEXT("老式坦克|RenaultFT17")) },
				{ FName(TEXT("Mass.France.Armor.Tank.RenaultR35")), FName(TEXT("轻型坦克|RenaultR35")) },
				{ FName(TEXT("Mass.France.Armor.Tank.SomuaS35")), FName(TEXT("早期中型坦克|SomuaS35")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PantherAusfD")), FName(TEXT("先进中型坦克|PantherAusfD")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.Panzer35t")), FName(TEXT("轻型坦克|Panzer35t")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.Panzer38tAusfA")), FName(TEXT("轻型坦克|Panzer38tAusfA")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PanzerIAusfB")), FName(TEXT("老式坦克|PanzerIAusfB")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PanzerIIAusfC")), FName(TEXT("轻型坦克|PanzerIIAusfC")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PanzerIII")), FName(TEXT("早期中型坦克|PanzerIII")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PanzerIVAusfD")), FName(TEXT("改进中型坦克|PanzerIVAusfD")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.PanzerVIIIMaus")), FName(TEXT("超重型坦克|PanzerVIIIMaus")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.TigerI")), FName(TEXT("改进重型坦克|TigerI")) },
				{ FName(TEXT("Mass.Germany.Armor.Tank.TigerIIHenschel")), FName(TEXT("先进重型坦克|TigerIIHenschel")) },
				{ FName(TEXT("Mass.Italy.Armor.Tank.L3_35")), FName(TEXT("老式坦克|L3_35")) },
				{ FName(TEXT("Mass.Japan.Armor.Tank.Type95HaGo")), FName(TEXT("轻型坦克|Type95HaGo")) },
				{ FName(TEXT("Mass.Poland.Armor.Tank.7TP")), FName(TEXT("轻型坦克|7TP")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.IS2Model1944")), FName(TEXT("改进重型坦克|IS2Model1944")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.KV1")), FName(TEXT("早期重型坦克|KV1")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.KV2Model1940")), FName(TEXT("早期重型坦克|KV2Model1940")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T26Model1931")), FName(TEXT("轻型坦克|T26")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T26Model1933")), FName(TEXT("轻型坦克|T26")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T26Model1936")), FName(TEXT("轻型坦克|T26")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T26Model1938")), FName(TEXT("轻型坦克|T26")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T26Model1939")), FName(TEXT("轻型坦克|T26")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T34_76Model1941")), FName(TEXT("改进中型坦克|T34_76")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T34_76Model1942")), FName(TEXT("改进中型坦克|T34_76")) },
				{ FName(TEXT("Mass.Soviet.Armor.Tank.T34_85Model1944")), FName(TEXT("先进中型坦克|T34_85")) },
				{ FName(TEXT("Mass.Sweden.Armor.Tank.LandsverkL60")), FName(TEXT("轻型坦克|LandsverkL60")) }
				};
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
		if (UnitProtocol)
		{
			const FName UnitClass = UnitProtocol->UnitTypeTag.IsValid()
				? UnitProtocol->UnitTypeTag.GetTagName()
				: NAME_None;
			if (UnitClass == FName(TEXT("RTS.UnitClass.Armor")))
			{
				Entry.TechnologyId = (Entry.ObjectPath.Contains(TEXT("/Army/Vehicle/"), ESearchCase::IgnoreCase)
					|| Entry.ObjectPath.Contains(TEXT("/VehicleFactory/"), ESearchCase::IgnoreCase))
					? FName(TEXT("RTS.Production.VehicleFactory"))
					: FName(TEXT("RTS.Production.TankFactory"));
			}
						else if (UnitClass == FName(TEXT("RTS.UnitClass.Artillery")))
						{
							Entry.TechnologyId = FName(TEXT("RTS.Production.VehicleFactory"));
						}
						else if (UnitClass == FName(TEXT("RTS.UnitClass.Infantry"))
							|| UnitClass == FName(TEXT("RTS.UnitClass.Officer")))
						{
							Entry.TechnologyId = FName(TEXT("RTS.Production.Barracks"));
						}
						else if (UnitClass == FName(TEXT("RTS.UnitClass.Air")))
						{
							Entry.TechnologyId = FName(TEXT("RTS.Production.Airfield"));
						}
						else if (UnitClass == FName(TEXT("RTS.UnitClass.Naval")))
						{
							Entry.TechnologyId = FName(TEXT("RTS.Production.Shipyard"));
						}
			FString GenericUnitName = UnitClass == FName(TEXT("RTS.UnitClass.Structure"))
				? Entry.DisplayName.ToString().TrimStartAndEnd()
				: UnitProtocol->Role.TrimStartAndEnd();
			GenericUnitName.ReplaceInline(TEXT("（属性待配置）"), TEXT(""));
			GenericUnitName.TrimStartAndEndInline();
			Entry.FamilyId = GenericUnitName.IsEmpty() ? UnitClass : FName(*GenericUnitName);
			const FName* TaxonomyFamily = GalleryTaxonomyByTypeKey.Find(FName(*UnitProtocol->TypeKey));
			if (TaxonomyFamily)
			{
				Entry.FamilyId = *TaxonomyFamily;
			}
			else if (Entry.FactionId == FName(TEXT("通用单位"))
				&& UnitProtocol->DisplayName.StartsWith(TEXT("通用_")))
			{
				FString GenericCategory = UnitProtocol->DisplayName.Mid(3);
				int32 SeparatorIndex = INDEX_NONE;
				if (GenericCategory.FindChar(TEXT('_'), SeparatorIndex))
				{
					GenericCategory = GenericCategory.Left(SeparatorIndex);
				}
				if (GenericCategory.FindChar(TEXT('·'), SeparatorIndex))
				{
					GenericCategory = GenericCategory.Left(SeparatorIndex);
				}
				if (!GenericCategory.IsEmpty())
				{
					Entry.FamilyId = FName(*GenericCategory);
				}
			}
			if (Entry.FactionId == FName(TEXT("通用单位"))
				&& !Entry.FamilyId.IsNone()
				&& UnitProtocol->DisplayName.TrimStartAndEnd().StartsWith(TEXT("通用_")))
			{
				FString GenericDisplayName = Entry.FamilyId.ToString();
				int32 FamilySeparator = INDEX_NONE;
				if (GenericDisplayName.FindChar(TEXT('|'), FamilySeparator))
				{
					GenericDisplayName = GenericDisplayName.Left(FamilySeparator);
				}
				if (!GenericDisplayName.IsEmpty())
				{
					Entry.DisplayName = FText::FromString(GenericDisplayName);
				}
			}
			const FString FamilyPath = Entry.FamilyId.ToString();
			FString FamilyName;
			FString ModelName;
			if (!FamilyPath.Split(TEXT("|"), &FamilyName, &ModelName))
			{
			FamilyName = FamilyPath;
			}
			if (FamilyName.Contains(TEXT("装甲侦察车")))
			{
				Entry.TechnologyId = FName(TEXT("RTS.Production.VehicleFactory"));
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "ReconVehicleLine", "装甲侦察车");
			}
			else if (FamilyName.Contains(TEXT("中型坦克")) || FamilyName.Contains(TEXT("轻型坦克"))
				|| FamilyName.Contains(TEXT("主战坦克")) || FamilyName.Contains(TEXT("机枪坦克")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "MediumTankLine", "中型坦克");
			}
			else if (FamilyName.Contains(TEXT("重型坦克")) || FamilyName.Contains(TEXT("超重型坦克"))
				|| FamilyName.Contains(TEXT("老式坦克")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "HeavyTankLine", "重型坦克");
			}
			else if (FamilyName.Contains(TEXT("坦克歼击车")) || FamilyName.Contains(TEXT("突击炮")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "TankDestroyerLine", "坦克歼击车");
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Armor"))
				&& Entry.TechnologyId == FName(TEXT("RTS.Production.VehicleFactory")))
			{
				if (FamilyName.Contains(TEXT("防空车")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "AntiAirVehicleLine", "防空车");
				}
				else if (FamilyName.Contains(TEXT("反坦克炮")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "AntiTankGunLine", "反坦克炮");
				}
				else if (FamilyName.Contains(TEXT("自行火炮")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "SelfPropelledArtilleryLine", "自行火炮");
				}
				else if (FamilyName.Contains(TEXT("火箭炮")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "RocketArtilleryLine", "火箭炮");
				}
				else if (FamilyName.Contains(TEXT("运兵车")) || FamilyName.Contains(TEXT("登陆车")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "TransportVehicleLine", "运输战车");
				}
				else
				{
					Entry.TechnologyName = FText::FromString(FamilyName);
				}
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Infantry")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "InfantryLine", "步兵");
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Officer")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "OfficerLine", "指挥与工程");
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Artillery")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "ArtilleryLine", "火炮");
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Armor")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "MediumTankLine", "中型坦克");
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Air")))
			{
				if (FamilyName.Contains(TEXT("战斗机")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "FighterLine", "战斗机");
				}
				else if (FamilyName.Contains(TEXT("轰炸机")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "BomberLine", "轰炸机");
				}
				else if (FamilyName.Contains(TEXT("强击机")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "GroundAttackLine", "强击机");
				}
				else if (FamilyName.Contains(TEXT("运输机")))
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "TransportAircraftLine", "运输机");
				}
				else
				{
					Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "AirLine", "航空");
				}
			}
			else if (UnitClass == FName(TEXT("RTS.UnitClass.Naval")))
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "NavalLine", "海军");
			}
			else
			{
				Entry.TechnologyName = NSLOCTEXT("MassBattleUnitGallery", "OtherLine", "其他");
			}
		}
		if (Entry.ObjectPath.Contains(TEXT("/Army/Infantry/ToonWW2/"), ESearchCase::IgnoreCase))
		{
			const FString AssetName = Asset.AssetName.ToString();
			FString GenericName;
			if (AssetName.Contains(TEXT("_Officer_")))
			{
				GenericName = TEXT("军官");
			}
			else if (AssetName.Contains(TEXT("_Rifleman_")))
			{
				GenericName = Entry.FactionId == FName(TEXT("美国单位")) ? TEXT("先进步枪")
					: Entry.FactionId == FName(TEXT("德国单位")) ? TEXT("改进步枪") : TEXT("早期步枪");
			}
			else if (AssetName.Contains(TEXT("_SubmachineGunner_")))
			{
				GenericName = TEXT("冲锋枪兵");
			}
			else if (AssetName.Contains(TEXT("_LightMachineGunner_")))
			{
				GenericName = TEXT("轻机枪兵");
			}
			else if (AssetName.Contains(TEXT("_AntiTank_")))
			{
				GenericName = TEXT("反坦克兵");
			}
			else if (AssetName.Contains(TEXT("_Flamethrower_")))
			{
				GenericName = TEXT("喷火兵");
			}
			else if (AssetName.Contains(TEXT("_Medic_")))
			{
				GenericName = TEXT("军医");
			}
			else if (AssetName.Contains(TEXT("_Scout_")))
			{
				GenericName = TEXT("侦察兵");
			}
			else if (AssetName.Contains(TEXT("_Raider_")))
			{
				GenericName = TEXT("突击兵");
			}
			if (!GenericName.IsEmpty())
			{
				FString ModelName = AssetName;
				int32 SeparatorIndex = INDEX_NONE;
				if (ModelName.FindChar(TEXT('_'), SeparatorIndex))
				{
					ModelName.RightChopInline(SeparatorIndex + 1);
				}
				if (ModelName.FindChar(TEXT('_'), SeparatorIndex))
				{
					ModelName.RightChopInline(SeparatorIndex + 1);
				}
				FString SkinName;
				if (ModelName.RemoveFromEnd(TEXT("_SkinA")))
				{
					SkinName = TEXT(" · A型");
				}
				else if (ModelName.RemoveFromEnd(TEXT("_SkinB")))
				{
					SkinName = TEXT(" · B型");
				}
				Entry.FamilyId = FName(*(GenericName + TEXT("|") + Entry.FactionId.ToString() + TEXT(".") + ModelName));
				Entry.DisplayName = FText::FromString(GenericName + TEXT("（") + ModelName + TEXT("）") + SkinName);
				Entry.TechnologyId = FName(TEXT("RTS.Production.Barracks"));
				Entry.TechnologyName = GenericName == TEXT("军官")
					? NSLOCTEXT("MassBattleUnitGallery", "OfficerLine", "指挥与工程")
					: NSLOCTEXT("MassBattleUnitGallery", "InfantryLine", "步兵");
			}
		}
		// Single source of truth for 4-level /Game/Unit/<Country>/<Building>/<Category>/<Unit>/Unit layout:
		// L1 = Country (skin), L2 = Production Building, L3 = Technology Line (category), L4 = Specific Unit (merged across countries).
		{
			TArray<FString> Segs;
			Asset.PackagePath.ToString().ParseIntoArray(Segs, TEXT("/"), true);
			// Expected: ["Game", "Unit", L1_Country, L2_Building, L3_Category, L4_Unit]
			if (Segs.Num() >= 6 && Segs[0].Equals(TEXT("Game"), ESearchCase::IgnoreCase) && Segs[1].Equals(TEXT("Unit"), ESearchCase::IgnoreCase))
			{
				const FString& L2 = Segs[3];
				const FString& L3 = Segs[4];
				const FString& L4 = Segs[5];

				const bool bIsKnownBuilding =
					L2.Equals(TEXT("Barracks"), ESearchCase::IgnoreCase)
					|| L2.Equals(TEXT("TankFactory"), ESearchCase::IgnoreCase)
					|| L2.Equals(TEXT("VehicleFactory"), ESearchCase::IgnoreCase)
					|| L2.Equals(TEXT("Airfield"), ESearchCase::IgnoreCase)
					|| L2.Equals(TEXT("Shipyard"), ESearchCase::IgnoreCase);

				if (bIsKnownBuilding)
				{
					// L2 -> Production Building (keep Tank/TD/AssaultGun in TankFactory even if source folder said VehicleFactory)
					if (L2.Equals(TEXT("Barracks"), ESearchCase::IgnoreCase))
					{
						Entry.TechnologyId = FName(TEXT("RTS.Production.Barracks"));
					}
					else if (L2.Equals(TEXT("Airfield"), ESearchCase::IgnoreCase))
					{
						Entry.TechnologyId = FName(TEXT("RTS.Production.Airfield"));
					}
					else if (L2.Equals(TEXT("Shipyard"), ESearchCase::IgnoreCase))
					{
						Entry.TechnologyId = FName(TEXT("RTS.Production.Shipyard"));
					}
					else if (L3.Equals(TEXT("MediumTank"), ESearchCase::IgnoreCase)
						|| L3.Equals(TEXT("HeavyTank"), ESearchCase::IgnoreCase)
						|| L3.Equals(TEXT("LightTank"), ESearchCase::IgnoreCase)
						|| L3.Equals(TEXT("MainBattleTank"), ESearchCase::IgnoreCase)
						|| L3.Equals(TEXT("TankDestroyer"), ESearchCase::IgnoreCase)
						|| L3.Equals(TEXT("AssaultGun"), ESearchCase::IgnoreCase)
						|| L2.Equals(TEXT("TankFactory"), ESearchCase::IgnoreCase))
					{
						Entry.TechnologyId = FName(TEXT("RTS.Production.TankFactory"));
					}
					else
					{
						Entry.TechnologyId = FName(TEXT("RTS.Production.VehicleFactory"));
					}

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
					FString FamilyLabel;
					bool bMappedFamily = false;
					if (const FString* Exact = L4ToFamily.Find(L4))
					{
						FamilyLabel = *Exact;
						bMappedFamily = true;
					}
					else if (L3.Equals(TEXT("Infantry"), ESearchCase::IgnoreCase))
					{
						FamilyLabel = L4.Contains(TEXT("Zhongzheng"), ESearchCase::IgnoreCase) ? TEXT("改进步枪") : TEXT("早期步枪");
						bMappedFamily = true;
					}
					else if (L3.Equals(TEXT("MachineGunner"), ESearchCase::IgnoreCase))
					{
						FamilyLabel = TEXT("改进机枪兵");
						bMappedFamily = true;
					}
					else if (L3.Equals(TEXT("AntiTankInfantry"), ESearchCase::IgnoreCase))
					{
						FamilyLabel = TEXT("反坦克兵");
						bMappedFamily = true;
					}
					else if (L3.Equals(TEXT("SpecialInfantry"), ESearchCase::IgnoreCase))
					{
						FamilyLabel = L4.Contains(TEXT("Mortar"), ESearchCase::IgnoreCase) ? TEXT("迫击炮班") : TEXT("特种步兵");
						bMappedFamily = true;
					}
					else if (L3.Equals(TEXT("AntiTankGun"), ESearchCase::IgnoreCase))
					{
						FamilyLabel = TEXT("反坦克炮");
						bMappedFamily = true;
					}
					else
					{
						FamilyLabel = Entry.DisplayName.IsEmpty() ? L4 : Entry.DisplayName.ToString();
					}
					Entry.FamilyId = FName(*FamilyLabel);
					if (Entry.FactionId == FName(TEXT("通用单位")) && (bMappedFamily || Entry.DisplayName.IsEmpty()))
					{
						Entry.DisplayName = FText::FromString(FamilyLabel);
					}
				}
			}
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
