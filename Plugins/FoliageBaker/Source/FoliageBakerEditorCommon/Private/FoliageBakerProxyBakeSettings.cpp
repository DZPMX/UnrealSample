#include "FoliageBakerProxyBakeSettings.h"

#include "FoliageBakerFeatureTool.h"

void UFoliageBakerProxyBakeSettings::PostEditUndo()
{
	Super::PostEditUndo();
	FFoliageBakerFeatureTool::SaveSettings(*this);
}
