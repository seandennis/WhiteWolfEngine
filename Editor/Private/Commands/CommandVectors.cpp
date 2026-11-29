#include "Commands/CommandVectors.h"

#include "Commands/CommandArguments.h"
#include "Reflection/PropertyValueTraits.h"

#include <glm/geometric.hpp>

#include <algorithm>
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
	const double Largest = bIsVector && IsFinite(Direction)
		? std::max({std::abs(Direction.x), std::abs(Direction.y), std::abs(Direction.z)})
		: 0.0;
	if (Largest <= 0.0)
	{
		OutError =
			std::format("{} must be a direction: three finite numbers that are not all zero, as [x, y, z].", Name);
		return false;
	}
	// Divided by its largest coordinate first, the vector is from one to the root of three long, so that its length
	// neither overflows nor underflows, whatever length the direction was given with.
	const FVector Scaled = Direction / Largest;
	OutDirection = Scaled / glm::length(Scaled);
	return true;
}
