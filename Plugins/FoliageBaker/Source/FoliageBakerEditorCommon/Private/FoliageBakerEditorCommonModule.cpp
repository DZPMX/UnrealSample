#include "FoliageBakerFeatureTool.h"
#include "Modules/ModuleManager.h"

class FFoliageBakerEditorCommonModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FFoliageBakerFeatureTool::RegisterResultLog();
	}

	virtual void ShutdownModule() override
	{
		FFoliageBakerFeatureTool::UnregisterResultLog();
	}
};

IMPLEMENT_MODULE(FFoliageBakerEditorCommonModule, FoliageBakerEditorCommon)
