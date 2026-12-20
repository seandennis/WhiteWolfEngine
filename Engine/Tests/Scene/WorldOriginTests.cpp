#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

// The world origin of a scene (WScene::GetWorldOrigin, SetWorldOrigin, D-130): the sector of the world that the
// places of the scene are measured from, which a scene moves by shifting its roots.

namespace
{
	FWorldSector MakeSector(int64 X, int64 Y, int64 Z)
	{
		FWorldSector Sector;
		Sector.X = X;
		Sector.Y = Y;
		Sector.Z = Z;
		return Sector;
	}

	/** Creates an entity with a relative location and a scale, unturned. */
	WEntity* CreatePlaced(WScene& Scene, const char* Name, WEntity* Parent, const FVector& Location, float Scale)
	{
		WEntity* const Entity = Scene.CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		FTransform Transform;
		Transform.Location = Location;
		Transform.Scale = FVector3f(Scale);
		Entity->SetRelativeTransform(Transform);
		return Entity;
	}

	/** Returns where every entity of the scene is in it, in the order of the scene. */
	std::vector<FVector> GetWorldLocations(const WScene& Scene)
	{
		std::vector<FVector> Locations;
		for (const WEntity* const Entity : Scene.GetAllEntities())
		{
			Locations.push_back(Entity->GetWorldLocation());
		}
		return Locations;
	}

	/** Returns the one warning that was logged, or fails the test. */
	std::string GetOnlyWarning(const FScopedLogCapture& Capture)
	{
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		REQUIRE(Messages.size() == 1);
		CHECK(Messages[0].Verbosity == ELogVerbosity::Warning);
		return Messages[0].Text;
	}
}

TEST_SUITE("WScene")
{
	TEST_CASE("A new scene is measured from the sector at the origin, and the same sector again changes nothing")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(3.0, 4.0, 5.0), 1.0f);
		CHECK(Scene->GetWorldOrigin() == FWorldSector());
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());

		const FScopedLogCapture Capture;
		CHECK(Scene->SetWorldOrigin(FWorldSector()));

		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("Moving the origin shifts every root by the shift between the sectors, and leaves the children")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const First = CreatePlaced(*Scene.Get(), "First", nullptr, FVector(1.0, 2.0, 3.0), 1.0f);
		WEntity* const Child = CreatePlaced(*Scene.Get(), "Child", First, FVector(0.5, 0.0, -0.5), 1.0f);
		WEntity* const Grandchild = CreatePlaced(*Scene.Get(), "Grandchild", Child, FVector(0.0, 1.0, 0.0), 1.0f);
		WEntity* const Second = CreatePlaced(*Scene.Get(), "Second", nullptr, FVector(-10.0, 0.0, 0.0), 1.0f);
		const FWorldSector NewOrigin = MakeSector(2, -1, 0);

		REQUIRE(Scene->SetWorldOrigin(NewOrigin));

		CHECK(Scene->GetWorldOrigin() == NewOrigin);
		// Two sectors further along X and one back along Y: the places are 2048 metres less along X, and 1024 more
		// along Y, measured from there.
		CHECK(First->GetRelativeTransform().Location == FVector(1.0 - 2048.0, 2.0 + 1024.0, 3.0));
		CHECK(Second->GetRelativeTransform().Location == FVector(-10.0 - 2048.0, 1024.0, 0.0));
		CHECK(Child->GetRelativeTransform().Location == FVector(0.5, 0.0, -0.5));
		CHECK(Grandchild->GetRelativeTransform().Location == FVector(0.0, 1.0, 0.0));
		// The roots keep their order, and the tree its shape.
		REQUIRE(Scene->GetRootEntities().size() == 2);
		CHECK(Scene->GetRootEntities()[0] == First);
		CHECK(Scene->GetRootEntities()[1] == Second);
		CHECK(Grandchild->GetParent() == Child);

		// Back to where it was, everything is where it began.
		REQUIRE(Scene->SetWorldOrigin(FWorldSector()));
		CHECK(First->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		CHECK(Second->GetRelativeTransform().Location == FVector(-10.0, 0.0, 0.0));
	}

	TEST_CASE("Every place of the world stays where it is, to the last bit, on eighths of a metre near and far")
	{
		constexpr std::array<double, 3> Distances = {0.0, 1.0e6, 1.0e13};
		for (const double Distance : Distances)
		{
			CAPTURE(Distance);
			const FScopedSceneTest SceneTest;
			const FScopedTestScene Scene;
			// Eighths of a metre around the distance, with children below roots that are twice as large, all of which
			// double precision holds exactly there.
			for (int32 Index = 0; Index < 8; ++Index)
			{
				const double Eighths = static_cast<double>(Index) / 8.0;
				const FVector Place(Distance + Eighths, -Distance - 3.0 * Eighths, Distance * 0.5 + 100.0 + Eighths);
				WEntity* const Root = CreatePlaced(*Scene.Get(), "Root", nullptr, Place, 2.0f);
				CreatePlaced(*Scene.Get(), "Child", Root, FVector(0.125 * Index, -0.25, 0.375), 1.0f);
			}
			const std::vector<FVector> Before = GetWorldLocations(*Scene.Get());

			// The sector nearest to the first root, which takes every place near the new origin.
			const std::optional<FWorldSector> Nearest =
				FWorldSector::FindNearest(FWorldSector(), Scene->GetRootEntities()[0]->GetRelativeTransform().Location);
			REQUIRE(Nearest.has_value());
			const std::optional<FVector> Shift = FWorldSector::FindShift(FWorldSector(), *Nearest);
			REQUIRE(Shift.has_value());
			REQUIRE(Scene->SetWorldOrigin(*Nearest));

			const std::vector<FVector> After = GetWorldLocations(*Scene.Get());
			REQUIRE(After.size() == Before.size());
			for (std::size_t Index = 0; Index < After.size(); ++Index)
			{
				CAPTURE(Index);
				CHECK(After[Index] == Before[Index] + *Shift);
				// Measured from the new origin, every place is within a sector of it.
				CHECK(std::abs(After[Index].x) <= FWorldSector::SectorSize);
			}
		}
	}

	TEST_CASE("A shift of the most sectors is taken, and one sector more along one axis is refused unchanged")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		WEntity* const Root = CreatePlaced(*Scene.Get(), "Root", nullptr, FVector(0.5, 0.0, 0.0), 1.0f);

		const FScopedLogCapture Capture;
		const FWorldSector Furthest = MakeSector(0, FWorldSector::MaxShiftSectors, 0);
		REQUIRE(Scene->SetWorldOrigin(Furthest));
		CHECK(Root->GetRelativeTransform().Location == FVector(0.5, -9007199254740992.0, 0.0));
		REQUIRE(Scene->SetWorldOrigin(FWorldSector()));
		CHECK(Root->GetRelativeTransform().Location == FVector(0.5, 0.0, 0.0));
		CHECK(Capture.GetMessages().empty());

		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());
		const FWorldSector TooFar = MakeSector(0, 0, -FWorldSector::MaxShiftSectors - 1);
		CHECK_FALSE(Scene->SetWorldOrigin(TooFar));

		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
		CHECK(Scene->GetWorldOrigin() == FWorldSector());
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Field' cannot be measured from the sector [0, 0, -8796093022209]: it is measured from [0, 0, 0], "
			"and "
			"the two are more than 8796093022208 sectors apart along an axis");
	}

	TEST_CASE("A shift between the ends of int64 is refused, and the scene is left as it was")
	{
		const FScopedSceneTest SceneTest;
		std::string Error;
		WScene* const Far = FSceneSerializer::LoadFromText(
			R"({"Format": "WhiteWolfScene", "Version": 2, "Properties": {"Name": "Far"}, )"
			R"("WorldOrigin": [-9223372036854775808, 0, 0], "Entities": []})",
			Error);
		REQUIRE(Far != nullptr);
		Far->AddToRoot();
		const std::string Before = FSceneSerializer::SaveToText(*Far);

		const FScopedLogCapture Capture;
		CHECK_FALSE(Far->SetWorldOrigin(MakeSector(std::numeric_limits<int64>::max(), 0, 0)));

		CHECK(FSceneSerializer::SaveToText(*Far) == Before);
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Far' cannot be measured from the sector [9223372036854775807, 0, 0]: it is measured from "
			"[-9223372036854775808, 0, 0], and the two are more than 8796093022208 sectors apart along an axis");
		Far->RemoveFromRoot();
	}

	TEST_CASE("A root that would be at a place that is not finite refuses the move, and no root is moved")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		WEntity* const Fine = CreatePlaced(*Scene.Get(), "Fine", nullptr, FVector(1.0, 0.0, 0.0), 1.0f);
		const double Infinity = std::numeric_limits<double>::infinity();
		CreatePlaced(*Scene.Get(), "Lost", nullptr, FVector(0.0, 0.0, Infinity), 1.0f);
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());

		const FScopedLogCapture Capture;
		CHECK_FALSE(Scene->SetWorldOrigin(MakeSector(1, 0, 0)));

		CHECK(Fine->GetRelativeTransform().Location == FVector(1.0, 0.0, 0.0));
		CHECK(Scene->GetWorldOrigin() == FWorldSector());
		CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Field' cannot be measured from the sector [1, 0, 0]: entity 2 'Lost' would be at a place that is "
			"not finite");
	}

	TEST_CASE("A scene that plays, or that has been destroyed, is not moved")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0, 0.0, 0.0), 1.0f);
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());

		SUBCASE("Playing")
		{
			Scene->BeginPlay();
			const FScopedLogCapture Capture;
			CHECK_FALSE(Scene->SetWorldOrigin(MakeSector(0, 0, 1)));
			CHECK(GetOnlyWarning(Capture) ==
				"Scene 'Field' cannot be measured from the sector [0, 0, 1]: it plays, and its world origin is moved "
				"only outside a game");
			Scene->EndPlay();
			CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);

			// Once the game has ended, it is moved.
			CHECK(Scene->SetWorldOrigin(MakeSector(0, 0, 1)));
		}
		SUBCASE("Destroyed")
		{
			Scene->Destroy();
			const FScopedLogCapture Capture;
			CHECK_FALSE(Scene->SetWorldOrigin(MakeSector(0, 0, 1)));
			CHECK(Scene->GetWorldOrigin() == FWorldSector());
			CHECK(GetOnlyWarning(Capture) ==
				"Scene 'Field' cannot be measured from the sector [0, 0, 1]: it has been destroyed");
		}
	}
}
