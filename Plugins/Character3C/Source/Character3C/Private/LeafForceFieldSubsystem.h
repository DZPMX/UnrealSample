#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "LeafForceFieldSubsystem.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;

/** Values of a leaf system's force field user parameters, as UAnimNotifyState_LeafForceField sets them. */
struct FLeafForceField
{
	/** World-space centre of the field. */
	FVector Centre = FVector::ZeroVector;
	/** Leaves closer than this to the centre are stirred. */
	float RadiusCm = 0.0f;
	/** Each frame, each leaf inside gets a random velocity of up to 10 times this in cm/s along each axis. */
	float Noise = 0.0f;
};

/**
 * Lends the force fields of a game world's leaf systems to Leaf Force Field windows. The first window to drive a leaf
 * component records the field the component had; while windows drive it, each writes its own field and the last write
 * holds; when the last of them ends, the recorded field is written back.
 */
UCLASS()
class ULeafForceFieldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Identifies a playing window: the mesh it plays on, then its notify. */
	using FWindowId = TPair<FObjectKey, FObjectKey>;

	/** Starts Window driving every component of LeafSystem in this world, with Field. */
	void BeginWindow(const FWindowId& Window, const UNiagaraSystem& LeafSystem, const FLeafForceField& Field);

	/** The field Window last wrote, while it plays. */
	const FLeafForceField* FindWindowField(const FWindowId& Window) const;

	/** Writes Field to the leaf components Window drives. */
	void UpdateWindow(const FWindowId& Window, const FLeafForceField& Field);

	/** Stops Window driving its leaf components; each one no window drives any more gets its recorded field back. */
	void EndWindow(const FWindowId& Window);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	/** A leaf component lent to windows. */
	struct FDrivenLeaf
	{
		TWeakObjectPtr<UNiagaraComponent> Component;
		/** Its field before the first window drove it. */
		FLeafForceField Original;
		/** The windows driving it. */
		TArray<FWindowId> Windows;
	};

	static FLeafForceField ReadField(const UNiagaraComponent& Leaf);
	static void WriteField(UNiagaraComponent& Leaf, const FLeafForceField& Field);

	/** The record of Leaf, added with its current field as the original when Leaf has none. */
	FDrivenLeaf& FindOrAddDrivenLeaf(UNiagaraComponent& Leaf);

	TArray<FDrivenLeaf> DrivenLeaves;
	TMap<FWindowId, FLeafForceField> WindowFields;
};
