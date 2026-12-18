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
 * Over the window the motor's Start Radius can grow (Start Radius Growth), its strength, radius, axial length and shell
 * settings can each rise linearly from 0 over their own Ramp In time, and its strength can follow the charge of the owning
 * character's vortex burst (Strength Scale At No Charge).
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

	/** Socket or bone of the mesh the motor attaches to; None attaches it at the mesh's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|挂点", meta = (DisplayName = "挂点骨骼"))
	FName SocketName;

	/** Motor location relative to Socket Name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|挂点", meta = (DisplayName = "位置偏移", Units = "cm"))
	FVector LocationOffset = FVector::ZeroVector;

	/** Motor rotation relative to Socket Name. Vortex, Sphere Shell and Cylinder Shell turn about the motor's local +Z axis; Directional, Moving Capsule and cylinder motors use its local +X axis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|挂点", meta = (DisplayName = "旋转偏移"))
	FRotator RotationOffset = FRotator::ZeroRotator;

	/** Kind of motor, as on the LocalWind Motor component. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|风源", meta = (DisplayName = "风源类型"))
	ELocalWindMotorType MotorType = ELocalWindMotorType::Omni;

	/** Velocity injection multiplier, not a target wind speed. Moving and Moving Capsule add 1 cm/s per cm traveled; Sphere Shell and Cylinder Shell scale their whole
	 * velocity (1 = as configured); the other types add 100 cm/s per second while the window lasts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|风源", meta = (DisplayName = "强度"))
	float Strength = 0.0f;

	/** Axial, radial or rotational flow. Cylinder Projected adjusts these directions using the two end cross-sections. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|风源", meta = (DisplayName = "流向模式",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected", EditConditionHides))
	ELocalWindCylinderMode CylinderMode = ELocalWindCylinderMode::Axial;

	/** Influence radius around the motor for Directional, Omni and Vortex, around the movement segment for Moving, or around the swept axis segment for Moving Capsule;
	 * the sphere's radius for Sphere Shell. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|形状", meta = (DisplayName = "半径", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::Directional || MotorType == ELocalWindMotorType::Omni || MotorType == ELocalWindMotorType::Vortex || MotorType == ELocalWindMotorType::Moving || MotorType == ELocalWindMotorType::MovingCapsule || MotorType == ELocalWindMotorType::SphereShell", EditConditionHides))
	float RadiusCm = 100.0f;

	/** Length along the motor's local X axis, centred on the motor; for Moving Capsule it bounds the capsule's axis segment. For Cylinder Shell, the height along local +Z. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|形状", meta = (DisplayName = "轴向长度", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::MovingCapsule || MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float CylinderLengthCm = 200.0f;

	/** Cross-section radius at the local -X end, or at the local -Z end (bottom) for Cylinder Shell. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|形状", meta = (DisplayName = "起始半径", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float StartRadiusCm = 100.0f;

	/** Signed radius difference from the local -X end to the local +X end (local -Z to +Z for Cylinder Shell, which then forms a cone). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|形状", meta = (DisplayName = "末端半径增量", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float EndRadiusDeltaCm = 0.0f;

	/** How far outside the surface particles are still drawn onto it, as on the LocalWind Motor component. Inside every particle is pushed out to it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "捕获距离", Units = "cm", ClampMin = "0",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellCaptureDistanceCm = 100.0f;

	/** Time for a particle that takes the wind velocity to close about 63% of its distance to the surface; values below 0.02 s are clamped. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "收敛时间", Units = "s", ClampMin = "0.02",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellConvergenceSeconds = 0.3f;

	/** Speed around the motor's local +Z axis on the surface (a sphere's equator); negative values reverse it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "旋转速度", Units = "cm/s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellSwirlSpeed = 100.0f;

	/** Pull along the surface toward the equator plane, as a fraction of the pull onto the surface: 0 leaves particles at their height. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "赤道吸引", ClampMin = "0",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellEquatorPull = 0.0f;

	/** Height of the equator plane along the motor's local +Z axis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "赤道偏移", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellEquatorOffsetCm = 0.0f;

	/** Flow along the motor's local +Z axis over the Cylinder Shell; with Swirl Speed, particles spiral along the surface. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|吸附面", meta = (DisplayName = "轴向速度", Units = "cm/s",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float ShellAxialSpeed = 0.0f;

	/** Seconds over which the motor's strength rises at a constant rate from 0 to its full value once the window begins; 0 starts it at full strength. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "强度渐入", ClampMin = "0", Units = "s"))
	float StrengthRampInSeconds = 0.0f;

	/** Seconds over which the motor's radius grows linearly from 0 to its full value once the window begins; 0 starts it at full radius. It scales Motor Radius and, for cylinders, the whole cross-section: Start Radius with the Start Radius Growth so far, and End Radius Offset From Start. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "半径渐入", ClampMin = "0", Units = "s"))
	float RadiusRampInSeconds = 0.0f;

	/** How far the motor's Start Radius grows over the window: linearly, from Start Radius as the window begins to Start Radius plus this as it ends. 0 keeps it constant. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "起始半径增长", ClampMin = "0", Units = "cm",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float StartRadiusGrowthCm = 0.0f;

	/** Seconds over which Axial Length grows linearly from 0 to its full value once the window begins, about the motor's position; 0 starts it at full length. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "长度渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::MovingCapsule || MotorType == ELocalWindMotorType::CylinderUnprojected || MotorType == ELocalWindMotorType::CylinderProjected || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float LengthRampInSeconds = 0.0f;

	/** Seconds over which Capture Distance grows linearly from 0 to its full value once the window begins. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "捕获距离渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float CaptureRampInSeconds = 0.0f;

	/** Seconds over which the pull onto the surface rises linearly from 0 to the pull Convergence Time gives, once the window begins; the pull toward the
	 * equator, a share of it, rises with it. Particles first move with the swirl, then gather onto the surface. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "吸附力渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float PullRampInSeconds = 0.0f;

	/** Seconds over which Swirl Speed rises linearly from 0 to its full value once the window begins. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "旋转速度渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float SwirlRampInSeconds = 0.0f;

	/** Seconds over which Equator Pull rises linearly from 0 to its full value once the window begins: particles spread over the surface gather to the ring. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "赤道吸引渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float EquatorPullRampInSeconds = 0.0f;

	/** Seconds over which Equator Offset moves linearly from 0 to its full value once the window begins: the ring moves from the motor's height to the offset. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "赤道偏移渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::SphereShell || MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float EquatorOffsetRampInSeconds = 0.0f;

	/** Seconds over which Axial Speed rises linearly from 0 to its full value once the window begins. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|渐变", meta = (DisplayName = "轴向速度渐入", ClampMin = "0", Units = "s",
		EditCondition = "MotorType == ELocalWindMotorType::CylinderShell", EditConditionHides))
	float AxialSpeedRampInSeconds = 0.0f;

	/** Scales Strength by the charge the owning character's vortex burst was started with: this share of Strength at no charge, all of it at full charge. 1 leaves Strength as set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "技能风|蓄力", meta = (DisplayName = "无蓄力强度比例", ClampMin = "0", ClampMax = "1"))
	float NoChargeStrengthScale = 1.0f;

#if WITH_EDITORONLY_DATA
	/** Draws this window's motor range in animation editor viewports; off by default. It does not affect the motor at run time. */
	UPROPERTY(EditAnywhere, Category = "技能风|调试", meta = (DisplayName = "显示调试范围"))
	bool bShowDebugRange = false;
#endif

private:
	/** Tag on the motor this window adds to a mesh. The notify object is shared by every actor playing the animation, so the tag tells this window's motor apart from other windows' motors. */
	FName GetMotorTag() const;

	/** The motor this window added to MeshComp, if it is there. */
	TObjectPtr<USkillWindMotorComponent> FindMotor(const USkeletalMeshComponent& MeshComp) const;

	/** Sets Motor's ramped and growing settings for the time its window has played on Owner, in a window lasting WindowDurationSeconds. */
	void ApplyWindowTime(USkillWindMotorComponent& Motor, const AActor& Owner, float WindowDurationSeconds) const;

	/** Share of Strength the motor raised on Owner gets: from Strength Scale At No Charge to 1 with Owner's vortex burst charge. */
	float GetChargeStrengthScale(const AActor& Owner) const;
};
