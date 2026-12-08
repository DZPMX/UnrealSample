#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SwordShieldAnimInstance.generated.h"

/**
 * Animation instance base for the sword-and-shield character.
 *
 * Exposes the locomotion state read by the animation blueprint's state machine. Root motion is
 * extracted from animations but not applied: dodge sequences keep their root bone in place and
 * the character moves through a root motion source instead.
 */
UCLASS()
class CHARACTER3C_API USwordShieldAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	USwordShieldAnimInstance();

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** Horizontal speed of the owning character. */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion", meta = (Units = "cm/s"))
	float GroundSpeed = 0.0f;

	/** True while the owning character's movement is falling, including jumps. */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsInAir = false;
};
