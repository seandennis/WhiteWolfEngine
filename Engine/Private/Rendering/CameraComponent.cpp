#include "Rendering/CameraComponent.h"

#include "Core/EnumClassFlags.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"

#include <glm/gtc/quaternion.hpp>

#include <cmath>

namespace
{
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/**
	 * Returns true if the rotation can be made of unit length: its components are finite and not all zero. The length
	 * is taken in double precision, in which the squares of every finite component of single precision are finite and
	 * those of the smallest are above zero, so that only a rotation of four zeros has no length.
	 */
	bool HasDirection(const FQuat& Rotation)
	{
		const glm::dquat InDouble(Rotation);
		const double Length = glm::length(InDouble);
		return std::isfinite(Length) && Length > 0.0;
	}

	bool IsPositiveAndFinite(float Value)
	{
		return std::isfinite(Value) && Value > 0.0f;
	}
}

FCameraView WCameraComponent::MakeView() const
{
	const ECameraViewReplacements Replaced = FindReplacedValues();
	const FCameraView Defaults;
	FCameraView View;

	const WEntity* const Entity = GetOwner();
	if (Entity != nullptr)
	{
		const FTransform WorldTransform = Entity->GetWorldTransform();
		if (!EnumHasAnyFlags(Replaced, ECameraViewReplacements::Location))
		{
			View.Location = WorldTransform.Location;
		}
		if (!EnumHasAnyFlags(Replaced, ECameraViewReplacements::Rotation))
		{
			// Made of unit length in double precision, so that a rotation of very small or very large components keeps
			// its direction, and then given to the view in the precision that it has.
			View.Rotation = FQuat(glm::normalize(glm::dquat(WorldTransform.Rotation)));
		}
	}

	View.VerticalFieldOfView = EnumHasAnyFlags(Replaced, ECameraViewReplacements::VerticalFieldOfView)
		? Defaults.VerticalFieldOfView
		: VerticalFieldOfView;
	View.NearPlane = EnumHasAnyFlags(Replaced, ECameraViewReplacements::NearPlane) ? Defaults.NearPlane : NearPlane;
	View.Exposure = EnumHasAnyFlags(Replaced, ECameraViewReplacements::Exposure) ? Defaults.Exposure : Exposure;
	return View;
}

ECameraViewReplacements WCameraComponent::FindReplacedValues() const
{
	ECameraViewReplacements Replaced = ECameraViewReplacements::None;
	const WEntity* const Entity = GetOwner();
	if (Entity == nullptr)
	{
		Replaced |= ECameraViewReplacements::Location | ECameraViewReplacements::Rotation;
	}
	else
	{
		const FTransform WorldTransform = Entity->GetWorldTransform();
		if (!IsFinite(WorldTransform.Location))
		{
			Replaced |= ECameraViewReplacements::Location;
		}
		if (!HasDirection(WorldTransform.Rotation))
		{
			Replaced |= ECameraViewReplacements::Rotation;
		}
	}

	// Asked as FCameraView::IsValid asks, so that a value that passes is one that a picture can be drawn with; a value
	// that is not a number fails each of them.
	const bool bIsFieldOfViewUsable =
		VerticalFieldOfView >= FCameraView::MinFieldOfView && VerticalFieldOfView <= FCameraView::MaxFieldOfView;
	if (!bIsFieldOfViewUsable)
	{
		Replaced |= ECameraViewReplacements::VerticalFieldOfView;
	}
	if (!IsPositiveAndFinite(NearPlane))
	{
		Replaced |= ECameraViewReplacements::NearPlane;
	}
	if (!IsPositiveAndFinite(Exposure))
	{
		Replaced |= ECameraViewReplacements::Exposure;
	}
	return Replaced;
}
