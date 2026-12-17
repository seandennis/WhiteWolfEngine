#pragma once

#include "CoreMinimal.h"

#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <string_view>

/** How a rigid body moves in a game (WRigidBodyComponent::Motion, D-122). */
enum class EBodyMotion : uint8
{
	/** The body never moves, as a floor or a wall does: other bodies collide with it and rest on it. */
	Static,

	/**
	 * The physics moves the body: it falls, collides, comes to rest and is pushed, and forces, impulses and
	 * velocities act on it.
	 */
	Dynamic,

	/**
	 * The body follows its entity, which something else moves, as a lift or a moving platform: it pushes dynamic
	 * bodies out of its way, and nothing pushes it.
	 */
	Kinematic,
};

/** The names of the values of EBodyMotion, which make it a type that properties can have (D-121). */
template <>
struct TEnumNames<EBodyMotion>
{
	static constexpr std::string_view TypeName = "EBodyMotion";
	static constexpr std::array<TEnumValueName<EBodyMotion>, 3> Values{{
		{EBodyMotion::Static, "Static"},
		{EBodyMotion::Dynamic, "Dynamic"},
		{EBodyMotion::Kinematic, "Kinematic"},
	}};
};
