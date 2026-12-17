#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectGlobals.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Object/WeakObjectPtr.h"
#include "Scene/Component.h"
#include "Scene/EndPlayReason.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class FPhysicsWorld;
class WPhysicsBackend;
class WRigidBodyComponent;

/** Log category of scenes, entities and components. */
extern ENGINE_API FLogCategory LogScene;

/**
 * A world: a tree of entities.
 *
 * The scene keeps its entities alive, and they keep their components alive, for as long as the scene itself is
 * reachable; whoever owns a scene holds it in a reflected TObjectPtr or adds it to the root set. Every entity and
 * component of a scene has an identifier, a positive number that is unique within the scene, never reused, and
 * saved with the scene, so that files and tools can refer to an object by it.
 *
 * Destroy() destroys the scene together with everything in it, and asks the garbage collector to start a
 * collection on its next tick instead of waiting for its timer, so that the memory of the old scene is on its way
 * out before a new one is loaded. A scene that plays ends its game first; destroying it from inside a component's
 * BeginPlay, Tick or EndPlay is a fatal error.
 *
 * A scene is also what plays a game. Between BeginPlay and EndPlay it plays in frames (StepFrame), each of which
 * stands for the same length of game time, and in which its components begin play and tick (WComponent::BeginPlay
 * and Tick) in the order of the scene: each root entity followed by its descendants, parents before children, and
 * the components of an entity in the order they were added. They end play (WComponent::EndPlay) when they leave the
 * game or it ends. After the ticks of a frame, the physics of the game steps, and moves the entities of its dynamic
 * rigid bodies (WRigidBodyComponent, D-122). Nothing in a frame reads a clock, so the same scene played for the same
 * number of frames comes out the same.
 */
WCLASS()
class ENGINE_API WScene : public WObject
{
	WW_DECLARE_CLASS(WScene, WObject)

public:
	/** The length of a frame of the game unless BeginPlay is given another: a sixtieth of a second. */
	static constexpr double DefaultFrameSeconds = 1.0 / 60.0;

	/** Makes a scene without entities, which does not play. Scenes are made with NewObject. */
	WScene();

	/** Frees the physics world of a game, if BeginDestroy has not, and touches no other object. */
	~WScene() override;

	WFUNCTION(BlueprintPure, Category = "Scene")
	const std::string& GetName() const;

	WFUNCTION(BlueprintCallable, Category = "Scene")
	void SetName(const std::string& NewName);

	/**
	 * Creates an entity in this scene.
	 *
	 * @param EntityName The entity's name. Names need not be unique.
	 * @param ParentEntity The entity to attach it to, or null to put it at the root of the scene.
	 * @return The new entity, or null, with a warning in the log, if this scene or ParentEntity has been destroyed
	 * or ParentEntity is in another scene.
	 */
	WEntity* CreateEntity(const std::string& EntityName, WEntity* ParentEntity = nullptr);

	/** Returns the entities without a parent, in the order they were created or moved to the root. */
	const std::vector<TObjectPtr<WEntity>>& GetRootEntities() const;

	/** Returns every entity of the scene: each root entity followed by its descendants, parents before children. */
	std::vector<WEntity*> GetAllEntities() const;

	/** Returns the entity with the given identifier, or null. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	WEntity* FindEntityById(int64 EntityId) const;

	/** Returns the component with the given identifier, or null. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	WComponent* FindComponentById(int64 ComponentId) const;

	/** Returns the first entity with the given name, in the order of GetAllEntities, or null. */
	WEntity* FindEntityByName(std::string_view EntityName) const;

	/**
	 * Returns the identifier that the next entity or component made in the scene gets: no object of the scene has had
	 * one at or above it. A scene loaded from a file goes on from where the scene that was saved had got to, so a scene
	 * loaded from an earlier state of itself, as an undo loads one, gives out again what came after that state.
	 */
	int64 GetNextId() const;

	/** Returns every component in the scene that is a ComponentType, in the order of GetAllEntities. */
	template <typename ComponentType>
	std::vector<ComponentType*> GetComponents() const
	{
		std::vector<ComponentType*> Result;
		for (const WEntity* const Entity : GetAllEntities())
		{
			for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
			{
				if (ComponentType* const Typed = Cast<ComponentType>(Component.Get()))
				{
					Result.push_back(Typed);
				}
			}
		}
		return Result;
	}

	/** Destroys every entity in the scene. The scene itself stays usable, and identifiers are not reused. */
	void DestroyAllEntities();

	/**
	 * Begins the game: the scene plays from frame 0, and every component begins play before this returns. Nothing
	 * ticks until the first StepFrame.
	 *
	 * The game is given what it needs from outside the scene (FPlayServices). With a physics backend, the scene makes
	 * an object of its class and the physics scene of the game from it before the first component begins; without
	 * one, the game has no physics, and warns once, when its first rigid body takes part, that rigid bodies do not
	 * move.
	 *
	 * A fatal error if the scene plays already or has been destroyed, if FrameSeconds is not a number of seconds
	 * above zero, if the physics backend is not a class of physics backend, is abstract or makes no physics scene, or
	 * if it is called from inside a component's BeginPlay, Tick or EndPlay.
	 *
	 * @param FrameSeconds The game time that a frame stands for.
	 * @param Services What the game is given from outside the scene.
	 */
	void BeginPlay(double FrameSeconds = DefaultFrameSeconds, const FPlayServices& Services = {});

	/**
	 * Plays one frame. First the components that were attached since the last frame begin play, now that whoever
	 * attached them has set them up; then every component whose class ticks (WComponent::bCanEverTick) ticks; then
	 * the physics of the game steps through the frame, and writes where its dynamic rigid bodies are to their
	 * entities, so that what ticks in the next frame finds them there (D-122). A component attached during the frame
	 * begins at the start of the next one. A component destroyed during the frame ends play at once and does not tick.
	 *
	 * A fatal error if the scene does not play, or if it is called from inside a component's BeginPlay, Tick or
	 * EndPlay.
	 */
	void StepFrame();

	/**
	 * Ends the game: every component that began play ends it (EEndPlayReason::PlayEnded), in the reverse of the order
	 * of the scene as it is now, the last component of the last entity first. That is the reverse of the order in
	 * which they began, unless the game attached components or moved entities. A component that was attached since
	 * the last frame has not begun, and is not told. Then the physics scene of the game is destroyed. The frame count
	 * is kept until the scene begins play again, which it can. Destroying a scene that plays ends its game first. Does
	 * nothing if the scene does not play.
	 *
	 * A fatal error if it is called from inside a component's BeginPlay, Tick or EndPlay.
	 */
	void EndPlay();

	/** Returns true from BeginPlay until EndPlay. */
	bool IsPlaying() const;

	/** Returns the game time that a frame stands for: what BeginPlay was given last, or DefaultFrameSeconds. */
	double GetFrameSeconds() const;

	/** Returns the number of frames played since the game began; during a frame, the number of that frame, from 1. */
	int64 GetPlayedFrameCount() const;

	/**
	 * Returns the game time played: the number of frames times the length of a frame, which is exact however the
	 * frames were stepped.
	 */
	double GetPlayedSeconds() const;

	/**
	 * Returns the object of the physics backend that the game was given (FPlayServices::PhysicsBackend), or null while
	 * the scene does not play or plays without physics.
	 */
	WPhysicsBackend* GetPhysicsBackend() const;

protected:
	void OnDestroyed() override;

	/**
	 * Destroys the physics scene of a game that was still going on when the scene was collected without being
	 * destroyed. No component is told: they are being collected with the scene.
	 */
	void BeginDestroy() override;

private:
	friend class FSceneSerializer;
	friend class WEntity;
	friend class WRigidBodyComponent;

	/** Takes the body of a rigid body out of the physics of the game, if the game has physics and the body exists. */
	void RemovePhysicsBody(const WRigidBodyComponent& RigidBody);

	/** Has a component begin play, counting the call in PlayCallDepth. */
	void BeginComponentPlay(WComponent& Component);

	/** Has a component tick through one frame, counting the call in PlayCallDepth. */
	void TickComponent(WComponent& Component);

	/** Has a component that began play end it, counting the call in PlayCallDepth. Does nothing for any other. */
	void EndComponentPlay(WComponent& Component, EEndPlayReason Reason);

	/** Creates an entity with a given identifier. ParentEntity, if not null, must be a valid entity of this scene. */
	WEntity* CreateEntityWithId(const std::string& EntityName, WEntity* ParentEntity, int64 EntityId);

	/** Returns an identifier that no object of this scene has had. */
	int64 AllocateId();

	/** Records which object an identifier belongs to, and makes sure the identifier is never allocated again. */
	void RegisterObject(int64 ObjectId, const WObject& Object);

	void UnregisterObject(int64 ObjectId);

	/** Returns the object with the given identifier, or null. */
	WObject* FindObjectById(int64 ObjectId) const;

	WPROPERTY()
	std::string Name;

	WPROPERTY(Transient)
	std::vector<TObjectPtr<WEntity>> RootEntities;

	/** The next identifier to hand out. */
	int64 NextId = 1;

	/** Every entity and component of the scene by identifier. Weak, because the tree above is what owns them. */
	std::unordered_map<int64, FWeakObjectPtr> ObjectsById;

	/** True from BeginPlay until EndPlay. */
	bool bIsPlaying = false;

	/** The game time that a frame stands for. */
	double PlayFrameSeconds = DefaultFrameSeconds;

	/** The number of frames played since the game began. */
	int64 PlayedFrameCount = 0;

	/** How many calls of components' BeginPlay, Tick and EndPlay are running, one inside another. */
	int32 PlayCallDepth = 0;

	/** The object of the physics backend of the game, from BeginPlay until EndPlay, or null without one. */
	WPROPERTY(Transient)
	TObjectPtr<WPhysicsBackend> PhysicsBackend;

	/** The physics of the game, from BeginPlay until EndPlay. */
	std::unique_ptr<FPhysicsWorld> PhysicsWorld;
};
