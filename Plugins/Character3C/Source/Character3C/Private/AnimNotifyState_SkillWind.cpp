#include "AnimNotifyState_SkillWind.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "SkillWindMotorComponent.h"
#include "SwordShieldCharacter.h"

void UAnimNotifyState_SkillWind::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	const TObjectPtr<AActor> Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (Owner)
	{
		// Transient: the motor lasts for the window only and is never saved with the actor.
		const TObjectPtr<USkillWindMotorComponent> Motor = NewObject<USkillWindMotorComponent>(Owner, NAME_None, RF_Transient);
		Motor->MotorType = MotorType;
		Motor->CylinderMode = CylinderMode;
		// The other settings as the window begins; with a ramp they start from 0 and NotifyTick raises them.
		ApplyWindowTime(*Motor, *Owner, TotalDuration);
		Motor->ComponentTags.Add(GetMotorTag());
		Motor->SetupAttachment(MeshComp, SocketName);
		Motor->SetRelativeLocation_Direct(LocationOffset);
		Motor->SetRelativeRotation_Direct(RotationOffset);
		Motor->RegisterComponent();
	}
}

void UAnimNotifyState_SkillWind::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	// Without ramps or growth the motor keeps the settings NotifyBegin gave it.
	const bool bChangesOverWindow = StrengthRampInSeconds > 0.0f || RadiusRampInSeconds > 0.0f || StartRadiusGrowthCm > 0.0f
		|| LengthRampInSeconds > 0.0f || CaptureRampInSeconds > 0.0f || PullRampInSeconds > 0.0f || SwirlRampInSeconds > 0.0f
		|| EquatorPullRampInSeconds > 0.0f || EquatorOffsetRampInSeconds > 0.0f || AxialSpeedRampInSeconds > 0.0f;
	const TObjectPtr<USkillWindMotorComponent> Motor = MeshComp && bChangesOverWindow ? FindMotor(*MeshComp) : nullptr;
	const TObjectPtr<AActor> Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!Motor || !Owner)
	{
		return;
	}

	// Each frame the window plays advances its time by the frame at the animation's rate scale, the way the engine's
	// timed Niagara notifies advance their progress; the motor keeps the time, which keeps advancing while a montage
	// loops inside the window.
	Motor->WindowSeconds += FrameDeltaTime * (Animation ? FMath::Abs(Animation->RateScale) : 1.0f);
	const FAnimNotifyEvent* Window = EventReference.GetNotify();
	ApplyWindowTime(*Motor, *Owner, Window ? Window->GetDuration() : 0.0f);
}

void UAnimNotifyState_SkillWind::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (MeshComp)
	{
		if (const TObjectPtr<ULocalWindMotorComponent> Motor = FindMotor(*MeshComp))
		{
			Motor->DestroyComponent();
		}
	}
}

#if WITH_EDITOR
void UAnimNotifyState_SkillWind::DrawInEditor(FPrimitiveDrawInterface* PDI, USkeletalMeshComponent* MeshComp, const UAnimSequenceBase* Animation, const FAnimNotifyEvent& NotifyEvent) const
{
	Super::DrawInEditor(PDI, MeshComp, Animation, NotifyEvent);

	if (PDI && MeshComp && bShowDebugRange)
	{
		// The world transform of the motor NotifyBegin attaches: the offsets under the mesh socket.
		FLocalWindMotorDebugRange Range;
		Range.WorldTransform = FTransform(RotationOffset, LocationOffset) * MeshComp->GetSocketTransform(SocketName);
		Range.MotorType = MotorType;
		Range.Strength = Strength;
		Range.RadiusCm = RadiusCm;
		Range.CylinderLengthCm = CylinderLengthCm;
		Range.StartRadiusCm = StartRadiusCm;
		Range.EndRadiusDeltaCm = EndRadiusDeltaCm;
		Range.CylinderMode = CylinderMode;
		Range.ShellCaptureDistanceCm = ShellCaptureDistanceCm;
		Range.ShellConvergenceSeconds = ShellConvergenceSeconds;
		Range.ShellSwirlSpeed = ShellSwirlSpeed;
		Range.ShellEquatorPull = ShellEquatorPull;
		Range.ShellEquatorOffsetCm = ShellEquatorOffsetCm;
		Range.ShellAxialSpeed = ShellAxialSpeed;
		ULocalWindMotorComponent::DrawDebugRange(*PDI, Range);
	}
}
#endif

FName UAnimNotifyState_SkillWind::GetMotorTag() const
{
	FName MotorTag = GetFName();
	MotorTag.SetNumber(GetUniqueID());
	return MotorTag;
}

TObjectPtr<USkillWindMotorComponent> UAnimNotifyState_SkillWind::FindMotor(const USkeletalMeshComponent& MeshComp) const
{
	const FName MotorTag = GetMotorTag();
	for (const TObjectPtr<USceneComponent>& Child : MeshComp.GetAttachChildren())
	{
		if (Child && Child->ComponentHasTag(MotorTag))
		{
			return Cast<USkillWindMotorComponent>(Child);
		}
	}
	return nullptr;
}

void UAnimNotifyState_SkillWind::ApplyWindowTime(USkillWindMotorComponent& Motor, const AActor& Owner, float WindowDurationSeconds) const
{
	// Ramps rise linearly from 0 to the full value over their times; Start Radius Growth spreads over the whole window.
	const float Seconds = Motor.WindowSeconds;
	const auto RampShare = [Seconds](float RampInSeconds)
	{
		return RampInSeconds > 0.0f ? FMath::Min(Seconds / RampInSeconds, 1.0f) : 1.0f;
	};
	const float RadiusShare = RampShare(RadiusRampInSeconds);
	const float GrowthShare = WindowDurationSeconds > 0.0f ? FMath::Min(Seconds / WindowDurationSeconds, 1.0f) : 0.0f;

	Motor.Strength = Strength * GetChargeStrengthScale(Owner) * RampShare(StrengthRampInSeconds);
	Motor.RadiusCm = RadiusCm * RadiusShare;
	Motor.StartRadiusCm = (StartRadiusCm + StartRadiusGrowthCm * GrowthShare) * RadiusShare;
	Motor.EndRadiusDeltaCm = EndRadiusDeltaCm * RadiusShare;
	Motor.CylinderLengthCm = CylinderLengthCm * RampShare(LengthRampInSeconds);
	Motor.ShellCaptureDistanceCm = ShellCaptureDistanceCm * RampShare(CaptureRampInSeconds);
	// The pull onto the surface is Strength / Convergence Time, so scaling the pull lengthens the time; at the very start
	// the time is so long that the pull is negligible.
	Motor.ShellConvergenceSeconds = ShellConvergenceSeconds / FMath::Max(RampShare(PullRampInSeconds), UE_KINDA_SMALL_NUMBER);
	Motor.ShellSwirlSpeed = ShellSwirlSpeed * RampShare(SwirlRampInSeconds);
	Motor.ShellEquatorPull = ShellEquatorPull * RampShare(EquatorPullRampInSeconds);
	Motor.ShellEquatorOffsetCm = ShellEquatorOffsetCm * RampShare(EquatorOffsetRampInSeconds);
	Motor.ShellAxialSpeed = ShellAxialSpeed * RampShare(AxialSpeedRampInSeconds);
}

float UAnimNotifyState_SkillWind::GetChargeStrengthScale(const AActor& Owner) const
{
	const TObjectPtr<const ASwordShieldCharacter> Character = Cast<const ASwordShieldCharacter>(&Owner);
	const float Charge = Character ? Character->GetVortexBurstCharge() : 0.0f;
	return FMath::Lerp(NoChargeStrengthScale, 1.0f, FMath::Clamp(Charge, 0.0f, 1.0f));
}
