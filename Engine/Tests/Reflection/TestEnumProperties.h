#pragma once

#include "CoreMinimal.h"

#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <string_view>

/** How fast something goes: an enum whose values have names, for the tests of properties of an enum. */
enum class ETestPace : uint8
{
	/** The first value. */
	Slow,

	/** The value that the properties of the tests begin with. */
	Steady,

	/** The last value. */
	Fast,
};

/** The names of the values of ETestPace, which make it a type that properties can have. */
template <>
struct TEnumNames<ETestPace>
{
	static constexpr std::string_view TypeName = "ETestPace";
	static constexpr std::array<TEnumValueName<ETestPace>, 3> Values{{
		{ETestPace::Slow, "Slow"},
		{ETestPace::Steady, "Steady"},
		{ETestPace::Fast, "Fast"},
	}};
};
