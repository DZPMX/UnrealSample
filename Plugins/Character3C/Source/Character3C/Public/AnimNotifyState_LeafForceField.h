#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AnimNotifyState_LeafForceField.generated.h"

class ULeafForceFieldSubsystem;
class UNiagaraSystem;

/**
 * Stirs the leaves around the character for the window. While the window plays in a game world, every component of
 * Leaf System there has its leaf force field centred at Socket Name each frame, with the Force Field Radius (reached
 * over Radius Ramp In) and Noise Force Field set here. When the window ends, including when the animation stops early,
 * each component gets back the field it had before.
 * Inside the field every leaf gets a fresh random velocity each frame (see Noise Force Field), which keeps the leaves a
 * skill lifts tumbling. A leaf system has one field: while windows on several actors drive it, it follows whichever
 * wrote it last, and it gets its earlier field back when the last of them ends. Leaf components that appear after a
 * window begins are not driven by that window.
 */
UCLASS(meta = (DisplayName = "Leaf Force Field"))
class CHARACTER3C_API UAnimNotifyState_LeafForceField : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	/** Leaf Niagara system whose force field this window drives, such as NS_FX_LeavesInteraction_LocalWind; every component of it in the actor's world is driven. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field")
	TObjectPtr<UNiagaraSystem> LeafSystem;

	/** Socket or bone of the mesh the field is centred on; None centres it on the mesh's origin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field")
	FName SocketName;

	/** Field centre relative to Socket Name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field", meta = (Units = "cm"))
	FVector LocationOffset = FVector::ZeroVector;

	/** Leaves within this distance of the field's centre are stirred. 0 stirs none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field", meta = (DisplayName = "Force Field Radius", ClampMin = "0", Units = "cm"))
	float ForceFieldRadiusCm = 0.0f;

	/** Seconds over which the field's radius grows at a constant rate from 0 to Force Field Radius once the window begins; 0 starts it at full radius. This time runs at the animation's rate scale and keeps running while a montage loops inside the window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field", meta = (DisplayName = "Radius Ramp In", ClampMin = "0", Units = "s"))
	float RadiusRampInSeconds = 0.0f;

	/** Each frame, every leaf inside the field gets a random velocity of up to 10 times this in cm/s along each axis, chosen afresh for each leaf and frame. The leaf system adds it once per frame, so higher frame rates stir harder. 0 stirs none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf Force Field", meta = (DisplayName = "Noise Force Field", ClampMin = "0"))
	float NoiseForceField = 0.0f;

private:
	/** The leaf force fields of MeshComp's world; none outside game worlds. */
	static ULeafForceFieldSubsystem* FindLeafForceFields(const USkeletalMeshComponent* MeshComp);

	/** World-space centre of the field on MeshComp: Location Offset from Socket Name. */
	FVector GetFieldCentre(const USkeletalMeshComponent& MeshComp) const;
};
