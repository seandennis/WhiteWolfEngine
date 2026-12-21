#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Rendering/CameraComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The automatic rebase of a game (WScene::SetOriginRebaseDistance, D-131): at the end of a frame, a scene whose game's
// camera has gone further from the origin than its distance is measured from the sector nearest to the camera.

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

	/** Puts an entity at a relative location, unturned. */
	void PutAt(WEntity& Entity, const FVector& Location)
	{
		FTransform Transform = Entity.GetRelativeTransform();
		Transform.Location = Location;
		Entity.SetRelativeTransform(Transform);
	}

	/** Returns the warnings of the rebase that were logged, in order. */
	std::vector<std::string> GetRebaseWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Text.find("does not rebase its world origin") != std::string::npos)
			{
				CHECK(Message.Verbosity == ELogVerbosity::Warning);
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/** Returns the events of the shift, in order. */
	std::vector<std::string> GetShiftEvents()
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

	/**
	 * A scene called Field with a root Crate at (1, 2, 3), which has a test component, and a root Eye, which has the
	 * camera of the game: the entities 1 and 3, the components 2 and 4.
	 */
	struct FRebaseTest
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* Crate = nullptr;
		WTestComponent* Watcher = nullptr;
		WEntity* Eye = nullptr;
		WCameraComponent* Camera = nullptr;

		FRebaseTest(const FVector& CameraPlace, double Distance)
		{
			Scene->SetName("Field");
			Crate = Scene->CreateEntity("Crate");
			REQUIRE(Crate != nullptr);
			PutAt(*Crate, FVector(1.0, 2.0, 3.0));
			Watcher = Crate->AddComponent<WTestComponent>();
			REQUIRE(Watcher != nullptr);
			Watcher->Label = "Crate";
			Eye = Scene->CreateEntity("Eye");
			REQUIRE(Eye != nullptr);
			PutAt(*Eye, CameraPlace);
			Camera = Eye->AddComponent<WCameraComponent>();
			REQUIRE(Camera != nullptr);
			Scene->SetOriginRebaseDistance(Distance);
			REQUIRE(Scene->GetOriginRebaseDistance() == Distance);
		}

		/** Plays frames, and returns how many of them moved the scene to another origin. */
		int32 StepFrames(int32 Count) const
		{
			int32 Moves = 0;
			for (int32 Frame = 0; Frame < Count; ++Frame)
			{
				const FWorldSector Before = Scene->GetWorldOrigin();
				Scene->StepFrame();
				if (Scene->GetWorldOrigin() != Before)
				{
					++Moves;
				}
			}
			return Moves;
		}
	};

	constexpr double NotANumber = std::numeric_limits<double>::quiet_NaN();
	constexpr double Infinity = std::numeric_limits<double>::infinity();

	/** 2^54 metres: 2^44 sectors, more than a shift reaches. */
	constexpr double BeyondShiftMetres = 18014398509481984.0;

	constexpr std::string_view CameraName = "Entity 'Eye', WCameraComponent 4";
}

TEST_SUITE("WScene origin rebase distance")
{
	TEST_CASE("A new scene does not rebase, and the distance is set to any finite number of metres of zero or more")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		CHECK(Scene->GetOriginRebaseDistance() == 0.0);
		const FScopedLogCapture Capture;

		for (const double Distance :
			{250.5, 0.0, std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::max(), -0.0})
		{
			Scene->SetOriginRebaseDistance(Distance);
			CHECK(Scene->GetOriginRebaseDistance() == Distance);
		}
		CHECK(Capture.GetMessages().empty());
	}

	TEST_CASE("A distance that is not finite or is below zero is refused with a warning, and the distance is kept")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		Scene->SetOriginRebaseDistance(100.0);

		struct FRefusal
		{
			double Distance;
			std::string_view Written;
		};
		const FRefusal Refusals[] = {
			{NotANumber, "nan"},
			{Infinity, "inf"},
			{-Infinity, "-inf"},
			{-1.0, "-1"},
			{-std::numeric_limits<double>::denorm_min(), "-5e-324"},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			INFO(std::string(Refusal.Written));
			const FScopedLogCapture Capture;
			Scene->SetOriginRebaseDistance(Refusal.Distance);
			CHECK(Scene->GetOriginRebaseDistance() == 100.0);
			const std::vector<FLogMessage> Messages = Capture.GetMessages();
			REQUIRE(Messages.size() == 1);
			CHECK(Messages[0].Verbosity == ELogVerbosity::Warning);
			CHECK(Messages[0].Text ==
				std::format("Scene 'Field' is not given the distance {} to rebase its world origin at: a distance is a "
							"finite number of metres of zero or more, and it keeps 100",
					Refusal.Written));
		}
	}

	TEST_CASE("A scene file keeps the distance, and one without it reads 0 without a warning")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		Scene->SetName("Field");
		Scene->SetOriginRebaseDistance(250.5);
		const std::string Text = FSceneSerializer::SaveToText(*Scene.Get());
		CHECK(Text.find("\"Name\": \"Field\",\n    \"OriginRebaseDistance\": 250.5\n") != std::string::npos);

		const FScopedLogCapture Capture;
		std::string Error;
		WScene* const Loaded = FSceneSerializer::LoadFromText(Text, Error);
		REQUIRE(Loaded != nullptr);
		CHECK(Loaded->GetOriginRebaseDistance() == 250.5);
		WScene* const Older = FSceneSerializer::LoadFromText(
			R"({"Format": "WhiteWolfScene", "Version": 2, "WorldOrigin": [0, 0, 0], "Properties": {"Name": "Old"}, )"
			R"("Entities": []})",
			Error);
		REQUIRE(Older != nullptr);
		CHECK(Older->GetOriginRebaseDistance() == 0.0);
		CHECK(Capture.GetMessages().empty());
		Loaded->Destroy();
		Older->Destroy();
	}
}

TEST_SUITE("WScene automatic rebase")
{
	TEST_CASE("A camera that goes past the distance has the scene measured from its nearest sector at the frame's end")
	{
		FRebaseTest Test(FVector(0.0), 100.0);
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(3) == 0);
		const FScopedLogCapture Capture;

		PutAt(*Test.Eye, FVector(3000.0, 0.0, -5000.0));
		// Between frames nothing is asked.
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		Test.Scene->StepFrame();

		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(3, 0, -5));
		const FVector Camera = Test.Eye->GetRelativeTransform().Location;
		CHECK(Camera == FVector(3000.0 - 3072.0, 0.0, -5000.0 + 5120.0));
		CHECK(std::abs(Camera.x) <= FWorldSector::SectorSize / 2.0);
		CHECK(std::abs(Camera.z) <= FWorldSector::SectorSize / 2.0);
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0 - 3072.0, 2.0, 3.0 + 5120.0));
		CHECK(GetShiftEvents() == std::vector<std::string>{"Shifted Crate (3072, 0, -5120)"});
		CHECK(Capture.GetMessages().empty());

		// Where it is now it stays.
		CHECK(Test.StepFrames(10) == 0);
		Test.Scene->EndPlay();
	}

	TEST_CASE("A camera exactly at the distance does not rebase, and one a double step past it does")
	{
		FRebaseTest Test(FVector(1000.0, 0.0, 0.0), 1000.0);
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(5) == 0);

		Test.Scene->SetOriginRebaseDistance(std::nextafter(1000.0, 0.0));
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(1, 0, 0));
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(1000.0 - 1024.0, 0.0, 0.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A scene whose distance is 0 is never rebased, however far its camera goes")
	{
		FRebaseTest Test(FVector(1.0e9, -1.0e9, 5000.0), 0.0);
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(10) == 0);
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(GetShiftEvents().empty());
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("Outside a game nothing is rebased")
	{
		FRebaseTest Test(FVector(5000.0, 0.0, 0.0), 100.0);
		Test.Scene->BeginPlay();
		Test.Scene->EndPlay();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(5000.0, 0.0, 0.0));
	}

	TEST_CASE("A camera half a sector out along every axis is no nearer elsewhere, and is not rebased")
	{
		FRebaseTest Test(FVector(512.0, 512.0, 512.0), 100.0);
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(10) == 0);
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(GetShiftEvents().empty());
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("A camera a sector and a half out is rebased once, to stand half a sector below the new origin")
	{
		FRebaseTest Test(FVector(1536.0, 0.0, 0.0), 100.0);
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(1) == 1);
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(2, 0, 0));
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(-512.0, 0.0, 0.0));

		CHECK(Test.StepFrames(10) == 0);
		CHECK(GetShiftEvents() == std::vector<std::string>{"Shifted Crate (2048, 0, 0)"});
		Test.Scene->EndPlay();
	}

	TEST_CASE(
		"The rebase has no band: a camera that crosses the middle between two sectors is followed at each crossing")
	{
		FRebaseTest Test(FVector(600.0, 0.0, 0.0), 100.0);
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(1) == 1);
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(1, 0, 0));
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(-424.0, 0.0, 0.0));

		// Back across the middle, 88 metres the other side of it: the scene is measured from the first sector again.
		PutAt(*Test.Eye, FVector(-600.0, 0.0, 0.0));
		CHECK(Test.StepFrames(1) == 1);
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(424.0, 0.0, 0.0));
		CHECK(Test.Crate->GetRelativeTransform().Location == FVector(1.0, 2.0, 3.0));

		CHECK(
			GetShiftEvents() == std::vector<std::string>{"Shifted Crate (1024, 0, 0)", "Shifted Crate (-1024, 0, 0)"});
		CHECK(Capture.GetMessages().empty());
		Test.Scene->EndPlay();
	}

	TEST_CASE("The camera's place in the world is followed, which a parent that moves changes")
	{
		FRebaseTest Test(FVector(0.0), 100.0);
		WEntity* const Cart = Test.Scene->CreateEntity("Cart");
		REQUIRE(Cart != nullptr);
		PutAt(*Cart, FVector(-3000.0, 0.0, 0.0));
		REQUIRE(Test.Eye->SetParent(Cart));
		PutAt(*Test.Eye, FVector(3000.0, 0.0, 0.0));
		Test.Scene->BeginPlay();

		// Far below its parent, and at the origin of the world.
		CHECK(Test.StepFrames(5) == 0);

		PutAt(*Cart, FVector(0.0));
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(3, 0, 0));
		CHECK(Cart->GetRelativeTransform().Location == FVector(-3072.0, 0.0, 0.0));
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(3000.0, 0.0, 0.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request of a script is done before the rebase of the same frame, and both are told")
	{
		FRebaseTest Test(FVector(5000.0, 0.0, 0.0), 100.0);
		FTestComponentStats::Get().OnTick = [](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(0, 0, 10)));
			}
		};
		std::vector<std::string> Told;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Told](WTestComponent& Component, const FVector&)
		{
			const FWorldSector Origin = Component.GetScene()->GetWorldOrigin();
			Told.push_back(std::format("[{}, {}, {}]", Origin.X, Origin.Y, Origin.Z));
		};
		WTestPlayComponent* const Ticker = Test.Crate->AddComponent<WTestPlayComponent>();
		REQUIRE(Ticker != nullptr);
		Ticker->Label = "Ticker";
		Test.Scene->BeginPlay();

		Test.Scene->StepFrame();

		// From [0, 0, 10] the camera at (5000, 0, -10240) is nearest to [5, 0, 0].
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(5, 0, 0));
		CHECK(Told == std::vector<std::string>{"[0, 0, 10]", "[0, 0, 10]", "[5, 0, 0]", "[5, 0, 0]"});
		CHECK(GetShiftEvents() ==
			std::vector<std::string>{"Shifted Crate (0, 0, 10240)",
				"Shifted Ticker (0, 0, 10240)",
				"Shifted Crate (5120, 0, -10240)",
				"Shifted Ticker (5120, 0, -10240)"});
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(5000.0 - 5120.0, 0.0, 0.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE(
		"A request made while told of the rebase is kept, and done at the end of the next frame before its rebase")
	{
		FRebaseTest Test(FVector(5000.0, 0.0, 0.0), 100.0);
		std::vector<std::string> Told;
		bool bHasAsked = false;
		FTestComponentStats::Get().OnWorldOriginShifted = [&Told, &bHasAsked](WTestComponent& Component, const FVector&)
		{
			WScene* const Scene = Component.GetScene();
			const FWorldSector Origin = Scene->GetWorldOrigin();
			Told.push_back(
				std::format("[{}, {}, {}] frame {}", Origin.X, Origin.Y, Origin.Z, Scene->GetPlayedFrameCount()));
			if (!std::exchange(bHasAsked, true))
			{
				CHECK(Scene->SetWorldOrigin(MakeSector(0, 7, 0)));
			}
		};
		Test.Scene->BeginPlay();

		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(5, 0, 0));
		CHECK(Told == std::vector<std::string>{"[5, 0, 0] frame 1"});

		// The kept request first, from where the camera is at (5000, -7168, 0), nearest to [5, 0, 0] again.
		Test.Scene->StepFrame();
		CHECK(Told == std::vector<std::string>{"[5, 0, 0] frame 1", "[0, 7, 0] frame 2", "[5, 0, 0] frame 2"});
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(5, 0, 0));
		CHECK(Test.StepFrames(5) == 0);
		Test.Scene->EndPlay();
	}

	TEST_CASE("A request kept while told of a move that the rebase then takes out of reach is refused, and warned of")
	{
		FRebaseTest Test(FVector(0.0), 100.0);
		constexpr int64 FarSector = 1 + FWorldSector::MaxShiftSectors;
		FTestComponentStats::Get().OnTick = [](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(1, 0, 0)));
			}
		};
		bool bHasAsked = false;
		FTestComponentStats::Get().OnWorldOriginShifted = [&bHasAsked](WTestComponent& Component, const FVector&)
		{
			// Within reach of [1, 0, 0], and one sector out of it from [0, 0, 0], where the camera takes the scene
			// back.
			if (!std::exchange(bHasAsked, true))
			{
				CHECK(Component.GetScene()->SetWorldOrigin(MakeSector(FarSector, 0, 0)));
			}
		};
		WTestPlayComponent* const Ticker = Test.Crate->AddComponent<WTestPlayComponent>();
		REQUIRE(Ticker != nullptr);
		Ticker->Label = "Ticker";
		Test.Scene->BeginPlay();

		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());

		const FScopedLogCapture Capture;
		Test.Scene->StepFrame();
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		REQUIRE(Messages.size() == 1);
		CHECK(Messages[0].Verbosity == ELogVerbosity::Warning);
		CHECK(Messages[0].Text ==
			"Scene 'Field' cannot be measured from the sector [8796093022209, 0, 0]: it is measured from "
			"[0, 0, 0], and the two are more than 8796093022208 sectors apart along an axis");
		Test.Scene->EndPlay();
	}

	TEST_CASE("What keeps a game from rebasing is warned of once in a game, and nothing is moved")
	{
		struct FCase
		{
			const char* Name;
			FVector Place;
			bool bHasCamera;
			std::string Warning;
		};
		const FCase Cases[] = {
			{"No camera",
				FVector(5000.0, 0.0, 0.0),
				false,
				"Scene 'Field' does not rebase its world origin: it has no camera that has begun play, whose place it "
				"follows"},
			{"A camera at no finite place",
				FVector(NotANumber, 0.0, 0.0),
				true,
				std::format("Scene 'Field' does not rebase its world origin: its game's camera, {}, is at (nan, 0, 0), "
							"which is not finite",
					CameraName)},
			{"A camera at infinity",
				FVector(0.0, Infinity, 0.0),
				true,
				std::format("Scene 'Field' does not rebase its world origin: its game's camera, {}, is at (0, inf, 0), "
							"which is not finite",
					CameraName)},
			{"No sector nearest",
				FVector(1.0e300, 0.0, 0.0),
				true,
				std::format("Scene 'Field' does not rebase its world origin: its game's camera, {}, is at (1e+300, 0, "
							"0) from the sector [0, 0, 0], further than any sector of the world is from its origin",
					CameraName)},
			{"No shift",
				FVector(BeyondShiftMetres, 0.0, 0.0),
				true,
				std::format("Scene 'Field' does not rebase its world origin: the sector [17592186044416, 0, 0] nearest "
							"to its game's camera, {}, is more than 8796093022208 sectors from [0, 0, 0], which it is "
							"measured from, along an axis",
					CameraName)},
		};
		for (const FCase& Case : Cases)
		{
			CAPTURE(Case.Name);
			FRebaseTest Test(Case.Place, 100.0);
			if (!Case.bHasCamera)
			{
				Test.Camera->Destroy();
			}
			const FVector Crate = Test.Crate->GetRelativeTransform().Location;
			const FScopedLogCapture Capture;

			Test.Scene->BeginPlay();
			CHECK(Test.StepFrames(20) == 0);
			CHECK(GetRebaseWarnings(Capture) == std::vector<std::string>{Case.Warning});
			CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
			CHECK(Test.Crate->GetRelativeTransform().Location == Crate);
			CHECK(GetShiftEvents().empty());
			Test.Scene->EndPlay();

			// A second game warns again.
			Test.Scene->BeginPlay();
			CHECK(Test.StepFrames(5) == 0);
			CHECK(GetRebaseWarnings(Capture) == std::vector<std::string>{Case.Warning, Case.Warning});
			Test.Scene->EndPlay();
		}
	}

	TEST_CASE("A distance that a file gives below zero is warned of once in a game and taken as never")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		std::string Error;
		WScene* const Scene = FSceneSerializer::LoadFromText(
			R"({"Format": "WhiteWolfScene", "Version": 2, "NextId": 3, "WorldOrigin": [0, 0, 0], )"
			R"("Properties": {"Name": "Field", "OriginRebaseDistance": -5.0}, "Entities": [)"
			R"({"Id": 1, "Properties": {"Name": "Eye", "RelativeTransform": {"Location": [5000.0, 0.0, 0.0], )"
			R"("Rotation": [1.0, 0.0, 0.0, 0.0], "Scale": [1.0, 1.0, 1.0]}}, )"
			R"("Components": [{"Id": 2, "Class": "WCameraComponent", "Properties": {}}]}]})",
			Error);
		REQUIRE(Scene != nullptr);
		Scene->AddToRoot();
		CHECK(Scene->GetOriginRebaseDistance() == -5.0);
		CHECK(Capture.GetMessages().empty());
		const std::string Warning = "Scene 'Field' does not rebase its world origin: its distance for it, -5, is not a "
									"finite number of metres of zero or more, so it is taken as never";

		Scene->BeginPlay();
		for (int32 Frame = 0; Frame < 20; ++Frame)
		{
			Scene->StepFrame();
		}
		CHECK(Scene->GetWorldOrigin() == FWorldSector());
		CHECK(Scene->FindEntityById(1)->GetRelativeTransform().Location == FVector(5000.0, 0.0, 0.0));
		CHECK(GetRebaseWarnings(Capture) == std::vector<std::string>{Warning});
		Scene->EndPlay();
		Scene->BeginPlay();
		Scene->StepFrame();
		CHECK(GetRebaseWarnings(Capture) == std::vector<std::string>{Warning, Warning});
		Scene->EndPlay();
		Scene->RemoveFromRoot();
		Scene->Destroy();
	}

	TEST_CASE("A camera at no finite place is not warned of for a rebase while the distance is 0")
	{
		for (const FVector& Place : {FVector(NotANumber, 0.0, 0.0), FVector(0.0, Infinity, 0.0)})
		{
			FRebaseTest Test(Place, 0.0);
			const FScopedLogCapture Capture;
			Test.Scene->BeginPlay();
			CHECK(Test.StepFrames(5) == 0);
			CHECK(GetRebaseWarnings(Capture).empty());
			Test.Scene->EndPlay();
		}
	}

	TEST_CASE("A camera at no finite place and then out of reach is warned of for both, once each")
	{
		FRebaseTest Test(FVector(NotANumber, 0.0, 0.0), 100.0);
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(3) == 0);
		PutAt(*Test.Eye, FVector(BeyondShiftMetres, 0.0, 0.0));
		CHECK(Test.StepFrames(10) == 0);
		PutAt(*Test.Eye, FVector(NotANumber, 0.0, 0.0));
		CHECK(Test.StepFrames(3) == 0);

		const std::vector<std::string> Warnings = GetRebaseWarnings(Capture);
		REQUIRE(Warnings.size() == 2);
		CHECK(Warnings[0].find("is at (nan, 0, 0), which is not finite") != std::string::npos);
		CHECK(Warnings[1].find("is more than 8796093022208 sectors from [0, 0, 0]") != std::string::npos);
		CHECK(Test.Scene->GetWorldOrigin() == FWorldSector());
		Test.Scene->EndPlay();
	}

	TEST_CASE("A camera that comes back within reach is rebased at the end of that frame")
	{
		FRebaseTest Test(FVector(BeyondShiftMetres, 0.0, 0.0), 100.0);
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(5) == 0);

		PutAt(*Test.Eye, FVector(5000.0, 0.0, 0.0));
		CHECK(Test.StepFrames(1) == 1);
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(5, 0, 0));
		CHECK(Test.Eye->GetRelativeTransform().Location == FVector(5000.0 - 5120.0, 0.0, 0.0));
		Test.Scene->EndPlay();
	}

	TEST_CASE("A camera added between frames is followed from the end of the frame in which it begins")
	{
		FRebaseTest Test(FVector(5000.0, 0.0, 0.0), 100.0);
		Test.Camera->Destroy();
		const FScopedLogCapture Capture;
		Test.Scene->BeginPlay();
		CHECK(Test.StepFrames(2) == 0);

		REQUIRE(Test.Eye->AddComponent<WCameraComponent>() != nullptr);
		CHECK(Test.StepFrames(1) == 1);
		CHECK(Test.Scene->GetWorldOrigin() == MakeSector(5, 0, 0));
		CHECK(GetRebaseWarnings(Capture).size() == 1);
		Test.Scene->EndPlay();
	}
}
