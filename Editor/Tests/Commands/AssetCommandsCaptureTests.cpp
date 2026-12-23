#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "EditorGraphics.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Math/Srgb.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Rendering/HdrImage.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/SceneViewMode.h"
#include "Rendering/TestGltfFiles.h"
#include "Rendering/TestRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorGraphics.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Asset.Capture, through FEditor::ExecuteCommand. Pictures and environments are made on the processor, so their
// pixels are checked exactly; what is drawn on the stage depends on the graphics card, so those pictures are checked
// by their colours and by where the stage's sky is.

namespace
{
	/** The size of the pictures of the stage that the tests take: small, and large enough to tell things apart. */
	constexpr int32 StagePictureSize = 64;

	/** Returns the picture that a command returned, which the test expects it to have. */
	FImage ReadReturnedPicture(const FCommandResult& Result)
	{
		REQUIRE_FALSE(Result.GetPicture().empty());
		FImage Picture;
		std::string Error;
		const bool bIsRead = FImageFile::LoadFromMemory(Result.GetPicture(), Picture, Error);
		INFO("Error: ", Error);
		REQUIRE(bIsRead);
		return Picture;
	}

	/** Gives Asset.Capture with arguments written as JSON text, which the test expects to succeed. */
	FCommandResult CaptureOrFail(FAssetCommandTest& Test, std::string_view ArgumentText)
	{
		FCommandResult Result = Test.Execute("Asset.Capture", ArgumentText);
		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result;
	}

	/** Takes the picture of an asset at a size, which the test expects to be taken. */
	FImage CapturePicture(FAssetCommandTest& Test, std::string_view AssetPath, int32 Size = StagePictureSize)
	{
		return ReadReturnedPicture(
			CaptureOrFail(Test, std::format(R"({{"Asset": "{}", "Size": {}}})", AssetPath, Size)));
	}

	/** Writes a picture into the project's content, as another program would. */
	void WriteContentPicture(const FAssetCommandTest& Test, const std::string& File, const FImage& Image)
	{
		std::string Error;
		REQUIRE(FImageFile::SavePng(Image, Test.GetContentDirectory() / FFileHelper::PathFromUtf8(File), Error));
	}

	/** Writes an environment into the project's content, as another program would. */
	void WriteContentEnvironment(const FAssetCommandTest& Test, const std::string& File, const FHdrImage& Image)
	{
		std::string Error;
		REQUIRE(FImageFile::SaveHdr(Image, Test.GetContentDirectory() / FFileHelper::PathFromUtf8(File), Error));
	}

	/** Writes the test square into the project's content, as a model of its own, with what the test changes of it. */
	void WriteContentSquare(const FAssetCommandTest& Test, const std::string& File, const FTestGltf& Gltf = FTestGltf())
	{
		WriteTestGltfFile(Test.GetContentDirectory() / FFileHelper::PathFromUtf8(File),
			Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}

	/** Makes a material in the project and gives it a base colour, as [R, G, B, A] in linear light. */
	void MakeMaterial(FAssetCommandTest& Test, const std::string& File, std::string_view BaseColor)
	{
		REQUIRE(Test.Execute("Asset.CreateMaterial", std::format(R"({{"Path": "{}"}})", File)).HasSucceeded());
		REQUIRE(Test.Execute("Asset.SetProperty",
						std::format(R"({{"Asset": "{}", "Property": "BaseColor", "Value": {}}})", File, BaseColor))
					.HasSucceeded());
	}

	/** Returns the byte that an amount of light from 0 to 1 comes out as on a display. */
	uint8 EncodeByte(float Light)
	{
		return static_cast<uint8>(std::lround(FSrgb::Encode(Light) * 255.0f));
	}

	/**
	 * Returns a picture of columns of black and white, one pixel wide, black first: shrunk to a quarter, every pixel of
	 * it covers as much black as white, which is half the light of white as colour and half its bytes as data.
	 */
	FImage MakeStripes(int32 Width, int32 Height)
	{
		FImage Stripes(Width, Height);
		for (int32 Y = 0; Y < Height; ++Y)
		{
			for (int32 X = 0; X < Width; ++X)
			{
				const uint8 Byte = X % 2 == 0 ? 0 : 255;
				Stripes.SetPixel(X, Y, FColor(Byte, Byte, Byte, 255));
			}
		}
		return Stripes;
	}

	/** Has the asset manager load an asset, as something that uses it would, which the test expects to work. */
	void LoadOrFail(std::string_view AssetPath)
	{
		std::string Error;
		INFO("Asset: ", std::string(AssetPath));
		REQUIRE(FAssetManager::Load(AssetPath, Error) != nullptr);
		REQUIRE(FAssetManager::FindLoaded(AssetPath) != nullptr);
	}

	/** Returns true if every pixel of a picture is within one of a colour. */
	bool IsAll(const FImage& Picture, FColor Color)
	{
		for (const FColor& Pixel : Picture.GetPixels())
		{
			if (!IsWithinOne(Pixel, Color))
			{
				return false;
			}
		}
		return true;
	}

	/** Returns how light a pixel is: the sum of its red, green and blue. */
	int32 GetLightness(const FColor& Pixel)
	{
		return Pixel.R + Pixel.G + Pixel.B;
	}

	/** Returns the pixel in the middle of a picture. */
	FColor GetMiddle(const FImage& Picture)
	{
		return Picture.GetPixel(Picture.GetWidth() / 2, Picture.GetHeight() / 2);
	}

	/**
	 * Returns true if the pixels along the edges of a picture of the stage are what another one shows there. The
	 * stage's sky does not depend on what is shown, so two pictures of the stage have the same sky where nothing
	 * covers it: what stays inside the edges of both leaves the edges the same.
	 */
	bool HasSameEdges(const FImage& Picture, const FImage& Reference)
	{
		REQUIRE(Picture.GetWidth() == Reference.GetWidth());
		REQUIRE(Picture.GetHeight() == Reference.GetHeight());
		const int32 Last = Picture.GetWidth() - 1;
		for (int32 Along = 0; Along <= Last; ++Along)
		{
			for (const auto& [X, Y] :
				{std::pair{Along, 0}, std::pair{Along, Last}, std::pair{0, Along}, std::pair{Last, Along}})
			{
				if (!IsWithinOne(Picture.GetPixel(X, Y), Reference.GetPixel(X, Y)))
				{
					return false;
				}
			}
		}
		return true;
	}

	/** An editor with a project, whose render device is open with validation, for pictures of the stage. */
	struct FStageCaptureTest : FAssetCommandTest
	{
		FStageCaptureTest()
		{
			OpenValidatedGraphics(Editor);
		}

		FScopedLogCapture LogCapture;
	};
}

TEST_SUITE("Asset commands capture")
{
	TEST_CASE("A picture that fits is returned as it is stored, without loading it and without the graphics card")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Wood.png") == nullptr);

		const FCommandResult Result = CaptureOrFail(Test, R"({"Asset": "Wood.png", "Size": 16})");

		CHECK(WriteTestJson(Result.GetValue()) == R"({"Asset":"Wood.png","Width":2,"Height":2})");
		const FImage Picture = ReadReturnedPicture(Result);
		CHECK(Picture.GetPixels() == std::vector<FColor>(4, FColor(255, 0, 0, 255)));
		CHECK(FAssetManager::FindLoaded("Wood.png") == nullptr);
		CHECK_FALSE(Test.Editor.GetGraphics().IsOpen());
	}

	TEST_CASE("A key of a picture whose other key is loaded is shown as loading it would make it, of the pixels read")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Bumps.png", FImage(2, 2, FColor(255, 0, 0, 255)));
		// The picture is used as data, as a normal texture is, and another program then paints it blue.
		LoadOrFail("Bumps.png#Linear");
		WriteContentPicture(Test, "Bumps.png", FImage(2, 2, FColor(0, 0, 255, 255)));

		CHECK(IsAll(CapturePicture(Test, "Bumps.png", 2), FColor(255, 0, 0, 255)));
		CHECK(FAssetManager::FindLoaded("Bumps.png") == nullptr);
		// Loaded, the colour texture is of those pixels, and so is its picture.
		LoadOrFail("Bumps.png");
		CHECK(IsAll(CapturePicture(Test, "Bumps.png", 2), FColor(255, 0, 0, 255)));
	}

	TEST_CASE("A picture whose package holds no texture, as after a key failed to load, is read from its file")
	{
		FAssetCommandTest Test;
		std::string Error;
		SUBCASE("A key that a picture does not have")
		{
			WriteContentPicture(Test, "Wood.png", FImage(2, 2, FColor(255, 0, 0, 255)));
			CHECK(FAssetManager::Load("Wood.png#Other", Error) == nullptr);
			const WAssetPackage* const Package = FAssetManager::FindLoadedPackage("Wood.png");
			REQUIRE(Package != nullptr);
			REQUIRE(Package->GetAssets().empty());

			CHECK(IsAll(CapturePicture(Test, "Wood.png", 2), FColor(255, 0, 0, 255)));
			CHECK(FAssetManager::FindLoaded("Wood.png") == nullptr);
		}
		SUBCASE("A file that is no picture")
		{
			REQUIRE(FFileHelper::SaveStringToFile("not a picture", Test.GetContentDirectory() / "Broken.png", Error));
			CHECK(FAssetManager::Load("Broken.png#Linear", Error) == nullptr);
			const WAssetPackage* const Package = FAssetManager::FindLoadedPackage("Broken.png");
			REQUIRE(Package != nullptr);
			REQUIRE(Package->GetAssets().empty());

			const FCommandResult Result = Test.Execute("Asset.Capture", R"({"Asset": "Broken.png", "Size": 2})");
			CHECK_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError().starts_with("The asset could not be loaded: "));
		}
	}

	TEST_CASE("A larger picture is made smaller to fit, its colours averaged as light, and a data texture's as stored")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Stripes.png", MakeStripes(64, 32));
		SUBCASE("Read from its file, which is not loaded")
		{
		}
		SUBCASE("Loaded, as when something uses it")
		{
			LoadOrFail("Stripes.png");
			LoadOrFail("Stripes.png#Linear");
		}

		const FImage Colour = CapturePicture(Test, "Stripes.png", 16);
		const FImage Data = CapturePicture(Test, "Stripes.png#Linear", 16);

		REQUIRE(Colour.GetWidth() == 16);
		REQUIRE(Colour.GetHeight() == 8);
		const uint8 HalfLight = EncodeByte(0.5f);
		CHECK(Colour.GetPixels() == std::vector<FColor>(16 * 8, FColor(HalfLight, HalfLight, HalfLight, 255)));
		REQUIRE(Data.GetWidth() == 16);
		REQUIRE(Data.GetHeight() == 8);
		CHECK(Data.GetPixels() == std::vector<FColor>(16 * 8, FColor(128, 128, 128, 255)));
	}

	TEST_CASE("A texture of a model is drawn from its pixels, as colour and as data")
	{
		FAssetCommandTest Test;
		// The model shows its one picture as its colour and as its normal map, which makes it a texture of each kind.
		std::string Error;
		const std::filesystem::path Kit = Test.GetSourceDirectory() / "Kit";
		std::filesystem::create_directories(Kit / "Textures");
		REQUIRE(FImageFile::SavePng(MakeStripes(64, 32), Kit / "Textures" / "Stripes.png", Error));
		FTestGltf Gltf;
		Gltf.More = R"("images": [{"uri": "Textures/Stripes.png"}], "textures": [{"source": 0}], )";
		Gltf.Materials =
			R"([{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "normalTexture": {"index": 0}}])";
		WriteTestGltfFile(Kit / "Striped.gltf", Gltf.BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
		REQUIRE(Test.Import(Kit / "Striped.gltf").HasSucceeded());
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Striped.gltf#Textures/0/Srgb") == nullptr);

		const FImage Colour = CapturePicture(Test, "Striped.gltf#Textures/0/Srgb", 16);
		const FImage Data = CapturePicture(Test, "Striped.gltf#Textures/0/Linear", 16);

		const uint8 HalfLight = EncodeByte(0.5f);
		CHECK(Colour.GetWidth() == 16);
		CHECK(Colour.GetPixels() == std::vector<FColor>(16 * 8, FColor(HalfLight, HalfLight, HalfLight, 255)));
		CHECK(Data.GetWidth() == 16);
		CHECK(Data.GetPixels() == std::vector<FColor>(16 * 8, FColor(128, 128, 128, 255)));
		CHECK_FALSE(Test.Editor.GetGraphics().IsOpen());
	}

	TEST_CASE("A picture is shrunk to fill the size it is given, which need be no half of its own")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Grass.png", FImage(100, 50, FColor(10, 200, 30, 255)));

		const FImage Picture = CapturePicture(Test, "Grass.png", 64);

		CHECK(Picture.GetWidth() == 64);
		CHECK(Picture.GetHeight() == 32);
		CHECK(IsAll(Picture, FColor(10, 200, 30, 255)));
	}

	TEST_CASE("A tall picture keeps its proportions, and a data texture that fits is returned as it is stored")
	{
		FAssetCommandTest Test;
		WriteContentPicture(Test, "Tall.png", FImage(8, 64, FColor(10, 20, 30, 40)));

		const FImage Shrunk = CapturePicture(Test, "Tall.png", 16);
		const FImage Stored = CapturePicture(Test, "Tall.png#Linear", 64);

		CHECK(Shrunk.GetWidth() == 2);
		CHECK(Shrunk.GetHeight() == 16);
		CHECK(Stored.GetPixels() == std::vector<FColor>(8 * 64, FColor(10, 20, 30, 40)));
	}

	TEST_CASE("An environment is averaged as light and shows as much of it as a display does, and is never enlarged")
	{
		FAssetCommandTest Test;
		// Half as bright as white in the first thirty columns, and four times as bright after them, so that the eighth
		// pixel of the picture, over the columns 28 to 31, covers both.
		FHdrImage Sky(64, 32);
		// Columns of no light and of the light of white.
		FHdrImage Lines(64, 32);
		for (int32 Y = 0; Y < Sky.GetHeight(); ++Y)
		{
			for (int32 X = 0; X < Sky.GetWidth(); ++X)
			{
				const float Light = X < 30 ? 0.5f : 4.0f;
				Sky.SetPixel(X, Y, FLinearColor(Light, Light, Light));
				const float LineLight = X % 2 == 0 ? 0.0f : 1.0f;
				Lines.SetPixel(X, Y, FLinearColor(LineLight, LineLight, LineLight));
			}
		}
		WriteContentEnvironment(Test, "Sky.hdr", Sky);
		WriteContentEnvironment(Test, "Lines.hdr", Lines);
		WriteContentEnvironment(Test, "Small.hdr", FHdrImage(4, 2, FLinearColor(0.5f, 0.5f, 0.5f)));
		bool bIsLoaded = false;
		SUBCASE("Read from their files, which are not loaded")
		{
		}
		SUBCASE("Loaded, as when something uses them")
		{
			LoadOrFail("Sky.hdr");
			LoadOrFail("Lines.hdr");
			LoadOrFail("Small.hdr");
			bIsLoaded = true;
		}

		const FImage Picture = CapturePicture(Test, "Sky.hdr", 16);
		const FImage Averaged = CapturePicture(Test, "Lines.hdr", 16);
		const FImage Small = CapturePicture(Test, "Small.hdr", 16);

		REQUIRE(Picture.GetWidth() == 16);
		REQUIRE(Picture.GetHeight() == 8);
		const FColor HalfLight(EncodeByte(0.5f), EncodeByte(0.5f), EncodeByte(0.5f), 255);
		const FColor White(255, 255, 255, 255);
		for (int32 Y = 0; Y < Picture.GetHeight(); ++Y)
		{
			CAPTURE(Y);
			CHECK(Picture.GetPixel(0, Y) == HalfLight);
			CHECK(Picture.GetPixel(6, Y) == HalfLight);
			// A little of a light brighter than white makes the pixel white.
			CHECK(Picture.GetPixel(7, Y) == White);
			CHECK(Picture.GetPixel(15, Y) == White);
		}
		CHECK(Averaged.GetPixels() == std::vector<FColor>(16 * 8, HalfLight));
		CHECK(Small.GetPixels() == std::vector<FColor>(4 * 2, HalfLight));
		CHECK((FAssetManager::FindLoaded("Sky.hdr") != nullptr) == bIsLoaded);
		CHECK((FAssetManager::FindLoaded("Small.hdr") != nullptr) == bIsLoaded);
	}

	TEST_CASE("A sound is shown as its waveform: in each column a line from the lowest to the highest of its samples")
	{
		FAssetCommandTest Test;
		// Two frames for each of the eight columns of a picture of 8 by 4 pixels, of two channels, left and right in
		// turn. Each row of the picture is a quarter of the way from 1 to -1: 32767 is in the top row, 16384 and 8192
		// in the second, 0 at the top of the third, and -16384 and -32768 in the bottom row.
		const std::vector<int16> Samples = {0,
			0,
			0,
			0, // Silence: the third row alone.
			32767,
			0,
			0,
			-32768, // From the highest to the lowest.
			16384,
			16384,
			16384,
			16384, // The second row alone.
			0,
			-16384,
			0,
			-16384, // Of the right channel only, below the middle.
			8192,
			8192,
			8192,
			8192, // The second row too.
			-16384,
			0,
			16384,
			0, // Of the left channel only, from the second row to the bottom.
			32767,
			32767,
			32767,
			32767, // The top row alone.
			-32768,
			-32768,
			-32768,
			-32768}; // The bottom row alone.
		const std::vector<std::vector<int32>> Rows = {{2}, {0, 1, 2, 3}, {1}, {2, 3}, {1}, {1, 2, 3}, {0}, {3}};
		REQUIRE(Test.Import(Test.WriteSound("Steps.wav", 2, 48000, Samples)).HasSucceeded());
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded("Steps.wav") == nullptr);

		const FCommandResult Result = CaptureOrFail(Test, R"({"Asset": "Steps.wav", "Size": 8})");

		CHECK(WriteTestJson(Result.GetValue()) == R"({"Asset":"Steps.wav","Width":8,"Height":4})");
		const FImage Picture = ReadReturnedPicture(Result);
		REQUIRE(Picture.GetWidth() == 8);
		REQUIRE(Picture.GetHeight() == 4);
		const FColor Ground = Picture.GetPixel(0, 0);
		const FColor Line = Picture.GetPixel(0, 2);
		CHECK(GetLightness(Line) > GetLightness(Ground) + 300);
		for (int32 X = 0; X < Picture.GetWidth(); ++X)
		{
			for (int32 Y = 0; Y < Picture.GetHeight(); ++Y)
			{
				CAPTURE(X);
				CAPTURE(Y);
				const std::vector<int32>& Column = Rows[static_cast<std::size_t>(X)];
				const bool bIsOnLine = std::ranges::find(Column, Y) != Column.end();
				CHECK(Picture.GetPixel(X, Y) == (bIsOnLine ? Line : Ground));
			}
		}
		// The sound was loaded for its picture and is let go of again, and no graphics card was needed.
		CHECK_FALSE(Test.Editor.GetGraphics().IsOpen());
		RunRequestedCollection();
		CHECK(FAssetManager::FindLoaded("Steps.wav") == nullptr);
	}

	TEST_CASE("A sound of fewer frames than its picture has columns is drawn whole, and silence across the middle")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WriteSound("Two.wav", 1, 8000, {32767, -32768})).HasSucceeded());
		REQUIRE(Test.Import(Test.WriteSound("Silence.wav", 1, 8000, std::vector<int16>(1000, 0))).HasSucceeded());

		const FImage Two = CapturePicture(Test, "Two.wav", 8);
		const FImage EvenSilence = CapturePicture(Test, "Silence.wav", 8);
		const FImage OddSilence = CapturePicture(Test, "Silence.wav", 7);
		const FImage Smallest = CapturePicture(Test, "Silence.wav", 1);

		// The first frame is the left half of the picture, in the top row, and the second the right half, at the
		// bottom.
		REQUIRE(Two.GetWidth() == 8);
		REQUIRE(Two.GetHeight() == 4);
		const FColor Line = Two.GetPixel(0, 0);
		const FColor Ground = Two.GetPixel(0, 1);
		CHECK(Line != Ground);
		for (int32 X = 0; X < 8; ++X)
		{
			CAPTURE(X);
			const int32 Row = X < 4 ? 0 : 3;
			for (int32 Y = 0; Y < 4; ++Y)
			{
				CAPTURE(Y);
				CHECK(Two.GetPixel(X, Y) == (Y == Row ? Line : Ground));
			}
		}
		// Silence is one row: the middle one of an odd number, and the one below the middle of an even number.
		REQUIRE(EvenSilence.GetHeight() == 4);
		REQUIRE(OddSilence.GetWidth() == 7);
		REQUIRE(OddSilence.GetHeight() == 3);
		for (const auto& [Picture, MiddleRow] : {std::pair{&EvenSilence, 2}, std::pair{&OddSilence, 1}})
		{
			for (int32 Y = 0; Y < Picture->GetHeight(); ++Y)
			{
				CAPTURE(Y);
				for (int32 X = 0; X < Picture->GetWidth(); ++X)
				{
					CHECK(Picture->GetPixel(X, Y) == (Y == MiddleRow ? Line : Ground));
				}
			}
		}
		REQUIRE(Smallest.GetWidth() == 1);
		REQUIRE(Smallest.GetHeight() == 1);
		CHECK(Smallest.GetPixel(0, 0) == Line);
	}

	TEST_CASE("A material is shown on a ball in front of the stage's sky, also with changes that are not saved")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");

		const FImage Red = CapturePicture(Test, "Paint.wwmaterial");
		REQUIRE(Test.Execute("Asset.SetProperty",
						R"({"Asset": "Paint.wwmaterial", "Property": "BaseColor", "Value": [0, 1, 0, 1]})")
					.HasSucceeded());
		const FImage Green = CapturePicture(Test, "Paint.wwmaterial");

		const FColor RedMiddle = GetMiddle(Red);
		CHECK(RedMiddle.R > 2 * RedMiddle.G);
		CHECK(RedMiddle.R > 2 * RedMiddle.B);
		// The ball fills the picture but for a margin: it is there a little way in from the middle of each edge.
		const int32 Middle = StagePictureSize / 2;
		const int32 Near = StagePictureSize / 8;
		for (const auto& [X, Y] : {std::pair{Middle, Near},
				 std::pair{Middle, StagePictureSize - 1 - Near},
				 std::pair{Near, Middle},
				 std::pair{StagePictureSize - 1 - Near, Middle}})
		{
			CAPTURE(X);
			CAPTURE(Y);
			const FColor OnBall = Red.GetPixel(X, Y);
			CHECK(OnBall.R > 2 * OnBall.G);
			CHECK(OnBall.R > 2 * OnBall.B);
		}
		const FColor GreenMiddle = GetMiddle(Green);
		CHECK(GreenMiddle.G > 2 * GreenMiddle.R);
		CHECK(GreenMiddle.G > 2 * GreenMiddle.B);
		// The sky is behind the ball: grey, the same on the left as on the right, and lighter above than below.
		const int32 Last = StagePictureSize - 1;
		const FColor TopLeft = Red.GetPixel(0, 0);
		CHECK(TopLeft.R == TopLeft.G);
		CHECK(TopLeft.G == TopLeft.B);
		CHECK(IsWithinOne(Red.GetPixel(Last, 0), TopLeft));
		CHECK(IsWithinOne(Red.GetPixel(Last, Last), Red.GetPixel(0, Last)));
		CHECK(GetLightness(TopLeft) > GetLightness(Red.GetPixel(0, Last)));
		CHECK(HasSameEdges(Green, Red));
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A smooth metal mirrors the stage's sky")
	{
		FStageCaptureTest Test;
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Chrome.wwmaterial"})").HasSucceeded());
		REQUIRE(
			Test.Execute("Asset.SetProperty", R"({"Asset": "Chrome.wwmaterial", "Property": "Metallic", "Value": 1})")
				.HasSucceeded());
		REQUIRE(Test.Execute(
						"Asset.SetProperty", R"({"Asset": "Chrome.wwmaterial", "Property": "Roughness", "Value": 0.1})")
					.HasSucceeded());

		const FImage Picture = CapturePicture(Test, "Chrome.wwmaterial");

		// A metal has no colour of its own to show: where it is not black, it is the sky that it mirrors.
		CHECK(GetLightness(GetMiddle(Picture)) > 60);
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A mesh is shown in grey, and the shapes of the engine are shown without a project")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture LogCapture;
		FEditor Editor;
		OpenValidatedGraphics(Editor);

		const FCommandResult Result =
			Editor.ExecuteCommand("Asset.Capture", ParseTestJson(R"({"Asset": "Engine/Shapes#Cube", "Size": 64})"));

		REQUIRE(Result.HasSucceeded());
		const FImage Picture = ReadReturnedPicture(Result);
		const FColor Middle = GetMiddle(Picture);
		CHECK(std::abs(Middle.R - Middle.G) <= 1);
		CHECK(std::abs(Middle.G - Middle.B) <= 1);
		CHECK_FALSE(IsWithinOne(Middle, Picture.GetPixel(0, 0)));
		CHECK(CountLoggedErrors(LogCapture) == 0);
	}

	TEST_CASE("The grey of a mesh is darker than a white material on the same ball")
	{
		FStageCaptureTest Test;
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "White.wwmaterial"})").HasSucceeded());

		const FImage Grey = CapturePicture(Test, "Engine/Shapes#Sphere");
		const FImage White = CapturePicture(Test, "White.wwmaterial");

		CHECK(GetLightness(GetMiddle(White)) > GetLightness(GetMiddle(Grey)) + 30);
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A whole model, and one of its meshes, are shown")
	{
		FStageCaptureTest Test;
		REQUIRE(Test.Import(Test.WriteSquare("Square.gltf")).HasSucceeded());
		const FImage Sky = CapturePicture(Test, "Engine/Shapes#Sphere");

		const FImage Model = CapturePicture(Test, "Square.gltf");
		const FImage Mesh = CapturePicture(Test, "Square.gltf#Meshes/0/Primitives/0");

		CHECK(GetLightness(GetMiddle(Model)) > GetLightness(Sky.GetPixel(0, StagePictureSize / 2)) + 30);
		CHECK(GetLightness(GetMiddle(Mesh)) > GetLightness(Sky.GetPixel(0, StagePictureSize / 2)) + 30);
		CHECK(HasSameEdges(Model, Sky));
		CHECK(HasSameEdges(Mesh, Sky));
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A prefab is shown as a copy of its tree, which leaves the stage as it was")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Red.wwmaterial", "[1, 0, 0, 1]");
		MakeMaterial(Test, "Green.wwmaterial", "[0, 1, 0, 1]");
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Red.wwmaterial"})").HasSucceeded());
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Green.wwmaterial"})").HasSucceeded());
		for (const std::string_view Colour : {"Red", "Green"})
		{
			const std::filesystem::path Source = Test.WriteText(std::format("{}.wwprefab", Colour),
				std::format(R"({{"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
				{{"Id": 1, "Properties": {{"Name": "Crate"}}, "Components": [{{"Id": 2, "Class": "WStaticMeshComponent",
				"Properties": {{"Mesh": "Engine/Shapes#Cube", "Material": "{}.wwmaterial"}}}}]}}]}})",
					Colour));
			REQUIRE(Test.Import(Source, "Prefabs").HasSucceeded());
		}
		const FImage Sky = CapturePicture(Test, "Engine/Shapes#Sphere");
		RunRequestedCollection();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		const FImage Red = CapturePicture(Test, "Prefabs/Red.wwprefab");
		RunRequestedCollection();
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		const FImage Green = CapturePicture(Test, "Prefabs/Green.wwprefab");
		RunRequestedCollection();

		// The cube of each fills the middle, in front of the stage's sky.
		const FColor RedMiddle = GetMiddle(Red);
		CHECK(RedMiddle.R > 2 * RedMiddle.G);
		CHECK(RedMiddle.R > 2 * RedMiddle.B);
		CHECK(HasSameEdges(Red, Sky));
		CHECK(HasSameEdges(Green, Sky));
		// The copy of the first is gone before the second is drawn: nothing of the second is red.
		for (const FColor& Pixel : Green.GetPixels())
		{
			CHECK_FALSE(Pixel.R > 2 * Pixel.G);
		}
		// What showed each is taken away by the collection that the picture asks for, and the stage holds what it held.
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A prefab is shown upright, what is above in it above in its picture")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Red.wwmaterial", "[1, 0, 0, 1]");
		MakeMaterial(Test, "Green.wwmaterial", "[0, 1, 0, 1]");
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Red.wwmaterial"})").HasSucceeded());
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Green.wwmaterial"})").HasSucceeded());
		// A red cube a metre above the root and a green one a metre below it.
		const std::filesystem::path Source =
			Test.WriteText("Tower.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Tower"}, "Components": []},
			{"Id": 2, "Parent": 1, "Properties": {"Name": "Top", "RelativeTransform": {"Location": [0.0, 1.0, 0.0],
				"Rotation": [1.0, 0.0, 0.0, 0.0], "Scale": [1.0, 1.0, 1.0]}}, "Components": [{"Id": 3,
				"Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube", "Material": "Red.wwmaterial"}}]},
			{"Id": 4, "Parent": 1, "Properties": {"Name": "Bottom", "RelativeTransform": {"Location": [0.0, -1.0, 0.0],
				"Rotation": [1.0, 0.0, 0.0, 0.0], "Scale": [1.0, 1.0, 1.0]}}, "Components": [{"Id": 5,
				"Class": "WStaticMeshComponent",
				"Properties": {"Mesh": "Engine/Shapes#Cube", "Material": "Green.wwmaterial"}}]}]})");
		REQUIRE(Test.Import(Source, "Prefabs").HasSucceeded());

		const FImage Picture = CapturePicture(Test, "Prefabs/Tower.wwprefab");

		// Red is seen in the upper half of the picture only, and green in the lower half only.
		int32 RedAbove = 0;
		int32 RedBelow = 0;
		int32 GreenAbove = 0;
		int32 GreenBelow = 0;
		for (int32 Y = 0; Y < Picture.GetHeight(); ++Y)
		{
			for (int32 X = 0; X < Picture.GetWidth(); ++X)
			{
				const FColor Pixel = Picture.GetPixel(X, Y);
				const bool bIsAbove = Y < Picture.GetHeight() / 2;
				if (Pixel.R > 2 * Pixel.G && Pixel.R > 2 * Pixel.B)
				{
					++(bIsAbove ? RedAbove : RedBelow);
				}
				if (Pixel.G > 2 * Pixel.R && Pixel.G > 2 * Pixel.B)
				{
					++(bIsAbove ? GreenAbove : GreenBelow);
				}
			}
		}
		CHECK(RedAbove > 0);
		CHECK(GreenBelow > 0);
		CHECK(RedBelow == 0);
		CHECK(GreenAbove == 0);
		RunRequestedCollection();
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("The picture of a prefab logs what its copy warns of once")
	{
		FStageCaptureTest Test;
		const std::filesystem::path Source =
			Test.WriteText("Odd.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Odd"}, "Components": [
				{"Id": 2, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}},
				{"Id": 3, "Class": "WNoSuchComponent", "Properties": {"Speed": 2.5}}]}]})");
		REQUIRE(Test.Import(Source, "Prefabs").HasSucceeded());
		const std::size_t MessagesBefore = Test.LogCapture.GetMessages().size();

		const FImage Picture = CapturePicture(Test, "Prefabs/Odd.wwprefab");

		CHECK(Picture.GetWidth() == StagePictureSize);
		std::vector<std::string> Spawned;
		const std::vector<FLogMessage> Messages = Test.LogCapture.GetMessages();
		for (std::size_t Index = MessagesBefore; Index < Messages.size(); ++Index)
		{
			if (Messages[Index].Text.starts_with("Spawning prefab: "))
			{
				Spawned.push_back(Messages[Index].Text);
			}
		}
		// The copy is made in the stage, whose identifiers go on from what the stage held before it.
		CHECK(Spawned ==
			std::vector<std::string>{
				"Spawning prefab: component 7 of entity 5: the class WNoSuchComponent may be "
				"a class of the scripts, which are not loaded; its data is kept and will be saved again unchanged"});
		RunRequestedCollection();
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A prefab that shows nothing is refused as the stage refuses what has no triangles")
	{
		FStageCaptureTest Test;
		const std::filesystem::path Source =
			Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		REQUIRE(Test.Import(Source).HasSucceeded());

		const FCommandResult Result = Test.Execute("Asset.Capture", R"({"Asset": "Lamp.wwprefab"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == "\"Lamp.wwprefab\" shows nothing: it has no triangles.");
		CHECK(Result.GetPicture().empty());
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("A prefab that shows nothing is taken off the stage by the collection that its picture asks for")
	{
		FStageCaptureTest Test;
		const std::filesystem::path Source =
			Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		REQUIRE(Test.Import(Source).HasSucceeded());
		// In use already, so that the picture loads nothing, and only what is on the stage is a reason to collect.
		LoadOrFail("Lamp.wwprefab");
		WAsset* const Lamp = FAssetManager::FindLoaded("Lamp.wwprefab");
		Lamp->AddToRoot();
		// The first picture makes the stage, with its sun and its sky.
		CapturePicture(Test, "Engine/Shapes#Sphere");
		RunRequestedCollection();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		const FCommandResult Result = Test.Execute("Asset.Capture", R"({"Asset": "Lamp.wwprefab"})");
		CHECK(Result.GetError() == "\"Lamp.wwprefab\" shows nothing: it has no triangles.");
		CHECK(FGarbageCollector::GetObjectCount() > ObjectCount);
		RunRequestedCollection();

		// A lamp left there would be an entity and its light more, and light everything that is pictured after it.
		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
		Lamp->RemoveFromRoot();
	}

	TEST_CASE("A model far from the origin, and a model of a centimetre, are shown whole")
	{
		FStageCaptureTest Test;
		FTestGltf Far;
		Far.Nodes = R"([{"name": "Square", "mesh": 0, "translation": [1000000, 0, -1000000]}])";
		WriteContentSquare(Test, "Far.gltf", Far);
		FTestGltf Tiny;
		Tiny.Nodes = R"([{"name": "Square", "mesh": 0, "scale": [0.01, 0.01, 0.01]}])";
		WriteContentSquare(Test, "Tiny.gltf", Tiny);
		const FImage Sky = CapturePicture(Test, "Engine/Shapes#Sphere");

		for (const char* const File : {"Far.gltf", "Tiny.gltf"})
		{
			CAPTURE(File);
			const FImage Picture = CapturePicture(Test, File);
			CHECK(GetLightness(GetMiddle(Picture)) > GetLightness(Sky.GetPixel(0, StagePictureSize / 2)) + 30);
			CHECK(HasSameEdges(Picture, Sky));
		}
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("The stage is seen from above and the side, and lit from above and the left without shadows")
	{
		FStageCaptureTest Test;

		// A cube as the viewport first sees a scene: its top, its front (+Z) on the left of the picture and its side
		// (+X) on the right. The sun shines from above and from the left: the top is the lightest, and the front is lit
		// where the side, which faces away from the sun, is not.
		const FImage Cube = CapturePicture(Test, "Engine/Shapes#Cube");
		const int32 Middle = StagePictureSize / 2;
		const int32 Quarter = StagePictureSize / 4;
		const int32 Top = GetLightness(Cube.GetPixel(Middle, Middle - Quarter));
		const int32 Front = GetLightness(Cube.GetPixel(Middle - Quarter, Middle + StagePictureSize / 8));
		const int32 Side = GetLightness(Cube.GetPixel(Middle + Quarter, Middle + StagePictureSize / 8));
		CHECK(Top > Front + 30);
		CHECK(Front > Side + 150);

		// A roof a metre and a half above the middle of a ground four metres wide, farther above it than ambient
		// occlusion reaches. Where the sun would throw the roof's shadow, which a picture drawn with the sun's shadows
		// on shows around the pixel (78, 70), the ground is as light as beside it on the same row.
		FTestGltf Gltf;
		Gltf.Scenes = R"([{"nodes": [0, 1]}])";
		Gltf.Nodes = R"([{"name": "Ground", "mesh": 0, "rotation": [-0.70710678, 0, 0, 0.70710678], "scale": [4, 4, 1]},
			{"name": "Roof", "mesh": 0, "translation": [0, 1.5, 0], "rotation": [-0.70710678, 0, 0, 0.70710678]}])";
		WriteContentSquare(Test, "Roofed.gltf", Gltf);
		const FImage Ground = CapturePicture(Test, "Roofed.gltf", 2 * StagePictureSize);
		const int32 WhereTheShadowWouldBe = GetLightness(Ground.GetPixel(78, 70));
		const int32 Beside = GetLightness(Ground.GetPixel(60, 70));
		CHECK(std::abs(WhereTheShadowWouldBe - Beside) <= 12);
		CHECK(WhereTheShadowWouldBe > GetLightness(Ground.GetPixel(0, 70)) + 150);
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("Asset.Capture draws a picture of 256 pixels unless it is given a size")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 1, 1, 1]");

		const FCommandResult Result = CaptureOrFail(Test, R"({"Asset": "Paint.wwmaterial"})");

		CHECK(WriteTestJson(Result.GetValue()) == R"({"Asset":"Paint.wwmaterial","Width":256,"Height":256})");
		const FImage Picture = ReadReturnedPicture(Result);
		CHECK(Picture.GetWidth() == 256);
		CHECK(Picture.GetHeight() == 256);
	}

	TEST_CASE("Asset.Capture with a Path writes the picture there and returns none")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Pictures" / "Wood.png";
		const int64 ContentRevision = Test.Editor.GetContentRevision();

		const FCommandResult Written = CaptureOrFail(Test,
			std::format(
				R"({{"Asset": "Wood.png", "Path": {}}})", WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(File)))));

		CHECK(Written.GetPicture().empty());
		CHECK(Test.Editor.GetContentRevision() != ContentRevision);
		CHECK(*Written.GetValue().FindMember("Path") == FJsonValue(FFileHelper::PathToUtf8(File)));
		FImage FromFile;
		std::string Error;
		REQUIRE(FImageFile::Load(File, FromFile, Error));
		CHECK(FromFile.GetPixels() == CapturePicture(Test, "Wood.png").GetPixels());
	}

	TEST_CASE(
		"Asset.Capture is no step, and leaves the scene, the camera, the view mode and the selection as they were")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Player"})").HasSucceeded());
		const int64 PlayerId = Test.Editor.GetScene().GetRootEntities().front()->GetId();
		Test.Editor.SetSelection({PlayerId});
		// Neither the camera nor the view mode of a new scene, which the stage is drawn with.
		REQUIRE(Test.Execute("Viewport.SetViewMode", R"({"Mode": "Unlit"})").HasSucceeded());
		REQUIRE(Test.Execute("Viewport.SetCamera", R"({"Location": [1, 2, 3], "LookAt": [0, 0, 0]})").HasSucceeded());
		const std::string SceneText = FSceneSerializer::SaveToText(Test.Editor.GetScene());
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		const int64 ContentRevision = Test.Editor.GetContentRevision();

		CapturePicture(Test, "Paint.wwmaterial");
		CapturePicture(Test, "Engine/Shapes#Cube");

		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == SceneText);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(Test.Editor.GetViewMode() == ESceneViewMode::Unlit);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{PlayerId});
		CHECK(Test.Editor.GetContentRevision() == ContentRevision);
	}

	TEST_CASE("The picture of an asset hides nothing, whatever the viewport hides of the scene being edited")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		const FImage Before = CapturePicture(Test, "Paint.wwmaterial");

		// The stage is a scene of its own, whose sun, sky and ball have the identifiers that any scene gives out
		// first: those of the first entities of the scene being edited, which the viewport is told to hide.
		std::vector<int64> Entities;
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Entities.push_back(Test.Editor.GetScene().CreateEntity("Thing")->GetId());
		}
		REQUIRE(Entities.front() == 1);
		Test.Editor.SetHiddenEntities(Entities);
		REQUIRE(Test.Editor.GetHiddenEntities() == Entities);
		// A picture of the viewport, which is drawn with the same renderer, leaves them out just before.
		REQUIRE(Test.Execute("Viewport.Capture", R"({"Width": 16, "Height": 16})").HasSucceeded());

		const FImage After = CapturePicture(Test, "Paint.wwmaterial");

		CHECK(After.GetPixels() == Before.GetPixels());
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("Asset.Capture works while a game plays, and leaves the game as it was")
	{
		FStageCaptureTest Test;
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		const FCommandResult Created = Test.Execute("Entity.Create", R"({"Name": "Mover"})");
		REQUIRE(Created.HasSucceeded());
		REQUIRE(Test.Execute("Component.Add",
						std::format(R"({{"Entity": {}, "Class": "WEditorTestMoverComponent"}})",
							Created.GetValue().FindMember("Id")->GetInteger()))
					.HasSucceeded());
		REQUIRE(Test.Execute("Play.Start").HasSucceeded());
		REQUIRE(Test.Execute("Play.Step", R"({"Frames": 2})").HasSucceeded());
		const std::string GameText = FSceneSerializer::SaveToText(Test.Editor.GetScene());

		CapturePicture(Test, "Paint.wwmaterial");

		CHECK(Test.Editor.IsPlaying());
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == GameText);
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 2);
		REQUIRE(Test.Execute("Play.Stop").HasSucceeded());
		CHECK(CountLoggedErrors(Test.LogCapture) == 0);
	}

	TEST_CASE("What is loaded only for a picture is let go of by the collection that the picture asks for")
	{
		FStageCaptureTest Test;
		REQUIRE(Test.Import(Test.WriteSquareWithExternalFiles("Square.gltf")).HasSucceeded());
		std::string_view AssetPath;
		SUBCASE("A mesh, shown on the stage")
		{
			AssetPath = "Square.gltf#Meshes/0/Primitives/0";
		}
		SUBCASE("A texture of a model, drawn from its pixels")
		{
			AssetPath = "Square.gltf#Textures/0/Srgb";
		}
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded(AssetPath) == nullptr);

		CapturePicture(Test, AssetPath);
		REQUIRE(FAssetManager::FindLoaded(AssetPath) != nullptr);
		// Ticks of no time start no collection of their own: only the one that was asked for runs, a part in each tick.
		constexpr int32 MaxTickCount = 1000;
		for (int32 Tick = 0; Tick < MaxTickCount && FAssetManager::FindLoaded(AssetPath) != nullptr; ++Tick)
		{
			FGarbageCollector::Tick(0.0);
		}

		CHECK(FAssetManager::FindLoaded(AssetPath) == nullptr);
	}

	TEST_CASE("A picture on the stage asks for a collection, which takes away what showed it, also of an asset kept")
	{
		FStageCaptureTest Test;
		// The editor keeps a material that it changed, so that the picture loads nothing of its own.
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		CapturePicture(Test, "Paint.wwmaterial");
		RunRequestedCollection();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		CapturePicture(Test, "Paint.wwmaterial");
		REQUIRE(FGarbageCollector::GetObjectCount() > ObjectCount);
		RunRequestedCollection();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
	}

	TEST_CASE("Asset.Capture refuses what has no picture, what it cannot read and sizes and paths out of range")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		std::string ArgumentText;
		std::string ExpectedError;
		SUBCASE("Not an asset path")
		{
			ArgumentText = R"({"Asset": "../Wood.png"})";
			ExpectedError = "The asset could not be loaded: ";
		}
		SUBCASE("A file that is not there")
		{
			ArgumentText = R"({"Asset": "Missing.png"})";
			ExpectedError = "The asset could not be loaded: ";
		}
		SUBCASE("A file of no kind that has assets")
		{
			WriteTestGltfFile(Test.GetContentDirectory() / "Notes.txt", "Not an asset");
			ArgumentText = R"({"Asset": "Notes.txt"})";
			ExpectedError = "The asset could not be loaded: ";
		}
		SUBCASE("A scene")
		{
			REQUIRE(Test.Execute("Scene.Save", R"({"Path": "Level.wwscene"})").HasSucceeded());
			ArgumentText = R"({"Asset": "Level.wwscene"})";
			ExpectedError =
				"\"Level.wwscene\" is a scene, which has no picture of its own: open it with Scene.Open and "
				"take one with Viewport.Capture.";
		}
		SUBCASE("A file of several assets that is no model")
		{
			ArgumentText = R"({"Asset": "Engine/Shapes"})";
			ExpectedError =
				"\"Engine/Shapes\" holds several assets, and a picture is of one of them, as \"Engine/Shapes#Cube\".";
		}
		SUBCASE("A model that cannot be read")
		{
			WriteTestGltfFile(Test.GetContentDirectory() / "Broken.gltf", "Not a model");
			ArgumentText = R"({"Asset": "Broken.gltf"})";
			ExpectedError = "The model was not shown: ";
		}
		SUBCASE("A model that shows nothing")
		{
			FTestGltf Empty;
			Empty.Nodes = R"([{"name": "Nothing"}])";
			WriteContentSquare(Test, "Empty.gltf", Empty);
			ArgumentText = R"({"Asset": "Empty.gltf"})";
			ExpectedError = "\"Empty.gltf\" shows nothing: it has no triangles.";
		}
		SUBCASE("A size of nothing")
		{
			ArgumentText = R"({"Asset": "Wood.png", "Size": 0})";
			ExpectedError = "Size must be from 1 to 1024 pixels, and 0 was given.";
		}
		SUBCASE("A size too large")
		{
			ArgumentText = R"({"Asset": "Wood.png", "Size": 1025})";
			ExpectedError = "Size must be from 1 to 1024 pixels, and 1025 was given.";
		}
		SUBCASE("A relative path")
		{
			ArgumentText = R"({"Asset": "Wood.png", "Path": "Wood.png"})";
			ExpectedError = "Path must be a whole path, such as C:/Pictures/Level1.png: a picture is no file of the "
							"project, and a relative path would be taken as one.";
		}
		SUBCASE("A path that is no PNG file")
		{
			ArgumentText = std::format(R"({{"Asset": "Wood.png", "Path": {}}})",
				WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(Test.Directory.GetPath() / "Wood.jpg"))));
			ExpectedError = "Path must name a PNG file, whose name ends in \".png\".";
		}
		CAPTURE(ArgumentText);
		const FScopedLogCapture LogCapture;

		const FCommandResult Result = Test.Execute("Asset.Capture", ArgumentText);

		REQUIRE_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with(ExpectedError));
		if (!ExpectedError.ends_with(": "))
		{
			CHECK(Result.GetError() == ExpectedError);
		}
		CHECK_FALSE(std::filesystem::exists(Test.Directory.GetPath() / "Wood.jpg"));
		CHECK_FALSE(Test.Editor.GetGraphics().IsOpen());
	}

	TEST_CASE("Without a project Asset.Capture refuses the assets of a project")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		const FCommandResult Result = Editor.ExecuteCommand("Asset.Capture", ParseTestJson(R"({"Asset": "Wood.png"})"));

		REQUIRE_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"No project is open, and assets belong to a project. Create one with Project.New or open one with "
			"Project.Open.");
	}

	TEST_CASE("Beside another render device a material is not drawn and says why, and a picture still is")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		MakeMaterial(Test, "Paint.wwmaterial", "[1, 0, 0, 1]");
		std::unique_ptr<FRenderDevice> Other = CreateValidatedDevice();

		const FCommandResult Refused = Test.Execute("Asset.Capture", R"({"Asset": "Paint.wwmaterial"})");
		const FCommandResult Picture = Test.Execute("Asset.Capture", R"({"Asset": "Wood.png"})");

		REQUIRE_FALSE(Refused.HasSucceeded());
		CHECK(Refused.GetError() ==
			"No picture could be drawn: a render device already exists, and only one can exist at a time.");
		CHECK(Picture.HasSucceeded());
		CHECK_FALSE(Test.Editor.GetGraphics().IsOpen());
	}
}
