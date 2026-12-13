#include "AnimNotify_VortexBurst.h"

#include "Components/SkeletalMeshComponent.h"
#include "SwordShieldCharacter.h"

void UAnimNotify_VortexBurst::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	const TObjectPtr<ASwordShieldCharacter> Character = MeshComp ? Cast<ASwordShieldCharacter>(MeshComp->GetOwner()) : nullptr;
	if (Character && Animation)
	{
		Character->OnVortexBurstNotify(*Animation);
	}
}
