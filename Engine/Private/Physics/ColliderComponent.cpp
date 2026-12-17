#include "Physics/ColliderComponent.h"

#include "Physics/PhysicsShape.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
	/** Returns true if every component of a vector is finite. */
	bool IsFinite(const FVector3f& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}
}

std::optional<FPhysicsShape> WColliderComponent::MakeShape(const FVector3f& Scale, std::string& OutProblem) const
{
	if (!IsFinite(Scale))
	{
		OutProblem = std::format("the scale of its entity, ({}, {}, {}), is not finite", Scale.x, Scale.y, Scale.z);
		return std::nullopt;
	}
	if (!std::isfinite(Friction))
	{
		OutProblem = std::format("its friction is {}, and has to be finite", Friction);
		return std::nullopt;
	}
	if (!std::isfinite(Restitution))
	{
		OutProblem = std::format("its restitution is {}, and has to be finite", Restitution);
		return std::nullopt;
	}

	FPhysicsShape Shape;
	Shape.Offset = Offset * Scale;
	if (!IsFinite(Shape.Offset))
	{
		OutProblem = std::format("its offset at the scale of its entity is ({}, {}, {}), and has to be finite",
			Shape.Offset.x,
			Shape.Offset.y,
			Shape.Offset.z);
		return std::nullopt;
	}
	if (!SizeShape(Scale, Shape, OutProblem))
	{
		return std::nullopt;
	}
	// A surface that holds less than ice, or gives a body back more speed than it brings or less than none, is taken
	// as the nearest that can be, as the renderer takes a material's Metallic and Roughness: a value out of its range
	// does not leave the collider out, which would let everything fall through a floor.
	Shape.Friction = std::max(Friction, 0.0f);
	Shape.Restitution = std::clamp(Restitution, 0.0f, 1.0f);
	Shape.bIsTrigger = bIsTrigger;
	return Shape;
}

bool WColliderComponent::IsShapeSize(float Value)
{
	return std::isfinite(Value) && Value > 0.0f;
}
