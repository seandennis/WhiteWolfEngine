#include "MeshBoxCorners.h"

#include "MeshContactChoice.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace
{
	/**
	 * Returns whether a point of a triangle's plane is over the triangle: inside each of its edges, or on one, seen
	 * from a side, along which its corners run counter-clockwise from one side and clockwise from the other.
	 */
	bool IsOverTriangle(const std::array<FVector, 3>& Triangle, const FVector& Side, const FVector& Foot)
	{
		double Turn = 0.0;
		for (std::size_t Edge = 0; Edge < 3; ++Edge)
		{
			const double EdgeTurn =
				glm::dot(glm::cross(Triangle[(Edge + 1) % 3] - Triangle[Edge], Foot - Triangle[Edge]), Side);
			if (EdgeTurn != 0.0 && Turn != 0.0 && (EdgeTurn > 0.0) != (Turn > 0.0))
			{
				return false;
			}
			Turn = EdgeTurn != 0.0 ? EdgeTurn : Turn;
		}
		return true;
	}
}

FMeshBoxCorners::FMeshBoxCorners(
	const FVector& Middle, const std::array<FVector, 3>& Axes, const FVector& HalfLengths, double InMargin)
	: Margin(InMargin)
{
	const FVector Core(std::max(HalfLengths.x - InMargin, 0.0),
		std::max(HalfLengths.y - InMargin, 0.0),
		std::max(HalfLengths.z - InMargin, 0.0));
	for (int32 Corner = 0; Corner < CornerCount; ++Corner)
	{
		const double AlongFirst = (Corner & 1) != 0 ? Core.x : -Core.x;
		const double AlongSecond = (Corner & 2) != 0 ? Core.y : -Core.y;
		const double AlongThird = (Corner & 4) != 0 ? Core.z : -Core.z;
		CoreCorners[static_cast<std::size_t>(Corner)] =
			Middle + (Axes[0] * AlongFirst + Axes[1] * AlongSecond + Axes[2] * AlongThird);
	}
}

const std::array<FVector, FMeshBoxCorners::CornerCount>& FMeshBoxCorners::GetCoreCorners() const
{
	return CoreCorners;
}

int32 FMeshBoxCorners::FindOverTriangle(const std::array<FVector, 3>& Triangle,
	const FVector& Side,
	double Reach,
	std::array<FMeshBoxCorner, CornerCount>& OutCorners) const
{
	int32 Count = 0;
	for (const FVector& CoreCorner : CoreCorners)
	{
		// The point of the box as Bullet rounds it that is nearest the plane: the corner of its core, moved by the
		// margin toward the plane. The sharp corner of the box would be further out than any point of Bullet's box.
		const FVector Point = CoreCorner - Side * Margin;
		const double Distance = glm::dot(Point - Triangle[0], Side);
		const FVector Foot = Point - Side * Distance;
		if (Distance > Reach || !IsOverTriangle(Triangle, Side, Foot))
		{
			continue;
		}
		OutCorners[static_cast<std::size_t>(Count)] = FMeshBoxCorner{Point, Foot, Distance};
		++Count;
	}
	return Count;
}

double FMeshBoxCorners::DeepenBound(
	double Bound, const FVector& FoundNormal, const FVector& TriangleNormal, double Distance)
{
	const bool bIsFoundSideways = std::abs(glm::dot(FoundNormal, TriangleNormal)) < SidewaysCosine;
	return bIsFoundSideways ? std::min(Bound, Distance) : Bound;
}

bool FMeshBoxCorners::IsWithinBound(double Distance, double Bound)
{
	return Bound == NoBound || Distance >= Bound;
}

bool FMeshBoxCorners::IsGivenBy(
	const FVector& CornerPoint, const FVector& CornerNormal, const FVector& ContactPoint, const FVector& ContactNormal)
{
	const FVector Apart = ContactPoint - CornerPoint;
	return glm::dot(Apart, Apart) <= FMeshContactChoice::TouchDistance * FMeshContactChoice::TouchDistance &&
		glm::dot(ContactNormal, CornerNormal) >= FMeshContactChoice::GroupCosine;
}
