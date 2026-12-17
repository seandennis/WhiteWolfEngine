#pragma once

#include "CoreMinimal.h"

#include "Reflection/EnumValueName.h"

#include <cstddef>
#include <iterator>
#include <string_view>
#include <type_traits>
#include <utility>

/**
 * The names of the values of an enum, which make the enum a type that properties can have: a member of it can be a
 * WPROPERTY() and a parameter or result of a WFUNCTION(), alone or as the elements of a std::vector. Such a value
 * is saved as its name, and the editor shows it as a list of the names to choose from.
 *
 * It is written beside the enum, at global scope, with the name of the enum and every value with its name:
 *
 *     enum class EBodyMotion : uint8
 *     {
 *         Static,
 *         Dynamic,
 *         Kinematic,
 *     };
 *
 *     template <>
 *     struct TEnumNames<EBodyMotion>
 *     {
 *         static constexpr std::string_view TypeName = "EBodyMotion";
 *         static constexpr std::array<TEnumValueName<EBodyMotion>, 3> Values{{
 *             {EBodyMotion::Static, "Static"},
 *             {EBodyMotion::Dynamic, "Dynamic"},
 *             {EBodyMotion::Kinematic, "Kinematic"},
 *         }};
 *     };
 *
 * The values of the enum are 0, 1, 2 and so on, and Values has every one of them, in that order, each with a name
 * that no other value has. Where the enum is the type of a property, the compiler holds each value against its
 * place in Values: Values in another order than the enum, a value missing before the last, a value that the enum
 * no longer has, an empty name or a name given twice does not compile. What it cannot see is for whoever reads the
 * code: whether a name is its value's own, by custom the value's name in the code, as two names swapped between
 * their values or a name spelt wrongly compile, and a value that is added at the end of the enum and not to
 * Values, which cannot be saved: saving it is a fatal error (TPropertyValueTraits).
 */
template <typename EnumType>
struct TEnumNames;

/** True for an enum that a TEnumNames gives names to, which makes it a type that properties can have. */
template <typename Type>
inline constexpr bool THasEnumNames = std::is_enum_v<Type> && requires {
	TEnumNames<Type>::TypeName;
	TEnumNames<Type>::Values;
};

/**
 * What the number of a value of an enum is read as: the widest integer that has a sign if the type that the enum
 * keeps its values in has one, and the widest that has none if not. It holds every value of the enum, and the
 * comparisons of <utility> take it, which they do not take a character.
 */
template <typename EnumType>
using TEnumNumber = std::conditional_t<std::is_signed_v<std::underlying_type_t<EnumType>>, int64, uint64>;

/** Returns the number that a value of an enum is kept as, read as a TEnumNumber. */
template <typename EnumType>
	requires std::is_enum_v<EnumType>
constexpr TEnumNumber<EnumType> GetEnumNumber(EnumType Value)
{
	return static_cast<TEnumNumber<EnumType>>(Value);
}

/** Returns true if TEnumNames<EnumType> has at least one value, and has the values 0, 1, 2 and so on in that order. */
template <typename EnumType>
	requires THasEnumNames<EnumType>
constexpr bool AreEnumValuesInOrder()
{
	if (std::size(TEnumNames<EnumType>::Values) == 0)
	{
		return false;
	}

	std::size_t Index = 0;
	for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
	{
		if (!std::cmp_equal(GetEnumNumber(Entry.Value), Index))
		{
			return false;
		}
		++Index;
	}
	return true;
}

/** Returns true if every value that TEnumNames<EnumType> has has a name that is not empty. */
template <typename EnumType>
	requires THasEnumNames<EnumType>
constexpr bool AreEnumNamesGiven()
{
	for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
	{
		if (Entry.Name.empty())
		{
			return false;
		}
	}
	return true;
}

/** Returns true if no two values that TEnumNames<EnumType> has have the same name. */
template <typename EnumType>
	requires THasEnumNames<EnumType>
constexpr bool AreEnumNamesDistinct()
{
	const std::size_t Count = std::size(TEnumNames<EnumType>::Values);
	for (std::size_t First = 0; First < Count; ++First)
	{
		for (std::size_t Second = First + 1; Second < Count; ++Second)
		{
			if (TEnumNames<EnumType>::Values[First].Name == TEnumNames<EnumType>::Values[Second].Name)
			{
				return false;
			}
		}
	}
	return true;
}
