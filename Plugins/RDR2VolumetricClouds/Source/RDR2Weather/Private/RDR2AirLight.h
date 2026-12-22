#pragma once

#include "CoreMinimal.h"

/**
 * The air of one weather at one hour, per metre at ground level, and the light it gives the clouds.
 *
 * The game lights its clouds with three colours it reads from its own sky every frame: the sun after its way through the air, the sky
 * averaged over the upper half, and the sky around the zenith. This works them out on the CPU from the same air the Sky Atmosphere
 * component is given, so no render target is needed. UE's distant sky light is no substitute: it averages the whole sphere at 6 km and
 * lacks the glow around the sun, which makes the shaded sides of the clouds too blue.
 * cloud_reference.py (AirLight, in SourceArt/RDR2Cloud) holds the same rules; check_reference.py compares them with captured frames.
 */
struct FRDR2Air
{
	/** Scattered by the gas; falls off over GasHeight. */
	FVector GasScattering = FVector::ZeroVector;
	/** Colour given to the light the gas scatters. It changes nothing about how much light gets through. */
	FVector GasTint = FVector::OneVector;
	/** Absorbed by the ozone; the game lets it fall off like the gas. */
	FVector OzoneAbsorption = FVector::ZeroVector;
	/** Scattered by haze particles; falls off over ParticleHeight. */
	double ParticleScattering = 0.0;
	/** Colour given to the light the particles scatter. */
	FVector ParticleTint = FVector::OneVector;
	/** m */
	double ParticleHeight = 1200.0;
	/** Anisotropy of the particles' phase function, below 1. */
	double ParticleForward = 0.8;

	/** Absorbed by the particles, as a share of what they scatter. */
	static constexpr double ParticleAbsorption = 1.0 / 9.0;
	/** m: the height over which the gas thins to 1/e. */
	static constexpr double GasHeight = 8000.0;
};

/** What is left of the sun at any height, for one air and one sun direction. */
class FRDR2SunThroughAir
{
public:
	/** ToSunUp is the upward part of the unit vector towards the sun. */
	FRDR2SunThroughAir(const FRDR2Air& Air, double ToSunUp);

	/** Share of the sunlight outside the atmosphere that arrives at a height in metres, per channel. Fades out over the sun's own width at the horizon. */
	FVector At(double Height) const;

	/**
	 * Share of the sun above the horizon of a height in metres, 0 to 1. The horizon counts for the sun's centre and lies lower the higher
	 * the spot is; the light fades over the sun's own width before that.
	 */
	static double AboveHorizon(double Height, double ToSunUp);

private:
	static constexpr int32 Heights = 32;
	FVector Shares[Heights];
};

/** Averages of the sky the game lights its clouds with, for a sun of illuminance 1 outside the atmosphere. */
struct FRDR2SkyLight
{
	/** The game's ambient cube over the upper half of the sky, averaged over its faces. */
	FVector UpperHalf = FVector::ZeroVector;
	/** The sky around the zenith. */
	FVector Zenith = FVector::ZeroVector;

	/** ToSun is a unit vector, game axes. */
	FRDR2SkyLight(const FRDR2Air& Air, const FVector& ToSun, const FRDR2SunThroughAir& Sun);
};
