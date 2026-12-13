#include "AnimNotify_VortexPlant.h"

#include "Components/SkeletalMeshComponent.h"
#include "SwordShieldCharacter.h"

void UAnimNotify_VortexPlant::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::Notify(MeshComp, Animation, EventReference);

	const TObjectPtr<ASwordShieldCharacter> Character = MeshComp ? Cast<ASwordShieldCharacter>(MeshComp->GetOwner()) : nullptr;
	if (Character && Animation)
	{
		Character->OnVortexPlantNotify(*Animation);
	}
}
