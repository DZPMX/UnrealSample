#pragma once

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class UFoliageBakerImpostorSettings;
class UFoliageBakerSourceMeshQueue;
struct FFoliageBakerProxyFeature;

class FOLIAGEBAKERIMPOSTOR_API FFoliageBakerImpostorModule final : public IModuleInterface
{
public:
	virtual void ShutdownModule() override;

	// Describes the Impostor feature: the settings object its panel edits and
	// how it bakes. MeshQueue is the Static Mesh queue shared by every Proxy
	// Bake feature page.
	FFoliageBakerProxyFeature MakeFeature(
		const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue);

private:
	void EnsureToolSettings();

	TStrongObjectPtr<UFoliageBakerImpostorSettings> ToolSettings;
};
