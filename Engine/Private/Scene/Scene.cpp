#include "Scene/Scene.h"

#include "Audio/AudioWorld.h"
#include "Core/EnumClassFlags.h"
#include "Input/InputState.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Physics/PhysicsBackend.h"
#include "Physics/PhysicsScene.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RigidBodyComponent.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/CameraView.h"
#include "Scene/Prefab.h"
#include "Scene/SceneSerializer.h"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

constinit FLogCategory LogScene("LogScene", ELogVerbosity::Log);

namespace
{
	/** Appends Entity and then its descendants, parents before children. */
	void AppendEntityTree(WEntity* Entity, std::vector<WEntity*>& OutEntities)
	{
		// An explicit stack, so that a very deep hierarchy cannot overflow the call stack.
		std::vector<WEntity*> Pending{Entity};
		while (!Pending.empty())
		{
			WEntity* const Current = Pending.back();
			Pending.pop_back();
			OutEntities.push_back(Current);

			// Pushed in reverse, so that the first child is the next entity taken.
			const std::vector<TObjectPtr<WEntity>>& Children = Current->GetChildren();
			for (auto Iterator = Children.rbegin(); Iterator != Children.rend(); ++Iterator)
			{
				if (*Iterator != nullptr)
				{
					Pending.push_back(*Iterator);
				}
			}
		}
	}

	/**
	 * Returns the components of a scene for which IsWanted is true, in the order of the scene. The references are
	 * weak, because what a component does in a game may destroy the components that come after it.
	 */
	template <typename PredicateType>
	std::vector<TWeakObjectPtr<WComponent>> GatherComponents(const WScene& Scene, const PredicateType& IsWanted)
	{
		std::vector<TWeakObjectPtr<WComponent>> Gathered;
		for (const WEntity* const Entity : Scene.GetAllEntities())
		{
			for (const TObjectPtr<WComponent>& Component : Entity->GetComponents())
			{
				if (Component != nullptr && IsWanted(*Component))
				{
					Gathered.emplace_back(Component);
				}
			}
		}
		return Gathered;
	}

	/** Names a camera of a scene in a warning, as "Entity 'Player', WCameraComponent 7". */
	std::string DescribeCamera(const WCameraComponent& Camera)
	{
		return std::format(
			"Entity '{}', {} {}", Camera.GetOwner()->GetName(), Camera.GetClass()->GetName(), Camera.GetId());
	}

	/** Where the fatal errors of play calls made from inside a game say that they were made. */
	constexpr std::string_view InsideGameWords = "from inside a component's BeginPlay, Tick or EndPlay, or a collision "
												 "or trigger callback, or OnWorldOriginShifted";

	/**
	 * Returns the words that begin the warning of a world origin that a scene refuses, made only where one is refused,
	 * as a script may ask in every frame.
	 */
	std::string DescribeRefusedOrigin(std::string_view SceneName, const FWorldSector& NewOrigin)
	{
		return std::format("Scene '{}' cannot be measured from the sector [{}, {}, {}]",
			SceneName,
			NewOrigin.X,
			NewOrigin.Y,
			NewOrigin.Z);
	}

	/** Warns that a scene measured from Origin cannot be measured from NewOrigin, as no shift reaches it. */
	void WarnOfUnreachedOrigin(std::string_view SceneName, const FWorldSector& Origin, const FWorldSector& NewOrigin)
	{
		WW_LOG(LogScene,
			Warning,
			"{}: it is measured from [{}, {}, {}], and the two are more than {} sectors apart along an axis",
			DescribeRefusedOrigin(SceneName, NewOrigin),
			Origin.X,
			Origin.Y,
			Origin.Z,
			FWorldSector::MaxShiftSectors);
	}

	/** Returns true if every component of a place is a finite number. */
	bool IsFinite(const FVector& Vector)
	{
		return std::isfinite(Vector.x) && std::isfinite(Vector.y) && std::isfinite(Vector.z);
	}

	/**
	 * Counts a call of a component's BeginPlay, Tick or EndPlay, a collision or trigger callback or
	 * OnWorldOriginShifted in a game, for as long as it runs, also when it ends in a fatal error that a test has turned
	 * into an exception.
	 */
	class FPlayCallScope
	{
	public:
		explicit FPlayCallScope(int32& InDepth)
			: Depth(InDepth)
		{
			++Depth;
		}

		~FPlayCallScope()
		{
			--Depth;
		}

		FPlayCallScope(const FPlayCallScope&) = delete;
		FPlayCallScope& operator=(const FPlayCallScope&) = delete;

	private:
		int32& Depth;
	};

	/**
	 * Marks the scene as telling its components that its origin moved, for as long as it does, also when that ends in
	 * a fatal error that a test has turned into an exception.
	 */
	class FTellingOfShiftScope
	{
	public:
		explicit FTellingOfShiftScope(bool& bInIsTelling)
			: bIsTelling(bInIsTelling)
			, bWasTelling(bInIsTelling)
		{
			bIsTelling = true;
		}

		~FTellingOfShiftScope()
		{
			bIsTelling = bWasTelling;
		}

		FTellingOfShiftScope(const FTellingOfShiftScope&) = delete;
		FTellingOfShiftScope& operator=(const FTellingOfShiftScope&) = delete;

	private:
		bool& bIsTelling;
		const bool bWasTelling;
	};
}

// Here, where the physics and audio worlds are whole types, which the scene's unique pointers to them need to be made
// and freed.
WScene::WScene() = default;

WScene::~WScene() = default;

const std::string& WScene::GetName() const
{
	return Name;
}

void WScene::SetName(const std::string& NewName)
{
	Name = NewName;
}

WEntity* WScene::CreateEntity(const std::string& EntityName, WEntity* ParentEntity)
{
	if (!IsValid(this))
	{
		WW_LOG(LogScene, Warning, "CreateEntity: scene '{}' has been destroyed", Name);
		return nullptr;
	}
	if (ParentEntity != nullptr)
	{
		if (!IsValid(ParentEntity))
		{
			WW_LOG(LogScene, Warning, "CreateEntity: the parent given for entity '{}' has been destroyed", EntityName);
			return nullptr;
		}
		if (ParentEntity->GetScene() != this)
		{
			WW_LOG(LogScene,
				Warning,
				"CreateEntity: the parent given for entity '{}' is not in scene '{}'",
				EntityName,
				Name);
			return nullptr;
		}
	}

	return CreateEntityWithId(EntityName, ParentEntity, AllocateId());
}

WEntity* WScene::CreateEntityWithId(const std::string& EntityName, WEntity* ParentEntity, int64 EntityId)
{
	WEntity* const Entity = NewObject<WEntity>();
	Entity->Name = EntityName;
	Entity->Id = EntityId;
	Entity->Scene = this;
	Entity->Parent = ParentEntity;
	RegisterObject(EntityId, *Entity);

	if (ParentEntity != nullptr)
	{
		ParentEntity->Children.push_back(Entity);
	}
	else
	{
		RootEntities.push_back(Entity);
	}

	return Entity;
}

const std::vector<TObjectPtr<WEntity>>& WScene::GetRootEntities() const
{
	return RootEntities;
}

std::vector<WEntity*> WScene::GetAllEntities() const
{
	std::vector<WEntity*> Entities;
	for (const TObjectPtr<WEntity>& RootEntity : RootEntities)
	{
		if (RootEntity != nullptr)
		{
			AppendEntityTree(RootEntity, Entities);
		}
	}
	return Entities;
}

WEntity* WScene::FindEntityById(int64 EntityId) const
{
	return Cast<WEntity>(FindObjectById(EntityId));
}

WComponent* WScene::FindComponentById(int64 ComponentId) const
{
	return Cast<WComponent>(FindObjectById(ComponentId));
}

void WScene::DestroyEntity(WEntity* Entity)
{
	if (Entity == nullptr)
	{
		WW_LOG(LogScene, Warning, "DestroyEntity: scene '{}' was given no entity to destroy", Name);
		return;
	}
	if (!IsValid(Entity))
	{
		WW_LOG(LogScene,
			Warning,
			"DestroyEntity: entity '{}' has been destroyed already, and scene '{}' destroys nothing",
			Entity->GetName(),
			Name);
		return;
	}
	if (Entity->GetScene() != this)
	{
		WW_LOG(LogScene,
			Warning,
			"DestroyEntity: entity '{}' is not in scene '{}', which destroys only its own entities",
			Entity->GetName(),
			Name);
		return;
	}
	Entity->Destroy();
}

WEntity* WScene::SpawnPrefab(WPrefab* Prefab, const FTransform& Transform, WEntity* Parent)
{
	if (Prefab == nullptr)
	{
		WW_LOG(LogScene, Warning, "SpawnPrefab: scene '{}' was given no prefab to spawn", Name);
		return nullptr;
	}
	if (!IsValid(Prefab))
	{
		WW_LOG(
			LogScene, Warning, "SpawnPrefab: the prefab given has been destroyed, and scene '{}' spawns nothing", Name);
		return nullptr;
	}

	std::string Error;
	WEntity* const Root = FSceneSerializer::SpawnPrefab(*Prefab, *this, Transform, Parent, Error);
	if (Root == nullptr)
	{
		WW_LOG(LogScene, Warning, "SpawnPrefab: {}", Error);
	}
	return Root;
}

WEntity* WScene::FindEntityByName(const std::string& EntityName) const
{
	const std::vector<WEntity*> Entities = GetAllEntities();
	const auto Found = std::ranges::find_if(
		Entities, [&EntityName](const WEntity* Entity) { return Entity->GetName() == EntityName; });
	return Found != Entities.end() ? *Found : nullptr;
}

int64 WScene::GetNextId() const
{
	return NextId;
}

void WScene::DestroyAllEntities()
{
	// Each entity removes itself from RootEntities as it is destroyed, so the list is taken first.
	const std::vector<TObjectPtr<WEntity>> RemovedEntities = std::exchange(RootEntities, {});
	for (const TObjectPtr<WEntity>& Entity : RemovedEntities)
	{
		if (Entity != nullptr)
		{
			Entity->Destroy();
		}
	}
}

FWorldSector WScene::GetWorldOrigin() const
{
	return WorldOrigin;
}

bool WScene::SetWorldOrigin(const FWorldSector& NewOrigin)
{
	if (!IsValid(this))
	{
		WW_LOG(LogScene, Warning, "{}: it has been destroyed", DescribeRefusedOrigin(Name, NewOrigin));
		return false;
	}
	if (bIsTellingOfShift && PlayCallDepth == 0)
	{
		WW_LOG(LogScene,
			Warning,
			"{}: its components are being told that it is measured from another sector, and it is moved again only "
			"once they have been",
			DescribeRefusedOrigin(Name, NewOrigin));
		return false;
	}
	const std::optional<FVector> Shift = FWorldSector::FindShift(WorldOrigin, NewOrigin);
	if (!Shift.has_value())
	{
		WarnOfUnreachedOrigin(Name, WorldOrigin, NewOrigin);
		return false;
	}

	// Inside a play call the frame goes on, and has to see one origin to its end: the step of the physics compares the
	// entities with what it read back from them, and the sound measures every source from the listener.
	if (PlayCallDepth > 0)
	{
		KeptWorldOrigin = NewOrigin;
		return true;
	}
	KeptWorldOrigin.reset();
	if (NewOrigin != WorldOrigin)
	{
		MoveWorldOrigin(NewOrigin, *Shift);
	}
	return true;
}

double WScene::GetOriginRebaseDistance() const
{
	return OriginRebaseDistance;
}

void WScene::SetOriginRebaseDistance(double NewDistance)
{
	if (!std::isfinite(NewDistance) || NewDistance < 0.0)
	{
		WW_LOG(LogScene,
			Warning,
			"Scene '{}' is not given the distance {} to rebase its world origin at: a distance is a finite number of "
			"metres of zero or more, and it keeps {}",
			Name,
			NewDistance,
			OriginRebaseDistance);
		return;
	}
	OriginRebaseDistance = NewDistance;
}

void WScene::RebaseToGameCamera()
{
	if (OriginRebaseDistance == 0.0)
	{
		return;
	}
	if (!std::isfinite(OriginRebaseDistance) || OriginRebaseDistance < 0.0)
	{
		if (!std::exchange(bWarnedOfRebaseDistance, true))
		{
			WW_LOG(LogScene,
				Warning,
				"Scene '{}' does not rebase its world origin: its distance for it, {}, is not a finite number "
				"of metres of zero or more, so it is taken as never",
				Name,
				OriginRebaseDistance);
		}
		return;
	}

	const WCameraComponent* const GameCamera = FindGameCamera();
	if (GameCamera == nullptr)
	{
		if (!std::exchange(bWarnedOfNoRebaseCamera, true))
		{
			WW_LOG(LogScene,
				Warning,
				"Scene '{}' does not rebase its world origin: it has no camera that has begun play, whose place it "
				"follows",
				Name);
		}
		return;
	}

	// The entity's place and not the view's, which puts a camera that is not finite at the origin. Asked before the
	// distance, which a place that is not finite never passes.
	const FVector Place = GameCamera->GetOwner()->GetWorldLocation();
	if (!IsFinite(Place))
	{
		if (!std::exchange(bWarnedOfRebaseCameraPlace, true))
		{
			WW_LOG(LogScene,
				Warning,
				"Scene '{}' does not rebase its world origin: its game's camera, {}, is at ({}, {}, {}), which is not "
				"finite",
				Name,
				DescribeCamera(*GameCamera),
				Place.x,
				Place.y,
				Place.z);
		}
		return;
	}
	if (glm::length(Place) <= OriginRebaseDistance)
	{
		return;
	}

	const std::optional<FWorldSector> Nearest = FWorldSector::FindNearest(WorldOrigin, Place);
	if (!Nearest.has_value())
	{
		if (!std::exchange(bWarnedOfNoNearestSector, true))
		{
			WW_LOG(LogScene,
				Warning,
				"Scene '{}' does not rebase its world origin: its game's camera, {}, is at ({}, {}, {}) from "
				"the sector [{}, {}, {}], further than any sector of the world is from its origin",
				Name,
				DescribeCamera(*GameCamera),
				Place.x,
				Place.y,
				Place.z,
				WorldOrigin.X,
				WorldOrigin.Y,
				WorldOrigin.Z);
		}
		return;
	}
	if (*Nearest == WorldOrigin)
	{
		return;
	}

	const std::optional<FVector> Added = FWorldSector::FindShift(WorldOrigin, *Nearest);
	if (!Added.has_value())
	{
		if (!std::exchange(bWarnedOfNoRebaseShift, true))
		{
			WW_LOG(LogScene,
				Warning,
				"Scene '{}' does not rebase its world origin: the sector [{}, {}, {}] nearest to its game's "
				"camera, {}, is more than {} sectors from [{}, {}, {}], which it is measured from, along an axis",
				Name,
				Nearest->X,
				Nearest->Y,
				Nearest->Z,
				DescribeCamera(*GameCamera),
				FWorldSector::MaxShiftSectors,
				WorldOrigin.X,
				WorldOrigin.Y,
				WorldOrigin.Z);
		}
		return;
	}

	// A place halfway between two sectors has the higher for its nearest, from where the camera is no nearer: moving
	// every root, the physics and every component for that would be for nothing.
	const bool bIsNearer = glm::length(Place + *Added) < glm::length(Place);
	if (!bIsNearer)
	{
		return;
	}
	MoveWorldOrigin(*Nearest, *Added);
}

void WScene::MoveWorldOrigin(const FWorldSector& NewOrigin, const FVector& Added)
{
	// Before the roots move, so that the physics can tell the entities that something moved since its last step from
	// those that only the shift moves.
	if (PhysicsWorld != nullptr)
	{
		PhysicsWorld->NoteUnseenMoves();
	}

	// A finite place plus a shift of at most 2^53 metres is finite, and a coordinate that is not finite stays what it
	// was, so every root is moved and none can stop the move.
	for (const TObjectPtr<WEntity>& Root : RootEntities)
	{
		if (Root == nullptr)
		{
			continue;
		}
		FTransform Transform = Root->GetRelativeTransform();
		Transform.Location += Added;
		Root->SetRelativeTransform(Transform);
	}
	WorldOrigin = NewOrigin;

	if (PhysicsWorld != nullptr)
	{
		PhysicsWorld->ShiftOrigin(Added);
	}

	// Last, once everything is where it is measured from now, and through weak references, as a component may destroy
	// what comes after it. A move asked for from inside is kept in a game and refused outside one, so this does not
	// begin again while it goes on.
	// A subtraction from zero, so that an axis along which nothing moved is a zero above zero, however a minus is made.
	const FVector Shift = FVector(0.0) - Added;
	const std::vector<TWeakObjectPtr<WComponent>> Components =
		GatherComponents(*this, []([[maybe_unused]] const WComponent& Component) { return true; });
	const FTellingOfShiftScope TellingScope(bIsTellingOfShift);
	for (const TWeakObjectPtr<WComponent>& Component : Components)
	{
		if (WComponent* const Told = Component.Get())
		{
			ShiftComponentOrigin(*Told, Shift);
		}
	}
}

void WScene::ShiftComponentOrigin(WComponent& Component, const FVector& Shift)
{
	if (bIsPlaying)
	{
		const FPlayCallScope CallScope(PlayCallDepth);
		Component.OnWorldOriginShifted(Shift);
		return;
	}
	Component.OnWorldOriginShifted(Shift);
}

void WScene::BeginPlay(double FrameSeconds, const FPlayServices& Services)
{
	WW_CHECKF(PlayCallDepth == 0, "Scene '{}' cannot begin play {}", Name, InsideGameWords);
	WW_CHECKF(IsValid(this), "Scene '{}' cannot begin play: it has been destroyed", Name);
	WW_CHECKF(!bIsPlaying, "Scene '{}' cannot begin play: it plays already", Name);
	WW_CHECKF(std::isfinite(FrameSeconds) && FrameSeconds > 0.0,
		"Scene '{}' cannot begin play in frames of {} seconds: a frame lasts a number of seconds above zero",
		Name,
		FrameSeconds);
	WClass* const BackendClass = Services.PhysicsBackend;
	WW_CHECKF(BackendClass == nullptr || BackendClass->IsChildOf(WPhysicsBackend::StaticClass()),
		"Scene '{}' cannot begin play with {} as its physics backend: it is not a class of physics backend",
		Name,
		BackendClass != nullptr ? BackendClass->GetName() : std::string());
	WW_CHECKF(BackendClass == nullptr || !BackendClass->IsAbstract(),
		"Scene '{}' cannot begin play with {} as its physics backend: the class is abstract",
		Name,
		BackendClass != nullptr ? BackendClass->GetName() : std::string());
	// Outside a game the telling of a moved origin is no play call, and the components after the one that is told
	// would be told from inside a game that the first began, which none of them has begun.
	WW_CHECKF(!bIsTellingOfShift,
		"Scene '{}' cannot begin play from inside a component's OnWorldOriginShifted: its components are being told "
		"that it is measured from another sector",
		Name);

	// The audio is made first, as it checks the engine that it is given, so that a game that cannot begin leaves
	// nothing made. Like the physics, it is there before the first component begins, which can play a sound.
	std::unique_ptr<FAudioWorld> NewAudioWorld = std::make_unique<FAudioWorld>(Services.Audio, *this, FrameSeconds);

	// The physics is there before the first component begins, so that what a component gives its rigid body in
	// BeginPlay is kept for a body.
	std::unique_ptr<IPhysicsScene> PhysicsScene;
	if (BackendClass != nullptr)
	{
		// Kept by the scene only once it has made a physics scene, so that a scene that does not play has no backend.
		WPhysicsBackend* const Backend = NewObject<WPhysicsBackend>(BackendClass);
		PhysicsScene = Backend->CreateScene();
		WW_CHECKF(PhysicsScene != nullptr, "The physics backend {} made no physics scene", BackendClass->GetName());
		PhysicsBackend = Backend;
	}
	PhysicsWorld = std::make_unique<FPhysicsWorld>(std::move(PhysicsScene));
	AudioWorld = std::move(NewAudioWorld);
	Input = Services.Input;
	// What an earlier game warned of, this one warns of again.
	CamerasWarnedOfAsSecond.clear();
	CameraValuesWarnedOf.clear();
	bWarnedOfRebaseDistance = false;
	bWarnedOfNoRebaseCamera = false;
	bWarnedOfRebaseCameraPlace = false;
	bWarnedOfNoNearestSector = false;
	bWarnedOfNoRebaseShift = false;

	bIsPlaying = true;
	PlayFrameSeconds = FrameSeconds;
	PlayedFrameCount = 0;

	const std::vector<TWeakObjectPtr<WComponent>> Components =
		GatherComponents(*this, [](const WComponent& Component) { return !Component.bHasBegunPlay; });
	for (const TWeakObjectPtr<WComponent>& Component : Components)
	{
		WComponent* const Existing = Component.Get();
		if (Existing != nullptr)
		{
			BeginComponentPlay(*Existing);
		}
	}

	// Once every component has begun, so that the game's camera is the one that its first frame is seen through.
	WarnOfGameCameras();
}

void WScene::StepFrame()
{
	WW_CHECKF(PlayCallDepth == 0, "Scene '{}' cannot play a frame {}", Name, InsideGameWords);
	WW_CHECKF(bIsPlaying, "Scene '{}' cannot play a frame: it does not play", Name);

	// The count goes up first, so that what ticks sees the time that its frame brings the game to.
	++PlayedFrameCount;

	const std::vector<TWeakObjectPtr<WComponent>> Components = GatherComponents(
		*this, [](const WComponent& Component) { return !Component.bHasBegunPlay || Component.bCanEverTick; });

	// What was attached since the last frame begins before anything ticks, so that a component that ticks finds the
	// others of the frame begun.
	for (const TWeakObjectPtr<WComponent>& Component : Components)
	{
		WComponent* const Existing = Component.Get();
		if (Existing != nullptr && !Existing->bHasBegunPlay)
		{
			BeginComponentPlay(*Existing);
		}
	}

	for (const TWeakObjectPtr<WComponent>& Component : Components)
	{
		WComponent* const Existing = Component.Get();
		if (Existing != nullptr && Existing->bCanEverTick)
		{
			TickComponent(*Existing);
		}
	}

	// After the ticks, so that what the components did in the frame, the places they gave and the pushes, is in the
	// step, and what ticks in the next frame finds the bodies where the step put them. The step ends by telling
	// components of what began and stopped touching in it.
	PhysicsWorld->Step(*this, PlayFrameSeconds);

	// Last, so that a sound that anything in the frame played, also in a collision callback, begins with the frame,
	// and is heard where the physics has put its entity.
	AudioWorld->Step(*this);

	// After everything else in the frame, which has seen one origin. The origin is the one that the request was taken
	// against unless the request was kept from the telling of a move at the end of the frame before, after which the
	// scene rebased to its camera: the shift is found again, and a sector that it no longer reaches is refused.
	if (KeptWorldOrigin.has_value())
	{
		const FWorldSector NewOrigin = *KeptWorldOrigin;
		KeptWorldOrigin.reset();
		if (NewOrigin != WorldOrigin)
		{
			const std::optional<FVector> Shift = FWorldSector::FindShift(WorldOrigin, NewOrigin);
			if (Shift.has_value())
			{
				MoveWorldOrigin(NewOrigin, *Shift);
			}
			else
			{
				WarnOfUnreachedOrigin(Name, WorldOrigin, NewOrigin);
			}
		}
	}

	// Here, whoever asks for the camera or its view, so that the log of a game is the same in the editor's window, in
	// an agent's session and in a test; and after the origin has moved, where the camera is seen from now.
	WarnOfGameCameras();

	// After the request of a play call, which a script made for a reason of its own, and before the input begins a
	// frame, so that what is told of the move reads the input of the frame.
	RebaseToGameCamera();

	// Last, so that everything in the frame, also what was told of the moved origin, read the input that the frame was
	// given, and what is given before the next frame is what that frame reads.
	if (Input != nullptr)
	{
		Input->BeginFrame();
	}
}

void WScene::EndPlay()
{
	WW_CHECKF(PlayCallDepth == 0, "Scene '{}' cannot end play {}", Name, InsideGameWords);
	if (!bIsPlaying)
	{
		return;
	}

	// The game is over before the first component is told, so that each of them finds the scene no longer playing.
	bIsPlaying = false;

	const std::vector<TWeakObjectPtr<WComponent>> Components =
		GatherComponents(*this, [](const WComponent& Component) { return Component.bHasBegunPlay; });
	for (auto Iterator = Components.rbegin(); Iterator != Components.rend(); ++Iterator)
	{
		WComponent* const Existing = Iterator->Get();
		if (Existing != nullptr)
		{
			EndComponentPlay(*Existing, EEndPlayReason::PlayEnded);
		}
	}

	// After the components, whose rigid bodies have taken their bodies out of it as they ended, and whose audio
	// sources have let go of their sounds.
	PhysicsWorld.reset();
	PhysicsBackend = nullptr;
	AudioWorld.reset();
	// Whoever gave the input may let it go once the game has ended, as a play session does.
	Input = nullptr;

	// A request of the last frames' play calls, or of the components as they ended, has no frame left to end.
	KeptWorldOrigin.reset();
}

bool WScene::IsPlaying() const
{
	return bIsPlaying;
}

double WScene::GetFrameSeconds() const
{
	return PlayFrameSeconds;
}

int64 WScene::GetPlayedFrameCount() const
{
	return PlayedFrameCount;
}

double WScene::GetPlayedSeconds() const
{
	// One multiplication, never a sum of frames, so that the time is exact however the frames were stepped.
	return static_cast<double>(PlayedFrameCount) * PlayFrameSeconds;
}

WPhysicsBackend* WScene::GetPhysicsBackend() const
{
	return PhysicsBackend;
}

bool WScene::RayCastPhysics(const FVector& Start,
	const FVector3f& Direction,
	double MaxDistance,
	TObjectPtr<WEntity>& OutEntity,
	FVector& OutPoint,
	FVector3f& OutNormal) const
{
	// The arguments are looked at whether or not the scene plays, so that a mistake in them is named wherever it is
	// made. The length is taken in double precision, in which every direction of finite components, not all of them
	// zero, has one: in single precision the squares of very small or very large components would not.
	const FVector DirectionInDouble(Direction);
	const double Length = glm::length(DirectionInDouble);
	std::string Problem;
	if (!IsFinite(Start))
	{
		Problem = std::format("the start ({}, {}, {}), which is not finite", Start.x, Start.y, Start.z);
	}
	else if (!std::isfinite(Length))
	{
		Problem = std::format("the direction ({}, {}, {}), which is not finite", Direction.x, Direction.y, Direction.z);
	}
	else if (Length == 0.0)
	{
		Problem = std::format("the direction ({}, {}, {}), which has no length", Direction.x, Direction.y, Direction.z);
	}
	else if (!(std::isfinite(MaxDistance) && MaxDistance > 0.0))
	{
		Problem = std::format("the distance {}, which is not finite and above zero", MaxDistance);
	}
	if (!Problem.empty())
	{
		WW_LOG(LogPhysics, Warning, "Scene '{}': RayCastPhysics was given {}, and meets nothing.", Name, Problem);
		return false;
	}

	// As the game ends, its components are told that it is over before its physics goes.
	if (!bIsPlaying || PhysicsWorld == nullptr)
	{
		return false;
	}
	if (!PhysicsWorld->CanMeasure(Start))
	{
		WW_LOG(LogPhysics,
			Warning,
			"Scene '{}': RayCastPhysics was given the start ({}, {}, {}), which is too far from the bodies of the game "
			"to be measured from them, and meets nothing.",
			Name,
			Start.x,
			Start.y,
			Start.z);
		return false;
	}
	const std::optional<FPhysicsWorld::FRayHit> Hit =
		PhysicsWorld->RayCast(Start, FVector3f(DirectionInDouble / Length), MaxDistance);
	if (!Hit.has_value() || Hit->Entity == nullptr)
	{
		return false;
	}
	OutEntity = Hit->Entity;
	OutPoint = Hit->Point;
	OutNormal = Hit->Normal;
	return true;
}

void WScene::OnDestroyed()
{
	Super::OnDestroyed();

	WW_CHECKF(PlayCallDepth == 0, "Scene '{}' cannot be destroyed {}", Name, InsideGameWords);
	// A game that is going on ends before the entities go, so that its components are told that the game ended,
	// in the order in which a game ends, rather than one by one that they were destroyed.
	EndPlay();
	DestroyAllEntities();

	// A whole scene has just become garbage. Collecting it soon, rather than when the timer next comes round,
	// frees its memory and resources before the next scene needs them.
	FGarbageCollector::RequestCollection();
}

void WScene::BeginDestroy()
{
	// A scene that is collected while it plays, without having been destroyed, still has the physics scene of its
	// game, which holds what a plugin's library made, and the sounds that the game plays in its audio engine. Its
	// components are being collected with it, and are not told.
	PhysicsWorld.reset();
	AudioWorld.reset();
	// Whoever owns the input, as a play session, may be gone already, and nothing that is collected with the scene may
	// read through it.
	Input = nullptr;

	Super::BeginDestroy();
}

void WScene::RemovePhysicsBody(const WRigidBodyComponent& RigidBody)
{
	if (PhysicsWorld != nullptr)
	{
		PhysicsWorld->RemoveBody(RigidBody);
	}
}

bool WScene::IsKeyDown(EKey Key) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->IsKeyDown(Key);
}

bool WScene::WasKeyPressed(EKey Key) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->WasKeyPressed(Key);
}

bool WScene::WasKeyReleased(EKey Key) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->WasKeyReleased(Key);
}

bool WScene::IsMouseButtonDown(EMouseButton Button) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->IsMouseButtonDown(Button);
}

bool WScene::WasMouseButtonPressed(EMouseButton Button) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->WasMouseButtonPressed(Button);
}

bool WScene::WasMouseButtonReleased(EMouseButton Button) const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr && PlayInput->WasMouseButtonReleased(Button);
}

void WScene::GetMouseMovement(double& OutX, double& OutY) const
{
	const FInputState* const PlayInput = GetPlayInput();
	const FVector2D Movement = PlayInput != nullptr ? PlayInput->GetMouseDelta() : FVector2D(0.0);
	OutX = Movement.x;
	OutY = Movement.y;
}

double WScene::GetScroll() const
{
	const FInputState* const PlayInput = GetPlayInput();
	return PlayInput != nullptr ? PlayInput->GetScrollDelta().y : 0.0;
}

WCameraComponent* WScene::FindGameCamera() const
{
	if (!bIsPlaying)
	{
		return nullptr;
	}
	for (WCameraComponent* const Camera : GetComponents<WCameraComponent>())
	{
		if (Camera->HasBegunPlay())
		{
			return Camera;
		}
	}
	return nullptr;
}

void WScene::WarnOfGameCameras()
{
	const WCameraComponent* const GameCamera = FindGameCamera();
	if (GameCamera == nullptr)
	{
		return;
	}

	for (const WCameraComponent* const Camera : GetComponents<WCameraComponent>())
	{
		const bool bIsAnotherBegunCamera = Camera != GameCamera && Camera->HasBegunPlay();
		if (bIsAnotherBegunCamera && CamerasWarnedOfAsSecond.insert(Camera->GetId()).second)
		{
			WW_LOG(LogScene,
				Warning,
				"{}: another camera comes before it in the scene, so the game is not seen through it.",
				DescribeCamera(*Camera));
		}
	}

	const ECameraViewReplacements Replaced = GameCamera->FindReplacedValues();
	ECameraViewReplacements& Warned = CameraValuesWarnedOf[GameCamera->GetId()];
	const ECameraViewReplacements NotWarnedYet = Replaced & ~Warned;
	if (NotWarnedYet == ECameraViewReplacements::None)
	{
		return;
	}
	Warned |= NotWarnedYet;

	const std::string Camera = DescribeCamera(*GameCamera);
	const FTransform WorldTransform = GameCamera->GetOwner()->GetWorldTransform();
	const FCameraView Defaults;
	if (EnumHasAnyFlags(NotWarnedYet, ECameraViewReplacements::Location))
	{
		const FVector& Location = WorldTransform.Location;
		WW_LOG(LogScene,
			Warning,
			"{}: its place ({}, {}, {}) is not finite, so the game is seen from (0, 0, 0).",
			Camera,
			Location.x,
			Location.y,
			Location.z);
	}
	if (EnumHasAnyFlags(NotWarnedYet, ECameraViewReplacements::Rotation))
	{
		const FQuat& Rotation = WorldTransform.Rotation;
		WW_LOG(LogScene,
			Warning,
			"{}: its rotation [{}, {}, {}, {}] is not finite or has no length, so the game is seen facing along -Z.",
			Camera,
			Rotation.w,
			Rotation.x,
			Rotation.y,
			Rotation.z);
	}
	if (EnumHasAnyFlags(NotWarnedYet, ECameraViewReplacements::VerticalFieldOfView))
	{
		WW_LOG(LogScene,
			Warning,
			"{}: its vertical field of view {} is not between {} and {} degrees, so the game is seen with {}.",
			Camera,
			GameCamera->VerticalFieldOfView,
			FCameraView::MinFieldOfView,
			FCameraView::MaxFieldOfView,
			Defaults.VerticalFieldOfView);
	}
	if (EnumHasAnyFlags(NotWarnedYet, ECameraViewReplacements::NearPlane))
	{
		WW_LOG(LogScene,
			Warning,
			"{}: its near plane {} is not finite and above zero, so the game is seen with {}.",
			Camera,
			GameCamera->NearPlane,
			Defaults.NearPlane);
	}
	if (EnumHasAnyFlags(NotWarnedYet, ECameraViewReplacements::Exposure))
	{
		WW_LOG(LogScene,
			Warning,
			"{}: its exposure {} is not finite and above zero, so the game is seen with {}.",
			Camera,
			GameCamera->Exposure,
			Defaults.Exposure);
	}
}

const FInputState* WScene::GetPlayInput() const
{
	// Asked first, so that a scene whose game has ended reads nothing of an input that may be gone.
	return bIsPlaying ? Input : nullptr;
}

FAudioWorld* WScene::GetAudioWorld() const
{
	return AudioWorld.get();
}

void WScene::BeginComponentPlay(WComponent& Component)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	// Set before the call, so that a component that destroys itself in BeginPlay is told EndPlay as well.
	Component.bHasBegunPlay = true;
	Component.BeginPlay();
}

void WScene::TickComponent(WComponent& Component)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	Component.Tick(PlayFrameSeconds);
}

void WScene::EndComponentPlay(WComponent& Component, EEndPlayReason Reason)
{
	if (!Component.bHasBegunPlay)
	{
		return;
	}

	const FPlayCallScope CallScope(PlayCallDepth);
	// Cleared before the call, so that the component is told only once, whatever it destroys in EndPlay.
	Component.bHasBegunPlay = false;
	Component.EndPlay(Reason);
}

void WScene::BeginComponentCollision(
	WComponent& Component, WEntity* Other, const FVector& Point, const FVector3f& Normal)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	Component.OnCollisionBegin(Other, Point, Normal);
}

void WScene::EndComponentCollision(WComponent& Component, WEntity* Other)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	Component.OnCollisionEnd(Other);
}

void WScene::EnterComponentTrigger(WComponent& Component, WEntity* Other)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	Component.OnTriggerEnter(Other);
}

void WScene::LeaveComponentTrigger(WComponent& Component, WEntity* Other)
{
	const FPlayCallScope CallScope(PlayCallDepth);
	Component.OnTriggerLeave(Other);
}

int64 WScene::AllocateId()
{
	return NextId++;
}

void WScene::RegisterObject(int64 ObjectId, const WObject& Object)
{
	ObjectsById[ObjectId] = FWeakObjectPtr(&Object);
	NextId = std::max(NextId, ObjectId + 1);
}

void WScene::UnregisterObject(int64 ObjectId)
{
	ObjectsById.erase(ObjectId);
}

WObject* WScene::FindObjectById(int64 ObjectId) const
{
	const auto Found = ObjectsById.find(ObjectId);
	return Found != ObjectsById.end() ? Found->second.Get() : nullptr;
}
