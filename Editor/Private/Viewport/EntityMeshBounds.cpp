#include "Viewport/EntityMeshBounds.h"

#include "Object/ObjectGlobals.h"
#include "Object/ObjectPtr.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"

void FEntityMeshBounds::Add(const WEntity& Entity, FBox& Bounds)
{
	for (const TObjectPtr<WComponent>& Component : Entity.GetComponents())
	{
		if (const WStaticMeshComponent* const Mesh = Cast<WStaticMeshComponent>(Component.Get()))
		{
			Bounds.Add(Mesh->GetWorldBounds());
		}
	}
	for (const TObjectPtr<WEntity>& Child : Entity.GetChildren())
	{
		Add(*Child, Bounds);
	}
}
