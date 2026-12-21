#include "Scene/Entity.h"

#include "Object/Class.h"
#include "Scene/EndPlayReason.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"

#include <cmath>
#include <optional>
#include <utility>

const std::string& WEntity::GetName() const
{
	return Name;
}

void WEntity::SetName(const std::string& NewName)
{
	Name = NewName;
}

int64 WEntity::GetId() const
{
	return Id;
}

WScene* WEntity::GetScene() const
{
	return Scene;
}

WEntity* WEntity::GetParent() const
{
	return Parent;
}

const std::vector<TObjectPtr<WEntity>>& WEntity::GetChildren() const
{
	return Children;
}

bool WEntity::SetParent(WEntity* NewParent, ETransformRule TransformRule)
{
	if (!IsValid(this))
	{
		WW_LOG(LogScene, Warning, "SetParent: entity '{}' has been destroyed", Name);
		return false;
	}
	if (NewParent == Parent.Get())
	{
		return true;
	}
	if (NewParent != nullptr)
	{
		if (!IsValid(NewParent))
		{
			WW_LOG(LogScene, Warning, "SetParent: the new parent of entity '{}' has been destroyed", Name);
			return false;
		}
		if (NewParent->Scene.Get() != Scene.Get())
		{
			WW_LOG(LogScene,
				Warning,
				"SetParent: entity '{}' and its new parent '{}' are in different scenes",
				Name,
				NewParent->Name);
			return false;
		}
		if (NewParent == this || NewParent->IsDescendantOf(this))
		{
			WW_LOG(LogScene,
				Warning,
				"SetParent: entity '{}' cannot become a child of '{}', which is the entity itself or one of its "
				"descendants",
				Name,
				NewParent->Name);
			return false;
		}
	}

	const FTransform WorldTransform = GetWorldTransform();

	std::vector<TObjectPtr<WEntity>>* const OldSiblings = GetSiblings();
	if (OldSiblings != nullptr)
	{
		std::erase_if(*OldSiblings, [this](const TObjectPtr<WEntity>& Sibling) { return Sibling.Get() == this; });
	}

	Parent = NewParent;

	std::vector<TObjectPtr<WEntity>>* const NewSiblings = GetSiblings();
	if (NewSiblings != nullptr)
	{
		NewSiblings->push_back(this);
	}

	if (TransformRule == ETransformRule::KeepWorld)
	{
		SetWorldTransform(WorldTransform);
	}

	return true;
}

bool WEntity::IsDescendantOf(const WEntity* Other) const
{
	for (const WEntity* Ancestor = Parent; Ancestor != nullptr; Ancestor = Ancestor->Parent)
	{
		if (Ancestor == Other)
		{
			return true;
		}
	}

	return false;
}

const FTransform& WEntity::GetRelativeTransform() const
{
	return RelativeTransform;
}

void WEntity::SetRelativeTransform(const FTransform& NewTransform)
{
	RelativeTransform = NewTransform;
}

FTransform WEntity::GetWorldTransform() const
{
	const WEntity* const ParentEntity = Parent;
	return ParentEntity != nullptr ? FTransform::Combine(ParentEntity->GetWorldTransform(), RelativeTransform)
								   : RelativeTransform;
}

void WEntity::SetWorldTransform(const FTransform& NewTransform)
{
	const WEntity* const ParentEntity = Parent;
	RelativeTransform =
		ParentEntity != nullptr ? NewTransform.GetRelativeTransform(ParentEntity->GetWorldTransform()) : NewTransform;
}

FVector WEntity::GetWorldLocation() const
{
	return GetWorldTransform().Location;
}

void WEntity::SetWorldLocation(const FVector& NewLocation)
{
	FTransform WorldTransform = GetWorldTransform();
	WorldTransform.Location = NewLocation;
	SetWorldTransform(WorldTransform);
}

bool WEntity::GetAbsoluteLocation(FWorldSector& OutSector, FVector& OutLocation) const
{
	const WScene* const OwningScene = Scene;
	if (!IsValid(this) || OwningScene == nullptr)
	{
		WW_LOG(LogScene, Warning, "GetAbsoluteLocation: entity '{}' has been destroyed", Name);
		return false;
	}

	const FVector World = GetWorldLocation();
	const bool bIsFinite = std::isfinite(World.x) && std::isfinite(World.y) && std::isfinite(World.z);
	if (!bIsFinite)
	{
		WW_LOG(LogScene,
			Warning,
			"GetAbsoluteLocation: entity '{}' is at ({}, {}, {}), which is not a place",
			Name,
			World.x,
			World.y,
			World.z);
		return false;
	}

	const FWorldSector Origin = OwningScene->GetWorldOrigin();
	const std::optional<FWorldSector> Nearest = FWorldSector::FindNearest(Origin, World);
	if (!Nearest.has_value())
	{
		WW_LOG(LogScene,
			Warning,
			"GetAbsoluteLocation: entity '{}' is at ({}, {}, {}) from the sector [{}, {}, {}], "
			"in a sector further than {} sectors from sector zero along an axis",
			Name,
			World.x,
			World.y,
			World.z,
			Origin.X,
			Origin.Y,
			Origin.Z,
			FWorldSector::MaxNearestSector);
		return false;
	}

	// The sectors taken off are those that FindNearest went from the origin, which it found as a double and so are
	// exact as one, and no rounding of its own could give another. A multiple of a power of two is exact, and so is the
	// difference, which is at most half of it (Sterbenz). Along an axis where no sector is taken off, the place is
	// given as it is, a zero below zero too.
	const auto ToSector = [](double Coordinate, int64 NearestSector, int64 OriginSector)
	{
		const double Sectors = static_cast<double>(NearestSector - OriginSector);
		return Sectors == 0.0 ? Coordinate : Coordinate - Sectors * FWorldSector::SectorSize;
	};
	OutSector = *Nearest;
	OutLocation = FVector(ToSector(World.x, Nearest->X, Origin.X),
		ToSector(World.y, Nearest->Y, Origin.Y),
		ToSector(World.z, Nearest->Z, Origin.Z));
	return true;
}

bool WEntity::SetAbsoluteLocation(const FWorldSector& Sector, const FVector& Location)
{
	const WScene* const OwningScene = Scene;
	if (!IsValid(this) || OwningScene == nullptr)
	{
		WW_LOG(LogScene, Warning, "SetAbsoluteLocation: entity '{}' has been destroyed", Name);
		return false;
	}
	const bool bIsFinite = std::isfinite(Location.x) && std::isfinite(Location.y) && std::isfinite(Location.z);
	if (!bIsFinite)
	{
		WW_LOG(LogScene,
			Warning,
			"SetAbsoluteLocation: entity '{}' was not moved: ({}, {}, {}) is not a place",
			Name,
			Location.x,
			Location.y,
			Location.z);
		return false;
	}

	const FWorldSector Origin = OwningScene->GetWorldOrigin();
	const std::optional<FVector> Shift = FWorldSector::FindShift(Sector, Origin);
	if (!Shift.has_value())
	{
		WW_LOG(LogScene,
			Warning,
			"SetAbsoluteLocation: entity '{}' was not moved: the sector [{}, {}, {}] is more than {} sectors from the "
			"scene's origin [{}, {}, {}] along an axis",
			Name,
			Sector.X,
			Sector.Y,
			Sector.Z,
			FWorldSector::MaxShiftSectors,
			Origin.X,
			Origin.Y,
			Origin.Z);
		return false;
	}

	SetWorldLocation(Location + *Shift);
	return true;
}

WComponent* WEntity::AddComponent(WClass* ComponentClass)
{
	if (!IsValid(this))
	{
		WW_LOG(LogScene, Warning, "AddComponent: entity '{}' has been destroyed", Name);
		return nullptr;
	}
	if (ComponentClass == nullptr)
	{
		WW_LOG(LogScene, Warning, "AddComponent: no component class was given for entity '{}'", Name);
		return nullptr;
	}
	if (!ComponentClass->IsChildOf(WComponent::StaticClass()))
	{
		WW_LOG(LogScene, Warning, "AddComponent: {} is not a component class", ComponentClass->GetName());
		return nullptr;
	}
	if (ComponentClass->IsAbstract())
	{
		WW_LOG(LogScene, Warning, "AddComponent: {} is abstract and cannot be created", ComponentClass->GetName());
		return nullptr;
	}

	WScene* const OwningScene = Scene;
	WComponent* const Component =
		CreateComponentWithId(ComponentClass, OwningScene != nullptr ? OwningScene->AllocateId() : 0);
	NotifyComponentAttached(*Component);
	return Component;
}

WComponent* WEntity::CreateComponentWithId(WClass* ComponentClass, int64 ComponentId)
{
	WComponent* const Component = NewObject<WComponent>(ComponentClass);
	Component->Owner = this;
	Component->Id = ComponentId;
	Components.push_back(Component);

	WScene* const OwningScene = Scene;
	if (OwningScene != nullptr)
	{
		OwningScene->RegisterObject(ComponentId, *Component);
	}

	return Component;
}

void WEntity::NotifyComponentAttached(WComponent& Component)
{
	Component.OnAttached();
}

const std::vector<TObjectPtr<WComponent>>& WEntity::GetComponents() const
{
	return Components;
}

WComponent* WEntity::FindComponent(const WClass* ComponentClass) const
{
	for (const TObjectPtr<WComponent>& Component : Components)
	{
		if (Component != nullptr && Component->IsA(ComponentClass))
		{
			return Component;
		}
	}

	return nullptr;
}

WComponent* WEntity::AddComponentOfClass(const std::string& ClassName)
{
	if (!IsValid(this))
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' has been destroyed, and is given no component of the class '{}'",
			Name,
			ClassName);
		return nullptr;
	}
	WClass* const Class = WClass::FindByName(ClassName);
	if (Class == nullptr)
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' is given no component, as no class is called '{}'",
			Name,
			ClassName);
		return nullptr;
	}
	if (!Class->IsChildOf(WComponent::StaticClass()))
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' is given no component of the class '{}', which is not a component class",
			Name,
			ClassName);
		return nullptr;
	}
	if (Class->IsAbstract())
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' is given no component of the class '{}', which is abstract",
			Name,
			ClassName);
		return nullptr;
	}
	if (Class == WComponent::StaticClass())
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' is given no component of the class '{}', which is what all components "
			"have in common and holds nothing by itself",
			Name,
			ClassName);
		return nullptr;
	}
	if (Class->IsChildOf(WMissingComponent::StaticClass()))
	{
		WW_LOG(LogScene,
			Warning,
			"AddComponentOfClass: entity '{}' is given no component of the class '{}', which stands in for the "
			"components of a scene file whose class is not found",
			Name,
			ClassName);
		return nullptr;
	}
	return AddComponent(Class);
}

WComponent* WEntity::GetComponentOfClass(const std::string& ClassName) const
{
	const WClass* const Class = WClass::FindByName(ClassName);
	if (Class == nullptr)
	{
		WW_LOG(LogScene,
			Warning,
			"GetComponentOfClass: entity '{}' was asked for a component of the class '{}', and no class has that name",
			Name,
			ClassName);
		return nullptr;
	}
	if (!Class->IsChildOf(WComponent::StaticClass()))
	{
		WW_LOG(LogScene,
			Warning,
			"GetComponentOfClass: entity '{}' was asked for a component of the class '{}', which is not a component "
			"class",
			Name,
			ClassName);
		return nullptr;
	}
	return FindComponent(Class);
}

bool WEntity::RemoveComponent(WComponent* Component)
{
	if (Component == nullptr)
	{
		WW_LOG(LogScene, Warning, "RemoveComponent: entity '{}' was given no component to remove", Name);
		return false;
	}
	if (Component->Owner.Get() != this)
	{
		WW_LOG(LogScene,
			Warning,
			"RemoveComponent: component {} is not a component of entity '{}', which removes only its own",
			Component->GetId(),
			Name);
		return false;
	}

	Component->Destroy();
	return true;
}

void WEntity::DetachComponent(WComponent& Component)
{
	// What the component's EndPlay and OnDetached do can destroy the component itself, a component beside it or this
	// entity, and each of those detaches components: for one that is leaving already, that is nothing.
	if (Component.bIsDetaching)
	{
		return;
	}
	Component.bIsDetaching = true;

	WScene* const OwningScene = Scene;
	if (OwningScene != nullptr)
	{
		// A component that leaves a game that goes on ends play first, while its entity and scene are still its own.
		OwningScene->EndComponentPlay(Component, EEndPlayReason::Destroyed);
	}

	Component.OnDetached();

	if (OwningScene != nullptr)
	{
		OwningScene->UnregisterObject(Component.Id);
	}
	Component.Owner = nullptr;
}

void WEntity::HandleComponentDestroyed(WComponent& Component)
{
	// The component leaves the list before its EndPlay and OnDetached run, as all of them do when the entity is
	// destroyed: what those do may move the list, and a reference to a destroyed component that is moved is stored as
	// null, which would then stay in the list.
	std::erase_if(
		Components, [&Component](const TObjectPtr<WComponent>& Existing) { return Existing.Get() == &Component; });
	DetachComponent(Component);
}

std::vector<TObjectPtr<WEntity>>* WEntity::GetSiblings() const
{
	WEntity* const ParentEntity = Parent;
	if (ParentEntity != nullptr)
	{
		return &ParentEntity->Children;
	}

	WScene* const OwningScene = Scene;
	return OwningScene != nullptr ? &OwningScene->RootEntities : nullptr;
}

void WEntity::OnDestroyed()
{
	Super::OnDestroyed();

	// Leave the hierarchy first, so that nothing reachable lists a destroyed entity.
	std::vector<TObjectPtr<WEntity>>* const Siblings = GetSiblings();
	if (Siblings != nullptr)
	{
		std::erase_if(*Siblings, [this](const TObjectPtr<WEntity>& Sibling) { return Sibling.Get() == this; });
	}

	// The lists are emptied before their contents are destroyed, because each component and child that is
	// destroyed looks for itself in the list of its owner.
	const std::vector<TObjectPtr<WComponent>> RemovedComponents = std::exchange(Components, {});
	for (const TObjectPtr<WComponent>& Component : RemovedComponents)
	{
		if (Component != nullptr)
		{
			DetachComponent(*Component);
			Component->Destroy();
		}
	}

	const std::vector<TObjectPtr<WEntity>> RemovedChildren = std::exchange(Children, {});
	for (const TObjectPtr<WEntity>& Child : RemovedChildren)
	{
		if (Child != nullptr)
		{
			Child->Destroy();
		}
	}

	WScene* const OwningScene = Scene;
	if (OwningScene != nullptr)
	{
		OwningScene->UnregisterObject(Id);
	}
	Parent = nullptr;
	Scene = nullptr;
}
