#pragma once

#include "CoreMinimal.h"

#include <optional>
#include <string_view>

/**
 * Reads the text of a whole number as a user types it into a field of the user interface.
 *
 * Such a text is digits from 0 to 9, at least one, after one plus or minus sign or none, with spaces and tabs before
 * and after it. A text with anything else in it, as a point, is no whole number, and nothing is read from its beginning
 * alone. A number beyond a bound is that bound, however many digits it has.
 */
class FWholeNumberText
{
public:
	/**
	 * Returns the number that a text says.
	 *
	 * @param Lowest The lowest number there is, which a number below it is taken for.
	 * @param Highest The highest number there is, no lower than Lowest, which a number above it is taken for.
	 * @return The number, or nothing if the text is no whole number.
	 */
	EDITOR_API static std::optional<int64> ReadSigned(std::string_view Text, int64 Lowest, int64 Highest);

	/** As ReadSigned, for a type without a sign, whose lowest number is 0: a number below zero is taken for 0. */
	EDITOR_API static std::optional<uint64> ReadUnsigned(std::string_view Text, uint64 Highest);
};
