#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SwordShieldHUD.generated.h"

/** Draws the shield throw's aiming reticle, a small cross at the screen centre, while the owning character aims the throw. */
UCLASS()
class CHARACTER3C_API ASwordShieldHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
