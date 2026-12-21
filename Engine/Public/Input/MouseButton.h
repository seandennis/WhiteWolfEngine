#pragma once

#include "CoreMinimal.h"

#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <string_view>

/** A button of the mouse. The values are the button codes of GLFW; see EKey. */
enum class EMouseButton : uint8
{
	Left = 0,
	Right = 1,
	Middle = 2,

	/** The first and second extra buttons, usually "back" and "forward" on the side of the mouse. */
	Extra1 = 3,
	Extra2 = 4,

	/** The largest button code; not a button itself. */
	Last = 7,
};

/**
 * The names of the buttons, which make EMouseButton a type that properties can have. The five buttons are 0 to 4,
 * with no gap; Last, the largest code, has no name.
 */
template <>
struct TEnumNames<EMouseButton>
{
	static constexpr std::string_view TypeName = "EMouseButton";
	static constexpr std::array<TEnumValueName<EMouseButton>, 5> Values{{
		{EMouseButton::Left, "Left"},
		{EMouseButton::Right, "Right"},
		{EMouseButton::Middle, "Middle"},
		{EMouseButton::Extra1, "Extra1"},
		{EMouseButton::Extra2, "Extra2"},
	}};
};
