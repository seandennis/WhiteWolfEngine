#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/Component.h"
#include "Scene/TransformRule.h"

#include <string>
#include <vector>

class WScene;

/**
 * A thing in a scene: a name, a transform, a place in the scene's hierarchy and a list of components.
 *
 * Entities are created with WScene::CreateEntity. An entity's transform is relative to its parent; an entity
 * without a parent is placed directly in the world. Locations are double precision, so an entity can be anywhere in
 * a very large world.
 *
 * Destroy() destroys the entity together with its components and all its descendants, and removes it from its
 * parent at once. Because that changes the lists returned by GetChildren, GetComponents and
 * WScene::GetRootEntities, copy such a list before destroying entities while going through it. During a game, each
 * of those components that began play ends it just before it is detached, in the order of the scene: the entity's
 * own in the order they were added, then those of its descendants, parents before children.
 */
WCLASS()
class ENGINE_API WEntity : public WObject
{
	WW_DECLARE_CLASS(WEntity, WObject)

public:
	WFUNCTION(BlueprintPure, Category = "Entity")
	const std::string& GetName() const;

	WFUNCTION(BlueprintCallable, Category = "Entity")
	void SetName(const std::string& NewName);

	/** Returns the number that identifies this entity within its scene; scene files refer to it by this number. */
	WFUNCTION(BlueprintPure, Category = "Entity")
	int64 GetId() const;

	/** Returns the scene this entity is in, or null once it has been destroyed. */
	WFUNCTION(BlueprintPure, Category = "Entity")
	WScene* GetScene() const;

	/** Returns the parent entity, or null for an entity at the root of its scene. */
	WFUNCTION(BlueprintPure, Category = "Hierarchy")
	WEntity* GetParent() const;

	/** Returns the entities whose parent this is, in the order they were attached. */
	WFUNCTION(BlueprintPure, Category = "Hierarchy")
	const std::vector<TObjectPtr<WEntity>>& GetChildren() const;

	/**
	 * Gives the entity another parent, or none. The entity becomes the last child of its new parent.
	 *
	 * @param NewParent The new parent, or null to move the entity to the root of the scene.
	 * @param TransformRule Whether the entity keeps its place in the world or its relative transform.
	 * @return False, with a warning in the log and nothing changed, if NewParent is this entity or one of its
	 * descendants, is in another scene, or has been destroyed. Called by reflection, a parent that was destroyed before
	 * the call stored its reference is given as null, and the entity is moved to the root (D-134).
	 */
	WFUNCTION(BlueprintCallable, Category = "Hierarchy")
	bool SetParent(WEntity* NewParent, ETransformRule TransformRule = ETransformRule::KeepWorld);

	/** Returns true if Other is this entity's parent, or its parent's parent, and so on. */
	bool IsDescendantOf(const WEntity* Other) const;

	/** Returns the transform relative to the parent entity, or to the world for an entity without a parent. */
	WFUNCTION(BlueprintPure, Category = "Transform")
	const FTransform& GetRelativeTransform() const;

	WFUNCTION(BlueprintCallable, Category = "Transform")
	void SetRelativeTransform(const FTransform& NewTransform);

	/** Returns the transform in world space: the relative transforms of this entity and all its ancestors combined. */
	WFUNCTION(BlueprintPure, Category = "Transform")
	FTransform GetWorldTransform() const;

	/** Moves the entity so that its world transform becomes NewTransform. Its children move with it. */
	WFUNCTION(BlueprintCallable, Category = "Transform")
	void SetWorldTransform(const FTransform& NewTransform);

	/** Returns the entity's position in world space. */
	WFUNCTION(BlueprintPure, Category = "Transform")
	FVector GetWorldLocation() const;

	/** Moves the entity to a position in world space, keeping its rotation and scale. */
	WFUNCTION(BlueprintCallable, Category = "Transform")
	void SetWorldLocation(const FVector& NewLocation);

	/**
	 * Says where the entity is in the whole world, whatever sector its scene is measured from: the sector whose origin
	 * is nearest to it along each axis, halfway to the higher (FWorldSector::FindNearest), and its place in metres from
	 * that sector's origin, from -512 up to, but not, 512 along each axis. So one place in the world gives the same two
	 * at every world origin, and the place is exact: per axis, with K the sectors from the scene's origin to the one
	 * found, OutLocation = World - K x SectorSize, which loses nothing, and OutSector = the scene's origin + K. Where K
	 * is zero the place is given as it is, a zero below zero too.
	 *
	 * @return False, with a warning to LogScene and the outputs left as they were, for an entity that has been
	 *         destroyed, one at a place that is not finite, and one whose sector would be further than
	 *         FWorldSector::MaxNearestSector from sector zero along an axis.
	 */
	WFUNCTION(BlueprintPure, Category = "World")
	bool GetAbsoluteLocation(FWorldSector& OutSector, FVector& OutLocation) const;

	/**
	 * Moves the entity to a place in the whole world, given as a sector and the metres from that sector's origin,
	 * keeping its rotation and scale: to Location plus the shift from that sector to the one its scene is measured
	 * from (FWorldSector::FindShift). Its children move with it.
	 *
	 * @return False, with a warning to LogScene and nothing changed, for an entity that has been destroyed, a Location
	 *         that is not finite, and a Sector more than FWorldSector::MaxShiftSectors from the scene's origin along an
	 *         axis.
	 */
	WFUNCTION(BlueprintCallable, Category = "World")
	bool SetAbsoluteLocation(const FWorldSector& Sector, const FVector& Location);

	/**
	 * Creates a component of the given class and adds it to this entity.
	 *
	 * @return The new component, or null, with a warning in the log, if ComponentClass is null, abstract or not a
	 * component class, or if this entity has been destroyed.
	 */
	WComponent* AddComponent(WClass* ComponentClass);

	/** Creates a component of type ComponentType and adds it to this entity. */
	template <typename ComponentType>
	ComponentType* AddComponent()
	{
		return static_cast<ComponentType*>(AddComponent(ComponentType::StaticClass()));
	}

	/**
	 * Creates a component of the class with the given name and adds it to this entity, for a script, which names
	 * classes by their names (D-134). A script, of a class that derives from WScript, is a class like any other here.
	 *
	 * @return The new component, or null, with a warning to LogScene that begins "AddComponentOfClass:" and names the
	 * entity and the name given, for an entity that has been destroyed, a name that no class has, a class that is not a
	 * component class, an abstract class, WComponent itself, and WMissingComponent or a class derived from it, which
	 * stands in for the components of a scene file whose class is not found.
	 */
	WFUNCTION(BlueprintCallable, Category = "Component")
	WComponent* AddComponentOfClass(const std::string& ClassName);

	/**
	 * Returns the first component of this entity that is of the class with the given name or of a class derived from
	 * it, so that "WColliderComponent", which is abstract, finds a box collider. Null, and nothing logged, where the
	 * entity has none, also for an entity that has been destroyed.
	 *
	 * @return Null, with a warning to LogScene that begins "GetComponentOfClass:" and names the entity and the name
	 * given, also where no class has the name or the class is not a component class: a name typed wrong is not taken
	 * for a component that is not there.
	 */
	WFUNCTION(BlueprintCallable, Category = "Component")
	WComponent* GetComponentOfClass(const std::string& ClassName) const;

	/** Returns the components of this entity, in the order they were added. */
	WFUNCTION(BlueprintPure, Category = "Component")
	const std::vector<TObjectPtr<WComponent>>& GetComponents() const;

	/** Returns the first component that is of the given class or of a class derived from it, or null. */
	WComponent* FindComponent(const WClass* ComponentClass) const;

	/** Returns the first component that is a ComponentType, or null. */
	template <typename ComponentType>
	ComponentType* FindComponent() const
	{
		return static_cast<ComponentType*>(FindComponent(ComponentType::StaticClass()));
	}

	/**
	 * Removes a component from this entity and destroys it; the same as calling Destroy on the component.
	 *
	 * @return False, with a warning to LogScene that names this entity, if Component is null or does not belong to
	 * this entity, as one that has been removed already does not.
	 */
	WFUNCTION(BlueprintCallable, Category = "Component")
	bool RemoveComponent(WComponent* Component);

protected:
	void OnDestroyed() override;

private:
	friend class FSceneSerializer;
	friend class WComponent;
	friend class WScene;

	/**
	 * Creates a component with a given identifier and adds it to this entity without telling it; the caller calls
	 * NotifyComponentAttached once the component is ready. ComponentClass must be a concrete component class.
	 */
	WComponent* CreateComponentWithId(WClass* ComponentClass, int64 ComponentId);

	/** Calls OnAttached on a component of this entity. */
	void NotifyComponentAttached(WComponent& Component);

	/**
	 * Tells a component of this entity that it is leaving it and forgets its identifier, once: a component that has
	 * begun to leave is left alone. Does not touch the list.
	 */
	void DetachComponent(WComponent& Component);

	/** Called by a component that was destroyed on its own. */
	void HandleComponentDestroyed(WComponent& Component);

	/** Returns the list this entity is in: its parent's children, or the scene's root entities. Null if neither. */
	std::vector<TObjectPtr<WEntity>>* GetSiblings() const;

	WPROPERTY()
	std::string Name;

	WPROPERTY()
	FTransform RelativeTransform;

	// The hierarchy is saved by the scene itself, as structure, rather than as property values.

	WPROPERTY(Transient)
	TObjectPtr<WScene> Scene;

	WPROPERTY(Transient)
	TObjectPtr<WEntity> Parent;

	WPROPERTY(Transient)
	std::vector<TObjectPtr<WEntity>> Children;

	WPROPERTY(Transient)
	std::vector<TObjectPtr<WComponent>> Components;

	int64 Id = 0;
};
