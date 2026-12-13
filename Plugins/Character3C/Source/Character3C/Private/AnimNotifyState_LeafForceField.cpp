#include "AnimNotifyState_LeafForceField.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "LeafForceFieldSubsystem.h"
#include "NiagaraSystem.h"

void UAnimNotifyState_LeafForceField::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	const TObjectPtr<ULeafForceFieldSubsystem> LeafForceFields = FindLeafForceFields(MeshComp);
	if (LeafForceFields && LeafSystem)
	{
		FLeafForceField Field;
		Field.Centre = GetFieldCentre(*MeshComp);
		// With Radius Ramp In the field starts with no radius; NotifyTick grows it.
		Field.RadiusCm = RadiusRampInSeconds > 0.0f ? 0.0f : ForceFieldRadiusCm;
		Field.Noise = NoiseForceField;
		LeafForceFields->BeginWindow(ULeafForceFieldSubsystem::FWindowId(MeshComp, this), *LeafSystem, Field);
	}
}

void UAnimNotifyState_LeafForceField::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	const TObjectPtr<ULeafForceFieldSubsystem> LeafForceFields = FindLeafForceFields(MeshComp);
	const ULeafForceFieldSubsystem::FWindowId Window(MeshComp, this);
	const FLeafForceField* CurrentField = LeafForceFields ? LeafForceFields->FindWindowField(Window) : nullptr;
	if (!CurrentField)
	{
		return;
	}

	// The field's centre follows the mesh every frame. Its radius grows by the frame at the animation's rate scale, the
	// way Skill Wind's Strength Ramp In does; the radius the window last wrote keeps the progress, so it keeps growing
	// while a montage loops inside the window.
	FLeafForceField Field;
	Field.Centre = GetFieldCentre(*MeshComp);
	Field.RadiusCm = ForceFieldRadiusCm;
	if (RadiusRampInSeconds > 0.0f)
	{
		const float WindowDeltaSeconds = FrameDeltaTime * (Animation ? FMath::Abs(Animation->RateScale) : 1.0f);
		Field.RadiusCm = FMath::FInterpConstantTo(CurrentField->RadiusCm, ForceFieldRadiusCm, WindowDeltaSeconds, ForceFieldRadiusCm / RadiusRampInSeconds);
	}
	Field.Noise = NoiseForceField;
	LeafForceFields->UpdateWindow(Window, Field);
}

void UAnimNotifyState_LeafForceField::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (const TObjectPtr<ULeafForceFieldSubsystem> LeafForceFields = FindLeafForceFields(MeshComp))
	{
		LeafForceFields->EndWindow(ULeafForceFieldSubsystem::FWindowId(MeshComp, this));
	}
}

ULeafForceFieldSubsystem* UAnimNotifyState_LeafForceField::FindLeafForceFields(const USkeletalMeshComponent* MeshComp)
{
	const TObjectPtr<UWorld> World = MeshComp ? MeshComp->GetWorld() : nullptr;
	return World ? World->GetSubsystem<ULeafForceFieldSubsystem>() : nullptr;
}

FVector UAnimNotifyState_LeafForceField::GetFieldCentre(const USkeletalMeshComponent& MeshComp) const
{
	return MeshComp.GetSocketTransform(SocketName).TransformPosition(LocationOffset);
}
