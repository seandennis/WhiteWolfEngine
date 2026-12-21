#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scene/EndPlayReason.h"

class WEntity;
class WScene;

/**
 * The base class of everything that can be added to an entity to give it data and behaviour: a mesh, a light, a
 * rigid body, a script.
 *
 * A component is created with WEntity::AddComponent and belongs to that entity until it is removed or the entity
 * is destroyed. Its WPROPERTY() members are saved with the scene and shown in the editor without further code.
 *
 * While its scene plays (WScene::BeginPlay), a component takes part in the game: BeginPlay once, Tick in every frame
 * if its class sets bCanEverTick, and EndPlay once. A scene that is only edited never plays, so OnAttached and
 * OnDetached are for what a component is in a scene, shown and edited, and BeginPlay, Tick and EndPlay for what it
 * does in a game. The scene being edited and a copy of it that plays can exist at the same time.
 *
 * In a game, a component of any class is told when the rigid body of its entity begins and stops touching that of
 * another (D-123): when a collision begins and ends (OnCollisionBegin, OnCollisionEnd), and when a trigger is entered
 * and left (OnTriggerEnter, OnTriggerLeave). These are the collision and trigger callbacks, which do nothing unless a
 * class overrides them.
 */
WCLASS()
class ENGINE_API WComponent : public WObject
{
	WW_DECLARE_CLASS(WComponent, WObject)

public:
	/** Returns the entity this component belongs to, or null once it has been removed from it. */
	WFUNCTION(BlueprintPure, Category = "Component")
	WEntity* GetOwner() const;

	/** Returns the scene of the owning entity, or null. */
	WFUNCTION(BlueprintPure, Category = "Component")
	WScene* GetScene() const;

	/** Returns the number that identifies this component within its scene; scene files refer to it by this number. */
	WFUNCTION(BlueprintPure, Category = "Component")
	int64 GetId() const;

	/**
	 * Returns true while the component takes part in its scene's game: from just before BeginPlay is called until
	 * just before EndPlay is called.
	 */
	bool HasBegunPlay() const;

	/**
	 * Removes the component from its entity and destroys it, as Destroy does: for a script, which reaches its own
	 * component and others through reflected functions (D-134). A component that has been destroyed already is left
	 * as it is.
	 */
	WFUNCTION(BlueprintCallable, Category = "Component")
	void DestroyComponent();

protected:
	/** Called once, after the component has been added to its entity. GetOwner returns that entity. */
	virtual void OnAttached();

	/**
	 * Called once, before the component leaves its entity, whether it is removed alone or the entity is destroyed.
	 * GetOwner still returns the entity, which may itself be marked for destruction; the component is no longer among
	 * its components (WEntity::GetComponents). Undo here what OnAttached did.
	 */
	virtual void OnDetached();

	/**
	 * Called once when the component begins to take part in its scene's game: when the scene begins play, or, for a
	 * component that was attached while the scene plays, at the start of the scene's next frame, before anything
	 * ticks in it. Whoever attached the component has set its properties by then. Overrides call Super::BeginPlay.
	 */
	virtual void BeginPlay();

	/**
	 * Called in every frame of the game between BeginPlay and EndPlay, if the class sets bCanEverTick. Overrides
	 * call Super::Tick.
	 *
	 * @param DeltaSeconds The game time that a frame stands for, the same in every frame (WScene::GetFrameSeconds).
	 */
	virtual void Tick(double DeltaSeconds);

	/**
	 * Called once when a component that began play stops taking part in the game: when the game ends, or when the
	 * component leaves a game that goes on. GetOwner and GetScene still return its entity and scene. A component that
	 * is leaving its entity is no longer among its components (WEntity::GetComponents), and OnDetached comes after.
	 * Overrides call Super::EndPlay.
	 *
	 * @param Reason Whether the game ended or the component left it.
	 */
	virtual void EndPlay(EEndPlayReason Reason);

	/**
	 * Called in a frame of the game in which the rigid body of the component's entity began to touch that of another
	 * entity, where no trigger is one of the two shapes that touch (D-123). It comes after the physics has stepped and
	 * written where the bodies are, to every component of both entities that has begun play. The collision then goes
	 * on while the bodies touch so, until OnCollisionEnd says that it ended. Overrides call Super::OnCollisionBegin.
	 *
	 * @param Other The other entity, or null where it has been destroyed by the time of the call, as by a callback
	 * before this one.
	 * @param Point Where the two bodies touched, in the world.
	 * @param Normal The direction in which the other entity pushes this one there, of unit length, along the world's
	 * axes.
	 */
	virtual void OnCollisionBegin(WEntity* Other, const FVector& Point, const FVector3f& Normal);

	/**
	 * Called in the first frame of the game after a collision that OnCollisionBegin told of ended: in the step of the
	 * physics after which the two bodies no longer touch, or the first one after one of them was taken out of the
	 * physics, with its rigid body or its entity (D-123). It comes to every component of both entities that has begun
	 * play, and to no component of an entity that has been destroyed. The end of a game ends no collision: the
	 * components end play instead. Overrides call Super::OnCollisionEnd.
	 *
	 * @param Other The other entity, or null where it has been destroyed.
	 */
	virtual void OnCollisionEnd(WEntity* Other);

	/**
	 * Called in a frame of the game in which the rigid body of the component's entity began to touch that of another
	 * entity where a trigger is one of the two shapes that touch (WColliderComponent::bIsTrigger, D-123), as
	 * OnCollisionBegin is for other shapes. A trigger pushes nothing: it only says that something is in it. Two bodies
	 * can touch through a trigger and through other shapes at once, and are then told of both, each beginning and
	 * ending on its own. Overrides call Super::OnTriggerEnter.
	 *
	 * @param Other The other entity, or null where it has been destroyed by the time of the call.
	 */
	virtual void OnTriggerEnter(WEntity* Other);

	/**
	 * Called in the first frame of the game after the two bodies that OnTriggerEnter told of no longer touch through a
	 * trigger, as OnCollisionEnd is after a collision (D-123). Overrides call Super::OnTriggerLeave.
	 *
	 * @param Other The other entity, or null where it has been destroyed.
	 */
	virtual void OnTriggerLeave(WEntity* Other);

	/**
	 * Called when the scene is measured from another sector of the world (WScene::SetWorldOrigin, D-130), once its
	 * roots, its origin and the physics of its game have all been moved: on every component of the scene, in the order
	 * of the scene, in a game or not and whether or not the component has begun play. A component that keeps a place
	 * of the world of its own, outside the transforms of entities, moves it by the shift here. In a game the call is a
	 * play call (D-082), from which the scene's BeginPlay, StepFrame and EndPlay, and its destruction, are fatal
	 * errors and SetWorldOrigin is kept and done at the end of the next frame that is played, also where the telling
	 * was at the end of a frame; outside a game SetWorldOrigin is refused from it, and the scene's BeginPlay is a fatal
	 * error from it.
	 * Overrides call Super::OnWorldOriginShifted.
	 *
	 * @param Shift What was subtracted from every place of the world, in metres: the place that was at Shift is at
	 *              the origin now.
	 */
	virtual void OnWorldOriginShifted(const FVector& Shift);

	void OnDestroyed() override;

	/**
	 * True for a class whose components act in every frame of a game; set it in the constructor of such a class.
	 * Only those are ticked, so that a scene of meshes and lights costs next to nothing to play.
	 */
	bool bCanEverTick = false;

private:
	friend class WEntity;
	friend class WScene;

	/** A back-pointer; it is cleared when the component is detached. */
	WPROPERTY(Transient)
	TObjectPtr<WEntity> Owner;

	int64 Id = 0;

	/**
	 * True from just before BeginPlay until just before EndPlay. Not a property, so that neither a scene file nor a
	 * copy of a component has begun play.
	 */
	bool bHasBegunPlay = false;

	/**
	 * True from the moment the component begins to leave its entity, and from then on: it leaves once, whatever its
	 * EndPlay and OnDetached do, such as destroying itself, a component beside it or the entity. A component never
	 * joins another entity.
	 */
	bool bIsDetaching = false;
};
