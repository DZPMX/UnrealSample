#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "AnimNotify_VortexPlant.generated.h"

/** Marks the frame of the sword-and-shield vortex montage where the sword is planted in the ground and the vortex starts gathering. */
UCLASS(meta = (DisplayName = "Vortex Plant"))
class CHARACTER3C_API UAnimNotify_VortexPlant : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
