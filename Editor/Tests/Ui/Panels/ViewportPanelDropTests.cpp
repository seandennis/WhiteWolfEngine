#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Commands/TestAssetCommands.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/Quat.h"
#include "Math/Srgb.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/TestViewportCamera.h"
#include "Viewport/ViewportCamera.h"
#include "Viewport/ViewportPicture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

// Tiles of the Content Browser let go of on the viewport, as a person drags them: with the mouse, through FEditorUi.
// What a drop comes to at a point of the picture is worked out by FViewportDrop, which is tested by numbers by itself
// (Tests/Viewport/ViewportDropTests.cpp); these tests are about the viewport taking the drop where the mouse lets go
// of it, once, giving the commands for it, and leaving everything else alone while a tile is held.

namespace
{
	const std::string CubeTile = "ContentBrowser/Tile/Engine/Shapes#Cube";

	/** Returns the entity that is selected, alone; the test fails if not exactly one is. */
	const WEntity& GetSelectedEntity(const FEditorUiTest& Test)
	{
		const std::vector<int64> Selection = Test.Editor.GetSelection();
		REQUIRE(Selection.size() == 1);
		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(Selection.front());
		REQUIRE(Entity != nullptr);
		return *Entity;
	}

	/** Returns the static mesh component of an entity, which the test expects it to have. */
	const WStaticMeshComponent& GetMeshComponent(const WEntity& Entity)
	{
		const WStaticMeshComponent* const Component = Entity.FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		return *Component;
	}

	/** Returns the static mesh component of the entity with an identifier, as the editor's scene has it now. */
	const WStaticMeshComponent& GetMeshComponent(const FEditorUiTest& Test, int64 EntityId)
	{
		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(EntityId);
		REQUIRE(Entity != nullptr);
		return GetMeshComponent(*Entity);
	}

	/** Returns what the last step of the history is called, or nothing if there is none. */
	std::string GetLastStepName(const FEditorUiTest& Test)
	{
		const std::vector<std::string> Names = Test.Editor.GetHistory().GetUndoStepNames();
		return Names.empty() ? std::string() : Names.front();
	}

	/** Returns how many steps of the history that can be undone have a name. */
	int64 CountSteps(const FEditorUiTest& Test, std::string_view Name)
	{
		const std::vector<std::string> Names = Test.Editor.GetHistory().GetUndoStepNames();
		return static_cast<int64>(std::ranges::count(Names, Name));
	}

	/**
	 * How far a place may be from what the numbers say, in metres, along each axis. A test aims at the picture by its
	 * item, which is what can be seen of it and may be a pixel smaller than the picture is, and where these tests let
	 * go of a tile, a pixel is about two centimetres.
	 */
	constexpr double PlaceTolerance = 0.05;

	void CheckNear(const FVector& Actual, const FVector& Expected)
	{
		INFO("Actual: ", Actual.x, ", ", Actual.y, ", ", Actual.z);
		CHECK(std::abs(Actual.x - Expected.x) <= PlaceTolerance);
		CHECK(std::abs(Actual.y - Expected.y) <= PlaceTolerance);
		CHECK(std::abs(Actual.z - Expected.z) <= PlaceTolerance);
	}

	/** Returns the byte that what the viewport shows where the scene has nothing comes out as, unlit. */
	uint8 GetEmptySpaceByte()
	{
		const float Encoded = FSrgb::Encode(FViewportPicture::GetEmptySpaceColor(ESceneViewMode::Unlit).R);
		return static_cast<uint8>(std::lround(Encoded * 255.0f));
	}

	/** Returns true if each channel of a colour, but alpha, is within one of a grey of the given byte. */
	bool IsGrey(const FColor& Color, uint8 Byte)
	{
		return std::abs(Color.R - Byte) <= 1 && std::abs(Color.G - Byte) <= 1 && std::abs(Color.B - Byte) <= 1;
	}

	/** Returns the pixel of the picture of the user interface, as the last frame drew it, at a place on the surface. */
	FColor ReadPixelAt(const FEditorUiTest& Test, const FVector2D& Place)
	{
		return Test.ReadPicture().GetPixel(
			static_cast<int32>(std::lround(Place.x)), static_cast<int32>(std::lround(Place.y)));
	}

	/** Drags a tile of the Content Browser to a place on the surface and lets go of it there. */
	void DropTile(FEditorUiTest& Test, std::string_view Tile, const FVector2D& Place)
	{
		Test.DragBetween(Test.RequireItem(Tile).GetCenter(), Place);
	}

	/** Drags a tile of the Content Browser to the middle of the viewport and lets go of it there. */
	void DropTileOnViewport(FEditorUiTest& Test, std::string_view Tile)
	{
		DropTile(Test, Tile, Test.RequireItem("Viewport").GetCenter());
	}
}

TEST_SUITE("FViewportPanel drops")
{
	TEST_CASE(
		"A cube let go of over the ground stands on it, selected, in one step called Place Cube that undo takes back")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, CubeTile);

		const WEntity& Cube = GetSelectedEntity(Test);
		const int64 CubeId = Cube.GetId();
		CHECK(Cube.GetName() == "Cube");
		CHECK(Cube.GetParent() == nullptr);
		CheckNear(Cube.GetRelativeTransform().Location, FVector(0.0, 0.5, 0.0));
		CHECK(Cube.GetRelativeTransform().Rotation == FQuat(1.0f, 0.0f, 0.0f, 0.0f));
		const WStaticMeshComponent& Component = GetMeshComponent(Cube);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == FAssetManager::CubeShape);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == std::vector<std::string>{"Place Cube"});

		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().FindEntityById(CubeId) == nullptr);
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A cube let go of on a box rests against the side of the box that is seen")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookFromFront(Test.Editor);
		const int64 Box = AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		Test.DrawFrame();

		DropTileOnViewport(Test, CubeTile);

		const WEntity& Cube = GetSelectedEntity(Test);
		CHECK(Cube.GetId() != Box);
		CheckNear(Cube.GetRelativeTransform().Location, FVector(0.0, 0.0, 1.0));
		CHECK(GetLastStepName(Test) == "Place Cube");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A cube let go of on a raised floor stands on it, where the mouse is")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		AddShape(Test, "Floor", FAssetManager::PlaneShape, FVector(0.0, 1.0, 0.0), FVector3f(10.0f, 1.0f, 10.0f));
		Test.DrawFrame();

		DropTile(Test, CubeTile, FindInViewport(Test, FVector(2.0, 1.0, 1.0)));

		CheckNear(GetSelectedEntity(Test).GetRelativeTransform().Location, FVector(2.0, 1.5, 1.0));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A cube let go of where nothing is seen goes into the air as far away as the focus point, under the mouse")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		// Level with the ground, so that what is above the middle of the picture is the air.
		LookFromFront(Test.Editor);
		Test.DrawFrame();

		DropTile(Test, CubeTile, FindInViewport(Test, FVector(1.0, 2.0, 0.0)));

		CheckNear(GetSelectedEntity(Test).GetRelativeTransform().Location, FVector(1.0, 2.0, 0.0));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A cube that is let go of is drawn in the viewport where it was let go of")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookFromFront(Test.Editor);
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		Test.DrawFrames(2);
		// A point of the front of the cube to be, away from its edge, where the selection's line is, and from the
		// handles of the gizmo, which point right, up and at the camera.
		const FVector2D OnFront = FindInViewport(Test, FVector(-0.3, -0.3, 0.5));
		REQUIRE(IsGrey(ReadPixelAt(Test, OnFront), GetEmptySpaceByte()));

		DropTile(Test, CubeTile, FindInViewport(Test, FVector(0.0)));
		Test.DrawFrame();

		CheckNear(GetSelectedEntity(Test).GetRelativeTransform().Location, FVector(0.0));
		CHECK(IsGrey(ReadPixelAt(Test, OnFront), 255));
		CHECK(IsGrey(ReadPixelAt(Test, FindInViewport(Test, FVector(-1.0, -0.3, 0.5))), GetEmptySpaceByte()));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model let go of over the ground is placed whole, standing on it, with the entity of its file selected")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Models/Crate.gltf");

		// The test square stands across the ground, half of it above the origin of its node.
		const WEntity& Crate = GetSelectedEntity(Test);
		CHECK(Crate.GetName() == "Crate");
		CheckNear(Crate.GetRelativeTransform().Location, FVector(0.0, 0.5, 0.0));
		REQUIRE(Crate.GetChildren().size() == 1);
		const WStaticMeshComponent& Component = GetMeshComponent(*Crate.GetChildren()[0]);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == "Models/Crate.gltf#Meshes/0/Primitives/0");
		REQUIRE(Component.Material != nullptr);
		CHECK(Component.Material->GetAssetPath() == "Models/Crate.gltf#Materials/0");
		CHECK(GetLastStepName(Test) == "Place Crate");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A prefab let go of over the ground is placed in one step called after its file, with its root selected")
	{
		FContentBrowserTest Test;
		Test.WriteText("Prefabs/Crate.wwprefab", std::string(CratePrefabText));
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Prefabs");
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Prefabs/Crate.wwprefab");

		// The lid's box has its middle half a metre above the root and a metre behind it along Z, and stands on the
		// ground with its middle where the mouse let go, at the origin.
		const WEntity& Root = GetSelectedEntity(Test);
		CHECK(Root.GetName() == "Crate Root");
		CHECK(Root.GetParent() == nullptr);
		CHECK(Root.GetRelativeTransform().Scale == FVector3f(2.0f));
		CheckNear(Root.GetRelativeTransform().Location, FVector(0.0, 0.5, 1.0));
		REQUIRE(Root.GetChildren().size() == 1);
		const WStaticMeshComponent& Component = GetMeshComponent(*Root.GetChildren()[0]);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == "Engine/Shapes#Cube");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == std::vector<std::string>{"Place Crate"});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A mesh of an opened model is placed as an entity named after the model that shows that mesh")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Models/Crate.gltf#Meshes/0/Primitives/0");

		const WEntity& Placed = GetSelectedEntity(Test);
		CHECK(Placed.GetName() == "Crate");
		CHECK(Placed.GetChildren().empty());
		const WStaticMeshComponent& Component = GetMeshComponent(Placed);
		REQUIRE(Component.Mesh != nullptr);
		CHECK(Component.Mesh->GetAssetPath() == "Models/Crate.gltf#Meshes/0/Primitives/0");
		CHECK(Component.Material == nullptr);
		CHECK(GetLastStepName(Test) == "Place Crate");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that cannot be read places nothing, and the log says why")
	{
		FContentBrowserTest Test;
		Test.WriteText("Models/Broken.gltf", "Not a model");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		LookDownAtOrigin(Test.Editor);
		const int64 Kept = AddShape(Test, "Kept", FAssetManager::CubeShape, FVector(10.0, 0.0, 0.0));
		Test.Editor.SetSelection({Kept});
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Models/Broken.gltf");

		CHECK(CountMessagesBeginningWith(
				  Test.Capture, "LogEditor", "Command Asset.Place failed: The file was not placed:") == 1);
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Kept});
		CHECK(CountSteps(Test, "Place Broken") == 0);
	}

	TEST_CASE(
		"A material let go of on a box is given to it, in one step called Set Material, and what is selected stays")
	{
		FContentBrowserTest Test;
		Test.WriteText("Brick.wwmaterial", EmptyMaterialText);
		Test.Refresh();
		LookFromFront(Test.Editor);
		const int64 Box = AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		const int64 Other = AddShape(Test, "Other", FAssetManager::CubeShape, FVector(4.0, 0.0, 0.0));
		Test.Editor.SetSelection({Other});
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Brick.wwmaterial");

		REQUIRE(GetMeshComponent(Test, Box).Material != nullptr);
		CHECK(GetMeshComponent(Test, Box).Material->GetAssetPath() == "Brick.wwmaterial");
		CHECK(GetMeshComponent(Test, Other).Material == nullptr);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Other});
		CHECK(GetLastStepName(Test) == "Set Material");

		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(GetMeshComponent(Test, Box).Material == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material let go of where no mesh is seen, or on a mesh that has it already, changes and logs nothing")
	{
		FContentBrowserTest Test;
		Test.WriteText("Brick.wwmaterial", EmptyMaterialText);
		Test.Refresh();
		LookFromFront(Test.Editor);
		const int64 Box = AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		const int64 Component = GetMeshComponent(Test, Box).GetId();
		RunCommand(Test,
			"Object.SetProperty",
			std::format(R"({{"Object": {}, "Property": "Material", "Value": "Brick.wwmaterial"}})", Component));
		Test.DrawFrame();
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Brick.wwmaterial");
		DropTile(Test, "ContentBrowser/Tile/Brick.wwmaterial", FindInViewport(Test, FVector(3.0, 2.0, 0.0)));

		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(GetMeshComponent(Test, Box).Material->GetAssetPath() == "Brick.wwmaterial");
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"An environment lights the scene through a new Sky Light that is selected, and then through that sky light")
	{
		FContentBrowserTest Test;
		Test.WriteEnvironment("Noon.hdr");
		Test.WriteEnvironment("Evening.hdr");
		Test.Refresh();
		LookFromFront(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, "ContentBrowser/Tile/Noon.hdr");

		const WEntity& Sky = GetSelectedEntity(Test);
		const int64 SkyId = Sky.GetId();
		CHECK(Sky.GetName() == "Sky Light");
		const WSkyLightComponent* const Light = Sky.FindComponent<WSkyLightComponent>();
		REQUIRE(Light != nullptr);
		REQUIRE(Light->Environment != nullptr);
		CHECK(Light->Environment->GetAssetPath() == "Noon.hdr");
		CHECK(GetLastStepName(Test) == "Place Sky Light");

		// The scene has a sky light now, which the next environment goes to; what is selected stays.
		Test.Editor.SetSelection({});
		Test.DrawFrame();
		DropTileOnViewport(Test, "ContentBrowser/Tile/Evening.hdr");

		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		const WEntity* const SameSky = Test.Editor.GetScene().FindEntityById(SkyId);
		REQUIRE(SameSky != nullptr);
		const WSkyLightComponent* const SameLight = SameSky->FindComponent<WSkyLightComponent>();
		REQUIRE(SameLight != nullptr);
		REQUIRE(SameLight->Environment != nullptr);
		CHECK(SameLight->Environment->GetAssetPath() == "Evening.hdr");
		CHECK(GetLastStepName(Test) == "Set Environment");
		CHECK(Test.Editor.GetSelection().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A picture and a scene let go of on the viewport change nothing and log nothing")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		LookFromFront(Test.Editor);
		Test.DoubleClick("ContentBrowser/Folder/Textures");

		DropTileOnViewport(Test, "ContentBrowser/Tile/Textures/Wood.png");
		Test.Click("ContentBrowser/Tree/Content");
		DropTileOnViewport(Test, "ContentBrowser/Tile/Level.wwscene");
		Test.DrawFrames(3);

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(Test.Editor.GetScenePath().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile let go of over the viewport's toolbar places nothing and presses no button")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);

		DropTile(Test, CubeTile, Test.RequireItem("Viewport/Toolbar/Rotate").GetCenter());

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile let go of over another panel or outside the window places nothing and logs nothing")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTile(Test, CubeTile, FindEmptyPlaceIn(Test, "Outliner"));
		DropTile(Test, CubeTile, FindEmptyPlaceIn(Test, "Details"));

		// Over the picture first, and then the mouse leaves the window and lets go out there.
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		Test.Input.HandleMouseLeave();
		Test.DrawFrame();
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Rows of the outliner dragged onto the viewport put nothing down there")
	{
		FContentBrowserTest Test;
		LookFromFront(Test.Editor);
		std::vector<int64> Things;
		for (int32 Index = 0; Index < 7; ++Index)
		{
			WEntity* const Thing = Test.Editor.GetScene().CreateEntity("Thing");
			REQUIRE(Thing != nullptr);
			Things.push_back(Thing->GetId());
		}
		Test.DrawFrame();

		// What a row carries is the identifier of its entity, which the viewport takes for no tile, whatever it is.
		for (const int64 Thing : {Things.front(), Things.back()})
		{
			CAPTURE(Thing);
			DropTile(Test, std::format("Outliner/{}", Thing), Test.RequireItem("Viewport").GetCenter());
		}

		CHECK(Test.Editor.GetScene().GetRootEntities().size() == Things.size());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile let go of on a handle of the gizmo places the thing, and the gizmo moves nothing")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookFromFront(Test.Editor);
		// An entity that shows nothing, so that nothing is behind the gizmo on it.
		WEntity* const Marker = Test.Editor.GetScene().CreateEntity("Marker");
		REQUIRE(Marker != nullptr);
		const int64 MarkerId = Marker->GetId();
		Test.Editor.SetSelection({MarkerId});
		Test.DrawFrame();
		const FVector2D Handle = Test.RequireItem("Viewport/Gizmo/X").GetCenter();

		DropTile(Test, CubeTile, Handle);

		const WEntity& Cube = GetSelectedEntity(Test);
		CHECK(Cube.GetName() == "Cube");
		const WEntity* const Unmoved = Test.Editor.GetScene().FindEntityById(MarkerId);
		REQUIRE(Unmoved != nullptr);
		CHECK(Unmoved->GetRelativeTransform() == FTransform());
		CHECK(GetLastStepName(Test) == "Place Cube");
		CHECK(CountSteps(Test, "Move") == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is let go of on the viewport has the gizmo on it in the frame in which it is let go of")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		// Something else is selected, which has the gizmo until the drop.
		WEntity* const Marker = Test.Editor.GetScene().CreateEntity("Marker");
		REQUIRE(Marker != nullptr);
		Marker->SetWorldLocation(FVector(-2.0, 0.0, -1.0));
		Test.Editor.SetSelection({Marker->GetId()});
		Test.DrawFrame();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), FindInViewport(Test, FVector(2.0, 0.0, 1.0)));

		// The button comes up, and that frame alone is drawn before the gizmo is looked at.
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();

		const WEntity& Cube = GetSelectedEntity(Test);
		REQUIRE(Cube.GetName() == "Cube");
		const FVector2D Gizmo = Test.RequireItem("Viewport/Gizmo").GetCenter();
		const FVector2D OnCube = FindInViewport(Test, Cube.GetWorldLocation());
		CHECK(std::abs(Gizmo.x - OnCube.x) <= 1.5);
		CHECK(std::abs(Gizmo.y - OnCube.y) <= 1.5);
		Test.DrawFrames(3);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game's camera has the viewport, a tile let go of on the picture puts nothing down, and says why")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		WEntity* const Eye = Test.Editor.GetScene().CreateEntity("Eye");
		REQUIRE(Eye != nullptr);
		Eye->SetWorldLocation(FVector(0.0, 0.0, 10.0));
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		REQUIRE(Test.Editor.IsGameCameraShown());

		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		CHECK(Test.HasItem("ContentBrowser/Drag/Refused"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Drop"));
		Test.ReleaseMouseButton();
		Test.DrawFrames(3);

		// The game's copy has the camera's entity and nothing else; nothing was selected or logged.
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(Test.Editor.GetSelection().empty());
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("During a game, Escape two frames after a tile is let go of stops the game")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());

		// The frame in which the button comes up, and the one after it, in which no key does anything (D-102).
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.IsPlaying());
		Test.Input.HandleKeyEvent(EKey::Escape, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Escape, EInputEvent::Released);
		Test.DrawFrames(3);

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile let go of in the frame in which the mouse comes onto the picture is placed there, and only once")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), FindEmptyPlaceIn(Test, "Outliner"));

		// In one frame the mouse comes onto the middle of the picture and the button comes up there; then the mouse
		// goes on.
		const FVector2D Middle = Test.RequireItem("Viewport").GetCenter();
		Test.Input.HandleMouseMove(Middle);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.MoveMouse(Middle + FVector2D(40.0, 20.0));
		Test.DrawFrames(3);

		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CheckNear(GetSelectedEntity(Test).GetRelativeTransform().Location, FVector(0.0, 0.5, 0.0));
		CHECK(CountSteps(Test, "Place Cube") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"While a tile is held over the picture, the other buttons and the wheel move no camera and select nothing")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookFromFront(Test.Editor);
		AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		Test.DrawFrame();
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());

		for (const EMouseButton Button : {EMouseButton::Right, EMouseButton::Middle})
		{
			CAPTURE(static_cast<int32>(Button));
			Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Pressed);
			Test.DrawFrame();
			// Looked at before the mouse goes back: a turn or a pan there and back would end where it began.
			MoveBy(Test, FVector2D(40.0, 30.0));
			CHECK(Test.Editor.GetViewportCamera() == Camera);
			Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Released);
			Test.DrawFrame();
			MoveBy(Test, FVector2D(-40.0, -30.0));
			CHECK(Test.Editor.GetViewportCamera() == Camera);
		}
		Test.Input.HandleScroll(FVector2D(0.0, 3.0));
		Test.DrawFrames(2);
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(Test.Editor.GetSelection().empty());

		// Let go of elsewhere, nothing is put down either.
		Test.MoveMouse(FindEmptyPlaceIn(Test, "Outliner"));
		Test.ReleaseMouseButton();
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(Test.Editor.GetSelection().empty());
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a tile is held, Delete and Ctrl+Z do nothing")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookFromFront(Test.Editor);
		const int64 Crate = RunCommand(Test, "Entity.Create", R"({"Name": "Crate"})").FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({Crate});
		Test.DrawFrame();
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());

		Test.PressKey(EKey::Delete);
		Test.PressKey(EKey::Z, {EKey::LeftControl});

		CHECK(Test.Editor.GetScene().FindEntityById(Crate) != nullptr);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(Test.HasItem("ContentBrowser/Drag"));
		Test.MoveMouse(FindEmptyPlaceIn(Test, "Outliner"));
		Test.ReleaseMouseButton();
		CHECK(Test.Editor.GetScene().FindEntityById(Crate) != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape gives up a drag over the picture: nothing is placed when the button comes up there")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		REQUIRE(Test.HasItem("ContentBrowser/Drag"));

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("During a game, Escape gives up a drag and the game goes on, and the next Escape stops it")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		REQUIRE(Test.HasItem("ContentBrowser/Drag"));

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		CHECK(Test.Editor.IsPlaying());
		Test.ReleaseMouseButton();
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The window losing the keyboard in the middle of a drag places nothing")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		REQUIRE(Test.HasItem("ContentBrowser/Drag"));

		// Another program takes the keyboard, and with it the button that was held, which comes up there.
		Test.Input.HandleFocusLost();
		Test.DrawFrame();
		Test.Input.HandleFocusGained();
		Test.DrawFrames(3);
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter() + FVector2D(20.0, 0.0));
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"After a tile is let go of on the viewport, the keyboard is the viewport's, and Delete deletes what was placed")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, CubeTile);
		const int64 Cube = GetSelectedEntity(Test).GetId();
		Test.PressKey(EKey::Delete);

		CHECK(Test.Editor.GetScene().FindEntityById(Cube) == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"During a game, what is let go of on the viewport goes into the game's copy, as no step, until the game stops")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.Editor.StartPlay();
		Test.DrawFrames(3);

		DropTileOnViewport(Test, CubeTile);

		REQUIRE(Test.Editor.IsPlaying());
		CheckNear(GetSelectedEntity(Test).GetRelativeTransform().Location, FVector(0.0, 0.5, 0.0));
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		Test.Editor.StopPlay();
		Test.DrawFrames(3);
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Without a project, the shapes that the engine has built in are dragged onto the viewport and placed")
	{
		FEditorUiTest Test;
		ShowShapes(Test);
		LookDownAtOrigin(Test.Editor);
		Test.DrawFrame();

		DropTileOnViewport(Test, CubeTile);

		const WEntity& Cube = GetSelectedEntity(Test);
		CHECK(Cube.GetName() == "Cube");
		CheckNear(Cube.GetRelativeTransform().Location, FVector(0.0, 0.5, 0.0));
		CHECK(GetLastStepName(Test) == "Place Cube");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
