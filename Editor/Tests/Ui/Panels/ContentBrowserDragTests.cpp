#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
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

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <initializer_list>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The tiles of the Content Browser as what is dragged: with the mouse, through FEditorUi. What letting go of one on
// the viewport does is for the tests of the viewport (ViewportPanelDropTests.cpp); these are about what is dragged,
// what it shows while it is held, and what a drag must leave alone.

namespace
{
	/** The tile of the material that WriteOneOfEach writes. */
	const std::string BrickTile = "ContentBrowser/Tile/Brick.wwmaterial";

	/** How many frames a tile is held over something: a second, longer than the library waits to open what it is over.
	 */
	constexpr int32 HoldFrameCount = 60;

	/** How many materials a project has whose tiles reach far below what the browser shows. */
	constexpr int32 ManyMaterialCount = 150;

	/** Returns how many pixels of an item, as the last frame drew it, are of a colour that a test of pixels says. */
	template <typename PixelTestType>
	int32 CountPixels(const FEditorUiTest& Test, std::string_view ItemName, PixelTestType IsWanted)
	{
		const FUiRectangle Rectangle = Test.RequireItem(ItemName);
		const FImage Picture = Test.ReadPicture();
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				Count += IsWanted(Picture.GetPixel(X, Y)) ? 1 : 0;
			}
		}
		return Count;
	}

	/** The colour that warnings are written in. */
	bool IsYellow(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G > 160 && Pixel.B < 110;
	}

	/** As light as the letters of text are, which are near white. */
	bool IsLetter(FColor Pixel)
	{
		return Pixel.R > 180 && Pixel.G > 180 && Pixel.B > 180;
	}

	/** Presses the left button where the mouse is and lets it go in the next frame, with a key going down then. */
	void ClickWithKeyAtRelease(FEditorUiTest& Test, EKey Key)
	{
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.Input.HandleKeyEvent(Key, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(Key, EInputEvent::Released);
		Test.DrawFrames(3);
	}
}

TEST_SUITE("FContentBrowserPanel drags")
{
	TEST_CASE("A tile that is dragged is selected, and a tooltip by the mouse names it as its own tooltip does")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		// The tile's own tooltip names it whole, with what its file ends in, and says what kind of asset it is.
		Test.MoveMouse(Test.RequireItem(BrickTile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		const float NameWidth = Test.RequireItem(BrickTile + "/Tooltip").GetWidth();
		const float KindWidth = Test.RequireItem(BrickTile + "/Tooltip/Kind").GetWidth();
		REQUIRE_FALSE(Test.IsTileSelected(BrickTile));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Drag"));

		const FVector2D Outliner = FindEmptyPlaceIn(Test, "Outliner");
		Test.HoldDragBetween(Test.RequireItem(BrickTile).GetCenter(), Outliner);
		Test.DrawFrame();

		// Below the mouse and to its right, where it hides nothing that the mouse points at.
		const FUiRectangle Name = Test.RequireItem("ContentBrowser/Drag");
		CHECK(Name.GetWidth() == doctest::Approx(NameWidth));
		const FUiRectangle Kind = Test.RequireItem("ContentBrowser/Drag/Kind");
		CHECK(Kind.GetWidth() == doctest::Approx(KindWidth));
		CHECK(Kind.Top >= Name.Bottom);
		CHECK(static_cast<double>(Name.Left) > Outliner.x);
		CHECK(static_cast<double>(Name.Left) < Outliner.x + 60.0);
		CHECK(static_cast<double>(Name.Top) > Outliner.y);
		CHECK(static_cast<double>(Name.Top) < Outliner.y + 60.0);
		// Away from the viewport there is nothing to say about letting go.
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Drop"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Refused"));

		// Let go of over the outliner, which takes nothing, the tile is still the one that is selected.
		Test.ReleaseMouseButton();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		CHECK(Test.IsTileSelected(BrickTile));
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Over the viewport the tooltip says what letting go would do, or in yellow why nothing would be done")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		const FVector2D Viewport = Test.RequireItem("Viewport").GetCenter();

		// A material is given to a mesh, and the viewport shows none.
		Test.HoldDragBetween(Test.RequireItem(BrickTile).GetCenter(), Viewport);
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Drop"));
		CHECK(CountPixels(Test, "ContentBrowser/Drag/Refused", IsYellow) > 20);
		// Over another panel, the tooltip names the tile and no more.
		Test.MoveMouse(FindEmptyPlaceIn(Test, "Outliner"));
		Test.DrawFrame();
		CHECK(Test.HasItem("ContentBrowser/Drag"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Refused"));
		Test.ReleaseMouseButton();

		// An environment lights the scene, through a sky light that letting go of it would put there.
		Test.HoldDragBetween(Test.RequireItem("ContentBrowser/Tile/Sky.hdr").GetCenter(), Viewport);
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Refused"));
		CHECK(CountPixels(Test, "ContentBrowser/Drag/Drop", IsLetter) > 20);
		CHECK(CountPixels(Test, "ContentBrowser/Drag/Drop", IsYellow) == 0);
		Test.MoveMouse(FindEmptyPlaceIn(Test, "Outliner"));
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Drop"));
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A sound dragged over the viewport says in yellow why nothing would be done, and letting go does nothing")
	{
		FContentBrowserTest Test;
		Test.WriteSound("Click.wav", 1, 48000, {100, -100});
		Test.Refresh();
		LookFromFront(Test.Editor);
		AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		Test.DrawFrame();
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		Test.HoldDragBetween(
			Test.RequireItem("ContentBrowser/Tile/Click.wav").GetCenter(), Test.RequireItem("Viewport").GetCenter());
		Test.DrawFrame();

		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag/Drop"));
		CHECK(CountPixels(Test, "ContentBrowser/Drag/Refused", IsYellow) > 20);
		Test.ReleaseMouseButton();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A long sentence in the tooltip of a drag goes on in a further line")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");

		// "A picture is not placed by itself: a material shows it, as one of its textures."
		Test.HoldDragBetween(Test.RequireItem("ContentBrowser/Tile/Textures/Wood.png").GetCenter(),
			Test.RequireItem("Viewport").GetCenter());
		Test.DrawFrame();

		CHECK(Test.RequireItem("ContentBrowser/Drag/Refused").GetHeight() >
			Test.RequireItem("ContentBrowser/Drag").GetHeight() * 1.5f);
		Test.MoveMouse(FindEmptyPlaceIn(Test, "Outliner"));
		Test.ReleaseMouseButton();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile that is no longer there in the middle of a drag is dragged no more, and lets go of nothing")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		LookFromFront(Test.Editor);
		const int64 Box = AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		Test.DrawFrame();
		Test.HoldDragBetween(Test.RequireItem(BrickTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		REQUIRE(Test.HasItem("ContentBrowser/Drag"));

		// The material's file goes, and the content is read again without it, as after a command that writes files.
		REQUIRE(std::filesystem::remove(Test.Content / "Brick.wwmaterial"));
		Test.Editor.NoteContentChange();
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem(BrickTile));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		Test.ReleaseMouseButton();

		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(Box);
		REQUIRE(Entity != nullptr);
		const WStaticMeshComponent* const Component = Entity->FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		CHECK(Component->Material == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder, a file of several assets that the engine has built in and a row of the tree are not dragged")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		const FVector2D Viewport = Test.RequireItem("Viewport").GetCenter();

		for (const std::string_view Item : {"ContentBrowser/Folder/Models", "ContentBrowser/Tree/Content/Models"})
		{
			CAPTURE(Item);
			Test.HoldDragBetween(Test.RequireItem(Item).GetCenter(), Viewport);
			Test.DrawFrame();
			CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
			Test.ReleaseMouseButton();
		}
		Test.Click("ContentBrowser/Tree/Engine");
		Test.HoldDragBetween(Test.RequireItem("ContentBrowser/Tile/Engine/Shapes").GetCenter(), Viewport);
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		Test.ReleaseMouseButton();

		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click on a tile, and a press that moves less than a drag, drag nothing and take no key from the gizmo")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);

		// E goes down in the frame in which the click's button comes up: a drag that began at the press would have
		// taken every key from then on, and E would be lost.
		Test.MoveMouse(Test.RequireItem(BrickTile).GetCenter());
		ClickWithKeyAtRelease(Test, EKey::E);
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK(Test.IsTileSelected(BrickTile));

		// A press on another tile that moves a little, less than the distance of a drag, and lets go with R.
		const std::string Sky = "ContentBrowser/Tile/Sky.hdr";
		const FVector2D SkyCenter = Test.RequireItem(Sky).GetCenter();
		Test.MoveMouse(SkyCenter);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.MoveMouse(SkyCenter + FVector2D(3.0, 2.0));
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::R, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::R, EInputEvent::Released);
		Test.DrawFrames(3);
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Scale);
		CHECK(Test.IsTileSelected(Sky));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile that is dragged has no tooltip of its own while the mouse rests on it")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		const FVector2D Brick = Test.RequireItem(BrickTile).GetCenter();

		Test.HoldDragBetween(Brick, Brick + FVector2D(12.0, 0.0));
		Test.DrawFrames(TileRestingFrameCount);

		CHECK(Test.HasItem("ContentBrowser/Drag"));
		CHECK_FALSE(Test.HasItem(BrickTile + "/Tooltip"));
		Test.ReleaseMouseButton();
		CHECK_FALSE(Test.HasItem("ContentBrowser/Drag"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile held over the tab of the Output Log, or over the row of a closed folder, opens neither")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		const std::string Props = "ContentBrowser/Tree/Content/Models/Props";
		REQUIRE_FALSE(Test.HasItem(Props));

		Test.HoldDragBetween(Test.RequireItem(BrickTile).GetCenter(), Test.RequireItem("Tab/Output Log").GetCenter());
		Test.DrawFrames(HoldFrameCount);
		CHECK(Test.HasItem("ContentBrowser/Tiles"));
		CHECK(Test.HasItem("ContentBrowser/Drag"));

		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tree/Content/Models").GetCenter());
		Test.DrawFrames(HoldFrameCount);
		CHECK_FALSE(Test.HasItem(Props));
		CHECK(Test.HasItem("ContentBrowser/Drag"));

		Test.ReleaseMouseButton();
		CHECK_FALSE(Test.HasItem(Props));
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile stays dragged while the tiles are scrolled from under it, and is let go of on the viewport")
	{
		FContentBrowserTest Test;
		for (int32 Index = 0; Index < ManyMaterialCount; ++Index)
		{
			Test.WriteText(std::format("M{:03}.wwmaterial", Index), EmptyMaterialText);
		}
		Test.Refresh();
		LookFromFront(Test.Editor);
		const int64 Box = AddShape(Test, "Box", FAssetManager::CubeShape, FVector(0.0));
		const std::string First = "ContentBrowser/Tile/M000.wwmaterial";

		// The mouse takes the first tile and stays over the tiles while the wheel scrolls it out of sight.
		const FVector2D Start = Test.RequireItem(First).GetCenter();
		Test.HoldDragBetween(Start, Start + FVector2D(0.0, 20.0));
		Test.Input.HandleScroll(FVector2D(0.0, -10.0));
		Test.DrawFrames(3);
		REQUIRE_FALSE(Test.HasItem(First));
		CHECK(Test.HasItem("ContentBrowser/Drag"));

		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		Test.DrawFrame();
		Test.ReleaseMouseButton();

		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(Box);
		REQUIRE(Entity != nullptr);
		const WStaticMeshComponent* const Component = Entity->FindComponent<WStaticMeshComponent>();
		REQUIRE(Component != nullptr);
		REQUIRE(Component->Material != nullptr);
		CHECK(Component->Material->GetAssetPath() == "M000.wwmaterial");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A tile let go of on the Content Browser, on itself or on a folder, opens nothing and changes nothing")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		// A scene let go of on its own tile is not opened, as a double click on it would have it, and fail: what
		// WriteOneOfEach writes is no scene file.
		const FVector2D Scene = Test.RequireItem("ContentBrowser/Tile/Level.wwscene").GetCenter();
		Test.HoldDragBetween(Scene, Scene + FVector2D(12.0, 8.0));
		REQUIRE(Test.HasItem("ContentBrowser/Drag"));
		Test.ReleaseMouseButton();
		Test.DrawFrames(3);

		// An environment let go of on a folder goes into it no more than the view does.
		Test.Drag("ContentBrowser/Tile/Sky.hdr", "ContentBrowser/Folder/Models");
		Test.DrawFrames(3);

		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Sky.hdr"));
		CHECK(Test.Editor.GetScenePath().empty());
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
