#include "SwordShieldAnimInstance.h"

#include "GameFramework/CharacterMovementComponent.h"
#include "KismetAnimationLibrary.h"
#include "SwordShieldCharacter.h"

USwordShieldAnimInstance::USwordShieldAnimInstance()
{
	RootMotionMode = ERootMotionMode::IgnoreRootMotion;
}

void USwordShieldAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	const TObjectPtr<const ASwordShieldCharacter> Character = Cast<ASwordShieldCharacter>(TryGetPawnOwner());
	if (!Character)
	{
		return;
	}

	GroundSpeed = Character->GetVelocity().Size2D();
	bIsInAir = Character->GetCharacterMovement()->IsFalling();
	MoveDirection = Character->IsStrafing() ? UKismetAnimationLibrary::CalculateDirection(Character->GetVelocity(), Character->GetActorRotation()) : 0.0f;
}
