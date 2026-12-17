#pragma once

#include "CoreMinimal.h"

#include <string_view>

/** A value of an enum and the name that it is saved and shown by: one line of a TEnumNames (Reflection/EnumNames.h). */
template <typename EnumType>
struct TEnumValueName
{
	/** The value. */
	EnumType Value{};

	/** Its name, which scene files hold and commands take for the value: by custom the name it has in the code. */
	std::string_view Name;
};
