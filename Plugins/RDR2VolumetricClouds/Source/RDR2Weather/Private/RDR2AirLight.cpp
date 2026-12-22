#include "RDR2AirLight.h"

namespace
{
	constexpr double PlanetRadius = 6360000.0;      // m: UE's Earth-sized Sky Atmosphere, which is also the game's
	constexpr double AirThickness = 60000.0;        // m
	constexpr double SunWidth = 0.00935;            // rad: the sun's apparent size, UE's default Source Angle of a directional light
	constexpr double EyeHeight = 80.0;              // m: where the sky is seen from. The captured frames lie at 81 to 82 m
	constexpr int32 SkyDirections = 64;             // over the upper half, as the game samples it
	/**
	 * Light scattered more than once, as a share of the light that reaches the spot, spread evenly. The game takes it from tables that
	 * were not recovered; with this share the sky light lies within 7% of three captured frames in every channel, without it within 10%.
	 */
	constexpr double RepeatedScattering = 0.1;

	/** Height above the curved ground after a distance along a ray that starts at a height with the upward part Up. */
	double HeightAlong(double StartHeight, double Up, double Distance)
	{
		const double Radius = PlanetRadius + StartHeight;
		return FMath::Max(FMath::Sqrt(Radius * Radius + Distance * (Distance + 2.0 * Radius * Up)) - PlanetRadius, 0.0);
	}

	/** Distance from a height to the top of the air along a ray that misses the ground. */
	double DistanceToSpace(double StartHeight, double Up)
	{
		const double Radius = PlanetRadius + StartHeight;
		const double Outer = PlanetRadius + AirThickness;
		return -Radius * Up + FMath::Sqrt(FMath::Max(Radius * Radius * (Up * Up - 1.0) + Outer * Outer, 0.0));
	}

	FVector ExpNegative(const FVector& Depth) { return FVector(FMath::Exp(-Depth.X), FMath::Exp(-Depth.Y), FMath::Exp(-Depth.Z)); }

	/** Rayleigh's phase function. */
	double GasPhase(double Cosine) { return 3.0 / (16.0 * UE_DOUBLE_PI) * (1.0 + Cosine * Cosine); }

	/** Cornette and Shanks' phase function. */
	double ParticlePhase(double Forward, double Cosine)
	{
		const double Square = Forward * Forward;
		return 3.0 * (1.0 - Square) / (8.0 * UE_DOUBLE_PI * (2.0 + Square)) * (1.0 + Cosine * Cosine) / FMath::Pow(1.0 + Square - 2.0 * Forward * Cosine, 1.5);
	}

	/** Direction Index of the game's even spread over the upper half: equal steps in height, turned by the index's reversed bits. */
	FVector SkyDirection(uint32 Index)
	{
		const double Up = 1.0 - (Index + 0.5) / SkyDirections;
		const double Turn = ReverseBits(Index) * (2.0 * UE_DOUBLE_PI / 4294967296.0);
		const double Flat = FMath::Sqrt(1.0 - Up * Up);
		return FVector(Flat * FMath::Cos(Turn), Flat * FMath::Sin(Turn), Up);
	}

	/** Light the sky sends from one direction, for a sun of illuminance 1. */
	FVector SkyFrom(const FRDR2Air& Air, const FVector& Direction, const FVector& ToSun, const FRDR2SunThroughAir& Sun)
	{
		constexpr int32 Steps = 20;                 // bunched towards the eye, where the air is dense
		constexpr double Even = 1.0 / (4.0 * UE_DOUBLE_PI);
		const double Cosine = Direction | ToSun;
		const FVector FromGas = Air.GasScattering * Air.GasTint * (GasPhase(Cosine) + RepeatedScattering * Even);
		const FVector FromParticles = Air.ParticleTint * (Air.ParticleScattering * (ParticlePhase(Air.ParticleForward, Cosine) + RepeatedScattering * Even));
		const double ParticleLoss = Air.ParticleScattering * (1.0 + FRDR2Air::ParticleAbsorption);
		const double Length = DistanceToSpace(EyeHeight, Direction.Z);

		FVector Light = FVector::ZeroVector;
		FVector Depth = FVector::ZeroVector;
		double Near = 0.0;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const double Far = Length * FMath::Square(static_cast<double>(Step) / Steps);
			const double Height = HeightAlong(EyeHeight, Direction.Z, 0.5 * (Near + Far));
			const double Gas = FMath::Exp(-Height / FRDR2Air::GasHeight) * (Far - Near);
			const double Particles = FMath::Exp(-Height / Air.ParticleHeight) * (Far - Near);
			const FVector Loss = (Air.GasScattering + Air.OzoneAbsorption) * Gas + FVector(ParticleLoss * Particles);
			// Light arriving from the middle of the step has half of the step's own air in front of it.
			Light += (FromGas * Gas + FromParticles * Particles) * Sun.At(Height) * ExpNegative(Depth + Loss * 0.5);
			Depth += Loss;
			Near = Far;
		}
		return Light;
	}
}

FRDR2SunThroughAir::FRDR2SunThroughAir(const FRDR2Air& Air, double ToSunUp)
{
	constexpr int32 Steps = 24;                     // bunched towards the start
	const double ParticleLoss = Air.ParticleScattering * (1.0 + FRDR2Air::ParticleAbsorption);
	for (int32 Index = 0; Index < Heights; ++Index)
	{
		const double Height = AirThickness * FMath::Cube(static_cast<double>(Index) / (Heights - 1));
		const double Shown = AboveHorizon(Height, ToSunUp);
		Shares[Index] = FVector::ZeroVector;
		if (Shown <= 0.0)
		{
			continue;
		}
		const double Length = DistanceToSpace(Height, ToSunUp);
		double Gas = 0.0;
		double Particles = 0.0;
		double Near = 0.0;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			const double Far = Length * FMath::Cube(static_cast<double>(Step) / Steps);
			const double Passed = HeightAlong(Height, ToSunUp, 0.5 * (Near + Far));
			Gas += FMath::Exp(-Passed / FRDR2Air::GasHeight) * (Far - Near);
			Particles += FMath::Exp(-Passed / Air.ParticleHeight) * (Far - Near);
			Near = Far;
		}
		Shares[Index] = ExpNegative((Air.GasScattering + Air.OzoneAbsorption) * Gas + FVector(ParticleLoss * Particles)) * Shown;
	}
}

double FRDR2SunThroughAir::AboveHorizon(double Height, double ToSunUp)
{
	const double Elevation = FMath::Asin(FMath::Clamp(ToSunUp, -1.0, 1.0));
	return FMath::SmoothStep(0.0, SunWidth, Elevation + FMath::Acos(PlanetRadius / (PlanetRadius + Height)));
}

FVector FRDR2SunThroughAir::At(double Height) const
{
	const double Place = FMath::Pow(FMath::Clamp(Height / AirThickness, 0.0, 1.0), 1.0 / 3.0) * (Heights - 1);
	const int32 Below = FMath::Min(static_cast<int32>(Place), Heights - 2);
	return FMath::Lerp(Shares[Below], Shares[Below + 1], Place - Below);
}

FRDR2SkyLight::FRDR2SkyLight(const FRDR2Air& Air, const FVector& ToSun, const FRDR2SunThroughAir& Sun)
{
	// An even sky of 1 gives the upward face 1 and each of the four side faces 0.5.
	constexpr double SideWeight = 3.0 / SkyDirections;
	// Around the zenith the game adds up these directions and divides by the size of a slightly larger set.
	constexpr uint32 ZenithDirections[] = { 0, 1, 2, 4, 8, 16, 32 };
	constexpr double ZenithDivisor = 12.0;

	FVector Sides = FVector::ZeroVector;            // the four side faces together
	FVector Top = FVector::ZeroVector;
	for (uint32 Index = 0; Index < SkyDirections; ++Index)
	{
		const FVector Direction = SkyDirection(Index);
		const FVector Light = SkyFrom(Air, Direction, ToSun, Sun);
		Top += Light * (SideWeight * Direction.Z * Direction.Z);
		Sides += Light * (SideWeight * (1.0 - Direction.Z * Direction.Z));
		for (const uint32 Chosen : ZenithDirections)
		{
			if (Chosen == Index)
			{
				Zenith += Light / ZenithDivisor;
			}
		}
	}
	// Each face takes pi times its own light; the side faces and the missing face below also take half of this mix of all faces.
	const FVector Mix = Sides * 0.125 + Top * 0.5;
	UpperHalf = ((Sides + Top) * UE_DOUBLE_PI + Mix * 3.0) / 6.0;
}
