#include "Physics/MeshColliderComponent.h"

#include "Math/Vector.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshVertex.h"

#include <glm/geometric.hpp>

#include <cmath>
#include <format>
#include <initializer_list>
#include <utility>
#include <vector>

namespace
{
	/**
	 * Returns true if a scale turns a shape into its mirror image: it is below zero along one axis or along all
	 * three. Below zero along two axes, it is a half turn and no mirror. This is the rule by which the renderer draws a
	 * mesh mirrored (IsMirroring in SceneRenderer.cpp, D-065), and the two have to stay the same, so that what
	 * collides is the side of a triangle that is drawn.
	 */
	bool IsMirroring(const FVector3f& Scale)
	{
		const int32 MirroredAxes = (Scale.x < 0.0f ? 1 : 0) + (Scale.y < 0.0f ? 1 : 0) + (Scale.z < 0.0f ? 1 : 0);
		return MirroredAxes % 2 == 1;
	}

	/**
	 * Returns true if a triangle has an area, worked out in double precision: false where its corners are in one place
	 * or, as far as that precision tells, in one line, as they are of every triangle that names a corner twice. Single
	 * precision would round the area of a long sliver away.
	 */
	bool HasArea(const FVector3f& First, const FVector3f& Second, const FVector3f& Third)
	{
		const FVector FirstCorner(First);
		const FVector Across = glm::cross(FVector(Second) - FirstCorner, FVector(Third) - FirstCorner);
		return Across != FVector(0.0);
	}
}

bool WMeshColliderComponent::SizeShape(const FVector3f& Scale, FPhysicsShape& OutShape, std::string& OutProblem) const
{
	const WStaticMesh* const ShapeMesh = Mesh.Get();
	if (ShapeMesh == nullptr || !ShapeMesh->HasGeometry())
	{
		OutProblem = "it has no mesh with triangles";
		return false;
	}
	if (Scale.x == 0.0f || Scale.y == 0.0f || Scale.z == 0.0f)
	{
		OutProblem =
			std::format("the scale of its entity, ({}, {}, {}), is zero along an axis, which flattens its mesh",
				Scale.x,
				Scale.y,
				Scale.z);
		return false;
	}

	std::vector<FVector3f> Vertices;
	Vertices.reserve(ShapeMesh->GetVertices().size());
	for (const FStaticMeshVertex& Vertex : ShapeMesh->GetVertices())
	{
		const FVector3f Position = Vertex.Position * Scale;
		if (!std::isfinite(Position.x) || !std::isfinite(Position.y) || !std::isfinite(Position.z))
		{
			OutProblem =
				std::format("its mesh at the scale of its entity, ({}, {}, {}), has a corner that is not finite",
					Scale.x,
					Scale.y,
					Scale.z);
			return false;
		}
		Vertices.push_back(Position);
	}

	// A triangle without an area has no surface to collide with, and a physics library may take it for something
	// else: Chrono points before the first corner for a triangle that names a corner twice (D-126). A mirror image
	// turns the corners of every triangle around, which is put right so that the front of each triangle is still the
	// side that the renderer draws.
	const std::vector<uint32>& MeshIndices = ShapeMesh->GetIndices();
	const bool bIsMirroring = IsMirroring(Scale);
	std::vector<uint32> Indices;
	Indices.reserve(MeshIndices.size());
	for (std::size_t Index = 0; Index + 2 < MeshIndices.size(); Index += 3)
	{
		const uint32 First = MeshIndices[Index];
		uint32 Second = MeshIndices[Index + 1];
		uint32 Third = MeshIndices[Index + 2];
		if (bIsMirroring)
		{
			std::swap(Second, Third);
		}
		if (HasArea(Vertices[First], Vertices[Second], Vertices[Third]))
		{
			Indices.insert(Indices.end(), {First, Second, Third});
		}
	}
	if (Indices.empty())
	{
		OutProblem = "no triangle of its mesh has an area: each names a corner twice or has its corners in one line";
		return false;
	}

	OutShape.Kind = EPhysicsShapeKind::Mesh;
	OutShape.Vertices = std::move(Vertices);
	OutShape.Indices = std::move(Indices);
	return true;
}
