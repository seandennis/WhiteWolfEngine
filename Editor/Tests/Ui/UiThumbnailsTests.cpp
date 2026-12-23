#include "Ui/UiThumbnails.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/AssetPictures.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/Material.h"
#include "Rendering/MaterialSerializer.h"
#include "Rendering/TestGltfFiles.h"
#include "Rendering/Texture.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/UiProgress.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** How large the pictures of the tests are at most: larger than their files, so that none is shrunk. */
	constexpr int32 PictureSize = 16;

	const FColor Red(255, 0, 0, 255);
	const FColor Green(0, 255, 0, 255);
	const FColor Blue(0, 0, 255, 255);

	/** Writes a picture of one colour into the content directory, as another program would. */
	void WriteContentPicture(const FAssetCommandTest& Test, const std::string& Name, FColor Color)
	{
		std::string Error;
		REQUIRE(FImageFile::SavePng(
			FImage(4, 4, Color), Test.GetContentDirectory() / FFileHelper::PathFromUtf8(Name), Error));
	}

	/** Writes a file into the content directory that has the name of a picture and is none. */
	void WriteBrokenPicture(const FAssetCommandTest& Test, const std::string& Name)
	{
		const std::filesystem::path File = Test.GetContentDirectory() / FFileHelper::PathFromUtf8(Name);
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile("This is no picture.", File, Error));
	}

	/** Returns what the tile of a file of the content asks for, with the file as it is now. */
	FUiThumbnails::FRequest MakeRequest(const FAssetCommandTest& Test, const std::string& AssetPath)
	{
		FUiThumbnails::FRequest Request;
		Request.AssetPath = AssetPath;
		Request.FileStamp = FFileStamp::Read(Test.GetContentDirectory() / FFileHelper::PathFromUtf8(AssetPath));
		Request.Size = PictureSize;
		return Request;
	}

	/**
	 * Runs one frame as the user interface does: the frame begins, a picture is made, and the tiles in sight ask for
	 * theirs, in the order of the requests. Returns what each was found to have.
	 */
	std::vector<FUiThumbnails::FFound> RunFrame(
		FUiThumbnails& Thumbnails, FEditor& Editor, const std::vector<FUiThumbnails::FRequest>& Requests)
	{
		Thumbnails.BeginFrame(Editor);
		Thumbnails.MakeNext(Editor);
		std::vector<FUiThumbnails::FFound> Found;
		for (const FUiThumbnails::FRequest& Request : Requests)
		{
			Found.push_back(Thumbnails.Find(Editor, Request));
		}
		return Found;
	}

	/** Returns the one colour that every pixel of a texture has, or nothing if they differ. */
	std::optional<FColor> GetOnlyColor(const WTexture& Texture)
	{
		const FImage& Image = Texture.GetImage();
		REQUIRE_FALSE(Image.IsEmpty());
		const FColor First = Image.GetPixel(0, 0);
		for (const FColor& Pixel : Image.GetPixels())
		{
			if (Pixel != First)
			{
				return std::nullopt;
			}
		}
		return First;
	}

	/** Returns the colour in the middle of a texture. */
	FColor GetMiddle(const WTexture& Texture)
	{
		const FImage& Image = Texture.GetImage();
		return Image.GetPixel(Image.GetWidth() / 2, Image.GetHeight() / 2);
	}

	/** Returns how many warnings begin with a text. */
	int32 CountWarningsBeginningWith(const FScopedLogCapture& Capture, std::string_view Beginning)
	{
		int32 Count = 0;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Verbosity == ELogVerbosity::Warning && Message.Text.starts_with(Beginning))
			{
				++Count;
			}
		}
		return Count;
	}

	/** Returns how many warnings say that a tile shows no picture. */
	int32 CountPictureWarnings(const FScopedLogCapture& Capture)
	{
		return CountWarningsBeginningWith(Capture, "The tile of ");
	}

	/** Gives a material of the project a base colour, as [R, G, B, A] in linear light. */
	void SetBaseColor(FAssetCommandTest& Test, std::string_view Material, std::string_view BaseColor)
	{
		REQUIRE(Test.Execute("Asset.SetProperty",
						std::format(R"({{"Asset": "{}", "Property": "BaseColor", "Value": {}}})", Material, BaseColor))
					.HasSucceeded());
	}

	/** Returns true if a colour is mostly red. */
	bool IsReddish(const FColor& Color)
	{
		return Color.R > 2 * Color.G && Color.R > 2 * Color.B;
	}

	/** Returns how many times a file of the content was loaded, as the asset manager logs it. */
	int32 CountLoads(const FScopedLogCapture& Capture, std::string_view File)
	{
		const std::string Beginning = std::format("Loaded '{}'", File);
		int32 Count = 0;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogAssets" && Message.Text.starts_with(Beginning))
			{
				++Count;
			}
		}
		return Count;
	}

	/**
	 * Writes a material of one base colour over a material file of the content, as another program would, later than
	 * the file was written before.
	 */
	void WriteMaterialAgain(const FAssetCommandTest& Test, const std::string& Name, const FLinearColor& BaseColor)
	{
		const std::filesystem::path File = Test.GetContentDirectory() / FFileHelper::PathFromUtf8(Name);
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);
		WMaterial* const Material = NewObject<WMaterial>();
		Material->BaseColor = BaseColor;
		std::string Error;
		REQUIRE(FMaterialSerializer::SaveToFile(*Material, File, Error));
		std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
	}

	/** Writes the test square into the content as a model with one material of a base colour, given as JSON. */
	void WriteModel(const FAssetCommandTest& Test, const std::string& Name, std::string_view BaseColor)
	{
		FTestGltf Gltf;
		Gltf.Materials =
			std::format(R"([{{"name": "Paint", "pbrMetallicRoughness": {{"baseColorFactor": {}}}}}])", BaseColor);
		WriteTestGltfFile(Test.GetContentDirectory() / FFileHelper::PathFromUtf8(Name),
			Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}
}

TEST_SUITE("FUiThumbnails")
{
	TEST_CASE("A picture that is asked for is made in the next frame, and the same one is shown from then on")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Red.png", Red);
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Red.png");
		FUiThumbnails Thumbnails;

		const FUiThumbnails::FFound Asked = RunFrame(Thumbnails, Test.Editor, {Request}).front();
		CHECK(Asked.Texture == nullptr);
		CHECK(Asked.Error.empty());
		REQUIRE(Thumbnails.GetProgress().has_value());

		const FUiThumbnails::FFound Made = RunFrame(Thumbnails, Test.Editor, {Request}).front();
		REQUIRE(Made.Texture != nullptr);
		CHECK(Made.Error.empty());
		// The picture as its file has it: four pixels wide, never enlarged to the size of the tile.
		CHECK(Made.Texture->GetImage().GetWidth() == 4);
		CHECK(GetOnlyColor(*Made.Texture) == Red);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());

		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture == Made.Texture);
		}
	}

	TEST_CASE("A prefab that shows nothing is found so once, counts as made, keeps no texture and warns of nothing")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		const FScopedLogCapture Capture;
		const std::filesystem::path File = Test.GetContentDirectory() / "Lamp.wwprefab";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})",
			File,
			Error));
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Lamp.wwprefab");
		FUiThumbnails Thumbnails;

		RunFrame(Thumbnails, Test.Editor, {Request});
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
		Thumbnails.BeginFrame(Test.Editor);
		Thumbnails.MakeNext(Test.Editor);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		const FUiThumbnails::FFound Found = Thumbnails.Find(Test.Editor, Request);
		CHECK(Found.Texture == nullptr);
		CHECK(Found.Error.empty());
		CHECK(Found.NothingToShow == "\"Lamp.wwprefab\" shows nothing: it has no triangles.");
		CHECK(CountPictureWarnings(Capture) == 0);
		CHECK(CountLoads(Capture, "Lamp.wwprefab") == 1);

		// Not found again for the same state, in the frames after.
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			const FUiThumbnails::FFound Again = RunFrame(Thumbnails, Test.Editor, {Request}).front();
			CHECK(Again.Texture == nullptr);
			CHECK(Again.NothingToShow == Found.NothingToShow);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}
		CHECK(CountLoads(Capture, "Lamp.wwprefab") == 1);

		// Written over with a mesh by another program, once what was loaded is let go of, it is drawn.
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);
		REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [
				{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}}]}]})",
			File,
			Error));
		std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
		CollectGarbage();
		const FUiThumbnails::FRequest Written = MakeRequest(Test, "Lamp.wwprefab");
		RunFrame(Thumbnails, Test.Editor, {Written});
		const FUiThumbnails::FFound Drawn = RunFrame(Thumbnails, Test.Editor, {Written}).front();
		CHECK(Drawn.Texture != nullptr);
		CHECK(Drawn.NothingToShow.empty());
		CHECK(Drawn.Error.empty());
		CHECK(CountPictureWarnings(Capture) == 0);
	}

	TEST_CASE("A prefab written over is not said to show nothing while its new picture waits")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		const std::filesystem::path File = Test.GetContentDirectory() / "Lamp.wwprefab";
		std::string Error;
		REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})",
			File,
			Error));
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Lamp.wwprefab");
		FUiThumbnails Thumbnails;
		CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().NothingToShow.empty());
		REQUIRE_FALSE(RunFrame(Thumbnails, Test.Editor, {Request}).front().NothingToShow.empty());

		// Another program writes a mesh into the file, and what was loaded of it is let go of.
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(File);
		REQUIRE(FFileHelper::SaveStringToFile(R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [
				{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}}]}]})",
			File,
			Error));
		std::filesystem::last_write_time(File, Before + std::chrono::seconds(2));
		CollectGarbage();
		const FUiThumbnails::FFound Waiting =
			RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Lamp.wwprefab")}).front();

		// Whether the file shows anything now is not known while its picture waits.
		REQUIRE(Thumbnails.GetProgress() == FUiProgress{0, 1});
		CHECK(Waiting.Texture == nullptr);
		CHECK(Waiting.Error.empty());
		CHECK(Waiting.NothingToShow.empty());
	}

	TEST_CASE("Pictures are made one in each frame, in the order in which they were asked for")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "A.png", Red);
		WriteContentPicture(Test, "B.png", Green);
		WriteContentPicture(Test, "C.png", Blue);
		WriteContentPicture(Test, "D.png", Red);
		const std::vector<FUiThumbnails::FRequest> Requests = {
			MakeRequest(Test, "C.png"), MakeRequest(Test, "A.png"), MakeRequest(Test, "B.png")};
		FUiThumbnails Thumbnails;

		std::vector<FUiThumbnails::FFound> Found = RunFrame(Thumbnails, Test.Editor, Requests);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 3});

		Found = RunFrame(Thumbnails, Test.Editor, Requests);
		CHECK(Found[0].Texture != nullptr);
		CHECK(Found[1].Texture == nullptr);
		CHECK(Found[2].Texture == nullptr);
		CHECK(Thumbnails.GetProgress() == FUiProgress{1, 3});

		Found = RunFrame(Thumbnails, Test.Editor, Requests);
		CHECK(Found[1].Texture != nullptr);
		CHECK(Found[2].Texture == nullptr);
		CHECK(Thumbnails.GetProgress() == FUiProgress{2, 3});

		// In the frame in which the last of them is made, another is asked for: the count begins anew with it.
		std::vector<FUiThumbnails::FRequest> More = Requests;
		More.push_back(MakeRequest(Test, "D.png"));
		Found = RunFrame(Thumbnails, Test.Editor, More);
		REQUIRE(Found[0].Texture != nullptr);
		REQUIRE(Found[1].Texture != nullptr);
		REQUIRE(Found[2].Texture != nullptr);
		CHECK(GetOnlyColor(*Found[0].Texture) == Blue);
		CHECK(GetOnlyColor(*Found[1].Texture) == Red);
		CHECK(GetOnlyColor(*Found[2].Texture) == Green);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
		Thumbnails.BeginFrame(Test.Editor);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
		Thumbnails.MakeNext(Test.Editor);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());

		// And once none waits, with the next that is asked for in a later frame.
		WriteContentPicture(Test, "E.png", Red);
		More.push_back(MakeRequest(Test, "E.png"));
		RunFrame(Thumbnails, Test.Editor, More);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
	}

	TEST_CASE("A picture that is no longer asked for by its turn is not made, and is made when it is asked for again")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "A.png", Red);
		WriteContentPicture(Test, "B.png", Green);
		const FUiThumbnails::FRequest A = MakeRequest(Test, "A.png");
		const FUiThumbnails::FRequest B = MakeRequest(Test, "B.png");
		FUiThumbnails Thumbnails;

		RunFrame(Thumbnails, Test.Editor, {A, B});
		// The tile of B goes out of sight while A is made.
		CHECK(RunFrame(Thumbnails, Test.Editor, {A}).front().Texture != nullptr);
		// It is not made in the frame after, and nothing waits any longer.
		Thumbnails.BeginFrame(Test.Editor);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		Thumbnails.MakeNext(Test.Editor);
		const FUiThumbnails::FFound Back = Thumbnails.Find(Test.Editor, B);
		CHECK(Back.Texture == nullptr);
		CHECK(Back.Error.empty());
		// Asked for again, it is the first of what waits now: the count began anew when nothing waited.
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});

		const FUiThumbnails::FFound Made = RunFrame(Thumbnails, Test.Editor, {B}).front();
		REQUIRE(Made.Texture != nullptr);
		CHECK(GetOnlyColor(*Made.Texture) == Green);
	}

	TEST_CASE("A changed asset that goes out of sight before its turn keeps the picture it had, until it is asked for")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "A.png", Red);
		WriteContentPicture(Test, "B.png", Green);
		const FUiThumbnails::FRequest A = MakeRequest(Test, "A.png");
		const FUiThumbnails::FRequest B = MakeRequest(Test, "B.png");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {A, B});
		RunFrame(Thumbnails, Test.Editor, {A, B});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {A, B})[1].Texture;
		REQUIRE(Before != nullptr);
		const TWeakObjectPtr<const WTexture> Kept(Before);

		// Both change, and go out of sight while A, which was asked for before B, is drawn again.
		WriteContentPicture(Test, "A.png", Blue);
		WriteContentPicture(Test, "B.png", Blue);
		FUiThumbnails::FRequest ChangedA = A;
		ChangedA.FileStamp.WriteTime += std::chrono::seconds(1);
		FUiThumbnails::FRequest ChangedB = B;
		ChangedB.FileStamp.WriteTime += std::chrono::seconds(1);
		RunFrame(Thumbnails, Test.Editor, {ChangedA, ChangedB});
		RunFrame(Thumbnails, Test.Editor, {});
		// B is not drawn, nothing waits, and the picture it had is there for when it is back in sight.
		Thumbnails.BeginFrame(Test.Editor);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		CHECK(Kept.IsValid());
		Thumbnails.MakeNext(Test.Editor);
		const FUiThumbnails::FFound Back = Thumbnails.Find(Test.Editor, ChangedB);
		REQUIRE(Back.Texture == Before);
		CHECK(GetOnlyColor(*Back.Texture) == Green);

		const FUiThumbnails::FFound Made = RunFrame(Thumbnails, Test.Editor, {ChangedB}).front();
		REQUIRE(Made.Texture != nullptr);
		CHECK(GetOnlyColor(*Made.Texture) == Blue);
	}

	TEST_CASE("A picture of a file that changed is made again, and the one before is shown until it is")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Paint.png", Red);
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.png");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(Before != nullptr);
		const TWeakObjectPtr<const WTexture> Shown(Before);

		// What a tile asks with says that the picture is no longer the one to show: its file, or its own size.
		WriteContentPicture(Test, "Paint.png", Green);
		FUiThumbnails::FRequest Changed = Request;
		SUBCASE("The size of the file")
		{
			Changed.FileStamp.Size += 1;
		}
		SUBCASE("The time of the file")
		{
			Changed.FileStamp.WriteTime += std::chrono::seconds(1);
		}
		SUBCASE("The size of the tile")
		{
			Changed.Size = PictureSize + 1;
		}

		const FUiThumbnails::FFound Waiting = RunFrame(Thumbnails, Test.Editor, {Changed}).front();
		CHECK(Waiting.Texture == Before);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});

		const FUiThumbnails::FFound Made = RunFrame(Thumbnails, Test.Editor, {Changed}).front();
		REQUIRE(Made.Texture != nullptr);
		CHECK(GetOnlyColor(*Made.Texture) == Green);
		// The picture before is given up as soon as the new one is there.
		CHECK_FALSE(Shown.IsValid());
	}

	TEST_CASE("A material that the editor changes is drawn again, once for a change over many frames")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})").HasSucceeded());
		SetBaseColor(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.wwmaterial");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const RedBall = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(RedBall != nullptr);
		const FColor RedMiddle = GetMiddle(*RedBall);
		CHECK(RedMiddle.R > 2 * RedMiddle.B);

		// A change, which is not in the material's file: the tile asks as before, and the picture is another.
		SetBaseColor(Test, "Paint.wwmaterial", "[0, 0, 1, 1]");
		CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture == RedBall);
		const WTexture* const BlueBall = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(BlueBall != nullptr);
		const FColor BlueMiddle = GetMiddle(*BlueBall);
		CHECK(BlueMiddle.B > 2 * BlueMiddle.R);
		const TWeakObjectPtr<const WTexture> KeptBlue(BlueBall);

		// While a step of the history is open, as while a value is dragged, the picture stays, and nothing waits.
		Test.Editor.BeginStep("Set Base Color");
		for (const char* const Value : {"[0.5, 0, 0.5, 1]", "[0.75, 0, 0.25, 1]", "[1, 0, 0, 1]"})
		{
			SetBaseColor(Test, "Paint.wwmaterial", Value);
			CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture == BlueBall);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}
		Test.Editor.EndStep();
		CHECK(KeptBlue.IsValid());

		// Once it is closed, the picture is drawn again, as the material is then.
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const Again = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(Again != nullptr);
		const FColor AgainMiddle = GetMiddle(*Again);
		CHECK(AgainMiddle.R > 2 * AgainMiddle.B);
		CHECK_FALSE(KeptBlue.IsValid());

		// Undo, which changes the material back, has it drawn again too.
		REQUIRE(Test.Execute("Edit.Undo").HasSucceeded());
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const Undone = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(Undone != nullptr);
		const FColor UndoneMiddle = GetMiddle(*Undone);
		CHECK(UndoneMiddle.B > 2 * UndoneMiddle.R);
	}

	TEST_CASE("A loaded asset's picture is of the file as it was read, and of the file once the asset is let go of")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Paint.png", Red);
		std::string Error;
		WAsset* const Loaded = FAssetManager::Load("Paint.png", Error);
		REQUIRE(Loaded != nullptr);
		Loaded->AddToRoot();
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.png")});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.png")})[0].Texture;
		REQUIRE(Before != nullptr);
		CHECK(GetOnlyColor(*Before) == Red);

		// Another program writes the file, later: what is loaded stays as it was read, and so does its picture.
		const std::filesystem::path File = Test.GetContentDirectory() / "Paint.png";
		const std::filesystem::file_time_type Written = std::filesystem::last_write_time(File);
		WriteContentPicture(Test, "Paint.png", Blue);
		std::filesystem::last_write_time(File, Written + std::chrono::seconds(2));
		const FUiThumbnails::FRequest Rewritten = MakeRequest(Test, "Paint.png");
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}

		// Let go of and collected, the asset is no longer what the picture is of: the file is.
		Loaded->RemoveFromRoot();
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Paint.png") == nullptr);
		CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
		const WTexture* const After = RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture;
		REQUIRE(After != nullptr);
		CHECK(GetOnlyColor(*After) == Blue);
	}

	TEST_CASE("A key of a picture whose other key is loaded is of the pixels read for that, until they are let go of")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Paint.png", Red);
		std::string Error;
		WAsset* const Data = FAssetManager::Load("Paint.png#Linear", Error);
		REQUIRE(Data != nullptr);
		Data->AddToRoot();
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.png")});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.png")})[0].Texture;
		REQUIRE(Before != nullptr);
		CHECK(GetOnlyColor(*Before) == Red);

		// Another program writes the file, later. The colour key, which is not loaded, would be made of the pixels read
		// for the data key, and so its picture stays, and stays once it is loaded.
		const std::filesystem::path File = Test.GetContentDirectory() / "Paint.png";
		const std::filesystem::file_time_type Written = std::filesystem::last_write_time(File);
		WriteContentPicture(Test, "Paint.png", Blue);
		std::filesystem::last_write_time(File, Written + std::chrono::seconds(2));
		const FUiThumbnails::FRequest Rewritten = MakeRequest(Test, "Paint.png");
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}
		REQUIRE(FAssetManager::Load("Paint.png", Error) != nullptr);
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}

		// Let go of and collected, the pixels that were read are no longer what the picture is of: the file is.
		Data->RemoveFromRoot();
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoadedPackage("Paint.png") == nullptr);
		CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
		const WTexture* const After = RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture;
		REQUIRE(After != nullptr);
		CHECK(GetOnlyColor(*After) == Blue);
	}

	TEST_CASE(
		"A picture whose package holds no texture, as after a key failed to load, is of its file as the tile says")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Paint.png", Red);
		std::string Error;
		CHECK(FAssetManager::Load("Paint.png#Other", Error) == nullptr);
		const WAssetPackage* const Package = FAssetManager::FindLoadedPackage("Paint.png");
		REQUIRE(Package != nullptr);
		REQUIRE(Package->GetAssets().empty());
		FUiThumbnails Thumbnails;
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.png");

		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const Drawn = RunFrame(Thumbnails, Test.Editor, {Request})[0].Texture;

		REQUIRE(Drawn != nullptr);
		CHECK(GetOnlyColor(*Drawn) == Red);
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture == Drawn);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}
	}

	TEST_CASE("An asset loaded only to be drawn is drawn once, also from a file written after the tile looked at it")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})").HasSucceeded());
		// The tile asks with the file as the content was read; another program writes it after that, red and later.
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.wwmaterial");
		WriteMaterialAgain(Test, "Paint.wwmaterial", FLinearColor(1.0f, 0.0f, 0.0f, 1.0f));
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Paint.wwmaterial") == nullptr);
		const FScopedLogCapture Capture;
		FUiThumbnails Thumbnails;

		// Drawing loads the material, and the collection that the window runs after each frame lets it go again.
		const WTexture* Shown = nullptr;
		for (int32 Frame = 0; Frame < 8; ++Frame)
		{
			Shown = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
			RunRequestedCollection();
		}

		REQUIRE(Shown != nullptr);
		CHECK(IsReddish(GetMiddle(*Shown)));
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		CHECK(CountLoads(Capture, "Paint.wwmaterial") == 1);
		CHECK(FAssetManager::FindLoaded("Paint.wwmaterial") == nullptr);

		// Read again, the content says what the picture was drawn from, and nothing is drawn for it.
		CHECK(RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.wwmaterial")}).front().Texture == Shown);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		CHECK(CountLoads(Capture, "Paint.wwmaterial") == 1);
	}

	TEST_CASE("A picture read from its file is drawn once, also from a file written after the tile looked at it")
	{
		FAssetCommandTest Test;
		const FScopedLogCapture Capture;
		WriteContentPicture(Test, "Paint.png", Red);
		// The tile asks with the file as the content was read; another program writes it after that, and later.
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.png");
		bool bIsPicture = false;
		SUBCASE("A picture")
		{
			WriteContentPicture(Test, "Paint.png", Blue);
			bIsPicture = true;
		}
		SUBCASE("A file that is no picture")
		{
			WriteBrokenPicture(Test, "Paint.png");
		}
		std::filesystem::last_write_time(
			Test.GetContentDirectory() / "Paint.png", Request.FileStamp.WriteTime + std::chrono::seconds(2));
		FUiThumbnails Thumbnails;

		// The picture is read from the file as it is now, and not loaded.
		RunFrame(Thumbnails, Test.Editor, {Request});
		const FUiThumbnails::FFound Drawn = RunFrame(Thumbnails, Test.Editor, {Request}).front();
		if (bIsPicture)
		{
			REQUIRE(Drawn.Texture != nullptr);
			CHECK(GetOnlyColor(*Drawn.Texture) == Blue);
		}
		else
		{
			CHECK(Drawn.Texture == nullptr);
			CHECK_FALSE(Drawn.Error.empty());
		}
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		CHECK(FAssetManager::FindLoaded("Paint.png") == nullptr);

		// Read again, the content says what the picture was drawn from, and nothing is drawn or tried for it.
		const FUiThumbnails::FFound Again = RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Paint.png")}).front();
		CHECK(Again.Texture == Drawn.Texture);
		CHECK(Again.Error == Drawn.Error);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		CHECK(CountPictureWarnings(Capture) == (bIsPicture ? 0 : 1));
	}

	TEST_CASE("A material that was changed and saved is drawn as it is once the editor keeps it no longer")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Paint.wwmaterial"})").HasSucceeded());
		// Making the material loaded it, and nothing collects it in this test: it stays loaded throughout, as it does
		// for a scene that uses it.
		REQUIRE(FAssetManager::FindLoaded("Paint.wwmaterial") != nullptr);
		const std::filesystem::path File = Test.GetContentDirectory() / "Paint.wwmaterial";
		const FFileStamp Made = FFileStamp::Read(File);
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.wwmaterial");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const WhiteBall = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(WhiteBall != nullptr);
		CHECK_FALSE(IsReddish(GetMiddle(*WhiteBall)));

		// Out of sight, the material is changed and saved, and another scene begins a history in which the editor
		// keeps it no longer: it is what its file says, as written.
		RunFrame(Thumbnails, Test.Editor, {});
		SetBaseColor(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Paint.wwmaterial"})").HasSucceeded());
		REQUIRE(FFileStamp::Read(File) != Made);
		REQUIRE(Test.Execute("Scene.New").HasSucceeded());
		REQUIRE_FALSE(Test.Editor.GetEditedAssets().IsKept("Paint.wwmaterial"));
		REQUIRE(FAssetManager::FindLoaded("Paint.wwmaterial") != nullptr);

		// Back in sight, the picture before the change is shown only until the material is drawn as it is.
		const FUiThumbnails::FRequest Saved = MakeRequest(Test, "Paint.wwmaterial");
		CHECK(RunFrame(Thumbnails, Test.Editor, {Saved}).front().Texture == WhiteBall);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
		const WTexture* const RedBall = RunFrame(Thumbnails, Test.Editor, {Saved}).front().Texture;
		REQUIRE(RedBall != nullptr);
		CHECK(IsReddish(GetMiddle(*RedBall)));
	}

	TEST_CASE("The picture of a whole model is of the model as it is loaded, while it is, and then of its file")
	{
		FAssetCommandTest Test;
		OpenValidatedGraphics(Test.Editor);
		WriteModel(Test, "Crate.gltf", "[1, 0, 0, 1]");
		std::string Error;
		WAssetPackage* const Crate = FAssetManager::LoadPackage("Crate.gltf", Error);
		REQUIRE(Crate != nullptr);
		Crate->AddToRoot();
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Crate.gltf")});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {MakeRequest(Test, "Crate.gltf")})[0].Texture;
		REQUIRE(Before != nullptr);
		CHECK(IsReddish(GetMiddle(*Before)));

		// Another program writes the model, later: it is placed on the stage as it is loaded, and so is its picture.
		const std::filesystem::path File = Test.GetContentDirectory() / "Crate.gltf";
		const std::filesystem::file_time_type Written = std::filesystem::last_write_time(File);
		WriteModel(Test, "Crate.gltf", "[0, 0, 1, 1]");
		std::filesystem::last_write_time(File, Written + std::chrono::seconds(2));
		const FUiThumbnails::FRequest Rewritten = MakeRequest(Test, "Crate.gltf");
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
			CHECK_FALSE(Thumbnails.GetProgress().has_value());
		}

		// Let go of and collected, the model is no longer what the picture is of: the file is.
		Crate->RemoveFromRoot();
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoadedPackage("Crate.gltf") == nullptr);
		CHECK(RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture == Before);
		CHECK(Thumbnails.GetProgress() == FUiProgress{0, 1});
		const WTexture* const After = RunFrame(Thumbnails, Test.Editor, {Rewritten}).front().Texture;
		REQUIRE(After != nullptr);
		const FColor AfterMiddle = GetMiddle(*After);
		CHECK(AfterMiddle.B > 2 * AfterMiddle.R);
		CHECK(AfterMiddle.B > 2 * AfterMiddle.G);
	}

	TEST_CASE("A picture that cannot be made says why, is logged once and is tried again only for a changed file")
	{
		FAssetCommandTest Test;
		const FScopedLogCapture Capture;
		WriteBrokenPicture(Test, "Broken.png");
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Broken.png");
		FUiThumbnails Thumbnails;

		CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Error.empty());
		const FUiThumbnails::FFound Failed = RunFrame(Thumbnails, Test.Editor, {Request}).front();
		CHECK(Failed.Texture == nullptr);
		INFO("Error: ", Failed.Error);
		CHECK(Failed.Error.starts_with("The asset could not be loaded: "));
		CHECK(CountPictureWarnings(Capture) == 1);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());

		// Neither tried nor logged again, also after the tile was out of sight.
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Error == Failed.Error);
		}
		RunFrame(Thumbnails, Test.Editor, {});
		RunFrame(Thumbnails, Test.Editor, {});
		CHECK(RunFrame(Thumbnails, Test.Editor, {Request}).front().Error == Failed.Error);
		CHECK(CountPictureWarnings(Capture) == 1);
		CHECK_FALSE(Thumbnails.GetProgress().has_value());

		// A file that is written again is tried again: what it is now is not known while it waits.
		WriteContentPicture(Test, "Broken.png", Blue);
		const FUiThumbnails::FRequest Mended = MakeRequest(Test, "Broken.png");
		REQUIRE(Mended.FileStamp != Request.FileStamp);
		const FUiThumbnails::FFound Waiting = RunFrame(Thumbnails, Test.Editor, {Mended}).front();
		CHECK(Waiting.Texture == nullptr);
		CHECK(Waiting.Error.empty());
		const FUiThumbnails::FFound Made = RunFrame(Thumbnails, Test.Editor, {Mended}).front();
		REQUIRE(Made.Texture != nullptr);
		CHECK(GetOnlyColor(*Made.Texture) == Blue);
		CHECK(Made.Error.empty());
		CHECK(CountPictureWarnings(Capture) == 1);
	}

	TEST_CASE("A picture that cannot be made is logged with the word for what shows it")
	{
		FAssetCommandTest Test;
		const FScopedLogCapture Capture;
		WriteBrokenPicture(Test, "Broken.png");
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Broken.png");
		FUiThumbnails Previews(FUiThumbnails::DefaultMaxKeptPixelCount, "editor");

		RunFrame(Previews, Test.Editor, {Request});
		const FUiThumbnails::FFound Failed = RunFrame(Previews, Test.Editor, {Request}).front();

		CHECK_FALSE(Failed.Error.empty());
		CHECK(CountWarningsBeginningWith(Capture, "The editor of \"Broken.png\" shows no picture. ") == 1);
		CHECK(CountPictureWarnings(Capture) == 0);
	}

	TEST_CASE("A picture that was shown and then cannot be made shows nothing any longer, and says why")
	{
		FAssetCommandTest Test;
		const FScopedLogCapture Capture;
		WriteContentPicture(Test, "Paint.png", Red);
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Paint.png");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {Request});
		const WTexture* const Before = RunFrame(Thumbnails, Test.Editor, {Request}).front().Texture;
		REQUIRE(Before != nullptr);
		const TWeakObjectPtr<const WTexture> Shown(Before);

		WriteBrokenPicture(Test, "Paint.png");
		FUiThumbnails::FRequest Broken = MakeRequest(Test, "Paint.png");
		Broken.FileStamp.WriteTime = Request.FileStamp.WriteTime + std::chrono::seconds(1);
		CHECK(RunFrame(Thumbnails, Test.Editor, {Broken}).front().Texture == Before);
		const FUiThumbnails::FFound Failed = RunFrame(Thumbnails, Test.Editor, {Broken}).front();

		CHECK(Failed.Texture == nullptr);
		CHECK_FALSE(Failed.Error.empty());
		CHECK_FALSE(Shown.IsValid());
		CHECK(CountPictureWarnings(Capture) == 1);
	}

	TEST_CASE("Beyond the number of pixels, pictures out of sight are given up, those asked for longest ago first")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "A.png", Red);
		WriteContentPicture(Test, "B.png", Green);
		WriteContentPicture(Test, "C.png", Blue);
		const FUiThumbnails::FRequest A = MakeRequest(Test, "A.png");
		const FUiThumbnails::FRequest B = MakeRequest(Test, "B.png");
		const FUiThumbnails::FRequest C = MakeRequest(Test, "C.png");
		// Room for two pictures of four by four pixels.
		FUiThumbnails Thumbnails(32);

		// Each is asked for in a frame of its own, after the one before it was made.
		RunFrame(Thumbnails, Test.Editor, {A});
		RunFrame(Thumbnails, Test.Editor, {B});
		RunFrame(Thumbnails, Test.Editor, {C});
		const std::vector<FUiThumbnails::FFound> Kept = RunFrame(Thumbnails, Test.Editor, {A, B, C});
		REQUIRE(Kept[0].Texture != nullptr);
		REQUIRE(Kept[1].Texture != nullptr);
		REQUIRE(Kept[2].Texture != nullptr);
		const TWeakObjectPtr<const WTexture> First(Kept[0].Texture);
		const TWeakObjectPtr<const WTexture> Second(Kept[1].Texture);
		const TWeakObjectPtr<const WTexture> Third(Kept[2].Texture);

		// While all three are in sight, all three are kept, though they are more than the number.
		RunFrame(Thumbnails, Test.Editor, {A, B, C});
		CHECK(First.IsValid());
		CHECK(Second.IsValid());
		CHECK(Third.IsValid());

		// Out of sight, the one asked for longest ago goes first: B and C were asked for after A.
		RunFrame(Thumbnails, Test.Editor, {B, C});
		RunFrame(Thumbnails, Test.Editor, {});
		CHECK_FALSE(First.IsValid());
		CHECK(Second.IsValid());
		CHECK(Third.IsValid());

		// Asked for again, A is made anew, and B, asked for after C, stays with it, though it comes first by its path.
		RunFrame(Thumbnails, Test.Editor, {B});
		RunFrame(Thumbnails, Test.Editor, {A});
		CHECK(RunFrame(Thumbnails, Test.Editor, {A}).front().Texture != nullptr);
		RunFrame(Thumbnails, Test.Editor, {});
		CHECK(Second.IsValid());
		CHECK_FALSE(Third.IsValid());
	}

	TEST_CASE("Every picture is given up for the content of another project")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Red.png", Red);
		const FUiThumbnails::FRequest Request = MakeRequest(Test, "Red.png");
		FUiThumbnails Thumbnails;
		RunFrame(Thumbnails, Test.Editor, {Request});
		const TWeakObjectPtr<const WTexture> Shown(RunFrame(Thumbnails, Test.Editor, {Request})[0].Texture);
		REQUIRE(Shown.IsValid());

		const FScopedTempDirectory Other;
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Directory", FFileHelper::PathToUtf8(Other.GetPath() / "Other"));
		Arguments.SetMember("Name", "Other");
		REQUIRE(Test.Editor.ExecuteCommand("Project.New", Arguments).HasSucceeded());
		Thumbnails.BeginFrame(Test.Editor);

		CHECK_FALSE(Shown.IsValid());
		CHECK_FALSE(Thumbnails.GetProgress().has_value());
		const FUiThumbnails::FFound Found = Thumbnails.Find(Test.Editor, Request);
		CHECK(Found.Texture == nullptr);
		CHECK(Found.Error.empty());
	}

	TEST_CASE("The pictures leave nothing behind when they go")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "A.png", Red);
		WriteContentPicture(Test, "B.png", Green);
		// What the new project left behind is collected first.
		CollectGarbage();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();
		{
			FUiThumbnails Thumbnails;
			const std::vector<FUiThumbnails::FRequest> Requests = {
				MakeRequest(Test, "A.png"), MakeRequest(Test, "B.png")};
			for (int32 Frame = 0; Frame < 3; ++Frame)
			{
				RunFrame(Thumbnails, Test.Editor, Requests);
			}
			CHECK(FGarbageCollector::GetObjectCount() == ObjectCount + 2);
		}

		CollectGarbage();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
	}

	TEST_CASE("A size of no pixels or of more than the largest picture is a mistake of the code")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Red.png", Red);
		FUiThumbnails::FRequest Request = MakeRequest(Test, "Red.png");
		FUiThumbnails Thumbnails;
		Thumbnails.BeginFrame(Test.Editor);
		const FScopedLogCapture Capture;

		Request.Size = 0;
		CHECK_THROWS_AS(Thumbnails.Find(Test.Editor, Request), FFatalErrorException);
		Request.Size = FAssetPictures::MaxSize + 1;
		CHECK_THROWS_AS(Thumbnails.Find(Test.Editor, Request), FFatalErrorException);
		Request.Size = FAssetPictures::MaxSize;
		CHECK_NOTHROW(Thumbnails.Find(Test.Editor, Request));
	}

	TEST_CASE("A number of pixels below one is a mistake of the code")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FUiThumbnails(0), FFatalErrorException);
		CHECK_NOTHROW(FUiThumbnails(1));
	}
}
