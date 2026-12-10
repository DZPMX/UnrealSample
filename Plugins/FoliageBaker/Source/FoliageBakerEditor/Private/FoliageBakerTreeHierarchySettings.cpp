#include "FoliageBakerTreeHierarchySettings.h"

#include "FoliageBakerFeatureTool.h"

void UFoliageBakerTreeHierarchySettings::PostEditUndo()
{
	Super::PostEditUndo();
	FFoliageBakerFeatureTool::SaveSettings(*this);
}
