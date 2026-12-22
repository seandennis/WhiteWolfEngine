#pragma once

#include "CoreMinimal.h"

#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/ObjectGlobals.h"
#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Object/WeakObjectPtr.h"
#include "Rendering/CameraViewReplacements.h"
#include "Scene/Component.h"
#include "Scene/EndPlayReason.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class FAudioWorld;
class FInputState;
class FPhysicsWorld;
class WCameraComponent;
class WPhysicsBackend;
class WPrefab;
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
 * BeginPlay, Tick or EndPlay, a collision or trigger callback, or OnWorldOriginShifted in a game, is a fatal error.
 *
 * A scene is also what plays a game. Between BeginPlay and EndPlay it plays in frames (StepFrame), each of which
 * stands for the same length of game time, and in which its components begin play and tick (WComponent::BeginPlay
 * and Tick) in the order of the scene: each root entity followed by its descendants, parents before children, and
 * the components of an entity in the order they were added. They end play (WComponent::EndPlay) when they leave the
 * game or it ends. After the ticks of a frame, the physics of the game steps, moves the entities of its dynamic
 * rigid bodies (WRigidBodyComponent, D-122), and tells the components of entities whose bodies began or stopped
 * touching (WComponent::OnCollisionBegin and the others, D-123); last, the sounds of its audio sources play through
 * the frame, as its audio listener hears them (WAudioSourceComponent, D-129). Nothing in a frame reads a clock, so the
 * same scene played for the same number of frames comes out the same.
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

	/** Frees the physics and the audio of a game, if BeginDestroy has not, and touches no other object. */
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
	 * or ParentEntity is in another scene. Called by reflection, a parent that was destroyed before the call stored its
	 * reference is given as null, and the entity is made at the root (D-134).
	 */
	WFUNCTION(BlueprintCallable, Category = "Scene")
	WEntity* CreateEntity(const std::string& EntityName, WEntity* ParentEntity = nullptr);

	/**
	 * Destroys an entity of this scene with its components and everything below it, as WEntity::Destroy does: for a
	 * script, which reaches entities through reflected functions (D-134).
	 *
	 * @param Entity The entity to destroy. Null, one that has been destroyed and one of another scene are refused with
	 * a warning to LogScene, each with its own sentence, and nothing is destroyed.
	 */
	WFUNCTION(BlueprintCallable, Category = "Scene")
	void DestroyEntity(WEntity* Entity);

	/**
	 * Puts a copy of a prefab's tree into this scene, its root below Parent with the relative transform
	 * Combine(Transform, the saved root's) before any component hears that it is attached, as
	 * FSceneSerializer::SpawnPrefab does: for a script, which spawns what it fires or builds (D-135). In a game, the
	 * components begin play at the start of the next frame.
	 *
	 * @param Prefab The prefab to copy. Null and one that has been destroyed are refused with a warning to LogScene,
	 * each with its own sentence.
	 * @param Transform Where the root goes below Parent. Its rotation is taken as it is.
	 * @param Parent The entity to put the root below, or null for the root of the scene.
	 * @return The root of the copy, or null, with a warning to LogScene that begins "SpawnPrefab:" and says why, also
	 * where FSceneSerializer::SpawnPrefab refuses: a prefab without a document, a scene or a parent that has been
	 * destroyed, a parent of another scene, a transform that is not finite.
	 */
	WFUNCTION(BlueprintCallable, Category = "Scene")
	WEntity* SpawnPrefab(WPrefab* Prefab, const FTransform& Transform, WEntity* Parent);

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

	/** Returns the first entity with the given name, in the order of GetAllEntities, or null. Logs nothing. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	WEntity* FindEntityByName(const std::string& EntityName) const;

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
	 * Returns the sector of the world that the places of the scene are measured from (D-130): a place in the scene is
	 * this sector's origin, SectorSize metres times its numbers along each axis, plus the place. A new scene is at the
	 * sector at the origin of the world, and a scene file keeps it.
	 */
	WFUNCTION(BlueprintPure, Category = "World")
	FWorldSector GetWorldOrigin() const;

	/**
	 * Measures the scene from another sector of the world, which moves nothing in the world: every root entity's
	 * relative location has the shift from the old sector to the new added to it (FWorldSector::FindShift), in the
	 * order of the roots, and the children, which are relative to their parents, are left as they are. A place that
	 * lies on the grid of double precision at the new distance from the origin, as a whole number of metres or of
	 * eighths of a metre does within 2^49 metres of it, comes out exact. A root at a place that is not finite along an
	 * axis keeps that coordinate and has the others moved. The same sector again does nothing.
	 *
	 * In a game, the physics origin moves with the roots, by the same whole metres, and the physics backend is told
	 * nothing: a place that comes out of the move exact is as far from the physics origin as it was, and a dynamic body
	 * whose entity something moved since the last step is still moved to it by the next step. A place that the move
	 * rounds, as it can one that it carries further from the origin, and every place that is made after the move, as
	 * the physics writes one, a script puts one or one is summed below a parent, is rounded at its distance from the
	 * new origin, and the backend is given it so, which can be another number than in the same game not moved. D-130
	 * has the limits. Among them, a dynamic body whose entity something moved or turned since the last step and, after
	 * the origin has moved, put back exactly as it had been, all before the next step, is moved by that step all the
	 * same; and a game that is moved before it has made a body takes its physics origin from where its first body is
	 * after the move, which can be a metre along an axis from the origin of the same game not moved, moved by the
	 * shift, as it is where that body is a whole number of metres and a half along the axis and the move took its
	 * entity from one side of zero to the other along it. Between frames the move is done at once. From inside a play
	 * call, a component's BeginPlay, Tick, EndPlay or OnWorldOriginShifted or a collision or trigger callback, it is
	 * kept, the last request taken winning, and done at the end of the frame, after the sound of the game has stepped,
	 * so that a frame sees one origin; until then GetWorldOrigin says the origin as it was. A request that is kept when
	 * the game ends is dropped.
	 *
	 * Once everything has moved, every component of the scene is told of it, in the order of the scene
	 * (WComponent::OnWorldOriginShifted): in a game as a play call, from which a request is kept and done at the end of
	 * the next frame that is played, also where the telling was at the end of a frame, and outside a game with
	 * requests from inside it refused.
	 *
	 * Refused, with a warning to LogScene and nothing changed or kept, for a scene that has been destroyed, for one
	 * outside a game whose components are being told of a move, and for a sector that FindShift gives no shift to from
	 * the origin that the scene is measured from now. A request that is taken is done, but for one that is kept from
	 * the telling of a move at the end of a frame, where the scene then rebases to its camera (SetOriginRebaseDistance)
	 * as far as no shift reaches the sector from its new origin: that is refused at the end of the next frame with the
	 * warning of a sector too far, and nothing is moved.
	 *
	 * @param NewOrigin The sector to measure the scene from.
	 * @return True if the scene is measured from NewOrigin, or will be at the end of the frame.
	 */
	WFUNCTION(BlueprintCallable, Category = "World")
	bool SetWorldOrigin(const FWorldSector& NewOrigin);

	/**
	 * Returns how far, in metres, the game's camera may be from the world origin before the scene is measured from the
	 * sector nearest to it (D-131): 0, the default, is never. A scene file keeps it.
	 */
	WFUNCTION(BlueprintPure, Category = "World")
	double GetOriginRebaseDistance() const;

	/**
	 * Sets how far the game's camera may be from the world origin before the scene rebases by itself.
	 *
	 * At the end of every frame of a game whose distance is above zero, after a world origin that a play call asked for
	 * has been taken and the cameras have been warned of, the scene looks at the place of the game's camera
	 * (FindGameCamera), its entity's location in the scene, and where that is further from the origin than the distance
	 * and the sector nearest to it (FWorldSector::FindNearest) is another than the origin, is reached by a shift
	 * (FWorldSector::FindShift) and brings the camera strictly nearer to the origin, the scene is measured from that
	 * sector, as SetWorldOrigin measures it between frames, with every component told. A distance that is not finite or
	 * below zero, as a file can hold, a game without a camera that has begun play, a camera at a place that is not
	 * finite, a place that no sector is nearest to and a sector that no shift reaches are each warned of to LogScene
	 * once in a game, and nothing is moved; the scene asks again at the end of every frame.
	 *
	 * @param NewDistance The distance in metres, or 0 for never. One that is not finite or is below zero is refused
	 * with a warning to LogScene, and the distance is left as it was.
	 */
	WFUNCTION(BlueprintCallable, Category = "World")
	void SetOriginRebaseDistance(double NewDistance);

	/**
	 * Begins the game: the scene plays from frame 0, and every component begins play before this returns. Nothing
	 * ticks until the first StepFrame. Then the scene warns of its cameras, as at the end of every frame (D-133),
	 * having forgotten what an earlier game warned of.
	 *
	 * The game is given what it needs from outside the scene (FPlayServices). With a physics backend, the scene makes
	 * an object of its class and the physics scene of the game from it before the first component begins; without
	 * one, the game has no physics, and warns once, when its first rigid body takes part, that rigid bodies do not
	 * move. With an audio engine, the sounds of the game are played in it; without one, or with frames longer than a
	 * second, they play without being heard.
	 *
	 * A fatal error if the scene plays already or has been destroyed, if FrameSeconds is not a number of seconds
	 * above zero, if the physics backend is not a class of physics backend, is abstract or makes no physics scene, if
	 * the audio engine is one that the frames of a game advance and another game plays with it, unless this game's
	 * frames are longer than a second, so that it is not heard and does not take the engine, or if it is called
	 * from inside a component's BeginPlay, Tick or EndPlay, a collision or trigger callback, or OnWorldOriginShifted,
	 * in a game or not.
	 *
	 * @param FrameSeconds The game time that a frame stands for.
	 * @param Services What the game is given from outside the scene.
	 */
	void BeginPlay(double FrameSeconds = DefaultFrameSeconds, const FPlayServices& Services = {});

	/**
	 * Plays one frame. First the components that were attached since the last frame begin play, now that whoever
	 * attached them has set them up; then every component whose class ticks (WComponent::bCanEverTick) ticks; then
	 * the physics of the game steps through the frame, and writes where its dynamic rigid bodies are to their
	 * entities, so that what ticks in the next frame finds them there (D-122), and the components of the entities whose
	 * bodies began or stopped touching in the step are told (D-123); then the sounds of the game play through the frame
	 * (D-129); then the scene is measured from the world origin that a play call of the frame asked for (D-130); then
	 * the scene warns of what it has not warned of yet in the game's cameras (FindGameCamera, D-133); then it is
	 * measured from the sector nearest to its camera, if the camera has gone further than the distance for that
	 * (SetOriginRebaseDistance, D-131); and last the input of the game begins a frame (FPlayServices::Input, D-132), so
	 * that everything in the frame, also what is told of the moved origin, reads the input that the frame was given. A
	 * component attached during the frame begins at the start of the next one. A component destroyed during the frame
	 * ends play at once and does not tick.
	 *
	 * A fatal error if the scene does not play, or if it is called from inside a component's BeginPlay, Tick or
	 * EndPlay, a collision or trigger callback, or OnWorldOriginShifted in a game.
	 */
	void StepFrame();

	/**
	 * Ends the game: every component that began play ends it (EEndPlayReason::PlayEnded), in the reverse of the order
	 * of the scene as it is now, the last component of the last entity first. That is the reverse of the order in
	 * which they began, unless the game attached components or moved entities. A component that was attached since
	 * the last frame has not begun, and is not told. Then the physics scene of the game is destroyed, which ends no
	 * collision and leaves no trigger: the components have ended play, and their sounds with it. The frame count is
	 * kept until the scene begins play again, which it can. Destroying a scene that plays ends its game first. The
	 * scene lets go of the input of the game with its physics and its sound, so that it reads nothing of it afterwards.
	 * Does nothing if the scene does not play.
	 *
	 * A fatal error if it is called from inside a component's BeginPlay, Tick or EndPlay, or a collision or trigger
	 * callback.
	 */
	void EndPlay();

	/** Returns true from BeginPlay until EndPlay. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	bool IsPlaying() const;

	/** Returns the game time that a frame stands for: what BeginPlay was given last, or DefaultFrameSeconds. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	double GetFrameSeconds() const;

	/** Returns the number of frames played since the game began; during a frame, the number of that frame, from 1. */
	WFUNCTION(BlueprintPure, Category = "Scene")
	int64 GetPlayedFrameCount() const;

	/**
	 * Returns the game time played: the number of frames times the length of a frame, which is exact however the
	 * frames were stepped.
	 */
	WFUNCTION(BlueprintPure, Category = "Scene")
	double GetPlayedSeconds() const;

	/**
	 * Returns the object of the physics backend that the game was given (FPlayServices::PhysicsBackend), or null while
	 * the scene does not play or plays without physics.
	 */
	WPhysicsBackend* GetPhysicsBackend() const;

	/**
	 * Returns whether a ray through the physics of the game meets the shape of a rigid body, a trigger as well as any
	 * other, and where it meets the first (D-123), as the physics of the backend says: the bodies are those that the
	 * game has made, each with the shapes that it was made with, in the first step after its rigid body began play
	 * (D-122), so that a rigid body that began play in this frame has no body yet. Outside a game, as the game ends, in
	 * a game without physics and before the game has made a body, it meets nothing, and so does a ray that meets the
	 * body of an entity that is being destroyed and whose rigid body has yet to end play.
	 *
	 * A start that is not finite, a direction that is not finite or has no length, and a distance that is not finite
	 * and above zero are refused with a warning to LogPhysics, which names the first of them in that order, and the
	 * ray meets nothing. So is, in a game that has made a body, a start too far from the physics origin to be measured
	 * from it in double precision, as 1e308 metres is from a body at -1e308.
	 *
	 * @param Start Where the ray begins, in the world.
	 * @param Direction Which way the ray goes, along the world's axes, of any length but zero.
	 * @param MaxDistance How far along the ray to look, in metres.
	 * @param OutEntity Receives the entity whose body the ray meets first. It is left as it was where the ray meets
	 * nothing, and so are OutPoint and OutNormal.
	 * @param OutPoint Receives where the ray meets that body, in the world.
	 * @param OutNormal Receives which way the surface faces there, of unit length, towards where the ray comes from.
	 * @return True if the ray meets a body.
	 */
	WFUNCTION(BlueprintCallable, Category = "Physics")
	bool RayCastPhysics(const FVector& Start,
		const FVector3f& Direction,
		double MaxDistance,
		TObjectPtr<WEntity>& OutEntity,
		FVector& OutPoint,
		FVector3f& OutNormal) const;

	/**
	 * Returns true while the key is held down in the game's input (FPlayServices::Input, D-132): a key that goes down
	 * between two frames is down from the second of them on, and one that comes up between two frames is up from the
	 * second of them on. False outside a game, as it ends, and in a game without input.
	 */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool IsKeyDown(EKey Key) const;

	/**
	 * Returns true in the frame that the key went down before, or during, even if it came up again since. False outside
	 * a game, as it ends, and in a game without input.
	 */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool WasKeyPressed(EKey Key) const;

	/**
	 * Returns true in the frame that the key came up before, or during. False outside a game, as it ends, and in a
	 * game without input.
	 */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool WasKeyReleased(EKey Key) const;

	/** Returns true while the mouse button is held down in the game's input, as IsKeyDown does for a key. */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool IsMouseButtonDown(EMouseButton Button) const;

	/** Returns true in the frame that the mouse button went down before, or during, as WasKeyPressed does. */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool WasMouseButtonPressed(EMouseButton Button) const;

	/** Returns true in the frame that the mouse button came up before, or during, as WasKeyReleased does. */
	WFUNCTION(BlueprintPure, Category = "Input")
	bool WasMouseButtonReleased(EMouseButton Button) const;

	/**
	 * Gives how far the mouse moved since the frame before, in pixels: what the game's input was given for this frame.
	 * Zero outside a game, as it ends, and in a game without input.
	 *
	 * @param OutX Receives the movement to the right.
	 * @param OutY Receives the movement down.
	 */
	WFUNCTION(BlueprintPure, Category = "Input")
	void GetMouseMovement(double& OutX, double& OutY) const;

	/**
	 * Returns how far the vertical wheel of the mouse turned since the frame before, in notches, away from the player
	 * above zero. Zero outside a game, as it ends, and in a game without input.
	 */
	WFUNCTION(BlueprintPure, Category = "Input")
	double GetScroll() const;

	/**
	 * Returns the camera that the game is seen through (D-133): in a game, the first camera component in the order of
	 * the scene that has begun play, so that one attached during a frame is the game's from the next frame on, once it
	 * has begun. Null outside a game, as it ends, and in a game without a camera that has begun play. The scene is
	 * searched when this is called; nothing is logged. What the scene warns of a game's cameras, it warns of at the end
	 * of BeginPlay and of every frame, whoever asks for the camera or for its view.
	 */
	WFUNCTION(BlueprintPure, Category = "Camera")
	WCameraComponent* FindGameCamera() const;

protected:
	void OnDestroyed() override;

	/**
	 * Destroys the physics scene and lets go of the sounds and the input of a game that was still going on when the
	 * scene was collected without being destroyed. No component is told: they are being collected with the scene. The
	 * input is let go of so that nothing that is collected with the scene reads through it an input whose owner may be
	 * gone.
	 */
	void BeginDestroy() override;

private:
	friend class FPhysicsWorld;
	friend class FSceneSerializer;
	friend class WAudioSourceComponent;
	friend class WEntity;
	friend class WRigidBodyComponent;

	/** Takes the body of a rigid body out of the physics of the game, if the game has physics and the body exists. */
	void RemovePhysicsBody(const WRigidBodyComponent& RigidBody);

	/** Returns the input of the game while it plays, or null outside a game, as it ends, and in a game without one. */
	const FInputState* GetPlayInput() const;

	/** Returns the audio of the game, from BeginPlay until EndPlay has ended the play of every component, or null. */
	FAudioWorld* GetAudioWorld() const;

	/**
	 * Warns to LogScene of the cameras of the game, once in a game for each: of a camera that has begun play after the
	 * game's camera, which is not looked through, and of each value of the game's camera that its view replaces
	 * (WCameraComponent::FindReplacedValues).
	 */
	void WarnOfGameCameras();

	/**
	 * Measures the scene from the sector nearest to the game's camera where the camera is further from the origin than
	 * OriginRebaseDistance, as SetOriginRebaseDistance says, at the end of a frame. What keeps it from that is warned
	 * of once in a game.
	 */
	void RebaseToGameCamera();

	/**
	 * Measures the scene from another sector, which FindShift has given the shift to: the roots, the origin and, in a
	 * game, the physics, and then tells every component of it. Nothing in it can fail.
	 *
	 * @param NewOrigin The sector to measure the scene from.
	 * @param Added What is added to every place of the scene, FindShift from the origin to NewOrigin.
	 */
	void MoveWorldOrigin(const FWorldSector& NewOrigin, const FVector& Added);

	/**
	 * Tells a component that the scene is measured from another sector (WComponent::OnWorldOriginShifted), counting
	 * the call in PlayCallDepth in a game.
	 */
	void ShiftComponentOrigin(WComponent& Component, const FVector& Shift);

	/** Has a component begin play, counting the call in PlayCallDepth. */
	void BeginComponentPlay(WComponent& Component);

	/** Has a component tick through one frame, counting the call in PlayCallDepth. */
	void TickComponent(WComponent& Component);

	/** Has a component that began play end it, counting the call in PlayCallDepth. Does nothing for any other. */
	void EndComponentPlay(WComponent& Component, EEndPlayReason Reason);

	/**
	 * Tells a component that a collision of its entity began (WComponent::OnCollisionBegin), counting the call in
	 * PlayCallDepth.
	 */
	void BeginComponentCollision(WComponent& Component, WEntity* Other, const FVector& Point, const FVector3f& Normal);

	/**
	 * Tells a component that a collision of its entity ended (WComponent::OnCollisionEnd), counting the call in
	 * PlayCallDepth.
	 */
	void EndComponentCollision(WComponent& Component, WEntity* Other);

	/**
	 * Tells a component that its entity entered a trigger (WComponent::OnTriggerEnter), counting the call in
	 * PlayCallDepth.
	 */
	void EnterComponentTrigger(WComponent& Component, WEntity* Other);

	/**
	 * Tells a component that its entity left a trigger (WComponent::OnTriggerLeave), counting the call in
	 * PlayCallDepth.
	 */
	void LeaveComponentTrigger(WComponent& Component, WEntity* Other);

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

	/** How far the game's camera may be from the world origin before the scene rebases by itself, or 0 for never. */
	WPROPERTY(Category = "World")
	double OriginRebaseDistance = 0.0;

	WPROPERTY(Transient)
	std::vector<TObjectPtr<WEntity>> RootEntities;

	/** The next identifier to hand out. */
	int64 NextId = 1;

	/**
	 * The sector that the places of the scene are measured from. Not a property: a scene file holds it as part of its
	 * structure ("WorldOrigin"), and only SetWorldOrigin changes it, moving the roots with it.
	 */
	FWorldSector WorldOrigin;

	/** The sector that a play call of the frame asked to measure the scene from last, done at the end of the frame. */
	std::optional<FWorldSector> KeptWorldOrigin;

	/** True while the components of the scene are told that its origin moved (OnWorldOriginShifted). */
	bool bIsTellingOfShift = false;

	/** Every entity and component of the scene by identifier. Weak, because the tree above is what owns them. */
	std::unordered_map<int64, FWeakObjectPtr> ObjectsById;

	/** True from BeginPlay until EndPlay. */
	bool bIsPlaying = false;

	/** The game time that a frame stands for. */
	double PlayFrameSeconds = DefaultFrameSeconds;

	/** The number of frames played since the game began. */
	int64 PlayedFrameCount = 0;

	/**
	 * How many calls of components' BeginPlay, Tick and EndPlay, and of their collision and trigger callbacks, are
	 * running, one inside another.
	 */
	int32 PlayCallDepth = 0;

	/** The object of the physics backend of the game, from BeginPlay until EndPlay, or null without one. */
	WPROPERTY(Transient)
	TObjectPtr<WPhysicsBackend> PhysicsBackend;

	/** The physics of the game, from BeginPlay until EndPlay. */
	std::unique_ptr<FPhysicsWorld> PhysicsWorld;

	/** The sound of the game, from BeginPlay until EndPlay. */
	std::unique_ptr<FAudioWorld> AudioWorld;

	/** The input of the game (FPlayServices::Input), from BeginPlay until EndPlay, or null without one. */
	FInputState* Input = nullptr;

	/**
	 * The identifiers of the cameras that the game has warned of as coming after its camera. Kept with the game, and
	 * forgotten when a game begins, so that a scene played again warns again.
	 */
	std::unordered_set<int64> CamerasWarnedOfAsSecond;

	/** The values that the game has warned of being replaced in the view of each camera, by its identifier. */
	std::unordered_map<int64, ECameraViewReplacements> CameraValuesWarnedOf;

	/**
	 * Whether the game has warned of what keeps it from rebasing to its camera, each once in a game: a distance that is
	 * not finite or below zero, no camera that has begun play, a camera at a place that is not finite, a place that no
	 * sector is nearest to, and a sector that no shift reaches. Forgotten when a game begins.
	 */
	bool bWarnedOfRebaseDistance = false;
	bool bWarnedOfNoRebaseCamera = false;
	bool bWarnedOfRebaseCameraPlace = false;
	bool bWarnedOfNoNearestSector = false;
	bool bWarnedOfNoRebaseShift = false;
};
