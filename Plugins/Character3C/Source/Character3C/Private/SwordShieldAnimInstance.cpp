#include "SwordShieldAnimInstance.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

USwordShieldAnimInstance::USwordShieldAnimInstance()
{
	RootMotionMode = ERootMotionMode::IgnoreRootMotion;
}

void USwordShieldAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const TObjectPtr<const ACharacter> Character = Cast<ACharacter>(TryGetPawnOwner());
	if (!Character)
	{
		return;
	}

	GroundSpeed = Character->GetVelocity().Size2D();
	bIsInAir = Character->GetCharacterMovement()->IsFalling();
}
