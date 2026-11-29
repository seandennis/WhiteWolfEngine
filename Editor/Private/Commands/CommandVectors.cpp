#include "Commands/CommandVectors.h"

#include "Commands/CommandArguments.h"
#include "Reflection/PropertyValueTraits.h"

#include <glm/geometric.hpp>

#include <cmath>
#include <format>

namespace
{
	/** Returns true if every coordinate of a vector is a finite number. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}
}

bool FCommandVectors::ReadPosition(
	const FCommandArguments& Arguments, std::string_view Name, FVector& OutPosition, std::string& OutError)
{
	std::string Reason;
	const bool bIsVector = TPropertyValueTraits<FVector>::FromJson(Arguments.GetJson(Name), OutPosition, Reason);
	const bool bIsPosition = bIsVector && IsFinite(OutPosition);
	if (!bIsPosition)
	{
		OutError = std::format("{} must be a position: three finite numbers, as [x, y, z].", Name);
	}
	return bIsPosition;
}

bool FCommandVectors::ReadDirection(
	const FCommandArguments& Arguments, std::string_view Name, FVector& OutDirection, std::string& OutError)
{
	std::string Reason;
	FVector Direction(0.0);
	const bool bIsVector = TPropertyValueTraits<FVector>::FromJson(Arguments.GetJson(Name), Direction, Reason);
	// The length too has to be a finite number above zero: of coordinates near the largest doubles, it overflows.
	const double Length = bIsVector && IsFinite(Direction) ? glm::length(Direction) : 0.0;
	const bool bIsDirection = std::isfinite(Length) && Length > 0.0;
	if (!bIsDirection)
	{
		OutError =
			std::format("{} must be a direction: three finite numbers that are not all zero, as [x, y, z].", Name);
		return false;
	}
	OutDirection = Direction / Length;
	return true;
}
