#include "SwordShieldHUD.h"

#include "Engine/Canvas.h"
#include "SwordShieldCharacter.h"

namespace SwordShieldHUD
{
	/** Reticle sizes are in pixels on a screen ReferenceScreenHeight pixels tall and scale with the screen height. */
	constexpr float ReferenceScreenHeight = 1080.0f;

	/** Distance from the screen centre to the inner end of each arm of the cross. */
	constexpr float ReticleGap = 4.0f;
	constexpr float ReticleArmLength = 8.0f;
	constexpr float ReticleThickness = 2.0f;
}

void ASwordShieldHUD::DrawHUD()
{
	Super::DrawHUD();

	const TObjectPtr<ASwordShieldCharacter> Character = Cast<ASwordShieldCharacter>(GetOwningPawn());
	if (!Character || !Character->IsAimingShield())
	{
		return;
	}

	const float Scale = Canvas->ClipY / SwordShieldHUD::ReferenceScreenHeight;
	const FVector2D Center(Canvas->ClipX * 0.5f, Canvas->ClipY * 0.5f);
	const float Inner = SwordShieldHUD::ReticleGap * Scale;
	const float Outer = (SwordShieldHUD::ReticleGap + SwordShieldHUD::ReticleArmLength) * Scale;
	for (const FVector2D& Arm : {FVector2D(1.0f, 0.0f), FVector2D(-1.0f, 0.0f), FVector2D(0.0f, 1.0f), FVector2D(0.0f, -1.0f)})
	{
		const FVector2D Start = Center + Arm * Inner;
		const FVector2D End = Center + Arm * Outer;
		DrawLine(Start.X, Start.Y, End.X, End.Y, FLinearColor::White, SwordShieldHUD::ReticleThickness * Scale);
	}
}
