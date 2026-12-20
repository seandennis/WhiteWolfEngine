#include "Math/WorldSector.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <optional>

namespace
{
	constexpr int64 Lowest = std::numeric_limits<int64>::min();
	constexpr int64 Highest = std::numeric_limits<int64>::max();
	constexpr int64 MaxShift = FWorldSector::MaxShiftSectors;
	constexpr int64 MaxNearest = FWorldSector::MaxNearestSector;
	constexpr double Size = FWorldSector::SectorSize;

	/** A sector that is the same along all three axes. */
	FWorldSector MakeSector(int64 Coordinate)
	{
		return FWorldSector{Coordinate, Coordinate, Coordinate};
	}
}

TEST_SUITE("FWorldSector")
{
	TEST_CASE("A sector is 1,024 metres along each axis, and two sectors are equal where their coordinates are")
	{
		CHECK(FWorldSector::SectorSize == 1024.0);
		CHECK(FWorldSector::MaxShiftSectors == 8796093022208);
		CHECK(FWorldSector::MaxNearestSector == 4611686018427387904);
		CHECK(FWorldSector() == FWorldSector{0, 0, 0});
		CHECK(FWorldSector{1, 2, 3} == FWorldSector{1, 2, 3});
		CHECK_FALSE(FWorldSector{1, 2, 3} == FWorldSector{1, 2, 4});
		CHECK_FALSE(FWorldSector{1, 2, 3} == FWorldSector{0, 2, 3});
	}

	TEST_CASE("FindShift gives the metres from one sector's origin to another's along each axis")
	{
		CHECK(FWorldSector::FindShift(FWorldSector(), FWorldSector()) == FVector(0.0));
		CHECK(FWorldSector::FindShift(FWorldSector{1, 0, 0}, FWorldSector()) == FVector(Size, 0.0, 0.0));
		CHECK(FWorldSector::FindShift(FWorldSector(), FWorldSector{1, 0, 0}) == FVector(-Size, 0.0, 0.0));
		CHECK(FWorldSector::FindShift(FWorldSector{3, -2, 7}, FWorldSector{1, 5, 7}) ==
			FVector(2.0 * Size, -7.0 * Size, 0.0));
		// The same difference far from sector zero gives the same metres.
		CHECK(FWorldSector::FindShift(FWorldSector{Highest, Lowest, 0}, FWorldSector{Highest - 1, Lowest + 1, 0}) ==
			FVector(Size, -Size, 0.0));
	}

	TEST_CASE("FindShift gives MaxShiftSectors either way exactly, and nothing one sector past it")
	{
		const std::optional<FVector> Furthest = FWorldSector::FindShift(MakeSector(MaxShift), FWorldSector());
		REQUIRE(Furthest.has_value());
		CHECK(*Furthest == FVector(std::ldexp(1.0, 53)));
		const std::optional<FVector> FurthestBack = FWorldSector::FindShift(MakeSector(-MaxShift), FWorldSector());
		REQUIRE(FurthestBack.has_value());
		CHECK(*FurthestBack == FVector(-std::ldexp(1.0, 53)));
		// One whole sector short of the bound is exact as well: 2^53 - 1024, which a double holds.
		CHECK(FWorldSector::FindShift(MakeSector(MaxShift - 1), FWorldSector()) == FVector(std::ldexp(1.0, 53) - Size));

		CHECK_FALSE(FWorldSector::FindShift(MakeSector(MaxShift + 1), FWorldSector()).has_value());
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(-MaxShift - 1), FWorldSector()).has_value());
		CHECK_FALSE(FWorldSector::FindShift(FWorldSector(), MakeSector(MaxShift + 1)).has_value());
		CHECK_FALSE(FWorldSector::FindShift(FWorldSector(), MakeSector(-MaxShift - 1)).has_value());
	}

	TEST_CASE("FindShift gives nothing where one axis alone is too far, whatever the others are")
	{
		CHECK_FALSE(FWorldSector::FindShift(FWorldSector{MaxShift + 1, 0, 0}, FWorldSector()).has_value());
		CHECK_FALSE(FWorldSector::FindShift(FWorldSector{0, MaxShift + 1, 0}, FWorldSector()).has_value());
		CHECK_FALSE(FWorldSector::FindShift(FWorldSector{0, 0, -MaxShift - 1}, FWorldSector()).has_value());
		CHECK(FWorldSector::FindShift(FWorldSector{MaxShift, -MaxShift, 0}, FWorldSector()).has_value());
	}

	TEST_CASE("FindShift gives nothing where the difference is more than a 64-bit integer holds")
	{
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(Highest), MakeSector(Lowest)).has_value());
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(Lowest), MakeSector(Highest)).has_value());
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(Highest), MakeSector(-1)).has_value());
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(Lowest), MakeSector(1)).has_value());
		CHECK_FALSE(FWorldSector::FindShift(MakeSector(0), MakeSector(Lowest)).has_value());
		CHECK(FWorldSector::FindShift(MakeSector(Lowest), MakeSector(Lowest)) == FVector(0.0));
		CHECK(FWorldSector::FindShift(MakeSector(Highest), MakeSector(Highest)) == FVector(0.0));
	}

	TEST_CASE("FindNearest rounds a place to the nearest sector's origin, halfway to the higher")
	{
		const FWorldSector Origin{10, -20, 30};

		CHECK(FWorldSector::FindNearest(Origin, FVector(0.0)) == Origin);
		CHECK(FWorldSector::FindNearest(Origin, FVector(Size, -Size, 3.0 * Size)) == FWorldSector{11, -21, 33});
		// Half a sector up goes to the next sector, and half a sector down stays at the origin's.
		CHECK(FWorldSector::FindNearest(Origin, FVector(Size / 2.0, -Size / 2.0, 0.0)) == FWorldSector{11, -20, 30});
		// The double just below half a sector down goes to the sector below.
		const double JustPastHalfDown = std::nextafter(-Size / 2.0, -Size);
		CHECK(FWorldSector::FindNearest(Origin, FVector(0.0, JustPastHalfDown, 0.0)) == FWorldSector{10, -21, 30});
		// The doubles just inside either half stay.
		const double JustUnderHalf = std::nextafter(Size / 2.0, 0.0);
		CHECK(FWorldSector::FindNearest(Origin, FVector(JustUnderHalf, -JustUnderHalf, 0.0)) == Origin);
		CHECK(FWorldSector::FindNearest(Origin, FVector(1.5 * Size, -1.5 * Size, 2.4 * Size)) ==
			FWorldSector{12, -21, 32});
	}

	TEST_CASE("A place on the plane halfway between two sectors has one nearest sector from every origin")
	{
		// The same place of the world, measured from the sector (0, 0, 0) and from (1, -1, 1).
		const std::optional<FWorldSector> FromZero =
			FWorldSector::FindNearest(FWorldSector(), FVector(Size / 2.0, -Size / 2.0, 1.5 * Size));
		const std::optional<FWorldSector> FromOther =
			FWorldSector::FindNearest(FWorldSector{1, -1, 1}, FVector(-Size / 2.0, Size / 2.0, Size / 2.0));
		CHECK(FromZero == FWorldSector{1, 0, 2});
		CHECK(FromOther == FWorldSector{1, 0, 2});
	}

	TEST_CASE("FindNearest leaves a place within half a sector of the sector it finds")
	{
		const FWorldSector Origin{-5, 0, 7};
		for (const double Local : {0.0, 511.0, 512.0, 513.0, -512.0, -513.0, 1.0e6, -1.0e6, 1.0e13, -7.25e12})
		{
			INFO("Local: ", Local);
			const std::optional<FWorldSector> Nearest = FWorldSector::FindNearest(Origin, FVector(Local));
			REQUIRE(Nearest.has_value());
			const std::optional<FVector> Shift = FWorldSector::FindShift(Origin, *Nearest);
			REQUIRE(Shift.has_value());
			const FVector Remaining = FVector(Local) + *Shift;
			CHECK(std::abs(Remaining.x) <= Size / 2.0);
			CHECK(Remaining.x == Remaining.y);
			CHECK(Remaining.y == Remaining.z);
		}
	}

	TEST_CASE("FindNearest gives nothing for a place that is not finite")
	{
		const double Infinity = std::numeric_limits<double>::infinity();
		const double NotANumber = std::numeric_limits<double>::quiet_NaN();

		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(NotANumber, 0.0, 0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(0.0, Infinity, 0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(0.0, 0.0, -Infinity)).has_value());
		// Nor from an origin far from sector zero, from which any number of sectors could be within the bound.
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(Highest), FVector(NotANumber)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(MaxNearest), FVector(-Infinity)).has_value());
	}

	TEST_CASE("FindNearest gives a sector up to MaxNearestSector either way, and nothing one sector past it")
	{
		const double Bound = static_cast<double>(MaxNearest) * Size;

		CHECK(FWorldSector::FindNearest(FWorldSector(), FVector(Bound, -Bound, 0.0)) ==
			FWorldSector{MaxNearest, -MaxNearest, 0});
		CHECK(FWorldSector::FindNearest(MakeSector(MaxNearest - 1), FVector(Size, 0.0, -Size)) ==
			FWorldSector{MaxNearest, MaxNearest - 1, MaxNearest - 2});
		CHECK(FWorldSector::FindNearest(MakeSector(-MaxNearest + 1), FVector(-Size)) == MakeSector(-MaxNearest));

		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(MaxNearest), FVector(Size, 0.0, 0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(-MaxNearest), FVector(0.0, -Size, 0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(0.0, 0.0, 2.0 * Bound)).has_value());
		// A place far beyond what an int64 of sectors holds, and the largest double there is.
		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(1.0e300, 0.0, 0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(FWorldSector(), FVector(-std::numeric_limits<double>::max(), 0.0, 0.0))
						.has_value());
	}

	TEST_CASE("FindNearest gives nothing where an origin at the extremes of int64 would overflow, and a sector within")
	{
		// Without a step, an origin beyond MaxNearestSector is too far itself.
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(Highest), FVector(0.0)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(Lowest), FVector(0.0)).has_value());
		// A step that would overflow the sum is refused, not wrapped around.
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(Highest), FVector(Size)).has_value());
		CHECK_FALSE(FWorldSector::FindNearest(MakeSector(Lowest), FVector(-Size)).has_value());
		// A step that brings such an origin back within the bound is a sector like any other: 2^63 - 1 less 2^62.
		const double BackWithinBound = -static_cast<double>(MaxNearest) * Size;
		CHECK(FWorldSector::FindNearest(FWorldSector{Highest, 0, 0}, FVector(BackWithinBound, 0.0, 0.0)) ==
			FWorldSector{MaxNearest - 1, 0, 0});
	}
}
