#include "Commands/AssetPlacement.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPath.h"
#include "Core/FileHelper.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

std::string FAssetPlacement::GetEntityName(const FAssetPath& Path, EContentKind Kind)
{
	// A sky light and a shape that the engine has built in are named as the toolbar's Add menu names them.
	if (Kind == EContentKind::Environment)
	{
		return "Sky Light";
	}
	if (FAssetManager::IsBuiltInFile(Path.File) && !Path.Key.empty())
	{
		return Path.Key;
	}
	return FFileHelper::PathToUtf8(FFileHelper::PathFromUtf8(Path.File).stem());
}

FVector FAssetPlacement::FindRestingLocation(
	const FBox& Bounds, const FVector& Point, const std::optional<FVector>& UnitNormal)
{
	if (!UnitNormal.has_value())
	{
		return Point;
	}

	// How far the box reaches from its middle against the normal: the half of each side, as much of it as lies along
	// the normal. The middle goes that far from the surface, and the origin with it. An empty box has no size and its
	// middle at the origin, which leaves the origin at Point.
	const FVector& Normal = *UnitNormal;
	const FVector HalfSize = Bounds.GetSize() * 0.5;
	const double Reach = glm::dot(glm::abs(Normal), HalfSize);
	return Point + Normal * Reach - Bounds.GetCenter();
}
