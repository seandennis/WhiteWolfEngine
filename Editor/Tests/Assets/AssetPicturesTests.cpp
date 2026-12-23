#include "Assets/AssetPictures.h"

#include "Assets/AssetPictureResult.h"
#include "Commands/TestAssetCommands.h"
#include "Editor.h"
#include "EditorGraphics.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/Image.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>

TEST_SUITE("FAssetPictures")
{
	TEST_CASE("Two pictures of one material are the same, pixel for pixel")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})").HasSucceeded());
		FAssetPictures& Pictures = Test.Editor.GetAssetPictures();

		FImage First;
		FImage Second;
		std::string Error;
		REQUIRE(Pictures.Draw(Test.Editor.GetGraphics(), "Paint.wwmaterial", 32, First, Error) ==
			EAssetPictureResult::Drawn);
		REQUIRE(Pictures.Draw(Test.Editor.GetGraphics(), "Paint.wwmaterial", 32, Second, Error) ==
			EAssetPictureResult::Drawn);

		CHECK(First.GetWidth() == 32);
		CHECK(First.GetPixels() == Second.GetPixels());
	}

	TEST_CASE("A picture that cannot be drawn leaves what it was to be drawn into as it was")
	{
		FAssetCommandTest Test;
		FImage Picture(3, 3);
		std::string Error;

		CHECK(Test.Editor.GetAssetPictures().Draw(Test.Editor.GetGraphics(), "Missing.png", 32, Picture, Error) ==
			EAssetPictureResult::Failed);

		CHECK(Error.starts_with("The asset could not be loaded: "));
		CHECK(Picture == FImage(3, 3));
	}

	TEST_CASE("A picture is drawn, shows nothing or fails, and only a failure is a fault of the asset")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		const std::filesystem::path Source =
			Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		REQUIRE(Test.Import(Source).HasSucceeded());
		FAssetPictures& Pictures = Test.Editor.GetAssetPictures();

		SUBCASE("A cube is drawn")
		{
			FImage Picture;
			std::string Error;
			CHECK(Pictures.Draw(Test.Editor.GetGraphics(), "Engine/Shapes#Cube", 16, Picture, Error) ==
				EAssetPictureResult::Drawn);
			CHECK(Picture.GetWidth() == 16);
			CHECK(Error.empty());
		}
		SUBCASE("A prefab of a light alone shows nothing, and says so, leaving the picture as it was")
		{
			FImage Picture(3, 3);
			std::string Error;
			CHECK(Pictures.Draw(Test.Editor.GetGraphics(), "Lamp.wwprefab", 16, Picture, Error) ==
				EAssetPictureResult::ShowsNothing);
			CHECK(Error == "\"Lamp.wwprefab\" shows nothing: it has no triangles.");
			CHECK(Picture == FImage(3, 3));
		}
		SUBCASE("A file that is not there fails")
		{
			FImage Picture(3, 3);
			std::string Error;
			CHECK(Pictures.Draw(Test.Editor.GetGraphics(), "Missing.wwprefab", 16, Picture, Error) ==
				EAssetPictureResult::Failed);
			CHECK(Error.starts_with("The asset could not be loaded: "));
			CHECK(Picture == FImage(3, 3));
		}
	}

	TEST_CASE("The stage of the pictures goes with the editor, and leaves nothing behind")
	{
		const FScopedEditorTest EditorTest;
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();
		{
			FEditor Editor;
			OpenValidatedGraphics(Editor);
			FImage Picture;
			std::string Error;
			REQUIRE(Editor.GetAssetPictures().Draw(Editor.GetGraphics(), "Engine/Shapes#Cube", 16, Picture, Error) ==
				EAssetPictureResult::Drawn);
		}

		CollectGarbage();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
	}

	TEST_CASE("A size of no pixels or of more than the largest is a mistake of the code")
	{
		FAssetCommandTest Test;
		const FScopedLogCapture Capture;
		FImage Picture;
		std::string Error;
		FAssetPictures& Pictures = Test.Editor.GetAssetPictures();

		CHECK_THROWS_AS(
			Pictures.Draw(Test.Editor.GetGraphics(), "Engine/Shapes#Cube", 0, Picture, Error), FFatalErrorException);
		CHECK_THROWS_AS(
			Pictures.Draw(Test.Editor.GetGraphics(), "Engine/Shapes#Cube", FAssetPictures::MaxSize + 1, Picture, Error),
			FFatalErrorException);
	}
}
