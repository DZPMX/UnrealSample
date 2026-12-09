#include "FoliageBakerCardsSettings.h"

#include "Materials/MaterialInstanceConstant.h"
#include "UObject/SoftObjectPath.h"

namespace
{
	const FSoftObjectPath BillboardParentPath(
		TEXT("/FoliageBaker/Materials/MR_Foliage_SingleBillboard.MR_Foliage_SingleBillboard"));
}

UFoliageBakerBillboardSettings::UFoliageBakerBillboardSettings()
{
	Mode = EFoliageBakerCardMode::Billboard;
	MaterialInstanceTemplate =
		TSoftObjectPtr<UMaterialInstanceConstant>(BillboardParentPath);
}

UFoliageBakerCrossCardsSettings::UFoliageBakerCrossCardsSettings()
{
	Mode = EFoliageBakerCardMode::CrossCards;
}

UFoliageBakerMultiBillboardSettings::UFoliageBakerMultiBillboardSettings()
{
	Mode = EFoliageBakerCardMode::MultiBillboard;
	MaterialInstanceTemplate =
		TSoftObjectPtr<UMaterialInstanceConstant>(BillboardParentPath);
}
