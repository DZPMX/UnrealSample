#include "LeafForceFieldSubsystem.h"

#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UObjectIterator.h"

namespace LeafForceFieldParameters
{
	// The leaf system's force field user parameters, read by NS_FX_LeavesInteraction_LocalWind's AdvanceLeaves module.

	/** Position, world space: centre of the field. */
	const FName Centre(TEXT("WeaponPositionNoChannel"));
	/** Float, cm: leaves closer than this to the centre get the noise velocity; 0 leaves none. */
	const FName Radius(TEXT("ForceFieldRadius"));
	/** Float: each frame, each leaf inside gets a random velocity of up to 10 times this in cm/s along each axis. */
	const FName Noise(TEXT("NoiseForceField"));
}

void ULeafForceFieldSubsystem::BeginWindow(const FWindowId& Window, const UNiagaraSystem& LeafSystem, const FLeafForceField& Field)
{
	WindowFields.Add(Window, Field);
	const TObjectPtr<UWorld> World = GetWorld();
	for (TObjectIterator<UNiagaraComponent> It; It; ++It)
	{
		const TObjectPtr<UNiagaraComponent> Leaf = *It;
		if (Leaf->GetWorld() == World && Leaf->GetAsset() == &LeafSystem)
		{
			FindOrAddDrivenLeaf(*Leaf).Windows.AddUnique(Window);
			WriteField(*Leaf, Field);
		}
	}
}

const FLeafForceField* ULeafForceFieldSubsystem::FindWindowField(const FWindowId& Window) const
{
	return WindowFields.Find(Window);
}

void ULeafForceFieldSubsystem::UpdateWindow(const FWindowId& Window, const FLeafForceField& Field)
{
	FLeafForceField* WindowField = WindowFields.Find(Window);
	if (!WindowField)
	{
		return;
	}

	*WindowField = Field;
	for (const FDrivenLeaf& DrivenLeaf : DrivenLeaves)
	{
		const TObjectPtr<UNiagaraComponent> Leaf = DrivenLeaf.Component.Get();
		if (Leaf && DrivenLeaf.Windows.Contains(Window))
		{
			WriteField(*Leaf, Field);
		}
	}
}

void ULeafForceFieldSubsystem::EndWindow(const FWindowId& Window)
{
	WindowFields.Remove(Window);
	for (int32 Index = DrivenLeaves.Num() - 1; Index >= 0; --Index)
	{
		FDrivenLeaf& DrivenLeaf = DrivenLeaves[Index];
		DrivenLeaf.Windows.Remove(Window);
		if (DrivenLeaf.Windows.IsEmpty())
		{
			if (const TObjectPtr<UNiagaraComponent> Leaf = DrivenLeaf.Component.Get())
			{
				WriteField(*Leaf, DrivenLeaf.Original);
			}
			DrivenLeaves.RemoveAtSwap(Index);
		}
	}
}

bool ULeafForceFieldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	// Game worlds only: leaf systems are placed in levels, and in an editor world the fields written would be kept by the level.
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

FLeafForceField ULeafForceFieldSubsystem::ReadField(const UNiagaraComponent& Leaf)
{
	bool bIsValid = false;
	FLeafForceField Field;
	Field.Centre = Leaf.GetVariablePosition(LeafForceFieldParameters::Centre, bIsValid);
	Field.RadiusCm = Leaf.GetVariableFloat(LeafForceFieldParameters::Radius, bIsValid);
	Field.Noise = Leaf.GetVariableFloat(LeafForceFieldParameters::Noise, bIsValid);
	return Field;
}

void ULeafForceFieldSubsystem::WriteField(UNiagaraComponent& Leaf, const FLeafForceField& Field)
{
	Leaf.SetVariablePosition(LeafForceFieldParameters::Centre, Field.Centre);
	Leaf.SetVariableFloat(LeafForceFieldParameters::Radius, Field.RadiusCm);
	Leaf.SetVariableFloat(LeafForceFieldParameters::Noise, Field.Noise);
}

ULeafForceFieldSubsystem::FDrivenLeaf& ULeafForceFieldSubsystem::FindOrAddDrivenLeaf(UNiagaraComponent& Leaf)
{
	for (FDrivenLeaf& DrivenLeaf : DrivenLeaves)
	{
		if (DrivenLeaf.Component.Get() == &Leaf)
		{
			return DrivenLeaf;
		}
	}

	FDrivenLeaf& DrivenLeaf = DrivenLeaves.AddDefaulted_GetRef();
	DrivenLeaf.Component = &Leaf;
	DrivenLeaf.Original = ReadField(Leaf);
	return DrivenLeaf;
}
