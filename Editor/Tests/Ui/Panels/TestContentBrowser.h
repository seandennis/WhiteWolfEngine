#pragma once

#include "CoreMinimal.h"

#include "Audio/TestSoundFiles.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Math/Vector.h"
#include "Rendering/HdrImage.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/TestGltfFiles.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// What the tests of the Content Browser share: a project in a temporary directory, whose files a test writes as
// another program would, or has the editor write with its commands.

/** How many frames the mouse rests on a tile for its tooltip: half a second, longer than any delay of the library. */
inline constexpr int32 TileRestingFrameCount = 30;

/** The text of a material file that gives its material nothing of its own. */
inline constexpr std::string_view EmptyMaterialText =
	R"({"Format": "WhiteWolfMaterial", "Version": 1, "Properties": {}})";

/** Returns how many messages of a category have been logged that begin with a text. */
inline int32 CountMessagesBeginningWith(
	const FScopedLogCapture& Capture, std::string_view Category, std::string_view Beginning)
{
	int32 Count = 0;
	for (const FLogMessage& Message : Capture.GetMessages())
	{
		if (Message.Category == Category && Message.Text.starts_with(Beginning))
		{
			++Count;
		}
	}
	return Count;
}

/** Gives the editor a command with arguments written as JSON text, which the test expects to succeed. */
inline FJsonValue RunCommand(FEditorUiTest& Test, std::string_view Name, std::string_view ArgumentText = "{}")
{
	const FCommandResult Result = Test.Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
	INFO("Command ", std::string(Name), ": ", Result.GetError());
	REQUIRE(Result.HasSucceeded());
	return Result.GetValue();
}

/**
 * Returns the colour that the text of an item is written in, as the last frame drew it: that of its brightest pixel,
 * which a stroke of a letter covers whole, where the item is light text on a dark ground and nothing else.
 */
inline FColor ReadTextColor(const FEditorUiTest& Test, std::string_view ItemName)
{
	const FUiRectangle Rectangle = Test.RequireItem(ItemName);
	const FImage Picture = Test.ReadPicture();
	FColor Brightest(0, 0, 0, 255);
	for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
	{
		for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
		{
			const FColor Pixel = Picture.GetPixel(X, Y);
			if (Pixel.R + Pixel.G + Pixel.B > Brightest.R + Brightest.G + Brightest.B)
			{
				Brightest = Pixel;
			}
		}
	}
	return Brightest;
}

/** Has the browser show the shapes that the engine has built in as its tiles: "ContentBrowser/Tile/Engine/Shapes#Cube".
 */
inline void ShowShapes(FEditorUiTest& Test)
{
	Test.Click("ContentBrowser/Tree/Engine");
	Test.DoubleClick("ContentBrowser/Tile/Engine/Shapes");
}

/**
 * Returns a place inside a docked panel of the default layout, a way below its tab, where the panel shows nothing that
 * the few entities of a test would put there: somewhere to let go of a tile that is not the viewport.
 */
inline FVector2D FindEmptyPlaceIn(const FEditorUiTest& Test, std::string_view Title)
{
	constexpr double BelowTab = 150.0;
	const FUiRectangle Tab = Test.RequireItem(std::format("Tab/{}", Title));
	return FVector2D(Tab.GetCenter().x, static_cast<double>(Tab.Bottom) + BelowTab);
}

/** An editor with its user interface and a project, into whose content the test writes the files it needs. */
struct FContentBrowserTest : FEditorUiTest
{
	static constexpr int32 SurfaceWidth = 1280;
	static constexpr int32 SurfaceHeight = 1000;

	/** How many frames WriteLoudSound writes: more than a picture of it has columns. */
	static constexpr int32 LoudSoundFrameCount = 4096;

	FContentBrowserTest()
		: FEditorUiTest(SurfaceWidth, SurfaceHeight)
	{
		Content = CreateTestProject(Editor, Directory.GetPath());
		DrawFrames(3);
	}

	/** Returns where a file of the project's content is, and makes sure that its folder is there. */
	std::filesystem::path MakeFilePath(const std::string& File) const
	{
		std::filesystem::path Path = Content / FFileHelper::PathFromUtf8(File);
		std::filesystem::create_directories(Path.parent_path());
		return Path;
	}

	void WritePicture(const std::string& File) const
	{
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), MakeFilePath(File), Error));
	}

	void WriteEnvironment(const std::string& File) const
	{
		std::string Error;
		REQUIRE(FImageFile::SaveHdr(FHdrImage(4, 2, FLinearColor(1.0f, 1.0f, 1.0f)), MakeFilePath(File), Error));
	}

	/** Writes the test square, a model of one mesh with one material. */
	void WriteSquare(const std::string& File) const
	{
		WriteTestGltfFile(MakeFilePath(File), FTestGltf().BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}

	void WriteText(const std::string& File, std::string_view Text) const
	{
		WriteTestGltfFile(MakeFilePath(File), Text);
	}

	/** Writes a 16-bit WAV file of the given samples. */
	void WriteSound(
		const std::string& File, int32 ChannelCount, int32 SampleRate, const std::vector<int16>& Samples) const
	{
		WriteText(File, MakeTestWav16(ChannelCount, SampleRate, Samples));
	}

	/** Writes a sound of one channel as loud as a sound is, from the highest sample to the lowest in every frame. */
	void WriteLoudSound(const std::string& File) const
	{
		std::vector<int16> Samples;
		for (int32 Frame = 0; Frame < LoudSoundFrameCount; ++Frame)
		{
			Samples.push_back(Frame % 2 == 0 ? int16{32767} : int16{-32768});
		}
		WriteSound(File, 1, 48000, Samples);
	}

	/** Writes a file of every kind, files that are no assets, and folders, one of them with nothing in it. */
	void WriteOneOfEach() const
	{
		WriteSquare("Models/Crate.gltf");
		WriteText("Models/Square.bin", "Not an asset");
		std::filesystem::create_directories(Content / "Models" / "Props");
		WritePicture("Textures/Wood.png");
		WriteEnvironment("Sky.hdr");
		WriteText("Brick.wwmaterial", EmptyMaterialText);
		WriteText("Level.wwscene", "A scene is not read to be shown");
		WriteText("Notes.txt", "Not an asset");
	}

	/** Writes a picture outside the project, where a file to import is, and returns its path. */
	std::filesystem::path WriteDownload(const std::string& Name) const
	{
		const std::filesystem::path Path = Directory.GetPath() / "Downloads" / FFileHelper::PathFromUtf8(Name);
		std::filesystem::create_directories(Path.parent_path());
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(0, 255, 0, 255)), Path, Error));
		return Path;
	}

	/** Has the browser read the content again, as its button does. */
	void Refresh()
	{
		Click("ContentBrowser/Refresh");
	}

	/** Moves the mouse onto the viewport, away from the tiles, whose colour it changes where it rests. */
	void MoveMouseAway()
	{
		MoveMouse(RequireItem("Viewport").GetCenter());
	}

	/**
	 * Returns true if a tile shows the accent of what is selected, below its picture, beside its name. The mouse is
	 * taken away from the tiles first.
	 */
	bool IsTileSelected(std::string_view Tile)
	{
		MoveMouseAway();
		const FUiRectangle Rectangle = RequireItem(Tile);
		const FColor Pixel = ReadPicture().GetPixel(
			static_cast<int32>(Rectangle.Left + 2.0f), static_cast<int32>(Rectangle.Bottom - 2.0f));
		return Pixel.B > 150 && Pixel.R < 60;
	}

	const FScopedTempDirectory Directory;
	std::filesystem::path Content;
};
