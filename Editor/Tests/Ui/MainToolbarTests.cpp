#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/Quat.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/CameraView.h"
#include "Rendering/Image.h"
#include "Rendering/ImageDifference.h"
#include "Rendering/ImageFile.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Ui/TestEditorUi.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <cmath>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Chooses a line of the list that the Add button of the toolbar opens. */
	void Add(FEditorUiTest& Test, const std::string& Label)
	{
		Test.Click("Toolbar/Add");
		Test.Click(std::format("Toolbar/Add/{}", Label));
	}

	/** Returns what the last step of the history is called, or nothing if there is none. */
	std::string GetLastStepName(const FEditorUiTest& Test)
	{
		const std::vector<std::string> Names = Test.Editor.GetHistory().GetUndoStepNames();
		return Names.empty() ? std::string() : Names.front();
	}
	/** A viewport camera that has been flown away from where a new editor's is, and turned. */
	FViewportCamera MakeMovedCamera()
	{
		FViewportCamera Camera;
		Camera.Location = FVector(1.234567, 2.5, 7.125);
		Camera.Yaw = 12.5f;
		Camera.Pitch = -8.25f;
		return Camera;
	}

	/** Returns true if two rotations turn alike: the dot product of the two is 1 or -1 within rounding. */
	bool IsSameRotation(const FQuat& First, const FQuat& Second)
	{
		return std::abs(std::abs(glm::dot(First, Second)) - 1.0f) < 1.0e-6f;
	}

	/** Gives the editor a command with arguments written as JSON text, which the test expects to succeed. */
	FCommandResult ExecuteOrFail(FEditor& Editor, std::string_view Name, std::string_view ArgumentText = "{}")
	{
		FCommandResult Result = Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
		INFO("Command ", std::string(Name), ": ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result;
	}

	/** Takes a picture with Viewport.Capture and returns it, with what the result says it was seen through. */
	FImage CaptureViewport(FEditor& Editor, std::string& OutView)
	{
		const FCommandResult Result = ExecuteOrFail(Editor, "Viewport.Capture", R"({"Width": 96, "Height": 64})");
		OutView = Result.GetValue().FindMember("View")->GetString();
		FImage Picture;
		std::string Error;
		const bool bIsRead = FImageFile::LoadFromMemory(Result.GetPicture(), Picture, Error);
		INFO("Error: ", Error);
		REQUIRE(bIsRead);
		return Picture;
	}
}

TEST_SUITE("FMainToolbar")
{
	TEST_CASE("Add makes a cube where the camera looks, and selects it")
	{
		FEditorUiTest Test;
		const FVector FocusPoint = Test.Editor.GetViewportCamera().GetFocusPoint();
		CHECK_FALSE(Test.HasItem("Toolbar/Add/Cube"));

		Test.Click("Toolbar/Add");
		REQUIRE(Test.HasItem("Toolbar/Add/Cube"));
		Test.Click("Toolbar/Add/Cube");

		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetAllEntities().size() == 1);
		const WEntity* const Cube = Scene.GetAllEntities()[0];
		CHECK(Cube->GetName() == "Cube");

		// At what the camera looks at, to the centimetre, so that its place reads as a number.
		const FVector Location = Cube->GetWorldLocation();
		CHECK(glm::length(Location - FocusPoint) < 0.01);
		for (const double Coordinate : {Location.x, Location.y, Location.z})
		{
			CHECK(std::round(Coordinate * 100.0) == doctest::Approx(Coordinate * 100.0));
		}

		REQUIRE(Cube->GetComponents().size() == 1);
		const WStaticMeshComponent* const Component = Cast<WStaticMeshComponent>(Cube->GetComponents()[0].Get());
		REQUIRE(Component != nullptr);
		REQUIRE(Component->Mesh != nullptr);
		CHECK(Component->Mesh->GetAssetPath() == "Engine/Shapes#Cube");
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Cube->GetId()});
		CHECK(GetLastStepName(Test) == "Add Cube");
		// The list has closed.
		CHECK_FALSE(Test.HasItem("Toolbar/Add/Cube"));

		// All of it was one thing to do, and is one thing to undo.
		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Where the place of what is added is zero, it is zero without a minus sign")
	{
		FEditorUiTest Test;
		// The camera of a new editor looks at a point a few millimetres to the left of the middle of the world.
		// To the centimetre that is zero, and rounded from below zero.
		const FVector Focus = Test.Editor.GetViewportCamera().GetFocusPoint();
		REQUIRE(Focus.x < 0.0);
		REQUIRE(Focus.x > -0.005);

		Test.Click("Toolbar/Add");
		Test.Click("Toolbar/Add/Cube");

		const std::vector<int64> Selection = Test.Editor.GetSelection();
		REQUIRE(Selection.size() == 1);
		const double X = Test.Editor.GetScene().FindEntityById(Selection.front())->GetWorldLocation().x;
		CHECK(X == 0.0);
		CHECK_FALSE(std::signbit(X));
	}

	TEST_CASE("Each line of the Add menu makes an entity with what the line names")
	{
		FEditorUiTest Test;
		std::string Label;
		std::string ExpectedName;
		std::string ExpectedClass;
		std::string ExpectedMesh;

		SUBCASE("An entity with nothing on it")
		{
			Label = "Empty Entity";
			ExpectedName = "Entity";
		}
		SUBCASE("A sphere")
		{
			Label = "Sphere";
			ExpectedName = "Sphere";
			ExpectedClass = "WStaticMeshComponent";
			ExpectedMesh = "Engine/Shapes#Sphere";
		}
		SUBCASE("A plane")
		{
			Label = "Plane";
			ExpectedName = "Plane";
			ExpectedClass = "WStaticMeshComponent";
			ExpectedMesh = "Engine/Shapes#Plane";
		}
		SUBCASE("A sun")
		{
			Label = "Directional Light";
			ExpectedName = "Directional Light";
			ExpectedClass = "WDirectionalLightComponent";
		}
		SUBCASE("A lamp")
		{
			Label = "Point Light";
			ExpectedName = "Point Light";
			ExpectedClass = "WPointLightComponent";
		}
		SUBCASE("The light of the sky")
		{
			Label = "Sky Light";
			ExpectedName = "Sky Light";
			ExpectedClass = "WSkyLightComponent";
		}
		SUBCASE("The eyes of a game")
		{
			Label = "Camera";
			ExpectedName = "Camera";
			ExpectedClass = "WCameraComponent";
		}

		Add(Test, Label);

		REQUIRE(Test.Editor.GetScene().GetAllEntities().size() == 1);
		const WEntity* const Entity = Test.Editor.GetScene().GetAllEntities()[0];
		CHECK(Entity->GetName() == ExpectedName);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Entity->GetId()});
		CHECK(GetLastStepName(Test) == std::format("Add {}", ExpectedName));

		if (ExpectedClass.empty())
		{
			CHECK(Entity->GetComponents().empty());
		}
		else
		{
			REQUIRE(Entity->GetComponents().size() == 1);
			const WComponent* const Component = Entity->GetComponents()[0];
			CHECK(Component->GetClass()->GetName() == ExpectedClass);
			if (!ExpectedMesh.empty())
			{
				const WStaticMeshComponent* const MeshComponent = Cast<WStaticMeshComponent>(Component);
				REQUIRE(MeshComponent != nullptr);
				REQUIRE(MeshComponent->Mesh != nullptr);
				CHECK(MeshComponent->Mesh->GetAssetPath() == ExpectedMesh);
			}
		}
		// The Details panel shows what was added, ready to be changed.
		CHECK(Test.HasItem("Details/Name"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A sun that is added shines down at a slant, and everything else stands as it is")
	{
		FEditorUiTest Test;

		Add(Test, "Directional Light");
		Add(Test, "Cube");

		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetAllEntities().size() == 2);
		// A light shines along its -Z axis.
		const FVector3f SunDirection =
			Scene.GetAllEntities()[0]->GetWorldTransform().Rotation * FVector3f(0.0f, 0.0f, -1.0f);
		CHECK(SunDirection.y < -0.5f);
		CHECK(SunDirection.y > -0.95f);
		CHECK(Scene.GetAllEntities()[1]->GetWorldTransform().Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
	}

	TEST_CASE("What Add makes is in the picture of the viewport at once")
	{
		FEditorUiTest Test;
		// Every surface in exactly its colour: a mesh without a material is white.
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		Test.DrawFrame();
		const FVector2D Middle = Test.RequireItem("Viewport").GetCenter();
		const FColor White(255, 255, 255);
		REQUIRE_FALSE(Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y)) == White);

		Add(Test, "Cube");

		// The camera looks at where the cube was put. What is selected has the gizmo on it, which lies over the
		// middle of the cube; with nothing selected, the cube is what is seen there.
		Test.Editor.SetSelection({});
		Test.DrawFrame();
		CHECK(Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y)) == White);
	}

	TEST_CASE("Things are added to the scene one after another, each a step of its own")
	{
		FEditorUiTest Test;

		Add(Test, "Cube");
		Add(Test, "Sphere");
		Add(Test, "Point Light");

		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetAllEntities().size() == 3);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Scene.GetAllEntities()[2]->GetId()});
		const std::vector<std::string> ExpectedSteps = {"Add Point Light", "Add Sphere", "Add Cube"};
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == ExpectedSteps);

		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
	}

	TEST_CASE(
		"A camera is added where the viewport's camera is, turned as it is, and is seen through as the viewport sees")
	{
		FEditorUiTest Test;
		const FViewportCamera Camera = MakeMovedCamera();
		Test.Editor.SetViewportCamera(Camera);
		Test.DrawFrame();

		Add(Test, "Camera");

		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetAllEntities().size() == 1);
		const WEntity* const Entity = Scene.GetAllEntities()[0];
		CHECK(Entity->GetName() == "Camera");
		// Exactly there, not rounded to the centimetre as what is put at the focus point is.
		CHECK(Entity->GetWorldLocation() == Camera.Location);
		CHECK(IsSameRotation(Entity->GetWorldTransform().Rotation, Camera.GetRotation()));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Entity->GetId()});
		CHECK(GetLastStepName(Test) == "Add Camera");

		// Its view is the picture's view before a game.
		REQUIRE(Entity->GetComponents().size() == 1);
		const WCameraComponent* const Component = Cast<WCameraComponent>(Entity->GetComponents()[0].Get());
		REQUIRE(Component != nullptr);
		const FCameraView Made = Component->MakeView();
		const FCameraView Shown = Test.Editor.GetPictureView();
		CHECK(Made.Location == Shown.Location);
		CHECK(IsSameRotation(Made.Rotation, Shown.Rotation));
		CHECK(Made.VerticalFieldOfView == Shown.VerticalFieldOfView);
		CHECK(Made.NearPlane == Shown.NearPlane);
		CHECK(Made.Exposure == Shown.Exposure);

		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is put at the focus point is not put where the viewport's camera is")
	{
		FEditorUiTest Test;
		const FViewportCamera Camera = MakeMovedCamera();
		Test.Editor.SetViewportCamera(Camera);
		Test.DrawFrame();

		Add(Test, "Point Light");

		const std::vector<WEntity*> Entities = Test.Editor.GetScene().GetAllEntities();
		REQUIRE(Entities.size() == 1);
		CHECK(glm::length(Entities[0]->GetWorldLocation() - Camera.GetFocusPoint()) < 0.01);
		CHECK(Entities[0]->GetWorldTransform().Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
	}

	TEST_CASE("The gizmo of a camera that is added at the eye draws nothing that fails, and logs nothing")
	{
		FEditorUiTest Test;
		Test.Editor.SetViewportCamera(MakeMovedCamera());
		Test.DrawFrame();

		Add(Test, "Camera");
		Test.DrawFrames(3);

		// The gizmo lies on the entity at the eye, which no point of the picture shows: it has no handles there.
		CHECK_FALSE(Test.HasItem("Viewport/Gizmo"));
		for (const char* const Handle : {"X", "Y", "Z", "XY", "XZ", "YZ", "All"})
		{
			CHECK_FALSE(Test.HasItem(std::format("Viewport/Gizmo/{}", Handle)));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// Once the viewport is flown back from it, the gizmo is on it.
		FViewportCamera Back = Test.Editor.GetViewportCamera();
		Back.Location += Back.GetRotation() * FVector3f(0.0f, 0.0f, 4.0f);
		Test.Editor.SetViewportCamera(Back);
		Test.DrawFrames(2);
		CHECK(Test.HasItem("Viewport/Gizmo"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A camera that is added from the viewport shows the game as the viewport showed the scene")
	{
		FEditorUiTest Test;
		const FCommandResult Created = ExecuteOrFail(Test.Editor, "Entity.Create", R"({"Name": "Cube"})");
		const int64 CubeId = Created.GetValue().FindMember("Id")->GetInteger();
		const FCommandResult Added = ExecuteOrFail(
			Test.Editor, "Component.Add", std::format(R"({{"Entity": {}, "Class": "WStaticMeshComponent"}})", CubeId));
		ExecuteOrFail(Test.Editor,
			"Object.SetProperty",
			std::format(R"({{"Object": {}, "Property": "Mesh", "Value": "Engine/Shapes#Cube"}})",
				Added.GetValue().FindMember("Id")->GetInteger()));
		ExecuteOrFail(Test.Editor, "Viewport.SetCamera", R"({"Location": [0.7, 0.4, 4.5], "LookAt": [0.1, 0, 0]})");
		ExecuteOrFail(Test.Editor, "Viewport.SetViewMode", R"({"Mode": "Unlit"})");
		Test.DrawFrame();
		Add(Test, "Camera");

		std::string View;
		const FImage Before = CaptureViewport(Test.Editor, View);
		CHECK(View == "Editor");
		ExecuteOrFail(Test.Editor, "Play.Start");
		const FImage During = CaptureViewport(Test.Editor, View);
		CHECK(View == "Game");

		const FImageDifference Difference = FImageDifference::Measure(During, Before, 0);
		INFO("Difference: ", Difference.Describe());
		CHECK(Difference.DifferentPixelCount == 0);
		ExecuteOrFail(Test.Editor, "Play.Stop");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
