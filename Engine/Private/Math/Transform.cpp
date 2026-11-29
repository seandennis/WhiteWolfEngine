#include "Math/Transform.h"

#include "Core/Assert.h"

#include <glm/geometric.hpp>

#include <cmath>

namespace
{
	/** Scale components with a magnitude at or below this are treated as zero when inverting a scale. */
	constexpr float SmallestInvertibleScale = 1.0e-8f;

	/** Returns 1 / Value, or zero when Value is too close to zero to invert. */
	float GetSafeReciprocal(float Value)
	{
		return std::abs(Value) <= SmallestInvertibleScale ? 0.0f : 1.0f / Value;
	}

	/** Returns the component-wise reciprocal of a scale, with zero for components that cannot be inverted. */
	FVector3f GetSafeScaleReciprocal(const FVector3f& Scale)
	{
		return FVector3f(GetSafeReciprocal(Scale.x), GetSafeReciprocal(Scale.y), GetSafeReciprocal(Scale.z));
	}
}

FVector FTransform::TransformPosition(const FVector& Position) const
{
	// The rotation is widened to double so that large positions keep their precision.
	const glm::dquat PreciseRotation(Rotation);
	return Location + PreciseRotation * (FVector(Scale) * Position);
}

FVector FTransform::InverseTransformPosition(const FVector& Position) const
{
	const glm::dquat PreciseInverseRotation = glm::conjugate(glm::dquat(Rotation));
	return FVector(GetSafeScaleReciprocal(Scale)) * (PreciseInverseRotation * (Position - Location));
}

FVector3f FTransform::InverseTransformVector(const FVector3f& Vector) const
{
	return GetSafeScaleReciprocal(Scale) * (glm::conjugate(Rotation) * Vector);
}

FVector3f FTransform::TransformNormal(const FVector3f& Normal) const
{
	WW_CHECKF(IsInvertible(),
		"A transform that flattens space along an axis turns no normal: its scale is ({}, {}, {})",
		Scale.x,
		Scale.y,
		Scale.z);
	// The inverse transpose of a rotation is the rotation itself, and that of a scale its reciprocal.
	return glm::normalize(Rotation * (Normal / Scale));
}

bool FTransform::IsInvertible() const
{
	return std::abs(Scale.x) > SmallestInvertibleScale && std::abs(Scale.y) > SmallestInvertibleScale &&
		std::abs(Scale.z) > SmallestInvertibleScale;
}

FTransform FTransform::Combine(const FTransform& Parent, const FTransform& Child)
{
	FTransform Result;
	Result.Location = Parent.TransformPosition(Child.Location);
	Result.Rotation = glm::normalize(Parent.Rotation * Child.Rotation);
	Result.Scale = Parent.Scale * Child.Scale;
	return Result;
}

FTransform FTransform::GetRelativeTransform(const FTransform& Parent) const
{
	FTransform Result;
	Result.Location = Parent.InverseTransformPosition(Location);
	Result.Rotation = glm::normalize(glm::conjugate(Parent.Rotation) * Rotation);
	Result.Scale = Scale * GetSafeScaleReciprocal(Parent.Scale);
	return Result;
}
