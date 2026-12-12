#include "SwordShieldPlungeCameraShake.h"

#include "Shakes/WaveOscillatorCameraShakePattern.h"

USwordShieldPlungeCameraShake::USwordShieldPlungeCameraShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UWaveOscillatorCameraShakePattern>(TEXT("RootShakePattern")))
{
	const TObjectPtr<UWaveOscillatorCameraShakePattern> Pattern = Cast<UWaveOscillatorCameraShakePattern>(GetRootShakePattern());
	if (!Pattern)
	{
		return;
	}

	Pattern->Duration = 0.35f;
	Pattern->BlendInTime = 0.0f;
	Pattern->BlendOutTime = 0.25f;

	// Stronger and longer than the shield catch: mostly vertical, with a pitch nod and a little sideways motion;
	// centimetres and degrees.
	Pattern->X.Amplitude = 0.0f;
	Pattern->Y.Amplitude = 2.0f;
	Pattern->Y.Frequency = 13.0f;
	Pattern->Z.Amplitude = 7.0f;
	Pattern->Z.Frequency = 16.0f;
	Pattern->RotationAmplitudeMultiplier = 1.0f;
	Pattern->Pitch.Amplitude = 1.2f;
	Pattern->Pitch.Frequency = 12.0f;
	Pattern->Yaw.Amplitude = 0.0f;
	Pattern->Roll.Amplitude = 0.0f;
}
