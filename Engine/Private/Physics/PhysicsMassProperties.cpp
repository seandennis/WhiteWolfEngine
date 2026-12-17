#include "Physics/PhysicsMassProperties.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <cmath>
#include <numbers>

namespace
{
	/**
	 * The radius of the ball that a mass is taken to be, in metres, where no shape of its body has an inside: half a
	 * metre, as a new sphere collider has.
	 */
	constexpr double MassWithoutShapeRadius = 0.5;

	/** Returns true if a shape has an inside, and so a share of the mass of its body. */
	bool HasInside(const FPhysicsShape& Shape)
	{
		return !Shape.bIsTrigger && Shape.Kind != EPhysicsShapeKind::Mesh;
	}

	/** Returns true if a number can be a size of a shape: above zero and finite. */
	bool IsSize(double Value)
	{
		return std::isfinite(Value) && Value > 0.0;
	}

	/** Checks what Compute takes for granted of a shape that has an inside: finite, with sizes above zero. */
	void CheckShape(const FPhysicsShape& Shape)
	{
		const FVector3f& Offset = Shape.Offset;
		WW_CHECKF(std::isfinite(Offset.x) && std::isfinite(Offset.y) && std::isfinite(Offset.z),
			"A shape of a body has to be at a finite place, not at ({}, {}, {})",
			Offset.x,
			Offset.y,
			Offset.z);
		if (Shape.Kind == EPhysicsShapeKind::Box)
		{
			const FVector3f& HalfExtents = Shape.HalfExtents;
			WW_CHECKF(IsSize(HalfExtents.x) && IsSize(HalfExtents.y) && IsSize(HalfExtents.z),
				"The half extents of a box have to be finite and above zero, not ({}, {}, {})",
				HalfExtents.x,
				HalfExtents.y,
				HalfExtents.z);
			return;
		}
		WW_CHECKF(IsSize(Shape.Radius), "The radius of a shape has to be finite and above zero, not {}", Shape.Radius);
		if (Shape.Kind == EPhysicsShapeKind::Capsule)
		{
			WW_CHECKF(
				IsSize(Shape.Height), "The height of a capsule has to be finite and above zero, not {}", Shape.Height);
		}
	}

	/** Returns the volume of a shape that has an inside, in cubic metres. */
	double GetVolume(const FPhysicsShape& Shape)
	{
		const double Radius = Shape.Radius;
		const double BallVolume = 4.0 / 3.0 * std::numbers::pi * Radius * Radius * Radius;
		switch (Shape.Kind)
		{
			case EPhysicsShapeKind::Box:
				return 8.0 * static_cast<double>(Shape.HalfExtents.x) * static_cast<double>(Shape.HalfExtents.y) *
					static_cast<double>(Shape.HalfExtents.z);
			case EPhysicsShapeKind::Sphere:
				return BallVolume;
			case EPhysicsShapeKind::Capsule:
				return std::numbers::pi * Radius * Radius * static_cast<double>(Shape.Height) + BallVolume;
			case EPhysicsShapeKind::Mesh:
			default:
				WW_CHECKF(false, "A shape of kind {} has no inside", static_cast<int32>(Shape.Kind));
				return 0.0;
		}
	}

	/**
	 * Returns the diagonal of the inertia tensor of a shape that has an inside, about its middle, for one kilogram
	 * spread evenly through it. The shape lies along the axes, so the rest of its tensor is zero.
	 */
	FVector GetInertiaPerKilogram(const FPhysicsShape& Shape)
	{
		const double Radius = Shape.Radius;
		const double RadiusSquared = Radius * Radius;
		switch (Shape.Kind)
		{
			case EPhysicsShapeKind::Box:
			{
				// A twelfth of the sum of the squares of the two other sides, each twice its half extent.
				const FVector Half = FVector(Shape.HalfExtents);
				const FVector HalfSquared = Half * Half;
				return FVector(HalfSquared.y + HalfSquared.z,
						   HalfSquared.x + HalfSquared.z,
						   HalfSquared.x + HalfSquared.y) /
					3.0;
			}
			case EPhysicsShapeKind::Sphere:
				return FVector(0.4 * RadiusSquared);
			case EPhysicsShapeKind::Capsule:
			{
				// A cylinder along Y and a ball cut in two, whose halves sit on its ends: the mass is shared by volume,
				// and each half ball, whose own centre of mass is three eighths of the radius from its flat side, is
				// carried over to the middle of the capsule by the parallel axis theorem.
				const double Height = Shape.Height;
				const double CylinderShare = Height / (Height + 4.0 / 3.0 * Radius);
				const double BallShare = 1.0 - CylinderShare;
				const double AlongAxis = CylinderShare * RadiusSquared / 2.0 + BallShare * 0.4 * RadiusSquared;
				const double Across = CylinderShare * (RadiusSquared / 4.0 + Height * Height / 12.0) +
					BallShare * (0.4 * RadiusSquared + Height * Height / 4.0 + 3.0 / 8.0 * Height * Radius);
				return FVector(Across, AlongAxis, Across);
			}
			case EPhysicsShapeKind::Mesh:
			default:
				WW_CHECKF(false, "A shape of kind {} has no inside", static_cast<int32>(Shape.Kind));
				return FVector(0.0);
		}
	}
}

FPhysicsMassProperties FPhysicsMassProperties::Compute(float InMass, std::span<const FPhysicsShape> Shapes)
{
	WW_CHECKF(IsSize(InMass), "The mass of a body has to be a finite number above zero, not {}", InMass);

	double TotalVolume = 0.0;
	for (const FPhysicsShape& Shape : Shapes)
	{
		if (HasInside(Shape))
		{
			CheckShape(Shape);
			TotalVolume += GetVolume(Shape);
		}
	}

	FPhysicsMassProperties Result;
	Result.Mass = InMass;
	if (TotalVolume == 0.0)
	{
		Result.InertiaDiagonal = FVector(0.4 * Result.Mass * MassWithoutShapeRadius * MassWithoutShapeRadius);
		return Result;
	}

	for (const FPhysicsShape& Shape : Shapes)
	{
		if (HasInside(Shape))
		{
			Result.CenterOfMass += GetVolume(Shape) / TotalVolume * FVector(Shape.Offset);
		}
	}

	Result.InertiaDiagonal = FVector(0.0);
	for (const FPhysicsShape& Shape : Shapes)
	{
		if (!HasInside(Shape))
		{
			continue;
		}
		const double ShapeMass = Result.Mass * GetVolume(Shape) / TotalVolume;
		const FVector Distance = FVector(Shape.Offset) - Result.CenterOfMass;
		const FVector DistanceSquared = Distance * Distance;
		const FVector AcrossAxes(DistanceSquared.y + DistanceSquared.z,
			DistanceSquared.x + DistanceSquared.z,
			DistanceSquared.x + DistanceSquared.y);
		Result.InertiaDiagonal += ShapeMass * (GetInertiaPerKilogram(Shape) + AcrossAxes);
		Result.InertiaOffDiagonal -=
			ShapeMass * FVector(Distance.x * Distance.y, Distance.x * Distance.z, Distance.y * Distance.z);
	}
	return Result;
}
