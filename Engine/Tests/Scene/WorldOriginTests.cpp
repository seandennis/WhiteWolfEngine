#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Reflection/Function.h"
#include "Reflection/Property.h"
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
#include <string_view>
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

	/**
	 * Keeps a scene that a test loaded in the root set for as long as it lives, and lets go of it when it goes, also
	 * when a failed REQUIRE leaves the test.
	 */
	class FRootedScene
	{
	public:
		explicit FRootedScene(WScene& InScene)
			: Scene(InScene)
		{
			Scene.AddToRoot();
		}

		~FRootedScene()
		{
			Scene.RemoveFromRoot();
		}

		FRootedScene(const FRootedScene&) = delete;
		FRootedScene& operator=(const FRootedScene&) = delete;

		WScene& Get() const
		{
			return Scene;
		}

	private:
		WScene& Scene;
	};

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

			// The sector nearest to the first root, which takes every place near the new origin, and one sector
			// further along every axis, so that the scene moves along all three at every distance, also at the origin.
			const std::optional<FWorldSector> Nearest =
				FWorldSector::FindNearest(FWorldSector(), Scene->GetRootEntities()[0]->GetRelativeTransform().Location);
			REQUIRE(Nearest.has_value());
			const FWorldSector NewOrigin = MakeSector(Nearest->X + 1, Nearest->Y - 1, Nearest->Z + 1);
			const std::optional<FVector> Shift = FWorldSector::FindShift(FWorldSector(), NewOrigin);
			REQUIRE(Shift.has_value());
			REQUIRE(Shift->x <= -FWorldSector::SectorSize);
			REQUIRE(Shift->y >= FWorldSector::SectorSize);
			REQUIRE(Shift->z <= -FWorldSector::SectorSize);
			REQUIRE(Scene->SetWorldOrigin(NewOrigin));

			const std::vector<FVector> After = GetWorldLocations(*Scene.Get());
			REQUIRE(After.size() == Before.size());
			for (std::size_t Index = 0; Index < After.size(); ++Index)
			{
				CAPTURE(Index);
				CHECK(After[Index] == Before[Index] + *Shift);
				// Measured from the new origin, every place is within two sectors of it along X.
				CHECK(std::abs(After[Index].x) <= 2.0 * FWorldSector::SectorSize);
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
			"Scene 'Field' cannot be measured from the sector [0, 0, -8796093022209]: it is measured from "
			"[0, 0, 0], and the two are more than 8796093022208 sectors apart along an axis");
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
		const FRootedScene Rooted(*Far);
		const std::string Before = FSceneSerializer::SaveToText(*Far);

		const FScopedLogCapture Capture;
		CHECK_FALSE(Far->SetWorldOrigin(MakeSector(std::numeric_limits<int64>::max(), 0, 0)));

		CHECK(FSceneSerializer::SaveToText(*Far) == Before);
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Far' cannot be measured from the sector [9223372036854775807, 0, 0]: it is measured from "
			"[-9223372036854775808, 0, 0], and the two are more than 8796093022208 sectors apart along an axis");
	}

	TEST_CASE("A component that is attached while a scene is loaded finds the scene measured from its saved origin")
	{
		const FScopedSceneTest SceneTest;
		std::vector<FWorldSector> Seen;
		FTestComponentStats::Get().OnAttached = [&Seen](WTestComponent& Component)
		{
			Seen.push_back(Component.GetScene()->GetWorldOrigin());
		};
		std::string Error;
		WScene* const Loaded = FSceneSerializer::LoadFromText(
			R"({"Format": "WhiteWolfScene", "Version": 2, "Properties": {"Name": "Far"}, "WorldOrigin": [3, -2, 7], )"
			R"("Entities": [{"Id": 1, "Components": [{"Id": 2, "Class": "WTestComponent", "Properties": {}}]}]})",
			Error);
		FTestComponentStats::Get().OnAttached = nullptr;
		INFO("Error: ", Error);
		REQUIRE(Loaded != nullptr);
		const FRootedScene Rooted(*Loaded);

		CHECK(Seen == std::vector<FWorldSector>{MakeSector(3, -2, 7)});
		CHECK(Loaded->GetWorldOrigin() == MakeSector(3, -2, 7));
	}

	TEST_CASE("A root at no finite place is moved along its finite coordinates, and does not stop the move")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		const double Infinity = std::numeric_limits<double>::infinity();
		// A root that is lost along each axis in turn, and after them one at a finite place.
		WEntity* const LostX = CreatePlaced(*Scene.Get(), "LostX", nullptr, FVector(Infinity, 2.0, 3.0), 1.0f);
		WEntity* const LostY = CreatePlaced(*Scene.Get(), "LostY", nullptr, FVector(2.0, -Infinity, 3.0), 1.0f);
		WEntity* const LostZ = CreatePlaced(*Scene.Get(), "LostZ", nullptr, FVector(2.0, 3.0, Infinity), 1.0f);
		WEntity* const Fine = CreatePlaced(*Scene.Get(), "Fine", nullptr, FVector(1.0, 0.0, 0.0), 1.0f);

		const FScopedLogCapture Capture;
		CHECK(Scene->SetWorldOrigin(MakeSector(1, -1, 1)));

		CHECK(Scene->GetWorldOrigin() == MakeSector(1, -1, 1));
		CHECK(LostX->GetRelativeTransform().Location == FVector(Infinity, 2.0 + 1024.0, 3.0 - 1024.0));
		CHECK(LostY->GetRelativeTransform().Location == FVector(2.0 - 1024.0, -Infinity, 3.0 - 1024.0));
		CHECK(LostZ->GetRelativeTransform().Location == FVector(2.0 - 1024.0, 3.0 + 1024.0, Infinity));
		CHECK(Fine->GetRelativeTransform().Location == FVector(1.0 - 1024.0, 1024.0, -1024.0));
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A scene that has been destroyed is not moved")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0, 0.0, 0.0), 1.0f);
		Scene->Destroy();
		const FScopedLogCapture Capture;
		CHECK_FALSE(Scene->SetWorldOrigin(MakeSector(0, 0, 1)));
		CHECK(Scene->GetWorldOrigin() == FWorldSector());
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Field' cannot be measured from the sector [0, 0, 1]: it has been destroyed");
	}
}

namespace
{
	/** A scene that plays, with a root that a ticking component carries, and the origin read in every tick. */
	struct FGameOriginTest
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* Crate = nullptr;
		WTestPlayComponent* Mover = nullptr;

		FGameOriginTest()
		{
			Scene->SetName("Field");
			Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0, 2.0, 3.0), 1.0f);
			Mover = Crate->AddComponent<WTestPlayComponent>();
			REQUIRE(Mover != nullptr);
			Mover->Label = "Mover";
		}

		/** Has every tick of a frame ask for the origins given, in order, and write down the origin that it reads. */
		void AskInFrame(int64 Frame, std::vector<FWorldSector> AskedOrigins, std::vector<std::string>& OutLines) const
		{
			FTestComponentStats::Get().OnTick = [Frame, Origins = std::move(AskedOrigins), &OutLines](
													WTestComponent& Component)
			{
				WScene* const Playing = Component.GetScene();
				if (Playing->GetPlayedFrameCount() != Frame)
				{
					return;
				}
				for (const FWorldSector& Origin : Origins)
				{
					const bool bTaken = Playing->SetWorldOrigin(Origin);
					const FWorldSector Now = Playing->GetWorldOrigin();
					OutLines.push_back(
						std::format("{} [{}, {}, {}]", bTaken ? "taken" : "refused", Now.X, Now.Y, Now.Z));
				}
			};
		}
	};
}

TEST_SUITE("WScene world origin in a game")
{
	TEST_CASE("Between frames a game is measured from another sector at once")
	{
		const FGameOriginTest Test;
		Test.Scene->BeginPlay();
		Test.Scene->StepFrame();
		const FScopedLogCapture Capture;

		CHECK(Test.Scene->SetWorldOrigin(MakeSector(1, 0, -1)));

		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(1, 0, -1));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0 - 1024.0, 2.0, 3.0 + 1024.0));
		CHECK(Capture.GetMessages().empty());
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(1, 0, -1));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request from a tick is kept, the last winning, and done at the end of the frame")
	{
		const FGameOriginTest Test;
		std::vector<std::string> Lines;
		Test.AskInFrame(2, {MakeSector(5, 0, 0), MakeSector(0, 3, 0)}, Lines);
		Test.Scene->BeginPlay();
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());

		const FScopedLogCapture Capture;
		Test.Scene->StepFrame();

		// The ticks read the origin as it was; the frame ends measured from the last request.
		CHECK(Lines == std::vector<std::string>{"taken [0, 0, 0]", "taken [0, 0, 0]"});
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 3, 0));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0 - 3.0 * 1024.0, 3.0));
		CHECK(Capture.GetMessages().empty());

		// Nothing is kept for the next frame.
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 3, 0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request for the origin that the scene has, after another in the same frame, leaves it there")
	{
		const FGameOriginTest Test;
		std::vector<std::string> Lines;
		Test.AskInFrame(1, {MakeSector(5, 0, 0), FWorldSector()}, Lines);
		Test.Scene->BeginPlay();

		Test.Scene->StepFrame();

		// Both are taken, and both read the origin as it was: a script that goes by the answer finds it there.
		CHECK(Lines == std::vector<std::string>{"taken [0, 0, 0]", "taken [0, 0, 0]"});
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request from a tick that no shift reaches is refused, and what was kept before it stays")
	{
		const FGameOriginTest Test;
		std::vector<std::string> Lines;
		Test.AskInFrame(1, {MakeSector(0, 0, 7), MakeSector(FWorldSector::MaxShiftSectors + 1, 0, 0)}, Lines);
		Test.Scene->BeginPlay();
		const FScopedLogCapture Capture;

		Test.Scene->StepFrame();

		CHECK(Lines == std::vector<std::string>{"taken [0, 0, 0]", "refused [0, 0, 0]"});
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Field' cannot be measured from the sector [8796093022209, 0, 0]: it is measured from "
			"[0, 0, 0], and the two are more than 8796093022208 sectors apart along an axis");
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 7));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request from a component that begins play is done at the end of the first frame")
	{
		const FGameOriginTest Test;
		FTestComponentStats::Get().OnBeginPlay = [](WTestComponent& Component)
		{
			CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(-2, 0, 0)));
		};

		Test.Scene->BeginPlay();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(-2, 0, 0));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0 + 2048.0, 2.0, 3.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request between frames takes the place of one that was kept as play began")
	{
		const FGameOriginTest Test;
		FTestComponentStats::Get().OnBeginPlay = [](WTestComponent& Component)
		{
			CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(-2, 0, 0)));
		};
		Test.Scene->BeginPlay();
		FTestComponentStats::Get().OnBeginPlay = nullptr;
		const FScopedLogCapture Capture;

		CHECK(Test.Scene->SetWorldOrigin(MakeSector(0, 0, 5)));

		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 5));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0 - 5.0 * 1024.0));
		// The first frame ends where the request between frames put the scene: the one kept before it is gone.
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 5));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0 - 5.0 * 1024.0));
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request that is kept when the game ends is dropped")
	{
		const FGameOriginTest Test;

		SUBCASE("Kept as play begins, and no frame played")
		{
			FTestComponentStats::Get().OnBeginPlay = [](WTestComponent& Component)
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(4, 0, 0)));
			};
			Test.Scene->BeginPlay();
		}
		SUBCASE("Asked as a component ends play")
		{
			FTestComponentStats::Get().OnEndPlay = [](WTestComponent& Component, EEndPlayReason)
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(4, 0, 0)));
			};
			Test.Scene->BeginPlay();
			Test.Scene->StepFrame();
		}
		Test.Scene->EndPlay();

		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));
		// The next game begins with nothing kept.
		FTestComponentStats::Get().OnBeginPlay = nullptr;
		FTestComponentStats::Get().OnEndPlay = nullptr;
		Test.Scene->BeginPlay();
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		Test.Scene->EndPlay();
	}
}

namespace
{
	/** What GetAbsoluteLocation gave, with outputs that start at values it never gives, to see them left alone. */
	struct FAbsolutePlace
	{
		bool bFound = false;
		FWorldSector Sector = MakeSector(77, 77, 77);
		FVector Location = FVector(7777.0);
	};

	FAbsolutePlace FindAbsolutePlace(const WEntity& Entity)
	{
		FAbsolutePlace Place;
		Place.bFound = Entity.GetAbsoluteLocation(Place.Sector, Place.Location);
		return Place;
	}

	/** Checks that GetAbsoluteLocation failed and left its outputs as they were. */
	void CheckNotFound(const FAbsolutePlace& Place)
	{
		CHECK_FALSE(Place.bFound);
		CHECK(Place.Sector == MakeSector(77, 77, 77));
		CHECK(Place.Location == FVector(7777.0));
	}
}

TEST_SUITE("WEntity absolute location")
{
	TEST_CASE("The absolute place is the nearest sector and the metres from it, halfway to the higher")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1500.5, -300.25, 2047.0), 1.0f);
		WEntity* const Halfway = CreatePlaced(*Scene.Get(), "Halfway", nullptr, FVector(512.0, -512.0, 0.0), 1.0f);
		WEntity* const Base = CreatePlaced(*Scene.Get(), "Base", nullptr, FVector(2048.0, 0.0, -3072.0), 1.0f);
		WEntity* const Arm = CreatePlaced(*Scene.Get(), "Arm", Base, FVector(100.25, 0.0, -600.0), 1.0f);
		const FScopedLogCapture Capture;

		const FAbsolutePlace CratePlace = FindAbsolutePlace(*Crate);
		CHECK(CratePlace.bFound);
		CHECK(CratePlace.Sector == MakeSector(1, 0, 2));
		CHECK(CratePlace.Location == FVector(476.5, -300.25, -1.0));

		const FAbsolutePlace HalfwayPlace = FindAbsolutePlace(*Halfway);
		CHECK(HalfwayPlace.bFound);
		CHECK(HalfwayPlace.Sector == MakeSector(1, 0, 0));
		CHECK(HalfwayPlace.Location == FVector(-512.0, -512.0, 0.0));

		// A child is placed by where it is in the world, not by its relative transform.
		const FAbsolutePlace ArmPlace = FindAbsolutePlace(*Arm);
		CHECK(ArmPlace.bFound);
		CHECK(ArmPlace.Sector == MakeSector(2, 0, -4));
		CHECK(ArmPlace.Location == FVector(100.25, 0.0, 424.0));

		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A place where no sector is taken off is given as it is, a zero below zero too")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(-0.0, 511.75, -0.0), 1.0f);

		const FAbsolutePlace Place = FindAbsolutePlace(*Crate);

		CHECK(Place.bFound);
		CHECK(Place.Sector == FWorldSector());
		CHECK(std::signbit(Place.Location.x));
		CHECK(Place.Location.y == 511.75);
		CHECK(std::signbit(Place.Location.z));
	}

	TEST_CASE("One place in the world gives the same absolute place at every world origin")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		// On quarters of a metre, which double precision holds 2^50 metres out, where a shift of 2^40 sectors takes
		// them.
		WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1500.5, -300.25, 2047.0), 1.0f);
		WEntity* const Base = CreatePlaced(*Scene.Get(), "Base", nullptr, FVector(-2048.0, 0.0, 3072.0), 1.0f);
		WEntity* const Arm = CreatePlaced(*Scene.Get(), "Arm", Base, FVector(100.25, 0.0, -600.0), 1.0f);
		// On the planes halfway between sectors along every axis.
		WEntity* const Halfway = CreatePlaced(*Scene.Get(), "Halfway", nullptr, FVector(512.0, -512.0, 1536.0), 1.0f);
		const FAbsolutePlace CrateBefore = FindAbsolutePlace(*Crate);
		const FAbsolutePlace ArmBefore = FindAbsolutePlace(*Arm);
		const FAbsolutePlace HalfwayBefore = FindAbsolutePlace(*Halfway);
		REQUIRE(CrateBefore.bFound);
		REQUIRE(ArmBefore.bFound);
		REQUIRE(HalfwayBefore.bFound);
		CHECK(HalfwayBefore.Sector == MakeSector(1, 0, 2));
		CHECK(HalfwayBefore.Location == FVector(-512.0, -512.0, -512.0));
		const int64 Far = int64{1} << 40;

		const std::array<FWorldSector, 5> Origins = {MakeSector(1, 0, 0),
			MakeSector(1, -1, 1),
			MakeSector(0, -1, -1),
			MakeSector(Far, -Far, Far),
			MakeSector(0, 0, 0)};
		for (const FWorldSector& Origin : Origins)
		{
			CAPTURE(Origin.X);
			CAPTURE(Origin.Y);
			REQUIRE(Scene->SetWorldOrigin(Origin));
			const FAbsolutePlace CrateAfter = FindAbsolutePlace(*Crate);
			const FAbsolutePlace ArmAfter = FindAbsolutePlace(*Arm);
			CHECK(CrateAfter.bFound);
			CHECK(CrateAfter.Sector == CrateBefore.Sector);
			CHECK(CrateAfter.Location == CrateBefore.Location);
			CHECK(ArmAfter.bFound);
			CHECK(ArmAfter.Sector == ArmBefore.Sector);
			CHECK(ArmAfter.Location == ArmBefore.Location);
			const FAbsolutePlace HalfwayAfter = FindAbsolutePlace(*Halfway);
			CHECK(HalfwayAfter.bFound);
			CHECK(HalfwayAfter.Sector == HalfwayBefore.Sector);
			CHECK(HalfwayAfter.Location == HalfwayBefore.Location);
		}
	}

	TEST_CASE("An entity is put at an absolute place, at its scene's origin or at another sector, with its children")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		REQUIRE(Scene->SetWorldOrigin(MakeSector(3, 0, -2)));
		WEntity* const Base = CreatePlaced(*Scene.Get(), "Base", nullptr, FVector(0.0), 2.0f);
		WEntity* const Arm = CreatePlaced(*Scene.Get(), "Arm", Base, FVector(1.0, 0.0, 0.0), 1.0f);
		WEntity* const Hand = CreatePlaced(*Scene.Get(), "Hand", Arm, FVector(0.5, 0.0, 0.0), 1.0f);
		const FScopedLogCapture Capture;

		// The sector of the scene's origin.
		REQUIRE(Base->SetAbsoluteLocation(MakeSector(3, 0, -2), FVector(10.0, 20.0, 30.0)));
		CHECK(Base->GetRelativeTransform().Location == FVector(10.0, 20.0, 30.0));
		CHECK(Base->GetRelativeTransform().Scale == FVector3f(2.0f));

		// Another sector: from [5, -1, -2] to [3, 0, -2] is 2 sectors along X and -1 along Y.
		REQUIRE(Base->SetAbsoluteLocation(MakeSector(5, -1, -2), FVector(10.0, 20.0, 30.0)));
		CHECK(Base->GetRelativeTransform().Location == FVector(2058.0, -1004.0, 30.0));
		CHECK(Arm->GetWorldLocation() == FVector(2060.0, -1004.0, 30.0));

		// A child keeps its parent and is given the relative transform that takes it there.
		REQUIRE(Hand->SetAbsoluteLocation(MakeSector(3, 0, -3), FVector(-6.0, 4.0, 0.0)));
		CHECK(Hand->GetParent() == Arm);
		CHECK(Hand->GetWorldLocation() == FVector(-6.0, 4.0, -1024.0));
		const FAbsolutePlace HandPlace = FindAbsolutePlace(*Hand);
		CHECK(HandPlace.Sector == MakeSector(3, 0, -3));
		CHECK(HandPlace.Location == FVector(-6.0, 4.0, 0.0));

		// As far as a shift reaches: 2^43 sectors, 2^53 metres.
		REQUIRE(
			Base->SetAbsoluteLocation(MakeSector(3 + FWorldSector::MaxShiftSectors, 0, -2), FVector(2.0, 0.0, 0.0)));
		CHECK(Base->GetRelativeTransform().Location == FVector(9007199254740994.0, 0.0, 0.0));

		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("An entity is not put at a sector further than a shift reaches, or at a place that is not finite")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		REQUIRE(Scene->SetWorldOrigin(MakeSector(-1, 0, 0)));
		WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0, 2.0, 3.0), 1.0f);
		const std::string Before = FSceneSerializer::SaveToText(*Scene.Get());
		const int64 Max = FWorldSector::MaxShiftSectors;
		const double Infinity = std::numeric_limits<double>::infinity();
		const double NotANumber = std::numeric_limits<double>::quiet_NaN();

		struct FRefusal
		{
			FWorldSector Sector;
			FVector Location;
			std::string Warning;
		};
		const std::string FarStart = "SetAbsoluteLocation: entity 'Crate' was not moved: the sector ";
		const std::string FarEnd =
			" is more than 8796093022208 sectors from the scene's origin [-1, 0, 0] along an axis";
		const std::vector<FRefusal> Refusals = {
			{MakeSector(Max, 0, 0), FVector(0.0), FarStart + "[8796093022208, 0, 0]" + FarEnd},
			{MakeSector(-1, Max + 1, 0), FVector(0.0), FarStart + "[-1, 8796093022209, 0]" + FarEnd},
			{MakeSector(-1, 0, -Max - 1), FVector(0.0), FarStart + "[-1, 0, -8796093022209]" + FarEnd},
			{MakeSector(std::numeric_limits<int64>::max(), 0, 0),
				FVector(0.0),
				FarStart + "[9223372036854775807, 0, 0]" + FarEnd},
			{MakeSector(-1, 0, 0),
				FVector(Infinity, 0.0, 0.0),
				"SetAbsoluteLocation: entity 'Crate' was not moved: (inf, 0, 0) is not a place"},
			{MakeSector(-1, 0, 0),
				FVector(0.0, 0.0, NotANumber),
				"SetAbsoluteLocation: entity 'Crate' was not moved: (0, 0, nan) is not a place"},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Warning);
			const FScopedLogCapture Capture;
			CHECK_FALSE(Crate->SetAbsoluteLocation(Refusal.Sector, Refusal.Location));
			CHECK(GetOnlyWarning(Capture) == Refusal.Warning);
			CHECK(FSceneSerializer::SaveToText(*Scene.Get()) == Before);
		}

		// One sector short of the furthest along X from the origin at -1 is the furthest from it.
		CHECK(Crate->SetAbsoluteLocation(MakeSector(Max - 1, 0, 0), FVector(0.0)));
	}

	TEST_CASE("No absolute place is given of a destroyed entity, a place that is not finite, or one past every sector")
	{
		const FScopedSceneTest SceneTest;
		const double Infinity = std::numeric_limits<double>::infinity();

		SUBCASE("Not finite")
		{
			const FScopedTestScene Scene;
			WEntity* const Lost = CreatePlaced(*Scene.Get(), "Lost", nullptr, FVector(0.0, -Infinity, 0.0), 1.0f);
			const FScopedLogCapture Capture;
			CheckNotFound(FindAbsolutePlace(*Lost));
			CHECK(GetOnlyWarning(Capture) ==
				"GetAbsoluteLocation: entity 'Lost' is at (0, -inf, 0), which is not a place");
		}
		SUBCASE("Past every sector, from the sector at the origin")
		{
			const FScopedTestScene Scene;
			WEntity* const Far = CreatePlaced(*Scene.Get(), "Far", nullptr, FVector(0.0, 0.0, 1.0e300), 1.0f);
			const FScopedLogCapture Capture;
			CheckNotFound(FindAbsolutePlace(*Far));
			CHECK(GetOnlyWarning(Capture) ==
				"GetAbsoluteLocation: entity 'Far' is at (0, 0, 1e+300) from the sector [0, 0, 0], in a sector further "
				"than 4611686018427387904 sectors from sector zero along an axis");
		}
		SUBCASE("At the last sector and one past it, from scenes measured from the ends")
		{
			const auto LoadAt = [](std::string_view Origin)
			{
				std::string Error;
				WScene* const Loaded = FSceneSerializer::LoadFromText(
					std::format(R"({{"Format": "WhiteWolfScene", "Version": 2, "Properties": {{"Name": "Edge"}}, )"
								R"("WorldOrigin": {}, "Entities": []}})",
						Origin),
					Error);
				REQUIRE(Loaded != nullptr);
				return Loaded;
			};
			const FRootedScene RootedLast(*LoadAt("[-4611686018427387904, 0, 0]"));
			const FRootedScene RootedFirst(*LoadAt("[4611686018427387904, 0, 0]"));
			const FRootedScene RootedEnd(*LoadAt("[-4611686018427387904, 0, 9223372036854775807]"));
			WScene* const Last = &RootedLast.Get();
			WScene* const First = &RootedFirst.Get();
			WScene* const End = &RootedEnd.Get();
			// Half a sector down stays at the scene's sector, and anything below it goes to the one below, past the
			// last.
			WEntity* const Inside = CreatePlaced(*Last, "Inside", nullptr, FVector(-512.0, 0.0, 0.0), 1.0f);
			WEntity* const Past = CreatePlaced(*Last, "Past", nullptr, FVector(-513.0, 0.0, 0.0), 1.0f);
			// Half a sector up goes to the one above, past the last at the other end, and anything below it stays.
			WEntity* const InsideUp = CreatePlaced(*First, "InsideUp", nullptr, FVector(511.5, 0.0, 0.0), 1.0f);
			WEntity* const PastUp = CreatePlaced(*First, "PastUp", nullptr, FVector(512.0, 0.0, 0.0), 1.0f);
			WEntity* const AtEnd = CreatePlaced(*End, "AtEnd", nullptr, FVector(-511.5, 0.0, 0.0), 1.0f);
			const FScopedLogCapture Capture;

			const FAbsolutePlace InsidePlace = FindAbsolutePlace(*Inside);
			CHECK(InsidePlace.bFound);
			CHECK(InsidePlace.Sector == MakeSector(-FWorldSector::MaxNearestSector, 0, 0));
			CHECK(InsidePlace.Location == FVector(-512.0, 0.0, 0.0));
			CheckNotFound(FindAbsolutePlace(*Past));
			const FAbsolutePlace InsideUpPlace = FindAbsolutePlace(*InsideUp);
			CHECK(InsideUpPlace.bFound);
			CHECK(InsideUpPlace.Sector == MakeSector(FWorldSector::MaxNearestSector, 0, 0));
			CHECK(InsideUpPlace.Location == FVector(511.5, 0.0, 0.0));
			CheckNotFound(FindAbsolutePlace(*PastUp));
			// A scene at the end of int64 along Z has no sector within MaxNearestSector of zero there.
			CheckNotFound(FindAbsolutePlace(*AtEnd));

			const std::vector<FLogMessage> Messages = Capture.GetMessages();
			REQUIRE(Messages.size() == 3);
			CHECK(Messages[0].Text ==
				"GetAbsoluteLocation: entity 'Past' is at (-513, 0, 0) from the sector [-4611686018427387904, 0, 0], "
				"in a sector further than 4611686018427387904 sectors from sector zero along an axis");
			CHECK(Messages[1].Text ==
				"GetAbsoluteLocation: entity 'PastUp' is at (512, 0, 0) from the sector [4611686018427387904, 0, 0], "
				"in a sector further than 4611686018427387904 sectors from sector zero along an axis");
			CHECK(Messages[2].Text ==
				"GetAbsoluteLocation: entity 'AtEnd' is at (-511.5, 0, 0) from the sector [-4611686018427387904, 0, "
				"9223372036854775807], in a sector further than 4611686018427387904 sectors "
				"from sector zero along an axis");
		}
		SUBCASE("Destroyed")
		{
			const FScopedTestScene Scene;
			WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0), 1.0f);
			Crate->Destroy();
			const FScopedLogCapture Capture;
			CheckNotFound(FindAbsolutePlace(*Crate));
			CHECK_FALSE(Crate->SetAbsoluteLocation(FWorldSector(), FVector(2.0)));
			const std::vector<FLogMessage> Messages = Capture.GetMessages();
			REQUIRE(Messages.size() == 2);
			CHECK(Messages[0].Text == "GetAbsoluteLocation: entity 'Crate' has been destroyed");
			CHECK(Messages[1].Text == "SetAbsoluteLocation: entity 'Crate' has been destroyed");
		}
	}

	TEST_CASE("Scripts reach the absolute place of an entity through reflection")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1500.5, 0.0, 0.0), 1.0f);

		const FFunction* const Get = WEntity::StaticClass()->FindFunction("GetAbsoluteLocation");
		REQUIRE(Get != nullptr);
		CHECK(Get->GetCategory() == "World");
		CHECK(Get->HasAnyFlags(EFunctionFlags::BlueprintPure));
		CHECK(Get->HasAnyFlags(EFunctionFlags::Const));
		REQUIRE(Get->GetParameters().size() == 2);
		CHECK(Get->GetParameters()[0]->GetName() == "OutSector");
		CHECK(Get->GetParameters()[0]->GetTypeName() == "FWorldSector");
		CHECK(Get->GetParameters()[0]->HasAnyFlags(EPropertyFlags::OutParameter));
		CHECK(Get->GetParameters()[1]->GetName() == "OutLocation");
		CHECK(Get->GetParameters()[1]->HasAnyFlags(EPropertyFlags::OutParameter));
		FWorldSector Sector;
		FVector Location(0.0);
		const std::array<void*, 2> GetArguments{&Sector, &Location};
		bool bFound = false;
		Get->Invoke(Crate, GetArguments, &bFound);
		CHECK(bFound);
		CHECK(Sector == MakeSector(1, 0, 0));
		CHECK(Location == FVector(476.5, 0.0, 0.0));

		const FFunction* const Set = WEntity::StaticClass()->FindFunction("SetAbsoluteLocation");
		REQUIRE(Set != nullptr);
		CHECK(Set->GetCategory() == "World");
		CHECK(Set->HasAnyFlags(EFunctionFlags::BlueprintCallable));
		REQUIRE(Set->GetParameters().size() == 2);
		CHECK_FALSE(Set->GetParameters()[0]->HasAnyFlags(EPropertyFlags::OutParameter));
		FWorldSector NewSector = MakeSector(0, 2, 0);
		FVector NewLocation(1.0, -3.0, 0.0);
		const std::array<void*, 2> SetArguments{&NewSector, &NewLocation};
		bool bMoved = false;
		Set->Invoke(Crate, SetArguments, &bMoved);
		CHECK(bMoved);
		CHECK(Crate->GetWorldLocation() == FVector(1.0, 2045.0, 0.0));
	}
}

namespace
{
	/** A scene of two roots, the first with two components and a child with one, the second with one. */
	struct FShiftTest
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* Crate = nullptr;

		FShiftTest()
		{
			Scene->SetName("Field");
			Crate = CreatePlaced(*Scene.Get(), "Crate", nullptr, FVector(1.0, 2.0, 3.0), 1.0f);
			WEntity* const Lid = CreatePlaced(*Scene.Get(), "Lid", Crate, FVector(0.0, 1.0, 0.0), 1.0f);
			WEntity* const Lamp = CreatePlaced(*Scene.Get(), "Lamp", nullptr, FVector(-4.0, 0.0, 0.0), 1.0f);
			AddTestComponent(*Crate, "Crate1");
			AddTestComponent(*Crate, "Crate2");
			AddTestComponent(*Lid, "Lid");
			AddTestComponent(*Lamp, "Lamp");
		}

		static void AddTestComponent(WEntity& Entity, const char* Label)
		{
			WTestComponent* const Component = Entity.AddComponent<WTestComponent>();
			REQUIRE(Component != nullptr);
			Component->Label = Label;
		}

		/** Returns the events of the shift, in order. */
		static std::vector<std::string> GetShiftEvents()
		{
			std::vector<std::string> Shifts;
			for (const std::string& Event : FTestComponentStats::Get().Events)
			{
				if (Event.starts_with("Shifted "))
				{
					Shifts.push_back(Event);
				}
			}
			return Shifts;
		}
	};
}

TEST_SUITE("WComponent OnWorldOriginShifted")
{
	TEST_CASE("Every component is told, in the order of the scene, once everything is measured from the new sector")
	{
		const FShiftTest Test;
		std::vector<std::string> Seen;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Seen](WTestComponent& Component, const FVector&)
		{
			const WScene* const Scene = Component.GetScene();
			const FVector Crate = Scene->FindEntityByName("Crate")->GetRelativeTransform().Location;
			Seen.push_back(std::format("{} at [{}] crate {}", Component.Label, Scene->GetWorldOrigin().X, Crate.x));
		};

		// The places of the scene grow by 1,024 metres along X and shrink by as much along Z: that is subtracted.
		CHECK(Test.Scene->SetWorldOrigin(MakeSector(-1, 0, 1)));

		CHECK(FShiftTest::GetShiftEvents() ==
			std::vector<std::string>{"Shifted Crate1 (-1024, 0, 1024)",
				"Shifted Crate2 (-1024, 0, 1024)",
				"Shifted Lid (-1024, 0, 1024)",
				"Shifted Lamp (-1024, 0, 1024)"});
		CHECK(Seen ==
			std::vector<std::string>{"Crate1 at [-1] crate 1025",
				"Crate2 at [-1] crate 1025",
				"Lid at [-1] crate 1025",
				"Lamp at [-1] crate 1025"});
	}

	TEST_CASE("No component is told of a move to the sector that the scene has, or of a move that is refused")
	{
		const FShiftTest Test;
		const FScopedLogCapture Capture;

		CHECK(Test.Scene->SetWorldOrigin(FWorldSector()));
		CHECK_FALSE(Test.Scene->SetWorldOrigin(MakeSector(FWorldSector::MaxShiftSectors + 1, 0, 0)));

		CHECK(FShiftTest::GetShiftEvents().empty());
		CHECK(Capture.GetMessages().size() == 1);
	}

	TEST_CASE("Outside a game a move asked for while the components are told is refused, and the others are told")
	{
		const FShiftTest Test;
		std::vector<std::string> Answers;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Answers](WTestComponent& Component, const FVector&)
		{
			if (Component.Label == "Crate2")
			{
				Answers.push_back(Component.GetScene()->SetWorldOrigin(MakeSector(9, 0, 0)) ? "taken" : "refused");
			}
		};
		const FScopedLogCapture Capture;

		CHECK(Test.Scene->SetWorldOrigin(MakeSector(0, 2, 0)));

		CHECK(Answers == std::vector<std::string>{"refused"});
		CHECK(GetOnlyWarning(Capture) ==
			"Scene 'Field' cannot be measured from the sector [9, 0, 0]: its components are being told that it is "
			"measured from another sector, and it is moved again only once they have been");
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 2, 0));
		CHECK(FShiftTest::GetShiftEvents().size() == 4);

		// Once they have been, it is moved again.
		FTestComponentStats::Get().OnWorldOriginShifted = nullptr;
		CHECK(Test.Scene->SetWorldOrigin(MakeSector(9, 0, 0)));
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(9, 0, 0));
	}

	TEST_CASE("A component that a component destroys while they are told is not told")
	{
		const FShiftTest Test;
		FTestComponentStats::Get().OnWorldOriginShifted = [](WTestComponent& Component, const FVector&)
		{
			if (Component.Label == "Crate2")
			{
				Component.GetScene()->FindEntityByName("Lid")->Destroy();
			}
		};

		CHECK(Test.Scene->SetWorldOrigin(MakeSector(1, 0, 0)));

		CHECK(FShiftTest::GetShiftEvents() ==
			std::vector<std::string>{
				"Shifted Crate1 (1024, 0, 0)", "Shifted Crate2 (1024, 0, 0)", "Shifted Lamp (1024, 0, 0)"});
	}

	TEST_CASE("In a game components are told whether or not they have begun, and a move asked for then is kept")
	{
		const FShiftTest Test;
		Test.Scene->BeginPlay();
		Test.Scene->StepFrame();
		// Added between frames, it begins at the start of the next frame, and is told before.
		FShiftTest::AddTestComponent(*Test.Crate, "Late");
		std::vector<std::string> Answers;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Answers](WTestComponent& Component, const FVector&)
		{
			if (Component.Label == "Lamp" && Component.GetScene()->GetWorldOrigin() == MakeSector(0, 0, 3))
			{
				Answers.push_back(Component.GetScene()->SetWorldOrigin(MakeSector(0, 0, 4)) ? "kept" : "refused");
			}
		};
		const FScopedLogCapture Capture;

		CHECK(Test.Scene->SetWorldOrigin(MakeSector(0, 0, 3)));

		CHECK(FShiftTest::GetShiftEvents() ==
			std::vector<std::string>{"Shifted Crate1 (0, 0, 3072)",
				"Shifted Crate2 (0, 0, 3072)",
				"Shifted Late (0, 0, 3072)",
				"Shifted Lid (0, 0, 3072)",
				"Shifted Lamp (0, 0, 3072)"});
		CHECK(Answers == std::vector<std::string>{"kept"});
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 3));

		// The kept move is done at the end of the next frame, and every component is told of it.
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 4));
		CHECK(FShiftTest::GetShiftEvents().size() == 10);
		CHECK(FShiftTest::GetShiftEvents().back() == "Shifted Lamp (0, 0, 1024)");
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("In a game a move asked for while told at the end of a frame is done at the end of the next frame")
	{
		const FGameOriginTest Test;
		FTestComponentStats::Get().OnTick = [](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(0, 0, 1)));
			}
		};
		std::vector<std::string> Told;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Told](WTestComponent& Component, const FVector& Shift)
		{
			WScene* const Scene = Component.GetScene();
			const FWorldSector Origin = Scene->GetWorldOrigin();
			Told.push_back(std::format("at [{}, {}, {}] by {}", Origin.X, Origin.Y, Origin.Z, Shift.z));
			if (Origin == MakeSector(0, 0, 1))
			{
				CHECK(Scene->SetWorldOrigin(MakeSector(0, 0, 2)));
			}
		};
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();

		// The telling at the end of frame 1 asks for another origin, which waits for the end of frame 2.
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 1));
		CHECK(Told == std::vector<std::string>{"at [0, 0, 1] by 1024"});
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(0, 0, 2));
		CHECK(Told == std::vector<std::string>{"at [0, 0, 1] by 1024", "at [0, 0, 2] by 1024"});
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0 - 2048.0));
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("In a game a component that is told cannot play or end the game, or destroy its scene")
	{
		struct FForbidden
		{
			const char* Name;
			void (*Call)(WScene& Played);
		};
		const std::array<FForbidden, 4> Forbidden{{
			{"BeginPlay",
				[](WScene& Played)
				{
					Played.BeginPlay();
				}},
			{"StepFrame",
				[](WScene& Played)
				{
					Played.StepFrame();
				}},
			{"EndPlay",
				[](WScene& Played)
				{
					Played.EndPlay();
				}},
			{"Destroy",
				[](WScene& Played)
				{
					Played.Destroy();
				}},
		}};
		for (const FForbidden& Call : Forbidden)
		{
			CAPTURE(Call.Name);
			const FShiftTest Test;
			Test.Scene->BeginPlay();
			FTestComponentStats::Get().OnWorldOriginShifted = [&Call](WTestComponent& Component, const FVector&)
			{
				Call.Call(*Component.GetScene());
			};
			const FScopedLogCapture Capture;

			CHECK_THROWS_AS(Test.Scene->SetWorldOrigin(MakeSector(1, 0, 0)), FFatalErrorException);

			const std::vector<FLogMessage> Messages = Capture.GetMessages();
			REQUIRE_FALSE(Messages.empty());
			CHECK(Messages.back().Text.find("from inside a component's BeginPlay, Tick or EndPlay, or a collision or "
											"trigger callback, or OnWorldOriginShifted") != std::string::npos);
			FTestComponentStats::Get().OnWorldOriginShifted = nullptr;
			if (std::string_view(Call.Name) != "Destroy")
			{
				CHECK(Test.Scene->IsPlaying());
				CHECK_NOTHROW(Test.Scene->EndPlay());
			}
		}
	}

	TEST_CASE("Outside a game a component that is told cannot begin a game")
	{
		const FShiftTest Test;
		FTestComponentStats::Get().OnWorldOriginShifted = [](WTestComponent& Component, const FVector&)
		{
			Component.GetScene()->BeginPlay();
		};
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(Test.Scene->SetWorldOrigin(MakeSector(1, 0, 0)), FFatalErrorException);
		FTestComponentStats::Get().OnWorldOriginShifted = nullptr;

		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		REQUIRE_FALSE(Messages.empty());
		// The words after the place of the check, which the log puts before them.
		const std::string Expected =
			std::format("Scene '{}' cannot begin play from inside a component's OnWorldOriginShifted: "
						"its components are being told that it is measured from another sector",
				Test.Scene->GetName());
		CHECK(Messages.back().Text.ends_with("] " + Expected));

		// Nothing of a game was begun, and the telling is over: the next move is taken and told.
		CHECK_FALSE(Test.Scene->IsPlaying());
		CHECK(Test.Scene->SetWorldOrigin(MakeSector(2, 0, 0)));
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(2, 0, 0));
		CHECK_FALSE(Test.Scene->IsPlaying());
	}
}
