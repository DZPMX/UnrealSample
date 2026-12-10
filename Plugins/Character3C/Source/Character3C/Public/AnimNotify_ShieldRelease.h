#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "AnimNotify_ShieldRelease.generated.h"

/** Marks the frame of the sword-and-shield throw montage where the shield leaves the hand. */
UCLASS(meta = (DisplayName = "Shield Release"))
class CHARACTER3C_API UAnimNotify_ShieldRelease : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
