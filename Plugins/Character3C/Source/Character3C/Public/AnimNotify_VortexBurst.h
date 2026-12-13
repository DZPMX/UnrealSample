#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "AnimNotify_VortexBurst.generated.h"

/** Marks the frame of the sword-and-shield vortex montage where the vortex bursts. */
UCLASS(meta = (DisplayName = "Vortex Burst"))
class CHARACTER3C_API UAnimNotify_VortexBurst : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
