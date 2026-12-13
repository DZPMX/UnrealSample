#pragma once

#include "CoreMinimal.h"
#include "LocalWindMotorComponent.h"
#include "SkillWindMotorComponent.generated.h"

/**
 * The LocalWind motor a Skill Wind window raises for as long as the window plays. It keeps how long its window has
 * played, from which the window sets the motor's strength and radii each frame.
 */
UCLASS()
class USkillWindMotorComponent : public ULocalWindMotorComponent
{
	GENERATED_BODY()

public:
	/** Seconds the window has played, at the animation's rate scale; they keep counting while a montage loops inside the window. */
	float WindowSeconds = 0.0f;
};
