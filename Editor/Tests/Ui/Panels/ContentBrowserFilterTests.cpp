#include "Assets/TestAssets.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "TestEditorObjects.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The search field and the list of kinds of the Content Browser, used as a person uses them.

namespace
{
	/** Writes files of several kinds in folders and at the top, which the tests narrow down. */
	void WriteNarrowable(const FContentBrowserTest& Test)
	{
		Test.WriteSquare("Models/Crate.gltf");
		Test.WritePicture("Models/Props/Crate Lid.png");
		Test.WritePicture("Textures/Wood.png");
		Test.WriteText("Crate Yard.wwscene", "A scene is not read to be shown");
		Test.WritePicture("Barrel.png");
	}

	/** Types a text into the search field, in the place of what it held. */
	void Search(FContentBrowserTest& Test, std::string_view Text)
	{
		Test.Click("ContentBrowser/Search");
		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.PressKey(EKey::Delete);
		Test.Type(Text);
	}

	/**
	 * Ticks a line of the list of kinds, or takes its tick away, and closes the list. The time of a double click passes
	 * first, so that the click is not taken for the second of one on the same place.
	 */
	void ToggleKind(FContentBrowserTest& Test, std::string_view Line)
	{
		Test.DrawFrames(TileRestingFrameCount);
		Test.Click("ContentBrowser/Filters");
		Test.Click(std::format("ContentBrowser/Filters/{}", Line));
		Test.PressKey(EKey::Escape);
	}

	/**
	 * Checks that the given items are tiles, on one row in their order. Tiles that are not given may be there too, so a
	 * test that a tile is left out says so of its own.
	 */
	void CheckTiles(const FContentBrowserTest& Test, const std::vector<std::string>& Items)
	{
		for (std::size_t Index = 0; Index < Items.size(); ++Index)
		{
			CAPTURE(Items[Index]);
			REQUIRE(Test.HasItem(Items[Index]));
			if (Index > 0)
			{
				CHECK(Test.RequireItem(Items[Index - 1]).Right <= Test.RequireItem(Items[Index]).Left);
			}
		}
	}

	/** The accent of a button that says what is in force: a blue, and none of the greys. */
	bool IsAccent(const FColor& Pixel)
	{
		return Pixel.B > 200 && Pixel.R < 40;
	}

	/** Returns the pixel of the surface on the ground of a button: beside its letters, at half its height. */
	FColor ReadButtonGround(const FContentBrowserTest& Test, std::string_view Button)
	{
		const FUiRectangle Rectangle = Test.RequireItem(Button);
		return Test.ReadPicture().GetPixel(
			static_cast<int32>(Rectangle.Left + 3.0f), static_cast<int32>(Rectangle.GetCenter().y));
	}

	/** A line of the list of kinds, and the tile of the one file of that kind that WriteOneOfEach writes. */
	struct FKindLine
	{
		const char* Line;
		const char* Tile;
	};
}

TEST_SUITE("FContentBrowserPanel filters")
{
	TEST_CASE("A search finds the files of the place and below it by their names, and shows no folders")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		// A folder whose name has the text, and a file in it whose name has not.
		Test.WritePicture("Crates/Hoop.png");
		Test.Refresh();

		Search(Test, "crate");

		CheckTiles(Test,
			{"ContentBrowser/Tile/Crate Yard.wwscene",
				"ContentBrowser/Tile/Models/Crate.gltf",
				"ContentBrowser/Tile/Models/Props/Crate Lid.png"});
		CHECK_FALSE(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Folder/Crates"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Crates/Hoop.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Barrel.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Textures/Wood.png"));
		// A text without kinds leaves the Filters button as it is, out of the accent.
		Test.MoveMouseAway();
		CHECK_FALSE(IsAccent(ReadButtonGround(Test, "ContentBrowser/Filters")));
		// A model is not looked into for what it holds.
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/") == 0);

		// What a name ends in is not part of it.
		Search(Test, "png");
		CHECK(Test.HasItem("ContentBrowser/NothingFound"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("From a folder a search looks in that folder and below it, and an empty field shows the folders again")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		// A folder beside it whose name begins with the same letters.
		Test.WritePicture("ModelsOld/Crate Box.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");

		Search(Test, "CRATE");

		CheckTiles(Test, {"ContentBrowser/Tile/Models/Crate.gltf", "ContentBrowser/Tile/Models/Props/Crate Lid.png"});
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Crate Yard.wwscene"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/ModelsOld/Crate Box.png"));

		Search(Test, "");
		CheckTiles(Test, {"ContentBrowser/Folder/Models/Props", "ContentBrowser/Tile/Models/Crate.gltf"});
	}

	TEST_CASE("Kinds narrow what is shown, several at once, and the Filters button is in the accent while they do")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		Test.Refresh();
		Test.MoveMouseAway();
		CHECK_FALSE(IsAccent(ReadButtonGround(Test, "ContentBrowser/Filters")));

		Test.Click("ContentBrowser/Filters");
		Test.Click("ContentBrowser/Filters/Pictures");
		// The list stays open for another kind.
		Test.Click("ContentBrowser/Filters/Scenes");
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Filters/Scenes"));

		CheckTiles(Test,
			{"ContentBrowser/Tile/Barrel.png",
				"ContentBrowser/Tile/Crate Yard.wwscene",
				"ContentBrowser/Tile/Models/Props/Crate Lid.png",
				"ContentBrowser/Tile/Textures/Wood.png"});
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		Test.MoveMouseAway();
		CHECK(IsAccent(ReadButtonGround(Test, "ContentBrowser/Filters")));

		// With a text as well, a name has to have it, and its kind has to be asked for still.
		Search(Test, "crate");
		CheckTiles(Test, {"ContentBrowser/Tile/Crate Yard.wwscene", "ContentBrowser/Tile/Models/Props/Crate Lid.png"});
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Barrel.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Textures/Wood.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));

		// Every kind taken out again, and no text: the folders are back, and the button is not in the accent.
		Search(Test, "");
		Test.Click("ContentBrowser/Filters");
		Test.Click("ContentBrowser/Filters/Pictures");
		Test.Click("ContentBrowser/Filters/Scenes");
		Test.PressKey(EKey::Escape);
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		Test.MoveMouseAway();
		CHECK_FALSE(IsAccent(ReadButtonGround(Test, "ContentBrowser/Filters")));
	}

	TEST_CASE("Each line of the list of kinds asks for its own kind")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.WriteSound("Sounds/Click.wav", 1, 48000, {100, -100});
		Test.WriteText("Prefabs/Crate.wwprefab", CratePrefabText);
		Test.Refresh();
		const std::vector<FKindLine> Lines = {
			{"Models", "ContentBrowser/Tile/Models/Crate.gltf"},
			{"Pictures", "ContentBrowser/Tile/Textures/Wood.png"},
			{"Environments", "ContentBrowser/Tile/Sky.hdr"},
			{"Materials", "ContentBrowser/Tile/Brick.wwmaterial"},
			{"Sounds", "ContentBrowser/Tile/Sounds/Click.wav"},
			{"Prefabs", "ContentBrowser/Tile/Prefabs/Crate.wwprefab"},
			{"Scenes", "ContentBrowser/Tile/Level.wwscene"},
		};

		for (const FKindLine& Line : Lines)
		{
			CAPTURE(Line.Line);
			ToggleKind(Test, Line.Line);
			for (const FKindLine& Other : Lines)
			{
				CAPTURE(Other.Tile);
				const bool bIsAskedFor = std::string_view(Other.Tile) == Line.Tile;
				CHECK(Test.HasItem(Other.Tile) == bIsAskedFor);
			}
			ToggleKind(Test, Line.Line);
		}

		// No file of a project is a mesh by itself: meshes are in models.
		ToggleKind(Test, "Meshes");
		CHECK(Test.HasItem("ContentBrowser/NothingFound"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click into the search field leaves what it holds as it is: what is typed then is added to it")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		Search(Test, "b");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		// The keyboard goes to the tiles, and comes back to the field with a click.
		Test.Click("ContentBrowser/Tile/Brick.wwmaterial");

		Test.Click("ContentBrowser/Search");
		Test.Type("r");

		// "br" is in one name. "r" by itself, which typing over a text that was selected would leave, is in two.
		CHECK(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Tab brings the keyboard into the search field with what it holds selected: what is typed takes its place")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		Search(Test, "b");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		// The keyboard goes to a button of the same row, two before the field.
		Test.Click("ContentBrowser/Refresh");

		// The first Tab shows the keyboard's mark where the keyboard is, the second takes it to the list of kinds, and
		// the third into the field.
		constexpr int32 TabCount = 3;
		for (int32 Tab = 0; Tab < TabCount; ++Tab)
		{
			Test.PressKey(EKey::Tab);
		}
		Test.Type("r");

		// "r" by itself is in two names. "br", which typing after the text that the field held would leave, is in one.
		CHECK(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("In an opened model a search and kinds look at its assets, and at nothing else")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		const std::string Material = "ContentBrowser/Tile/Models/Crate.gltf#Materials/0";
		const std::string Mesh = "ContentBrowser/Tile/Models/Crate.gltf#Meshes/0/Primitives/0";

		// A text that both assets have, and the files of the folder too.
		Search(Test, "r");
		CHECK(Test.HasItem(Material));
		CHECK(Test.HasItem(Mesh));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Props/Crate Lid.png"));

		Search(Test, "mat");
		CHECK(Test.HasItem(Material));
		CHECK_FALSE(Test.HasItem(Mesh));

		// An asset is known by its name in the file, not by the file's.
		Search(Test, "crate");
		CHECK(Test.HasItem("ContentBrowser/NothingFound"));

		Search(Test, "");
		ToggleKind(Test, "Meshes");
		CHECK(Test.HasItem(Mesh));
		CHECK_FALSE(Test.HasItem(Material));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("At the top of Engine a search and kinds look at the assets of the built-in files, and at nothing else")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		Test.Refresh();
		Test.Click("ContentBrowser/Tree/Engine");

		// A text that the three shapes have, and files of the project too.
		Search(Test, "e");
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Plane"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Sphere"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Engine/Shapes"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Barrel.png"));

		Search(Test, "cu");
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Sphere"));

		Search(Test, "");
		ToggleKind(Test, "Meshes");
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Sphere"));
		ToggleKind(Test, "Meshes");
		ToggleKind(Test, "Materials");
		CHECK(Test.HasItem("ContentBrowser/NothingFound"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that a search found below the place opens where it is, and whole")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		Test.Refresh();
		Search(Test, "crate");

		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");

		CHECK(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf#Materials/0"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf#Meshes/0/Primitives/0"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 1);
		// The narrowing has ended: the folder of the model shows its folders again.
		Test.Click("ContentBrowser/Tree/Content/Models");
		CHECK(Test.HasItem("ContentBrowser/Folder/Models/Props"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A search in a model that cannot be read says only why")
	{
		FContentBrowserTest Test;
		Test.WriteText("Broken.gltf", "This is no glTF");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Tile/Broken.gltf");
		REQUIRE(Test.HasItem("ContentBrowser/Error"));

		Search(Test, "a");

		CHECK(Test.HasItem("ContentBrowser/Error"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/NothingFound"));
	}

	TEST_CASE("A search that finds nothing says so, and what is imported meanwhile is found at once")
	{
		FContentBrowserTest Test;
		WriteNarrowable(Test);
		Test.Refresh();

		Search(Test, "oak");
		CHECK(Test.HasItem("ContentBrowser/NothingFound"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Empty"));

		// A picture beside the project, which an import copies into it.
		const std::filesystem::path Source = Test.Directory.GetPath() / "Oak.png";
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(0, 255, 0, 255)), Source, Error));
		RunCommand(Test,
			"Asset.Import",
			std::format(R"({{"Source": {}, "Folder": "Textures"}})",
				WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(Source)))));
		Test.DrawFrame();

		CHECK(Test.HasItem("ContentBrowser/Tile/Textures/Oak.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/NothingFound"));
	}
}
