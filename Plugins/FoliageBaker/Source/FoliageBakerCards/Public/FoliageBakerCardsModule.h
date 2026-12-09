#pragma once

#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

class UFoliageBakerCardsSettings;
class UFoliageBakerSourceMeshQueue;
enum class EFoliageBakerCardMode : uint8;
struct FFoliageBakerProxyFeature;

class FOLIAGEBAKERCARDS_API FFoliageBakerCardsModule final : public IModuleInterface
{
public:
	virtual void ShutdownModule() override;

	// Describes one Cards feature (Billboard, Cross Cards or MultiBillboard):
	// the settings object its panel edits and how it bakes. MeshQueue is the
	// Static Mesh queue shared by every Proxy Bake feature page.
	FFoliageBakerProxyFeature MakeFeature(
		EFoliageBakerCardMode Mode,
		const TStrongObjectPtr<UFoliageBakerSourceMeshQueue>& MeshQueue);

private:
	void EnsureToolSettings(EFoliageBakerCardMode Mode);
	const TStrongObjectPtr<UFoliageBakerCardsSettings>& GetToolSettings(
		EFoliageBakerCardMode Mode) const;

	TStrongObjectPtr<UFoliageBakerCardsSettings> BillboardSettings;
	TStrongObjectPtr<UFoliageBakerCardsSettings> CrossCardsSettings;
	TStrongObjectPtr<UFoliageBakerCardsSettings> MultiBillboardSettings;
};
