#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "LocalWindMotorComponent.h"
#include "AnimNotifyState_SkillWind.generated.h"

class USkillWindMotorComponent;

/**
 * Raises the action's own wind for the window: when the window begins it adds a LocalWind motor configured here to the
 * owning actor, attached to the mesh at Socket Name, and it removes that motor when the window ends, including when the
 * animation stops early. Each actor playing the animation gets its own motor.
 * Over the window the motor's Start Radius can grow (Start Radius Growth), its strength and its radius can rise from 0
 * (Strength Ramp In, Radius Ramp In), and its strength can follow the charge of the owning character's vortex burst
 * (Strength Scale At No Charge).
 * The figure's wind is configured on its animations only: each animation sequence carries the motion wind of the body
 * and the sword, and each skill montage carries its skill's wind. The thrown shield, which flies apart from them,
 * keeps its own wind on its Blueprint.
 * With 显示调试范围 checked, animation editor viewports draw the window's motor range at all times, as the motor's own
 * 显示调试范围 does, at Socket Name on the previewed pose, at full radius and at the window's starting Start Radius; several windows can be
 * checked at once. The viewport's Show > Animation > Show Notification hides every notify's drawing.
 */
UCLASS(meta = (DisplayName = "Skill Wind"))
class CHARACTER3C_API UAnimNotifyState_SkillWind : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
#if WITH_EDITOR
	virtual void DrawInEditor(FPrimitiveDrawInterface* PDI, USkeletalMeshComponent* MeshComp, const UAnimSequenceBase* Animation, const FAnimNotifyEvent& NotifyEvent) const override;
#endif

#if WITH_EDITORONLY_DATA
	/** Draws this window's motor range in animation editor viewports; off by default. It does not affect the motor at run time. */
	UPROPERTY(EditAnywhere, Category = "Skill Wind", meta = (DisplayName = "显示调试范围"))
	bool bShowDebugRange = false;
#endif

	/** Socket or bone of the mesh the motor attaches to; None attaches it at the mesh's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind")
	FName SocketName;

	/** Motor location relative to Socket Name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind", meta = (Units = "cm"))
	FVector LocationOffset = FVector::ZeroVector;

	/** Motor rotation relative to Socket Name. Vortex turns about the motor's local +Z axis; Directional, Moving Capsule and cylinder motors use its local +X axis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind")
	FRotator RotationOffset = FRotator::ZeroRotator;

	/** How far the motor's Start Radius grows over the window: linearly, from Start Radius as the window begins to Start Radius plus this as it ends. 0 keeps it constant. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind", meta = (DisplayName = "Start Radius Growth", ClampMin = "0", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	float StartRadiusGrowthCm = 0.0f;

	/** Scales Strength by the charge the owning character's vortex burst was started with: this share of Strength at no charge, all of it at full charge. 1 leaves Strength as set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind", meta = (DisplayName = "Strength Scale At No Charge", ClampMin = "0", ClampMax = "1"))
	float NoChargeStrengthScale = 1.0f;

	/** Seconds over which the motor's strength rises at a constant rate from 0 to its full value once the window begins; 0 starts it at full strength. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind", meta = (DisplayName = "Strength Ramp In", ClampMin = "0", Units = "s"))
	float StrengthRampInSeconds = 0.0f;

	/** Seconds over which the motor's radius grows linearly from 0 to its full value once the window begins; 0 starts it at full radius. It scales Motor Radius and, for cylinders, the whole cross-section: Start Radius with the Start Radius Growth so far, and End Radius Offset From Start. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skill Wind", meta = (DisplayName = "Radius Ramp In", ClampMin = "0", Units = "s"))
	float RadiusRampInSeconds = 0.0f;

	/** Kind of motor, as on the LocalWind Motor component. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Motor Type"))
	ELocalWindMotorType MotorType = ELocalWindMotorType::Omni;

	/** Velocity injection multiplier, not a target wind speed. Moving and Moving Capsule add 1 cm/s per cm traveled; the other types add 100 cm/s per second while the window lasts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Strength"))
	float Strength = 0.0f;

	/** Influence radius around the motor for Directional, Omni and Vortex, around the movement segment for Moving, or around the swept axis segment for Moving Capsule. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Motor Radius", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::Directional || MotorType == ELocalWindMotorType::Omni || MotorType == ELocalWindMotorType::Vortex || MotorType == ELocalWindMotorType::Moving || MotorType == ELocalWindMotorType::MovingCapsule", EditConditionHides))
	float RadiusCm = 100.0f;

	/** Length along the motor's local X axis, centred on the motor; for Moving Capsule it bounds the capsule's axis segment. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Axial Length", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::MovingCapsule || MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	float CylinderLengthCm = 200.0f;

	/** Cross-section radius at the local -X end. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Start Radius", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	float StartRadiusCm = 100.0f;

	/** Signed radius difference from the local -X end to the local +X end. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "End Radius Offset From Start", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	float EndRadiusDeltaCm = 0.0f;

	/** Axial, radial or rotational flow. Cylinder Projected adjusts these directions using the two end cross-sections. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Local Wind", meta = (DisplayName = "Flow Mode",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	ELocalWindCylinderMode CylinderMode = ELocalWindCylinderMode::Axial;

private:
	/** Tag on the motor this window adds to a mesh. The notify object is shared by every actor playing the animation, so the tag tells this window's motor apart from other windows' motors. */
	FName GetMotorTag() const;

	/** The motor this window added to MeshComp, if it is there. */
	TObjectPtr<USkillWindMotorComponent> FindMotor(const USkeletalMeshComponent& MeshComp) const;

	/** Sets Motor's strength and radii for the time its window has played on Owner, in a window lasting WindowDurationSeconds. */
	void ApplyWindowTime(USkillWindMotorComponent& Motor, const AActor& Owner, float WindowDurationSeconds) const;

	/** Share of Strength the motor raised on Owner gets: from Strength Scale At No Charge to 1 with Owner's vortex burst charge. */
	float GetChargeStrengthScale(const AActor& Owner) const;
};
