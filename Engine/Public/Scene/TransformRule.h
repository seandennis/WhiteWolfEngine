#pragma once

#include "CoreMinimal.h"

#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <string_view>

/** What happens to an entity's transform when it is given another parent. */
enum class ETransformRule : uint8
{
	/** The entity keeps its transform relative to its parent, so it moves in the world with its new parent. */
	KeepRelative,

	/** The entity stays where it is in the world; its relative transform is recalculated for the new parent. */
	KeepWorld,
};

/** The names of the rules, which make ETransformRule a type that the parameters of reflected functions can have. */
template <>
struct TEnumNames<ETransformRule>
{
	static constexpr std::string_view TypeName = "ETransformRule";
	static constexpr std::array<TEnumValueName<ETransformRule>, 2> Values{{
		{ETransformRule::KeepRelative, "KeepRelative"},
		{ETransformRule::KeepWorld, "KeepWorld"},
	}};
};
