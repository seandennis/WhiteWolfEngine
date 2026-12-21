#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"
#include "Math/LinearColor.h"
#include "Math/WorldSector.h"
#include "Reflection/EnumNames.h"
#include "Reflection/EnumValueName.h"

#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <format>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

/**
 * Describes a value type that can be a reflected property: its name and how it converts to and from JSON.
 *
 * There is a specialization for each such type: bool, the fixed-width integers, float, double, std::string, FVector,
 * FVector3f, FQuat, FTransform, FLinearColor and FWorldSector, and every enum that a TEnumNames gives names to. Each
 * provides:
 *
 *     static constexpr std::string_view TypeName;
 *     static FJsonValue ToJson(const ValueType& Value);
 *     static bool FromJson(const FJsonValue& Json, ValueType& OutValue, std::string& OutError);
 *
 * FromJson returns false and explains why in OutError when Json does not hold a value of the type; OutValue is then
 * in an unspecified but valid state.
 *
 * A type whose values have names, as an enum's have, also provides the names, in the order of the values:
 *
 *     static constexpr std::array<std::string_view, Count> ValueNames;
 */
template <typename ValueType>
struct TPropertyValueTraits;

template <>
struct TPropertyValueTraits<bool>
{
	static constexpr std::string_view TypeName = "bool";

	ENGINE_API static FJsonValue ToJson(const bool& bValue);
	ENGINE_API static bool FromJson(const FJsonValue& Json, bool& bOutValue, std::string& OutError);
};

/** True for the number types that can be reflected: the fixed-width integers, float and double. */
template <typename Type>
inline constexpr bool TIsReflectedNumber = std::same_as<Type, int8> || std::same_as<Type, int16> ||
	std::same_as<Type, int32> || std::same_as<Type, int64> || std::same_as<Type, uint8> || std::same_as<Type, uint16> ||
	std::same_as<Type, uint32> || std::same_as<Type, uint64> || std::same_as<Type, float> || std::same_as<Type, double>;

/** Returns the engine's name for a reflected number type: "int32", "float". */
template <typename NumberType>
	requires TIsReflectedNumber<NumberType>
constexpr std::string_view GetReflectedNumberTypeName()
{
	if constexpr (std::same_as<NumberType, int8>)
	{
		return "int8";
	}
	else if constexpr (std::same_as<NumberType, int16>)
	{
		return "int16";
	}
	else if constexpr (std::same_as<NumberType, int32>)
	{
		return "int32";
	}
	else if constexpr (std::same_as<NumberType, int64>)
	{
		return "int64";
	}
	else if constexpr (std::same_as<NumberType, uint8>)
	{
		return "uint8";
	}
	else if constexpr (std::same_as<NumberType, uint16>)
	{
		return "uint16";
	}
	else if constexpr (std::same_as<NumberType, uint32>)
	{
		return "uint32";
	}
	else if constexpr (std::same_as<NumberType, uint64>)
	{
		return "uint64";
	}
	else if constexpr (std::same_as<NumberType, float>)
	{
		return "float";
	}
	else
	{
		return "double";
	}
}

template <typename NumberType>
	requires TIsReflectedNumber<NumberType>
struct TPropertyValueTraits<NumberType>
{
	static constexpr std::string_view TypeName = GetReflectedNumberTypeName<NumberType>();

	static FJsonValue ToJson(const NumberType& Value)
	{
		return FJsonValue(Value);
	}

	static bool FromJson(const FJsonValue& Json, NumberType& OutValue, std::string& OutError)
	{
		if (!Json.IsNumber())
		{
			OutError = std::format("expected a number but found {}", Json.GetTypeDescription());
			return false;
		}

		if constexpr (std::floating_point<NumberType>)
		{
			// A number fits that rounds to a finite value of the type: up to halfway between its largest value and
			// the next one that it would have. The shortest decimal that names the largest float, which is what the
			// engine writes for it, is a little larger than it, and fits so.
			const double Value = Json.GetNumber();
			const NumberType Largest = std::numeric_limits<NumberType>::max();
			const double HalfStep =
				(static_cast<double>(Largest) - static_cast<double>(std::nextafter(Largest, NumberType{0}))) / 2.0;
			const bool bFits = !std::isfinite(Value) || std::abs(Value) < static_cast<double>(Largest) + HalfStep;
			if (!bFits)
			{
				OutError = std::format("{} is out of range for {}", Value, TypeName);
				return false;
			}

			OutValue = static_cast<NumberType>(Value);
			return true;
		}
		else
		{
			if (Json.IsInteger())
			{
				const int64 Value = Json.GetInteger();
				if (!std::in_range<NumberType>(Value))
				{
					OutError = std::format("{} is out of range for {}", Value, TypeName);
					return false;
				}

				OutValue = static_cast<NumberType>(Value);
				return true;
			}

			if (Json.IsUnsignedInteger())
			{
				const uint64 Value = Json.GetUnsignedInteger();
				if (!std::in_range<NumberType>(Value))
				{
					OutError = std::format("{} is out of range for {}", Value, TypeName);
					return false;
				}

				OutValue = static_cast<NumberType>(Value);
				return true;
			}

			// A double is accepted when it holds a whole number in range, so that 3.0 can be read as 3.
			const double Value = Json.GetNumber();
			const double LowerBound = static_cast<double>(std::numeric_limits<NumberType>::min());
			const double ExclusiveUpperBound = std::ldexp(1.0, std::numeric_limits<NumberType>::digits);
			const bool bIsWholeNumber = std::isfinite(Value) && std::trunc(Value) == Value;
			if (!bIsWholeNumber || Value < LowerBound || Value >= ExclusiveUpperBound)
			{
				OutError = std::format("{} is not a whole number in the range of {}", Value, TypeName);
				return false;
			}

			OutValue = static_cast<NumberType>(Value);
			return true;
		}
	}
};

template <>
struct TPropertyValueTraits<std::string>
{
	static constexpr std::string_view TypeName = "std::string";

	ENGINE_API static FJsonValue ToJson(const std::string& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, std::string& OutValue, std::string& OutError);
};

/** A double-precision vector is saved as [x, y, z]. */
template <>
struct TPropertyValueTraits<FVector>
{
	static constexpr std::string_view TypeName = "FVector";

	ENGINE_API static FJsonValue ToJson(const FVector& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FVector& OutValue, std::string& OutError);
};

/** A single-precision vector is saved as [x, y, z]. */
template <>
struct TPropertyValueTraits<FVector3f>
{
	static constexpr std::string_view TypeName = "FVector3f";

	ENGINE_API static FJsonValue ToJson(const FVector3f& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FVector3f& OutValue, std::string& OutError);
};

/**
 * A quaternion is saved as [w, x, y, z], the order of FQuat's constructor. It is a rotation, and is read at unit
 * length: one that is written longer or shorter is read as the rotation that it turns as, and one without a length
 * is refused. One whose length is one to four digits is read exactly as it is written, so that what the engine
 * wrote is what it reads.
 */
template <>
struct TPropertyValueTraits<FQuat>
{
	static constexpr std::string_view TypeName = "FQuat";

	ENGINE_API static FJsonValue ToJson(const FQuat& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FQuat& OutValue, std::string& OutError);
};

/** A colour is saved as [red, green, blue, alpha], in linear space. */
template <>
struct TPropertyValueTraits<FLinearColor>
{
	static constexpr std::string_view TypeName = "FLinearColor";

	ENGINE_API static FJsonValue ToJson(const FLinearColor& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FLinearColor& OutValue, std::string& OutError);
};

/**
 * A transform is saved as an object with the members "Location", "Rotation" and "Scale". A member that is missing
 * when a transform is loaded keeps its identity value; a member with any other name is an error.
 */
template <>
struct TPropertyValueTraits<FTransform>
{
	static constexpr std::string_view TypeName = "FTransform";

	ENGINE_API static FJsonValue ToJson(const FTransform& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FTransform& OutValue, std::string& OutError);
};

/**
 * A sector of the world is saved as [x, y, z], three integers. Reading takes only numbers written as integers, in the
 * range of int64: a number with a fraction or an exponent is refused, also one that is whole, because double
 * precision cannot hold every sector beyond 2^53 and would name another sector than the one written.
 */
template <>
struct TPropertyValueTraits<FWorldSector>
{
	static constexpr std::string_view TypeName = "FWorldSector";

	ENGINE_API static FJsonValue ToJson(const FWorldSector& Value);
	ENGINE_API static bool FromJson(const FJsonValue& Json, FWorldSector& OutValue, std::string& OutError);
};

/**
 * An enum that a TEnumNames gives names to (Reflection/EnumNames.h) is saved as the name of its value, a string.
 * Reading takes one of those names, letter for letter, and refuses anything else with the names that there are. A
 * value that has no name cannot be written down: saving one is a mistake in the code, and a fatal error.
 */
template <typename EnumType>
	requires THasEnumNames<EnumType>
struct TPropertyValueTraits<EnumType>
{
	static_assert(!TEnumNames<EnumType>::TypeName.empty(), "TEnumNames needs the name of its enum as TypeName");
	static_assert(THasEnumGaps<EnumType> || AreEnumValuesInOrder<EnumType>(),
		"TEnumNames needs every value of its enum in Values, in order: the values 0, 1, 2 and so on, unless it "
		"declares bHasGaps");
	static_assert(!THasEnumGaps<EnumType> || AreEnumValuesIncreasing<EnumType>(),
		"A TEnumNames that declares bHasGaps needs at least one value in Values, and each value above the one before");
	static_assert(AreEnumNamesGiven<EnumType>(), "Every value in TEnumNames needs a name");
	static_assert(AreEnumNamesDistinct<EnumType>(), "No two values in TEnumNames may have the same name");

	static constexpr std::string_view TypeName = TEnumNames<EnumType>::TypeName;

	/** The names of the values, in the order of the lines of TEnumNames<EnumType>::Values. */
	static constexpr std::array<std::string_view, std::size(TEnumNames<EnumType>::Values)> ValueNames = []
	{
		std::array<std::string_view, std::size(TEnumNames<EnumType>::Values)> Names{};
		std::size_t Index = 0;
		for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
		{
			Names[Index] = Entry.Name;
			++Index;
		}
		return Names;
	}();

	static FJsonValue ToJson(const EnumType& Value)
	{
		const std::size_t Index = FindEnumValueIndex(Value);
		WW_CHECKF(Index < ValueNames.size(),
			"{} has no name for its value {}, which therefore cannot be saved: give it one in TEnumNames<{}>",
			TypeName,
			GetEnumNumber(Value),
			TypeName);
		return FJsonValue(ValueNames[Index]);
	}

	static bool FromJson(const FJsonValue& Json, EnumType& OutValue, std::string& OutError)
	{
		if (!Json.IsString())
		{
			OutError = std::format("expected one of {} but found {}", ListValueNames(), Json.GetTypeDescription());
			return false;
		}

		const std::string& Name = Json.GetString();
		for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
		{
			if (Entry.Name == Name)
			{
				OutValue = Entry.Value;
				return true;
			}
		}
		OutError = std::format("\"{}\" is not one of {}", Name, ListValueNames());
		return false;
	}

	/** Returns the names of the values, in their order and with a comma between two: "Static, Dynamic, Kinematic". */
	static std::string ListValueNames()
	{
		std::string List;
		for (const std::string_view Name : ValueNames)
		{
			if (!List.empty())
			{
				List += ", ";
			}
			List += Name;
		}
		return List;
	}
};
