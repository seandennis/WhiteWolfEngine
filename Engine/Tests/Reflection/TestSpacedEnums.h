#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <string_view>
#include <vector>

/** An enum whose values have gaps, which its TEnumNames declares: 0, 5 and 9, for the tests of such an enum. */
enum class ETestSpacedEnum : uint8
{
	/** The first value. */
	Near = 0,

	/** A value between the other two, with gaps on both sides of it. */
	Middle = 5,

	/** The last value. */
	Far = 9,
};

/** The names of the values of ETestSpacedEnum, which declare that its values have gaps. */
template <>
struct TEnumNames<ETestSpacedEnum>
{
	static constexpr std::string_view TypeName = "ETestSpacedEnum";
	static constexpr bool bHasGaps = true;
	static constexpr std::array<TEnumValueName<ETestSpacedEnum>, 3> Values{{
		{ETestSpacedEnum::Near, "Near"},
		{ETestSpacedEnum::Middle, "Middle"},
		{ETestSpacedEnum::Far, "Far"},
	}};
};

/** An enum that declares gaps and has a value below zero: -3, 0 and 7. */
enum class ETestBelowZeroEnum : int8
{
	/** The first value, below zero. */
	Under = -3,

	/** Zero, which is no first value here. */
	Level = 0,

	/** The last value. */
	Over = 7,
};

/** The names of the values of ETestBelowZeroEnum, which declare that its values have gaps. */
template <>
struct TEnumNames<ETestBelowZeroEnum>
{
	static constexpr std::string_view TypeName = "ETestBelowZeroEnum";
	static constexpr bool bHasGaps = true;
	static constexpr std::array<TEnumValueName<ETestBelowZeroEnum>, 3> Values{{
		{ETestBelowZeroEnum::Under, "Under"},
		{ETestBelowZeroEnum::Level, "Level"},
		{ETestBelowZeroEnum::Over, "Over"},
	}};
};

/** An object with properties of the enums whose values have gaps, alone and in a list. */
WCLASS()
class WTestSpacedObject : public WObject
{
	WW_DECLARE_CLASS(WTestSpacedObject, WObject)

public:
	WPROPERTY()
	ETestSpacedEnum Spacing = ETestSpacedEnum::Middle;

	WPROPERTY()
	std::vector<ETestSpacedEnum> Spacings;

	WPROPERTY()
	ETestBelowZeroEnum Height = ETestBelowZeroEnum::Level;
};
