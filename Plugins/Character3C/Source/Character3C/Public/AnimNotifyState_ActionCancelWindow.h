#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_ActionCancelWindow.generated.h"

/**
 * Marks the recovery of a sword-and-shield light attack. Inside the window the character may start
 * the next light attack, the whirlwind or the dodge; buffered light attack input runs when it begins.
 */
UCLASS(meta = (DisplayName = "Action Cancel Window"))
class CHARACTER3C_API UAnimNotifyState_ActionCancelWindow : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
};
