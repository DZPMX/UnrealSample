#pragma once

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class UFoliageBakerBillboardCloudsSettings;
class UFoliageBakerSourceMeshQueue;
struct FFoliageBakerProxyFeature;

class FOLIAGEBAKERBILLBOARDCLOUDS_API FFoliageBakerBillboardCloudsModule final : public IModuleInterface
{
public:
	virtual void ShutdownModule() override;

	// Describes the BillboardClouds feature: the settings object its panel
	// edits and how it bakes. MeshQueue is the Static Mesh queue shared by
	// every Proxy Bake feature page.
	FFoliageBakerProxyFeature MakeFeature(
		const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue);

private:
	void EnsureToolSettings();

	TStrongObjectPtr<UFoliageBakerBillboardCloudsSettings> ToolSettings;
};
