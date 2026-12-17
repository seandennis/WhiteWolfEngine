#include "Physics/CapsuleColliderComponent.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <glm/common.hpp>

#include <algorithm>
#include <format>

bool WCapsuleColliderComponent::SizeShape(
	const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const
{
	const FVector3f Size = glm::abs(Scale);
	const float SizedRadius = Radius * std::max(Size.x, Size.z);
	const float SizedHeight = Height * Size.y;
	if (!IsShapeSize(SizedRadius))
	{
		OutProblem = std::format(
			"its radius at the scale of its entity is {}, and has to be finite and above zero", SizedRadius);
		return false;
	}
	if (!IsShapeSize(SizedHeight))
	{
		OutProblem = std::format(
			"its height at the scale of its entity is {}, and has to be finite and above zero", SizedHeight);
		return false;
	}
	OutShape.Kind = EPhysicsShapeKind::Capsule;
	OutShape.Radius = SizedRadius;
	OutShape.Height = SizedHeight;
	return true;
}
