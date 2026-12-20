#include "Math/WorldSector.h"

#include <cmath>
#include <limits>

namespace
{
	/** Returns A - B, or nothing where the difference is more than a 64-bit integer holds. */
	std::optional<int64> SubtractSectors(int64 A, int64 B)
	{
		constexpr int64 Lowest = std::numeric_limits<int64>::min();
		constexpr int64 Highest = std::numeric_limits<int64>::max();
		const bool bOverflows = (B < 0 && A > Highest + B) || (B > 0 && A < Lowest + B);
		if (bOverflows)
		{
			return std::nullopt;
		}
		return A - B;
	}

	/** Returns A + B, or nothing where the sum is more than a 64-bit integer holds. */
	std::optional<int64> AddSectors(int64 A, int64 B)
	{
		constexpr int64 Lowest = std::numeric_limits<int64>::min();
		constexpr int64 Highest = std::numeric_limits<int64>::max();
		const bool bOverflows = (B > 0 && A > Highest - B) || (B < 0 && A < Lowest - B);
		if (bOverflows)
		{
			return std::nullopt;
		}
		return A + B;
	}

	/** Returns the metres from the sector To to the sector From along one axis, or nothing where they are too far. */
	std::optional<double> FindAxisShift(int64 From, int64 To)
	{
		const std::optional<int64> Difference = SubtractSectors(From, To);
		if (!Difference.has_value() || *Difference > FWorldSector::MaxShiftSectors ||
			*Difference < -FWorldSector::MaxShiftSectors)
		{
			return std::nullopt;
		}

		// At most 2^43 sectors of 2^10 metres: at most 2^53, which double precision holds exactly.
		return static_cast<double>(*Difference) * FWorldSector::SectorSize;
	}

	/** Returns the nearest sector along one axis, or nothing where the place is not finite or the sector too far. */
	std::optional<int64> FindAxisNearest(int64 Origin, double Local)
	{
		if (!std::isfinite(Local))
		{
			return std::nullopt;
		}

		// Dividing by a power of two and rounding are exact. The number of sectors is compared as a double before it is
		// converted, because converting one beyond the range of int64 is undefined.
		const double Sectors = std::round(Local / FWorldSector::SectorSize);
		const double Limit = static_cast<double>(FWorldSector::MaxNearestSector);
		if (Sectors > Limit || Sectors < -Limit)
		{
			return std::nullopt;
		}

		const std::optional<int64> Sum = AddSectors(Origin, static_cast<int64>(Sectors));
		if (!Sum.has_value() || *Sum > FWorldSector::MaxNearestSector || *Sum < -FWorldSector::MaxNearestSector)
		{
			return std::nullopt;
		}
		return Sum;
	}
}

std::optional<FVector> FWorldSector::FindShift(const FWorldSector& From, const FWorldSector& To)
{
	const std::optional<double> ShiftX = FindAxisShift(From.X, To.X);
	const std::optional<double> ShiftY = FindAxisShift(From.Y, To.Y);
	const std::optional<double> ShiftZ = FindAxisShift(From.Z, To.Z);
	if (!ShiftX.has_value() || !ShiftY.has_value() || !ShiftZ.has_value())
	{
		return std::nullopt;
	}
	return FVector(*ShiftX, *ShiftY, *ShiftZ);
}

std::optional<FWorldSector> FWorldSector::FindNearest(const FWorldSector& Origin, const FVector& Local)
{
	const std::optional<int64> NearestX = FindAxisNearest(Origin.X, Local.x);
	const std::optional<int64> NearestY = FindAxisNearest(Origin.Y, Local.y);
	const std::optional<int64> NearestZ = FindAxisNearest(Origin.Z, Local.z);
	if (!NearestX.has_value() || !NearestY.has_value() || !NearestZ.has_value())
	{
		return std::nullopt;
	}
	return FWorldSector{*NearestX, *NearestY, *NearestZ};
}
