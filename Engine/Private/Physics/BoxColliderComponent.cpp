#include "Physics/BoxColliderComponent.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <glm/common.hpp>

#include <format>

bool WBoxColliderComponent::SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const
{
	const FVector3f Sized = HalfExtents * glm::abs(Scale);
	if (!IsShapeSize(Sized.x) || !IsShapeSize(Sized.y) || !IsShapeSize(Sized.z))
	{
		OutProblem = std::format(
			"its half extents at the scale of its entity are ({}, {}, {}), and each has to be finite and above zero",
			Sized.x,
			Sized.y,
			Sized.z);
		return false;
	}
	OutShape.Kind = EPhysicsShapeKind::Box;
	OutShape.HalfExtents = Sized;
	return true;
}
