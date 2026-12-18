#include "MeshSurface.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <tuple>

namespace
{
	/** The index of the front in the arrays of a triangle's sides. */
	constexpr std::size_t FrontIndex = 0;

	/** The index of the back in the arrays of a triangle's sides. */
	constexpr std::size_t BackIndex = 1;

	/** Returns the index of a side in the arrays of a triangle's sides. */
	std::size_t GetSideIndex(EMeshSide Side)
	{
		return Side == EMeshSide::Front ? FrontIndex : BackIndex;
	}

	/** Returns the key of an edge between two places, the lower first. */
	std::array<std::size_t, 2> MakeEdgeKey(std::size_t First, std::size_t Second)
	{
		return {std::min(First, Second), std::max(First, Second)};
	}

	/** Returns the coordinates of a corner, to order corners by and to find those at one place. */
	std::tuple<double, double, double> GetCoordinates(const FVector& Corner)
	{
		return std::make_tuple(Corner.x, Corner.y, Corner.z);
	}

	/**
	 * Returns whether a surface that goes on from an edge at an angle is flat there, or bends up toward a side by less
	 * than a half turn, seen from that side.
	 *
	 * @param Bend The angle about the edge at which the surface goes on, in radians: 0 where it goes on flat, up to pi
	 * where it bends up toward the front until it folds back onto the triangle, and down to -pi toward the back.
	 * @param SideSign 1 for the front, -1 for the back.
	 */
	bool IsInnerBend(double Bend, double SideSign)
	{
		const double TowardSide = Bend * SideSign;
		return TowardSide >= -FMeshSurface::FlatAngle && TowardSide <= std::numbers::pi - FMeshSurface::FlatAngle;
	}
}

/**
 * Which triangles meet at each edge and at each place, in flat lists rather than in maps with a node for each edge or
 * place: the making of a surface reads them, and the surface does not keep them.
 */
struct FMeshSurface::FNeighbours
{
	/** In EdgeOthers, an edge that not exactly two edges of triangles lie on. */
	static constexpr int32 NotSharedByTwo = -1;

	/**
	 * For each triangle and each of its edges, the other triangle where exactly two edges of triangles lie on it, which
	 * is the triangle itself where both are its own; NotSharedByTwo where fewer or more do, and at an edge of no
	 * length.
	 */
	std::vector<std::array<int32, 3>> EdgeOthers;

	/** Where the triangles of each place begin in PlaceTriangles, and after the last place where its triangles end. */
	std::vector<std::size_t> PlaceStarts;

	/** The triangles that have a corner at each place, each once and in the order of their numbers, place by place. */
	std::vector<int32> PlaceTriangles;

	/** Returns whether a corner of a triangle is the first of its corners at its place: it is at a place once. */
	static bool IsFirstAtPlace(const FTriangle& Triangle, std::size_t Corner)
	{
		const std::size_t Place = Triangle.Places[Corner];
		return (Corner < 1 || Triangle.Places[0] != Place) && (Corner < 2 || Triangle.Places[1] != Place);
	}

	/** Returns the triangles that have a corner at a place, in the order of their numbers. */
	std::span<const int32> FindAtPlace(std::size_t Place) const
	{
		return std::span<const int32>(PlaceTriangles)
			.subspan(PlaceStarts[Place], PlaceStarts[Place + 1] - PlaceStarts[Place]);
	}

	/**
	 * Returns whether exactly two edges of triangles lie on the edge of a triangle between two of its places, which
	 * are not one.
	 */
	bool IsSharedByTwo(const FTriangle& Triangle, int32 Number, std::size_t From, std::size_t To) const
	{
		const std::array<std::size_t, 2> Ends = MakeEdgeKey(From, To);
		for (std::size_t Edge = 0; Edge < 3; ++Edge)
		{
			if (MakeEdgeKey(Triangle.Places[Edge], Triangle.Places[(Edge + 1) % 3]) == Ends)
			{
				return EdgeOthers[static_cast<std::size_t>(Number)][Edge] != NotSharedByTwo;
			}
		}
		WW_CHECKF(false, "A triangle of a mesh surface has no edge between the places {} and {}", From, To);
		return false;
	}
};

FMeshSurface::FMeshSurface(const std::vector<FVector>& Corners, const std::vector<uint32>& Indices)
{
	WW_CHECKF(Indices.size() % 3 == 0, "A mesh surface needs whole triangles, not {} indices", Indices.size());
	// Corners at one place are found by ordering the corners by their coordinates, and each place is numbered in the
	// order in which its first corner comes.
	std::vector<std::size_t> Order(Corners.size());
	for (std::size_t Corner = 0; Corner < Order.size(); ++Corner)
	{
		Order[Corner] = Corner;
	}
	std::ranges::stable_sort(Order, {}, [&Corners](std::size_t Corner) { return GetCoordinates(Corners[Corner]); });
	// For each corner the first corner at its place, which is the first of its run in the order.
	std::vector<std::size_t> FirstAtPlace(Corners.size());
	for (std::size_t Position = 0; Position < Order.size(); ++Position)
	{
		const bool bIsNewPlace =
			Position == 0 || GetCoordinates(Corners[Order[Position - 1]]) < GetCoordinates(Corners[Order[Position]]);
		FirstAtPlace[Order[Position]] = bIsNewPlace ? Order[Position] : FirstAtPlace[Order[Position - 1]];
	}
	std::vector<std::size_t> CornerPlaces(Corners.size());
	for (std::size_t Corner = 0; Corner < Corners.size(); ++Corner)
	{
		if (FirstAtPlace[Corner] == Corner)
		{
			CornerPlaces[Corner] = Places.size();
			Places.push_back(Corners[Corner]);
		}
		else
		{
			CornerPlaces[Corner] = CornerPlaces[FirstAtPlace[Corner]];
		}
	}

	// Every edge of every triangle that has a length, by the places of its ends, the lower first, then the triangle
	// and the edge's index in it.
	std::vector<std::tuple<std::array<std::size_t, 2>, int32, std::size_t>> Edges;
	Edges.reserve(Indices.size());
	FNeighbours Neighbours;
	Neighbours.PlaceStarts.assign(Places.size() + 1, 0);
	Triangles.reserve(Indices.size() / 3);
	for (std::size_t Index = 0; Index < Indices.size(); Index += 3)
	{
		const int32 Number = static_cast<int32>(Triangles.size());
		FTriangle Triangle;
		for (std::size_t Corner = 0; Corner < 3; ++Corner)
		{
			const uint32 CornerIndex = Indices[Index + Corner];
			WW_CHECKF(CornerIndex < Corners.size(),
				"A triangle of a mesh surface names the corner {} of {}",
				CornerIndex,
				Corners.size());
			Triangle.Corners[Corner] = CornerIndex;
			Triangle.Places[Corner] = CornerPlaces[CornerIndex];
		}
		const FVector& First = Places[Triangle.Places[0]];
		const FVector Cross = glm::cross(Places[Triangle.Places[1]] - First, Places[Triangle.Places[2]] - First);
		const double Area = glm::length(Cross);
		if (Area > 0.0 && std::isfinite(Area))
		{
			Triangle.Normal = Cross / Area;
			for (std::size_t Edge = 0; Edge < 3; ++Edge)
			{
				const FVector Along = Places[Triangle.Places[(Edge + 1) % 3]] - Places[Triangle.Places[Edge]];
				Triangle.Inward[Edge] = glm::normalize(glm::cross(Triangle.Normal, Along));
			}
		}
		for (std::size_t Edge = 0; Edge < 3; ++Edge)
		{
			const std::size_t From = Triangle.Places[Edge];
			const std::size_t To = Triangle.Places[(Edge + 1) % 3];
			// A triangle that has two corners at one place has an edge of no length there, which joins nothing.
			if (From != To)
			{
				Edges.emplace_back(MakeEdgeKey(From, To), Number, Edge);
			}
			if (FNeighbours::IsFirstAtPlace(Triangle, Edge))
			{
				++Neighbours.PlaceStarts[From + 1];
			}
		}
		Triangles.push_back(Triangle);
	}

	std::ranges::sort(Edges);
	Neighbours.EdgeOthers.assign(
		Triangles.size(), {FNeighbours::NotSharedByTwo, FNeighbours::NotSharedByTwo, FNeighbours::NotSharedByTwo});
	for (std::size_t First = 0; First < Edges.size();)
	{
		std::size_t End = First + 1;
		while (End < Edges.size() && std::get<0>(Edges[End]) == std::get<0>(Edges[First]))
		{
			++End;
		}
		if (End - First == 2)
		{
			const int32 Triangle = std::get<1>(Edges[First]);
			const int32 OtherTriangle = std::get<1>(Edges[First + 1]);
			Neighbours.EdgeOthers[static_cast<std::size_t>(Triangle)][std::get<2>(Edges[First])] = OtherTriangle;
			Neighbours.EdgeOthers[static_cast<std::size_t>(OtherTriangle)][std::get<2>(Edges[First + 1])] = Triangle;
		}
		First = End;
	}

	// The triangles of each place, put where the counts of the places before it end, in the order of their numbers.
	for (std::size_t Place = 0; Place < Places.size(); ++Place)
	{
		Neighbours.PlaceStarts[Place + 1] += Neighbours.PlaceStarts[Place];
	}
	Neighbours.PlaceTriangles.resize(Neighbours.PlaceStarts.back());
	std::vector<std::size_t> PlaceFilled(Neighbours.PlaceStarts.begin(), Neighbours.PlaceStarts.end() - 1);
	for (std::size_t Number = 0; Number < Triangles.size(); ++Number)
	{
		for (std::size_t Corner = 0; Corner < 3; ++Corner)
		{
			if (FNeighbours::IsFirstAtPlace(Triangles[Number], Corner))
			{
				Neighbours.PlaceTriangles[PlaceFilled[Triangles[Number].Places[Corner]]++] = static_cast<int32>(Number);
			}
		}
	}
	FindInnerFeatures(Neighbours);

	// The first triangle of each three indices, as the triangles come in the order of their numbers among those with
	// the same indices.
	TrianglesByCorners.resize(Triangles.size());
	for (std::size_t Number = 0; Number < Triangles.size(); ++Number)
	{
		TrianglesByCorners[Number] = static_cast<int32>(Number);
	}
	const auto GetCorners = [this](int32 Number) -> const std::array<uint32, 3>&
	{
		return Triangles[static_cast<std::size_t>(Number)].Corners;
	};
	std::ranges::stable_sort(TrianglesByCorners, {}, GetCorners);
	const auto Repeated = std::ranges::unique(TrianglesByCorners, {}, GetCorners);
	TrianglesByCorners.erase(Repeated.begin(), Repeated.end());
	TrianglesByCorners.shrink_to_fit();
}

int32 FMeshSurface::GetTriangleCount() const
{
	return static_cast<int32>(Triangles.size());
}

std::optional<int32> FMeshSurface::FindTriangle(uint32 First, uint32 Second, uint32 Third) const
{
	const std::array<uint32, 3> Corners = {First, Second, Third};
	const auto GetCorners = [this](int32 Number) -> const std::array<uint32, 3>&
	{
		return Triangles[static_cast<std::size_t>(Number)].Corners;
	};
	const auto Found = std::ranges::lower_bound(TrianglesByCorners, Corners, {}, GetCorners);
	if (Found == TrianglesByCorners.end() || GetCorners(*Found) != Corners)
	{
		return std::nullopt;
	}
	return *Found;
}

const FVector& FMeshSurface::GetNormal(int32 Triangle) const
{
	return FindByNumber(Triangle).Normal;
}

bool FMeshSurface::IsInnerEdge(int32 Triangle, int32 Edge, EMeshSide Side) const
{
	WW_CHECKF(Edge >= 0 && Edge < 3, "A triangle has no edge {}", Edge);
	return FindByNumber(Triangle).InnerEdges[static_cast<std::size_t>(Edge)][GetSideIndex(Side)];
}

bool FMeshSurface::IsInnerCorner(int32 Triangle, int32 Corner, EMeshSide Side) const
{
	WW_CHECKF(Corner >= 0 && Corner < 3, "A triangle has no corner {}", Corner);
	return FindByNumber(Triangle).InnerCorners[static_cast<std::size_t>(Corner)][GetSideIndex(Side)];
}

FVector FMeshSurface::MendNormal(int32 Triangle, const FVector& Point, const FVector& Normal) const
{
	const FTriangle& Touched = FindByNumber(Triangle);
	const double NormalAlong = glm::dot(Normal, Touched.Normal);
	// A triangle without an area has a normal of zero, which says no side either.
	if (NormalAlong == 0.0 || !std::isfinite(NormalAlong))
	{
		return Normal;
	}
	const double SideSign = NormalAlong > 0.0 ? 1.0 : -1.0;
	const std::size_t Side = NormalAlong > 0.0 ? FrontIndex : BackIndex;
	const std::size_t OtherSide = NormalAlong > 0.0 ? BackIndex : FrontIndex;
	// A normal that lies in the plane of the triangle is of a contact beside it as much as on either side.
	const bool bIsInPlane = std::abs(NormalAlong) <= std::sin(FlatAngle);

	std::array<bool, 3> bIsAtEdge = {false, false, false};
	int32 EdgeCount = 0;
	for (std::size_t Edge = 0; Edge < 3; ++Edge)
	{
		// Below zero beyond the edge, where a contact of the edge or of a corner on it is found too.
		const double Inside = glm::dot(Point - Places[Touched.Places[Edge]], Touched.Inward[Edge]);
		bIsAtEdge[Edge] = Inside <= FeatureDistance;
		EdgeCount += bIsAtEdge[Edge] ? 1 : 0;
	}

	// Whether the feature that the point is at is inner for each side, the front first.
	std::array<bool, 2> bIsInner = {false, false};
	// The angle by which the surface bends away from the contact's side at the edge that the point is at, if any.
	double RidgeAngle = 0.0;
	FVector Outward(0.0);
	if (EdgeCount == 1)
	{
		const std::size_t Edge = static_cast<std::size_t>(std::ranges::find(bIsAtEdge, true) - bIsAtEdge.begin());
		bIsInner = Touched.InnerEdges[Edge];
		RidgeAngle = Touched.RidgeAngles[Edge][Side];
		Outward = -Touched.Inward[Edge];
	}
	else if (EdgeCount == 2)
	{
		// The two edges after the one that the point is not at meet at the corner two after it: the edges 1 and 2
		// at the corner 2, the edges 2 and 0 at the corner 0, and the edges 0 and 1 at the corner 1.
		const std::size_t NotAtEdge = static_cast<std::size_t>(std::ranges::find(bIsAtEdge, false) - bIsAtEdge.begin());
		bIsInner = Touched.InnerCorners[(NotAtEdge + 2) % 3];
	}
	else if (EdgeCount == 3)
	{
		// A triangle so small that the point is near all its edges: the point is at its nearest corner.
		std::size_t Nearest = 0;
		for (std::size_t Corner = 1; Corner < 3; ++Corner)
		{
			const double ToCorner = glm::length(Point - Places[Touched.Places[Corner]]);
			if (ToCorner < glm::length(Point - Places[Touched.Places[Nearest]]))
			{
				Nearest = Corner;
			}
		}
		bIsInner = Touched.InnerCorners[Nearest];
	}
	// Beside an edge or a corner that is outer for the other side, as beside the edge of a step, the contact is of
	// that side as much as of this one, where its normal is one that the surface has.
	const bool bIsOfOuterSide = bIsInPlane && !bIsInner[OtherSide];
	const FVector SideNormal = Touched.Normal * SideSign;
	if (bIsInner[Side] && !bIsOfOuterSide)
	{
		return SideNormal;
	}
	// At an edge where the surface bends away, as at a ridge, the surface pushes along the normal of one of the two
	// triangles or one between them, turned about the edge from this triangle's by no more than the bend: Bullet's may
	// lean back over the edge, which slows what slides across it, or beyond the other triangle's.
	if (RidgeAngle > 0.0 && !bIsInPlane)
	{
		const double Turned = std::atan2(glm::dot(Normal, Outward), glm::dot(Normal, SideNormal));
		if (Turned < 0.0)
		{
			return SideNormal;
		}
		if (Turned > RidgeAngle)
		{
			return SideNormal * std::cos(RidgeAngle) + Outward * std::sin(RidgeAngle);
		}
	}
	return Normal;
}

const FMeshSurface::FTriangle& FMeshSurface::FindByNumber(int32 Triangle) const
{
	WW_CHECKF(Triangle >= 0 && Triangle < GetTriangleCount(),
		"A mesh surface of {} triangles has no triangle {}",
		GetTriangleCount(),
		Triangle);
	return Triangles[static_cast<std::size_t>(Triangle)];
}

void FMeshSurface::FindInnerFeatures(const FNeighbours& Neighbours)
{
	const double FlatSine = std::sin(FlatAngle);
	const auto HasArea = [this](int32 Triangle)
	{
		return Triangles[static_cast<std::size_t>(Triangle)].Normal != FVector(0.0);
	};

	for (std::size_t Number = 0; Number < Triangles.size(); ++Number)
	{
		FTriangle& Triangle = Triangles[Number];
		if (!HasArea(static_cast<int32>(Number)))
		{
			continue;
		}
		for (std::size_t Edge = 0; Edge < 3; ++Edge)
		{
			const std::size_t From = Triangle.Places[Edge];
			const std::size_t To = Triangle.Places[(Edge + 1) % 3];
			const int32 Other = Neighbours.EdgeOthers[Number][Edge];
			if (Other == FNeighbours::NotSharedByTwo || !HasArea(Other))
			{
				continue;
			}
			// The corner of the other triangle that is not on the edge, which the surface goes on to.
			const std::array<std::size_t, 3>& OtherPlaces = Triangles[static_cast<std::size_t>(Other)].Places;
			const auto Beyond = std::ranges::find_if(
				OtherPlaces, [From, To](std::size_t Place) { return Place != From && Place != To; });
			const FVector Onward = Places[*Beyond] - Places[From];
			// Measured from straight on, away from the inside of the triangle, toward its front.
			const double Bend = std::atan2(glm::dot(Onward, Triangle.Normal), -glm::dot(Onward, Triangle.Inward[Edge]));
			Triangle.InnerEdges[Edge][FrontIndex] = IsInnerBend(Bend, 1.0);
			Triangle.InnerEdges[Edge][BackIndex] = IsInnerBend(Bend, -1.0);
			// Away from the front where the surface goes on toward the back, and the other way round.
			Triangle.RidgeAngles[Edge][FrontIndex] = -Bend > FlatAngle ? -Bend : 0.0;
			Triangle.RidgeAngles[Edge][BackIndex] = Bend > FlatAngle ? Bend : 0.0;
		}
	}

	for (FTriangle& Triangle : Triangles)
	{
		if (Triangle.Normal == FVector(0.0))
		{
			continue;
		}
		for (std::size_t Corner = 0; Corner < 3; ++Corner)
		{
			const std::size_t Place = Triangle.Places[Corner];
			// The two edges of the triangle that meet at the corner: the one before it and the one from it.
			const std::size_t Before = (Corner + 2) % 3;
			std::array<bool, 2> bIsInner = {
				Triangle.InnerEdges[Before][FrontIndex] && Triangle.InnerEdges[Corner][FrontIndex],
				Triangle.InnerEdges[Before][BackIndex] && Triangle.InnerEdges[Corner][BackIndex]};
			for (const int32 Other : Neighbours.FindAtPlace(Place))
			{
				for (const std::size_t OtherPlace : Triangles[static_cast<std::size_t>(Other)].Places)
				{
					if (OtherPlace == Place)
					{
						continue;
					}
					if (!Neighbours.IsSharedByTwo(Triangles[static_cast<std::size_t>(Other)], Other, Place, OtherPlace))
					{
						bIsInner = {false, false};
						continue;
					}
					const FVector Onward = Places[OtherPlace] - Places[Place];
					const double Rise = glm::dot(Onward, Triangle.Normal) / glm::length(Onward);
					bIsInner[FrontIndex] = bIsInner[FrontIndex] && Rise >= -FlatSine;
					bIsInner[BackIndex] = bIsInner[BackIndex] && -Rise >= -FlatSine;
				}
			}
			Triangle.InnerCorners[Corner] = bIsInner;
		}
	}
}
