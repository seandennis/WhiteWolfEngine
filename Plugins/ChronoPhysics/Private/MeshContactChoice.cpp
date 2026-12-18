#include "MeshContactChoice.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

namespace
{
	/**
	 * Returns two directions of unit length, square to each other and to a normal, which depend on the normal alone:
	 * the first is square to the axis of the world that the normal is least along, the first such axis of a tie.
	 */
	std::array<FVector, 2> MakePlaneAxes(const FVector& Normal)
	{
		const FVector Size = glm::abs(Normal);
		FVector Axis(1.0, 0.0, 0.0);
		if (Size.y < Size.x && Size.y <= Size.z)
		{
			Axis = FVector(0.0, 1.0, 0.0);
		}
		else if (Size.z < Size.x && Size.z < Size.y)
		{
			Axis = FVector(0.0, 0.0, 1.0);
		}
		const FVector First = glm::normalize(glm::cross(Normal, Axis));
		return {First, glm::cross(Normal, First)};
	}

	/** Returns the point of a contact on the mesh, which is half its distance beyond its point along its normal. */
	FVector FindSurfacePoint(const FMeshContact& Contact)
	{
		return Contact.Point + Contact.Normal * (Contact.Distance * 0.5);
	}
}

std::vector<int32> FMeshContactChoice::Choose(const std::vector<FMeshContact>& Contacts)
{
	std::vector<FVector> GroupNormals;
	std::vector<std::vector<std::size_t>> Groups;
	for (std::size_t Index = 0; Index < Contacts.size(); ++Index)
	{
		std::size_t Group = 0;
		while (Group < Groups.size() && glm::dot(Contacts[Index].Normal, GroupNormals[Group]) < GroupCosine)
		{
			++Group;
		}
		if (Group == Groups.size())
		{
			GroupNormals.push_back(Contacts[Index].Normal);
			Groups.emplace_back();
		}
		Groups[Group].push_back(Index);
	}

	std::vector<std::size_t> Deepests;
	for (const std::vector<std::size_t>& Members : Groups)
	{
		std::size_t Deepest = Members.front();
		for (const std::size_t Member : Members)
		{
			if (Contacts[Member].Distance < Contacts[Deepest].Distance)
			{
				Deepest = Member;
			}
		}
		Deepests.push_back(Deepest);
	}

	// Two groups that push opposite ways from one surface, the two sides of it, ask the solver to push the body both
	// ways, which no impulse does: of those, the side that the body is less deep in is the side that it came from.
	std::vector<bool> bIsLeftOut(Groups.size(), false);
	for (std::size_t First = 0; First < Groups.size(); ++First)
	{
		for (std::size_t Second = First + 1; Second < Groups.size(); ++Second)
		{
			const FMeshContact& FirstDeepest = Contacts[Deepests[First]];
			const FMeshContact& SecondDeepest = Contacts[Deepests[Second]];
			const bool bIsOpposite = glm::dot(GroupNormals[First], GroupNormals[Second]) < -GroupCosine;
			// How far the surface that the first pushes from lies beyond the one that the second pushes from, along
			// the first's normal: the room between them, which a body has none of between two sides of one surface.
			const double Room =
				glm::dot(FindSurfacePoint(FirstDeepest) - FindSurfacePoint(SecondDeepest), GroupNormals[First]);
			if (bIsOpposite && Room <= TouchDistance)
			{
				bIsLeftOut[SecondDeepest.Distance <= FirstDeepest.Distance ? Second : First] = true;
			}
		}
	}

	std::vector<bool> bIsChosen(Contacts.size(), false);
	for (std::size_t Group = 0; Group < Groups.size(); ++Group)
	{
		if (bIsLeftOut[Group])
		{
			continue;
		}
		const std::vector<std::size_t>& Members = Groups[Group];
		const std::size_t Deepest = Deepests[Group];
		bIsChosen[Deepest] = true;

		// The deepest bears, so that every direction has a contact that bears, at worst the deepest itself.
		const double BearingDistance = std::max(Contacts[Deepest].Distance, 0.0) + TouchDistance;
		const std::array<FVector, 2> Axes = MakePlaneAxes(GroupNormals[Group]);
		for (int32 DirectionIndex = 0; DirectionIndex < DirectionCount; ++DirectionIndex)
		{
			const double Angle = 2.0 * std::numbers::pi * static_cast<double>(DirectionIndex) / DirectionCount;
			const FVector Direction = Axes[0] * std::cos(Angle) + Axes[1] * std::sin(Angle);
			// The outermost of the contacts that bear and, beside it, never in its place, the outermost of those that
			// do not bear yet: the far end of a body that lands at a slant, which the solver holds to an approach of
			// no more than its distance within the sub-step, and which would otherwise have no contact until it is in.
			std::array<std::size_t, 2> Outermosts = {Deepest, Deepest};
			std::array<bool, 2> bHasOutermosts = {false, false};
			for (const std::size_t Member : Members)
			{
				const std::size_t Kind = Contacts[Member].Distance <= BearingDistance ? 0 : 1;
				const bool bIsFurtherOut =
					glm::dot(Contacts[Member].Point, Direction) > glm::dot(Contacts[Outermosts[Kind]].Point, Direction);
				if (!bHasOutermosts[Kind] || bIsFurtherOut)
				{
					Outermosts[Kind] = Member;
					bHasOutermosts[Kind] = true;
				}
			}
			bIsChosen[Outermosts[0]] = true;
			if (bHasOutermosts[1])
			{
				bIsChosen[Outermosts[1]] = true;
			}
		}
	}

	std::vector<int32> Chosen;
	for (std::size_t Index = 0; Index < Contacts.size(); ++Index)
	{
		if (bIsChosen[Index])
		{
			Chosen.push_back(static_cast<int32>(Index));
		}
	}
	return Chosen;
}
