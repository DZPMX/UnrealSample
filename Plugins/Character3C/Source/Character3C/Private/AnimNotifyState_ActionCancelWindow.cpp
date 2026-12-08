#include "AnimNotifyState_ActionCancelWindow.h"

#include "Components/SkeletalMeshComponent.h"
#include "SwordShieldCharacter.h"

void UAnimNotifyState_ActionCancelWindow::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	const TObjectPtr<ASwordShieldCharacter> Character = MeshComp ? Cast<ASwordShieldCharacter>(MeshComp->GetOwner()) : nullptr;
	if (Character && Animation)
	{
		Character->OnCancelWindowBegin(*Animation);
	}
}

void UAnimNotifyState_ActionCancelWindow::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	const TObjectPtr<ASwordShieldCharacter> Character = MeshComp ? Cast<ASwordShieldCharacter>(MeshComp->GetOwner()) : nullptr;
	if (Character && Animation)
	{
		Character->OnCancelWindowEnd(*Animation);
	}
}
