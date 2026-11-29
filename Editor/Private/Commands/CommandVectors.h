#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <string>
#include <string_view>

class FCommandArguments;

/** Reads the arguments of commands that are positions and directions, as [x, y, z]. */
class FCommandVectors
{
public:
	/**
	 * Reads an argument that is a position: three finite numbers.
	 *
	 * @param Name The argument, which the command has to have been given: a Json parameter.
	 * @param OutError Receives the command's failure, a whole sentence that names the argument, if it is no position.
	 * @return False if the argument is no position, leaving OutPosition as it was or with part of the argument.
	 */
	static bool ReadPosition(
		const FCommandArguments& Arguments, std::string_view Name, FVector& OutPosition, std::string& OutError);

	/**
	 * Reads an argument that is a direction: three finite numbers that are not all zero, of any length. It is made a
	 * unit long, in double precision.
	 *
	 * @param Name The argument, which the command has to have been given: a Json parameter.
	 * @param OutError Receives the command's failure, a whole sentence that names the argument, if it is no direction.
	 * @return False if the argument is no direction, leaving OutDirection as it was or with part of the argument.
	 */
	static bool ReadDirection(
		const FCommandArguments& Arguments, std::string_view Name, FVector& OutDirection, std::string& OutError);
};
