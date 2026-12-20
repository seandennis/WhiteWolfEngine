#pragma once

#include "Core/CoreTypes.h"
#include "Math/Vector.h"

#include <optional>

/**
 * A sector of the world: a cube of SectorSize metres along each axis, named by three 64-bit integers.
 *
 * A scene measures the places of its entities from the sector that is its world origin, so that places stay small
 * and precise wherever in a very large world the scene is. Sector (0, 0, 0) has its corner, and so its origin, at
 * the origin of the world; sector (1, 0, 0) is SectorSize metres from it along +X. A place is then a sector and a
 * local position, in metres from the sector's origin, as a script reads an absolute place.
 *
 * The size is a power of two and a whole number of metres: moving the origin by whole sectors moves every local
 * place by whole metres, which leaves a place exactly on the grid of double precision wherever the moved place is
 * no further from the origin than it was.
 */
struct FWorldSector
{
	/** The length of a side of a sector, in metres. */
	static constexpr double SectorSize = 1024.0;

	/**
	 * The most sectors that two sectors may be apart along an axis for FindShift to give the metres between them:
	 * 2^43 sectors, 2^53 metres. Beyond it, whole metres are no longer exact in double precision.
	 */
	static constexpr int64 MaxShiftSectors = int64{1} << 43;

	/**
	 * The furthest from sector zero, along each axis, that FindNearest gives a sector: 2^62. A sector found there can
	 * be moved by any shift that FindShift accepts and stay within the range of a 64-bit integer.
	 */
	static constexpr int64 MaxNearestSector = int64{1} << 62;

	int64 X = 0;
	int64 Y = 0;
	int64 Z = 0;

	/**
	 * Returns the metres that are added to a place measured from the origin of the sector From to measure it from the
	 * origin of the sector To: (From - To) times SectorSize along each axis, exact.
	 *
	 * @return Nothing where the difference along an axis is more than MaxShiftSectors either way, or is more than a
	 *         64-bit integer holds.
	 */
	ENGINE_API static std::optional<FVector> FindShift(const FWorldSector& From, const FWorldSector& To);

	/**
	 * Returns the sector whose origin is nearest to a place measured from the origin of the sector Origin, along each
	 * axis: Origin plus Local divided by SectorSize, rounded to the nearest whole number, and halfway to the higher, so
	 * that a place of the world on the plane halfway between two sectors has the same nearest sector whatever sector it
	 * is measured from. A scene that moves its origin to the sector found has the place from half a sector below it up
	 * to, but not, half a sector above, along each axis.
	 *
	 * @return Nothing where a coordinate of Local is not finite, or where the sector would be further than
	 *         MaxNearestSector from sector zero along an axis.
	 */
	ENGINE_API static std::optional<FWorldSector> FindNearest(const FWorldSector& Origin, const FVector& Local);

	bool operator==(const FWorldSector& Other) const = default;
};
