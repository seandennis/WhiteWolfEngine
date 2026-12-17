#include "Physics/MeshColliderComponent.h"

#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsShapeKind.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshVertex.h"

#include <cmath>
#include <format>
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

	// A mirror image turns the corners of every triangle around, which is put right so that the front of each
	// triangle is still the side that the renderer draws.
	std::vector<uint32> Indices = ShapeMesh->GetIndices();
	if (IsMirroring(Scale))
	{
		for (std::size_t Index = 0; Index + 2 < Indices.size(); Index += 3)
		{
			std::swap(Indices[Index + 1], Indices[Index + 2]);
		}
	}

	OutShape.Kind = EPhysicsShapeKind::Mesh;
	OutShape.Vertices = std::move(Vertices);
	OutShape.Indices = std::move(Indices);
	return true;
}
