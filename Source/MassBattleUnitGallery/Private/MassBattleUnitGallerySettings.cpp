#include "MassBattleUnitGallerySettings.h"

UMassBattleUnitGallerySettings::UMassBattleUnitGallerySettings()
{
	UnitSearchRoots = {
		TEXT("/Game"),
		TEXT("/MassBattle")
	};
	DefaultPrimaryUnit = TSoftObjectPtr<UMassBattleAgentConfigDataAsset>(FSoftObjectPath(
		TEXT("/Game/Unit/Actor/Army/Soldier/Japan/MCPGenerated/Gen_JapanInfantry_Type99/AgentConfig_JapanInfantry_Type99.AgentConfig_JapanInfantry_Type99")));
	GallerySandbagUnit = TSoftObjectPtr<UMassBattleAgentConfigDataAsset>(FSoftObjectPath(
		TEXT("/MassBattleUnitGallery/Units/AgentConfig_GalleryInvisibleSandbag.AgentConfig_GalleryInvisibleSandbag")));
	GalleryWidgetClass = TSoftClassPtr<UMassBattleUnitGalleryWidget>(FSoftObjectPath(
		TEXT("/MassBattleUnitGallery/UI/WBP_MassBattleUnitGallery_Adaptive.WBP_MassBattleUnitGallery_Adaptive_C")));
	BatchFxRendererClasses = {
		TSoftClassPtr<AActor>(FSoftObjectPath(
			TEXT("/Game/Unit/Shared/FX/Infantry/InstantAttack/BP_FxRenderer_InfantryInstantFlash_Batch.BP_FxRenderer_InfantryInstantFlash_Batch_C"))),
		TSoftClassPtr<AActor>(FSoftObjectPath(
			TEXT("/Game/Unit/Shared/FX/Infantry/InstantAttack/BP_FxRenderer_InfantryAimTracer_Batch.BP_FxRenderer_InfantryAimTracer_Batch_C")))
	};
}
