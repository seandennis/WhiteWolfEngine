#include "Rendering/SceneRayCast.h"

#include "Math/Ray.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <span>
#include <vector>

namespace
{
	/**
	 * Adds an entity and the entities below it to a list, parents before children, leaving out a hidden one with
	 * everything below it.
	 */
	void AddShownEntities(
		const WEntity& Entity, std::span<const int64> HiddenEntities, std::vector<const WEntity*>& OutEntities)
	{
		if (std::ranges::find(HiddenEntities, Entity.GetId()) != HiddenEntities.end())
		{
			return;
		}
		OutEntities.push_back(&Entity);
		for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
		{
			if (IsValid(Child.Get()))
			{
				AddShownEntities(*Child, HiddenEntities, OutEntities);
			}
		}
	}
}

std::optional<FSceneRayHit> FSceneRayCast::FindFirstHit(
	const WScene& Scene, const FRay& Ray, std::span<const int64> HiddenEntities)
{
	std::vector<const WEntity*> Entities;
	for (const TObjectPtr<WEntity>& Root : Scene.GetRootEntities())
	{
		if (IsValid(Root.Get()))
		{
			AddShownEntities(*Root, HiddenEntities, Entities);
		}
	}

	std::optional<FSceneRayHit> First;
	for (const WEntity* const Entity : Entities)
	{
		for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
		{
			const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Component.Get());
			if (!IsValid(Mesh))
			{
				continue;
			}

			FVector3f Normal(0.0f);
			const std::optional<double> Distance = Mesh->IntersectRay(Ray, &Normal);
			if (Distance.has_value() && (!First.has_value() || *Distance < First->Distance))
			{
				First = FSceneRayHit{Mesh, *Distance, Normal};
			}
		}
	}
	return First;
}
