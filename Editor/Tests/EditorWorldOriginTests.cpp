#include "Editor.h"

#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Json/JsonValue.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Gives the editor a command with arguments written as JSON text, which the test expects to succeed. */
	FCommandResult ExecuteOrFail(FEditor& Editor, std::string_view Name, std::string_view ArgumentText = "{}")
	{
		FCommandResult Result = Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
		INFO("Command ", std::string(Name), ": ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result;
	}

	/** Returns the location of an entity relative to its parent. */
	FVector GetLocation(const FEditor& Editor, int64 EntityId)
	{
		const WEntity* const Entity = Editor.GetScene().FindEntityById(EntityId);
		REQUIRE(Entity != nullptr);
		return Entity->GetRelativeTransform().Location;
	}

	/** Puts an entity at a place, below a parent or at the root, and returns its identifier. */
	int64 AddEntity(FEditor& Editor, const std::string& Name, const FVector& Location, WEntity* Parent = nullptr)
	{
		WEntity* const Entity = Editor.GetScene().CreateEntity(Name, Parent);
		REQUIRE(Entity != nullptr);
		FTransform Transform;
		Transform.Location = Location;
		Entity->SetRelativeTransform(Transform);
		return Entity->GetId();
	}

	/** Returns a camera of the viewport at a place, which the tests give the editor. */
	FViewportCamera MakeCamera(const FVector& Location)
	{
		FViewportCamera Camera;
		Camera.Location = Location;
		Camera.Yaw = 20.0f;
		Camera.Pitch = -10.0f;
		Camera.FocusDistance = 12.0;
		return Camera;
	}

	/** Returns a camera moved to another place and otherwise as it was. */
	FViewportCamera MoveCamera(FViewportCamera Camera, const FVector& Location)
	{
		Camera.Location = Location;
		return Camera;
	}

	/** An editor with a crate at the root, a lid below it, and the camera of the viewport looking at them. */
	struct FWorldOriginTest
	{
		FWorldOriginTest()
		{
			CrateId = AddEntity(Editor, "Crate", FVector(10.0, 2.0, -3.0));
			LidId = AddEntity(Editor, "Lid", FVector(0.0, 0.5, 0.0), Editor.GetScene().FindEntityById(CrateId));
			Editor.SetViewportCamera(Camera);
			// The entities are a step of their own, which beginning a step makes, so that what a test counts is what
			// its commands did.
			Editor.BeginStep("Set Up");
			Editor.EndStep();
		}

		FScopedEditorTest EditorTest;
		FScopedLogCapture LogCapture;
		FEditor Editor;
		const FViewportCamera Camera = MakeCamera(FVector(4.0, 2.0, 6.0));
		int64 CrateId = 0;
		int64 LidId = 0;
	};
}

TEST_SUITE("FEditor world origin")
{
	TEST_CASE("Scene.GetWorldOrigin answers the sector that the scene is measured from and the size of a sector")
	{
		FWorldOriginTest Test;
		CHECK(WriteTestJson(ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin").GetValue()) ==
			R"({"Sector":[0,0,0],"SectorSize":1024,"RebaseDistance":0.0})");

		REQUIRE(Test.Editor.GetScene().SetWorldOrigin(FWorldSector{-5, 0, 9765625000}));
		CHECK(WriteTestJson(ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin").GetValue()) ==
			R"({"Sector":[-5,0,9765625000],"SectorSize":1024,"RebaseDistance":0.0})");
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Scene.SetWorldOrigin moves the roots by the shift, and the camera of the viewport with them, as a step")
	{
		FWorldOriginTest Test;
		const int32 StepCountBefore = static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size());

		const FCommandResult Result = ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [1, 0, -2]})");
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Sector":[1,0,-2],"SectorSize":1024,"RebaseDistance":0.0})");

		// From the sector (1, 0, -2) a place of the sector zero is 1,024 metres less along X and 2,048 more along Z.
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{1, 0, -2});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0 - 1024.0, 2.0, -3.0 + 2048.0));
		CHECK(GetLocation(Test.Editor, Test.LidId) == FVector(0.0, 0.5, 0.0));
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Test.Camera, FVector(4.0 - 1024.0, 2.0, 6.0 + 2048.0)));

		// The step is named by the command, as every command's is.
		REQUIRE(static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size()) == StepCountBefore + 1);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Scene.SetWorldOrigin");
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Scene.SetWorldOrigin to the origin that the scene has changes nothing and is no step")
	{
		FWorldOriginTest Test;
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();

		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, 0]})");
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
	}

	TEST_CASE("An undo and a redo of Scene.SetWorldOrigin take the camera of the viewport with the scene")
	{
		FWorldOriginTest Test;
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 3, 0]})");
		const FViewportCamera Moved = MoveCamera(Test.Camera, FVector(4.0, 2.0 - 3072.0, 6.0));
		REQUIRE(Test.Editor.GetViewportCamera() == Moved);

		REQUIRE(Test.Editor.Undo() == std::optional<std::string>("Scene.SetWorldOrigin"));
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);

		REQUIRE(Test.Editor.Redo() == std::optional<std::string>("Scene.SetWorldOrigin"));
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 3, 0});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0 - 3072.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Moved);

		// The commands of the history do the same.
		ExecuteOrFail(Test.Editor, "Edit.Undo");
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Scene.SetWorldOrigin refuses a sector that is not three integers, or too far, and changes nothing")
	{
		FWorldOriginTest Test;
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();

		struct FRefusal
		{
			std::string_view Arguments;
			std::string_view Error;
		};
		const std::vector<FRefusal> Refusals = {
			{R"({"Sector": [1, 2]})",
				"The world origin was not set: expected an array of 3 integers for FWorldSector."},
			{R"({"Sector": "far"})", "The world origin was not set: expected an array of 3 integers for FWorldSector."},
			{R"({"Sector": [0, 1.5, 0]})",
				"The world origin was not set: component 1 of FWorldSector: expected an integer in the range of int64, "
				"written without a fraction or an exponent, but found 1.5."},
			{R"({"Sector": [0, 0, 9223372036854775808]})",
				"The world origin was not set: component 2 of FWorldSector: "
				"9223372036854775808 is out of range for int64."},
			{R"({"Sector": [8796093022209, 0, 0]})",
				"The world origin was not set: the sector [8796093022209, 0, 0] is more than 8796093022208 "
				"sectors from [0, 0, 0], which the scene is measured from, along an axis, further than a place can "
				"be moved exactly."},
			{R"({"Sector": [0, -8796093022209, 0]})",
				"The world origin was not set: the sector [0, -8796093022209, 0] is more than 8796093022208 "
				"sectors from [0, 0, 0], which the scene is measured from, along an axis, further than a place can "
				"be moved exactly."},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Arguments);
			const FCommandResult Result =
				Test.Editor.ExecuteCommand("Scene.SetWorldOrigin", ParseTestJson(Refusal.Arguments));
			CHECK_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError() == Refusal.Error);
			CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
			CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
			CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		}
		// Without either argument the command has nothing to do.
		const FCommandResult Missing = Test.Editor.ExecuteCommand("Scene.SetWorldOrigin", ParseTestJson("{}"));
		CHECK_FALSE(Missing.HasSucceeded());
		CHECK(Missing.GetError() ==
			"The world origin was not set: give the argument \"Sector\", the argument \"RebaseDistance\" or both.");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);

		// The furthest that a shift reaches is taken.
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [8796093022208, 0, 0]})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{8796093022208, 0, 0});
	}

	TEST_CASE("Scene.SetWorldOrigin sets the rebase distance alone as a step, which an undo takes back")
	{
		FWorldOriginTest Test;
		const int32 StepCountBefore = static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size());

		const FCommandResult Result =
			ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"RebaseDistance": 2500.5})");
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Sector":[0,0,0],"SectorSize":1024,"RebaseDistance":2500.5})");
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 2500.5);
		CHECK(WriteTestJson(ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin").GetValue()) ==
			R"({"Sector":[0,0,0],"SectorSize":1024,"RebaseDistance":2500.5})");
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		REQUIRE(static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size()) == StepCountBefore + 1);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Scene.SetWorldOrigin");

		ExecuteOrFail(Test.Editor, "Edit.Undo");
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 0.0);
		ExecuteOrFail(Test.Editor, "Edit.Redo");
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 2500.5);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Scene.SetWorldOrigin given a sector alone keeps the rebase distance that the scene has")
	{
		FWorldOriginTest Test;
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"RebaseDistance": 750})");

		const FCommandResult Result = ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, 1]})");
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Sector":[0,0,1],"SectorSize":1024,"RebaseDistance":750.0})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 0, 1});
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 750.0);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Scene.SetWorldOrigin given both a sector and a distance takes both as one step")
	{
		FWorldOriginTest Test;
		const int32 StepCountBefore = static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size());

		const FCommandResult Result =
			ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 2, 0], "RebaseDistance": 0})");
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Sector":[0,2,0],"SectorSize":1024,"RebaseDistance":0.0})");
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [1, 2, 0], "RebaseDistance": 300})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{1, 2, 0});
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 300.0);
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0 - 1024.0, 2.0 - 2048.0, -3.0));
		CHECK(static_cast<int32>(Test.Editor.GetHistory().GetUndoStepNames().size()) == StepCountBefore + 2);

		ExecuteOrFail(Test.Editor, "Edit.Undo");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 2, 0});
		CHECK(Test.Editor.GetScene().GetOriginRebaseDistance() == 0.0);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE(
		"Scene.SetWorldOrigin refuses a distance below zero before a sector, and a refused sector sets no distance")
	{
		FWorldOriginTest Test;
		const std::string TextBefore = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();

		struct FRefusal
		{
			std::string_view Arguments;
			std::string_view Error;
		};
		const std::vector<FRefusal> Refusals = {
			{R"({"RebaseDistance": -1})",
				"The world origin was not set: the rebase distance -1 is below zero, and is a number of metres of zero "
				"or more, 0 for never."},
			{R"({"RebaseDistance": -5e-324})",
				"The world origin was not set: the rebase distance -5e-324 is below zero, and is a number of metres of "
				"zero or more, 0 for never."},
			// The distance is asked first, and the sector, which would be refused too, is not.
			{R"({"Sector": "far", "RebaseDistance": -2.5})",
				"The world origin was not set: the rebase distance -2.5 is below zero, and is a number of metres of "
				"zero or more, 0 for never."},
			{R"({"Sector": [1, 2], "RebaseDistance": 50})",
				"The world origin was not set: expected an array of 3 integers for FWorldSector."},
			{R"({"Sector": [8796093022209, 0, 0], "RebaseDistance": 50})",
				"The world origin was not set: the sector [8796093022209, 0, 0] is more than 8796093022208 "
				"sectors from [0, 0, 0], which the scene is measured from, along an axis, further than a place can "
				"be moved exactly."},
		};
		for (const FRefusal& Refusal : Refusals)
		{
			CAPTURE(Refusal.Arguments);
			const FCommandResult Result =
				Test.Editor.ExecuteCommand("Scene.SetWorldOrigin", ParseTestJson(Refusal.Arguments));
			CHECK_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError() == Refusal.Error);
			CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == TextBefore);
			CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		}
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
		// The scene was never asked for what it would refuse with a warning: only the editor's own warnings of the
		// refused commands are logged.
		CHECK(CountLoggedProblems(Test.LogCapture) == static_cast<int32>(Refusals.size()));
	}

	TEST_CASE("A game played in the editor rebases by itself as its camera goes past the distance")
	{
		FWorldOriginTest Test;
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"RebaseDistance": 100})");
		ExecuteOrFail(Test.Editor, "Play.Start");

		// A camera that is put far out between frames takes the game there at the end of the next frame.
		WEntity* const Eye =
			Test.Editor.GetScene().FindEntityById(AddEntity(Test.Editor, "Eye", FVector(3000.0, 0.0, 0.0)));
		REQUIRE(Eye != nullptr);
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
		ExecuteOrFail(Test.Editor, "Play.Step", R"({"Frames": 1})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{3, 0, 0});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0 - 3072.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Test.Camera, FVector(4.0 - 3072.0, 2.0, 6.0)));

		ExecuteOrFail(Test.Editor, "Play.Stop");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE(
		"In a game Scene.SetWorldOrigin moves the game's copy at once, and the camera goes back as the game stops")
	{
		FWorldOriginTest Test;
		ExecuteOrFail(Test.Editor, "Play.Start");
		const std::vector<std::string> StepsBefore = Test.Editor.GetHistory().GetUndoStepNames();

		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, 1]})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 0, 1});
		CHECK(WriteTestJson(ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin").GetValue()) ==
			R"({"Sector":[0,0,1],"SectorSize":1024,"RebaseDistance":0.0})");
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0 - 1024.0));
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Test.Camera, FVector(4.0, 2.0, 6.0 - 1024.0)));
		ExecuteOrFail(Test.Editor, "Play.Step", R"({"Frames": 2})");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 0, 1});

		// The scene being edited was never moved, and the camera is back where it is from its origin.
		ExecuteOrFail(Test.Editor, "Play.Stop");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(WriteTestJson(ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin").GetValue()) ==
			R"({"Sector":[0,0,0],"SectorSize":1024,"RebaseDistance":0.0})");
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == StepsBefore);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("A game that moves its origin from a tick takes the camera of the viewport with it")
	{
		FWorldOriginTest Test;
		WEntity* const Crate = Test.Editor.GetScene().FindEntityById(Test.CrateId);
		WEditorTestRebaserComponent* const Rebaser = Crate->AddComponent<WEditorTestRebaserComponent>();
		REQUIRE(Rebaser != nullptr);
		Rebaser->Origin = FWorldSector{-2, 0, 0};
		Rebaser->Frame = 2;
		Test.Editor.StartPlay();

		// The request of the second frame is done at its end, and the camera follows once the frames are played, by the
		// editor itself and not only after the command that plays them.
		Test.Editor.StepPlay(1);
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		Test.Editor.StepPlay(1);
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{-2, 0, 0});
		CHECK(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0 + 2048.0, 2.0, -3.0));
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Test.Camera, FVector(4.0 + 2048.0, 2.0, 6.0)));

		// Real time that passes for the game moves the camera as frames that are stepped do.
		Test.Editor.StopPlay();
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		Rebaser->Frame = 1;
		Test.Editor.StartPlay();
		Test.Editor.AdvancePlay(1.5 / 60.0);
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{-2, 0, 0});
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Test.Camera, FVector(4.0 + 2048.0, 2.0, 6.0)));
		Test.Editor.StopPlay();
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE(
		"Scene.New and Scene.Open leave the camera's numbers as they are, and it follows the new scene from there")
	{
		FWorldOriginTest Test;
		const FScopedTempDirectory Directory;
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, 9765625000]})");
		const FViewportCamera Camera = MakeCamera(FVector(-3.0, 1.5, 7.25));
		Test.Editor.SetViewportCamera(Camera);
		FJsonValue SaveArguments = FJsonValue::MakeObject();
		SaveArguments.SetMember("Path", FFileHelper::PathToUtf8(Directory.GetPath() / "Far.wwscene"));
		REQUIRE(Test.Editor.ExecuteCommand("Scene.Save", SaveArguments).HasSucceeded());

		// Another scene is another world: the camera looks at it from the same numbers, here from the zero sector.
		ExecuteOrFail(Test.Editor, "Scene.New");
		REQUIRE(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(Test.Editor.GetViewportCamera() == Camera);

		// And here from the far sector of the file.
		REQUIRE(Test.Editor.ExecuteCommand("Scene.Open", SaveArguments).HasSucceeded());
		REQUIRE(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{0, 0, 9765625000});
		CHECK(Test.Editor.GetViewportCamera() == Camera);

		// The camera is measured from the origin of the scene that was opened: a move there takes it by that move
		// alone.
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, 9765625001]})");
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Camera, FVector(-3.0, 1.5, 7.25 - 1024.0)));
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("A scene object at another sector given to the editor leaves the camera's numbers as they are")
	{
		FWorldOriginTest Test;
		WScene* const Other = NewObject<WScene>();
		REQUIRE(Other->SetWorldOrigin(FWorldSector{3, -1, 0}));

		Test.Editor.SetScene(*Other, std::filesystem::path());
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);

		// The next command follows the origin, and finds nothing to follow: the editor noted the new scene's.
		ExecuteOrFail(Test.Editor, "Scene.GetWorldOrigin");
		CHECK(Test.Editor.GetViewportCamera() == Test.Camera);
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("A game moved further than a shift reaches puts the camera where a new one is when it stops")
	{
		FWorldOriginTest Test;
		ExecuteOrFail(Test.Editor, "Play.Start");

		// Two moves that a shift each reaches take the copy further from the scene being edited than one reaches.
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [8796093022208, 0, 0]})");
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [17592186044416, 0, 0]})");
		ExecuteOrFail(Test.Editor, "Play.Stop");
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(Test.Editor.GetViewportCamera() == FViewportCamera());

		// From there the camera follows again, by the shift of each move.
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [1, 0, 0]})");
		CHECK(Test.Editor.GetViewportCamera() ==
			MoveCamera(FViewportCamera(), FViewportCamera().Location - FVector(1024.0, 0.0, 0.0)));
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Entities copied before Scene.SetWorldOrigin are pasted where their originals are in the world")
	{
		FWorldOriginTest Test;
		FJsonValue CopyArguments = FJsonValue::MakeObject();
		CopyArguments.SetMember("Entities", ParseTestJson(std::format("[{}]", Test.CrateId)));
		const FCommandResult Copied = Test.Editor.ExecuteCommand("Entity.Copy", CopyArguments);
		REQUIRE(Copied.HasSucceeded());

		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [1, 0, 0]})");
		REQUIRE(GetLocation(Test.Editor, Test.CrateId) == FVector(10.0 - 1024.0, 2.0, -3.0));

		// The document says the sector that it was copied at, and its root is moved from there to the scene's: the copy
		// is where the crate is, and the lid below it where the lid is below the crate.
		FJsonValue PasteArguments = FJsonValue::MakeObject();
		PasteArguments.SetMember("Document", Copied.GetValue());
		const FCommandResult Pasted = Test.Editor.ExecuteCommand("Entity.Paste", PasteArguments);
		REQUIRE(Pasted.HasSucceeded());
		CHECK(WriteTestJson(*Pasted.GetValue().FindMember("Warnings")) == "[]");
		const FJsonValue& Copies = *Pasted.GetValue().FindMember("Entities");
		REQUIRE(Copies.GetElements().size() == 1);
		const int64 CopyId = Copies.GetElements().front().GetInteger();
		const WEntity* const Copy = Test.Editor.GetScene().FindEntityById(CopyId);
		REQUIRE(Copy != nullptr);
		CHECK(Copy->GetParent() == nullptr);
		CHECK(GetLocation(Test.Editor, CopyId) == FVector(10.0 - 1024.0, 2.0, -3.0));
		REQUIRE(Copy->GetChildren().size() == 1);
		CHECK(Copy->GetChildren().front()->GetRelativeTransform().Location == FVector(0.0, 0.5, 0.0));
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("An undo of a move far out gives the entities back their places, and the camera the rounding of the move")
	{
		FWorldOriginTest Test;
		const FViewportCamera Camera = MakeCamera(FVector(4.0, 2.0, 0.3));
		Test.Editor.SetViewportCamera(Camera);
		const int64 MarkerId = AddEntity(Test.Editor, "Marker", FVector(0.0, 0.0, 0.3));
		Test.Editor.BeginStep("Add Marker");
		Test.Editor.EndStep();

		// Ten billion kilometres from the new origin the places are steps of 2^-9 metres apart, and 0.3 is rounded to
		// the nearest, 154/512.
		ExecuteOrFail(Test.Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, -9765625000]})");
		REQUIRE(GetLocation(Test.Editor, MarkerId).z == 1.0e13 + 154.0 / 512.0);

		// The undo loads the scene as it was written down, so the marker is at 0.3 again; the camera is moved back by
		// the shift and keeps the rounding.
		REQUIRE(Test.Editor.Undo() == std::optional<std::string>("Scene.SetWorldOrigin"));
		CHECK(Test.Editor.GetScene().GetWorldOrigin() == FWorldSector{});
		CHECK(GetLocation(Test.Editor, MarkerId).z == 0.3);
		CHECK(Test.Editor.GetViewportCamera().Location.z == 154.0 / 512.0);
		CHECK(Test.Editor.GetViewportCamera() == MoveCamera(Camera, FVector(4.0, 2.0, 154.0 / 512.0)));
		CHECK(CountLoggedProblems(Test.LogCapture) == 0);
	}

	TEST_CASE("Viewport.Capture draws the same picture before and after Scene.SetWorldOrigin")
	{
		FScopedEditorTest EditorTest;
		FScopedLogCapture LogCapture;
		FEditor Editor;
		OpenValidatedGraphics(Editor);
		const FCommandResult Created = ExecuteOrFail(Editor, "Entity.Create", R"({"Name": "Cube"})");
		const int64 CubeId = Created.GetValue().FindMember("Id")->GetInteger();
		const FCommandResult Added = ExecuteOrFail(
			Editor, "Component.Add", std::format(R"({{"Entity": {}, "Class": "WStaticMeshComponent"}})", CubeId));
		ExecuteOrFail(Editor,
			"Object.SetProperty",
			std::format(R"({{"Object": {}, "Property": "Mesh", "Value": "Engine/Shapes#Cube"}})",
				Added.GetValue().FindMember("Id")->GetInteger()));
		ExecuteOrFail(Editor, "Viewport.SetCamera", R"({"Location": [0.5, 0.75, 4], "LookAt": [0, 0, 0]})");
		ExecuteOrFail(Editor, "Viewport.SetViewMode", R"({"Mode": "Unlit"})");

		const auto ReadPicture = [&Editor]()
		{
			const FCommandResult Result = ExecuteOrFail(Editor, "Viewport.Capture", R"({"Width": 64, "Height": 48})");
			REQUIRE_FALSE(Result.GetPicture().empty());
			FImage Picture;
			std::string Error;
			INFO("Error: ", Error);
			REQUIRE(FImageFile::LoadFromMemory(Result.GetPicture(), Picture, Error));
			return Picture;
		};
		const FImage Before = ReadPicture();

		// The cube and the camera are measured from 10 billion kilometres along Z, the same metres apart: what is drawn
		// is measured from the camera, so the picture is the same to the last pixel.
		ExecuteOrFail(Editor, "Scene.SetWorldOrigin", R"({"Sector": [0, 0, -9765625000]})");
		REQUIRE(Editor.GetViewportCamera().Location.z == 4.0 + 1.0e13);
		const FImage After = ReadPicture();
		CHECK(After == Before);
		CHECK(CountLoggedProblems(LogCapture) == 0);
	}
}
