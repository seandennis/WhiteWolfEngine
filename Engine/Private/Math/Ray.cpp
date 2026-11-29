#include "Math/Ray.h"

#include <glm/geometric.hpp>

#include <cmath>

namespace
{
	/**
	 * How close to zero the cosine of the angle between a ray and the way a plane faces may be before the ray
	 * counts as running along the plane: below this, what is divided by it is rounding and nothing else.
	 */
	constexpr double SmallestCosine = 1.0e-6;
}

std::optional<double> FRay::IntersectPlane(const FVector& PlanePoint, const FVector3f& PlaneNormal) const
{
	// How fast the ray comes towards the plane, and how far from the plane it begins, both along the normal. A ray or
	// a plane that is not made of finite numbers is gone through nowhere: an endless direction comes an endless way,
	// by which a distance would be divided to nothing.
	const FVector Normal(PlaneNormal);
	const double Approach = glm::dot(FVector(Direction), Normal);
	if (!std::isfinite(Approach) || std::abs(Approach) < SmallestCosine)
	{
		return std::nullopt;
	}

	// The rest of what is not finite gives a distance that is no number, or one without end.
	const double Distance = glm::dot(PlanePoint - Origin, Normal) / Approach;
	if (!std::isfinite(Distance) || Distance < 0.0)
	{
		return std::nullopt;
	}
	return Distance;
}
