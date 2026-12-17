#include "Physics/SphereColliderComponent.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"

#include <glm/common.hpp>

#include <algorithm>
#include <format>

bool WSphereColliderComponent::SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const
{
	const FVector3f Size = glm::abs(Scale);
	const float SizedRadius = Radius * std::max({Size.x, Size.y, Size.z});
	if (!IsShapeSize(SizedRadius))
	{
		OutProblem = std::format(
			"its radius at the scale of its entity is {}, and has to be finite and above zero", SizedRadius);
		return false;
	}
	OutShape.Kind = EPhysicsShapeKind::Sphere;
	OutShape.Radius = SizedRadius;
	return true;
}
