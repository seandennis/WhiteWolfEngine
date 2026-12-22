#pragma once

#include "CoreMinimal.h"

#include "Audio/TestSoundFiles.h"
#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/LinearColor.h"
#include "Rendering/HdrImage.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/TestGltfFiles.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

/**
 * The text of a prefab whose root, "Crate Root", is turned half a turn about Y and twice as large, and shows nothing,
 * with a child "Lid" a quarter of a metre up and half a metre along Z from it, in its space, that shows the engine's
 * cube. Placed at the origin, the lid's box, two metres along each side, has its middle at (0, 0.5, -1), and resting
 * on a floor the root is half a metre above it and a metre along Z from where the box touches.
 */
inline constexpr std::string_view CratePrefabText = R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
	{"Id": 1, "Properties": {"Name": "Crate Root", "RelativeTransform": {"Location": [0.0, 0.0, 0.0],
		"Rotation": [0.0, 0.0, 1.0, 0.0], "Scale": [2.0, 2.0, 2.0]}}, "Components": []},
	{"Id": 2, "Parent": 1, "Properties": {"Name": "Lid", "RelativeTransform": {"Location": [0.0, 0.25, 0.5],
		"Rotation": [1.0, 0.0, 0.0, 0.0], "Scale": [1.0, 1.0, 1.0]}},
		"Components": [{"Id": 3, "Class": "WStaticMeshComponent", "Properties": {"Mesh": "Engine/Shapes#Cube"}}]}]})";

/**
 * An editor with a project in a temporary directory, and beside the project a directory of files that are not in
 * it yet, to import: what the tests of the asset commands share.
 */
struct FAssetCommandTest
{
	FAssetCommandTest()
	{
		std::filesystem::create_directories(GetSourceDirectory());
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Directory", FFileHelper::PathToUtf8(Directory.GetPath() / "Project"));
		Arguments.SetMember("Name", "Game");
		REQUIRE(Editor.ExecuteCommand("Project.New", Arguments).HasSucceeded());
	}

	std::filesystem::path GetSourceDirectory() const
	{
		return Directory.GetPath() / "Downloads";
	}

	std::filesystem::path GetContentDirectory() const
	{
		return Directory.GetPath() / "Project" / "Content";
	}

	/** Writes a PNG file into the directory of files to import, and returns where it is. */
	std::filesystem::path WritePicture(const std::string& Name) const
	{
		const std::filesystem::path Path = GetSourceDirectory() / FFileHelper::PathFromUtf8(Name);
		std::filesystem::create_directories(Path.parent_path());
		std::string Error;
		REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(255, 0, 0, 255)), Path, Error));
		return Path;
	}

	/** Writes a Radiance HDR file into the directory of files to import, and returns where it is. */
	std::filesystem::path WriteEnvironment(const std::string& Name) const
	{
		const std::filesystem::path Path = GetSourceDirectory() / FFileHelper::PathFromUtf8(Name);
		std::string Error;
		REQUIRE(FImageFile::SaveHdr(FHdrImage(4, 2, FLinearColor(1.0f, 1.0f, 1.0f)), Path, Error));
		return Path;
	}

	/** Writes a file of the given text into the directory of files to import, and returns where it is. */
	std::filesystem::path WriteText(const std::string& Name, std::string_view Text) const
	{
		const std::filesystem::path Path = GetSourceDirectory() / FFileHelper::PathFromUtf8(Name);
		WriteTestGltfFile(Path, Text);
		return Path;
	}

	/** Writes a 16-bit WAV file of the given samples into the directory of files to import, and returns where it is. */
	std::filesystem::path WriteSound(
		const std::string& Name, int32 ChannelCount, int32 SampleRate, const std::vector<int16>& Samples) const
	{
		return WriteText(Name, MakeTestWav16(ChannelCount, SampleRate, Samples));
	}

	/**
	 * Writes a material file into the directory of files to import, and returns where it is.
	 *
	 * @param Properties The JSON text of its "Properties".
	 */
	std::filesystem::path WriteMaterial(const std::string& Name, const std::string& Properties = "{}") const
	{
		return WriteText(Name, R"({"Format": "WhiteWolfMaterial", "Version": 1, "Properties": )" + Properties + "}");
	}

	/** Writes the test square as a .gltf file that holds everything itself, and returns where it is. */
	std::filesystem::path WriteSquare(const std::string& Name) const
	{
		return WriteText(Name, FTestGltf().BuildWithEmbeddedBuffer(MakeTestSquareBuffer()));
	}

	/**
	 * Writes the test square as a .gltf file that keeps its buffer in "Square.bin" beside it and its one picture
	 * in "Textures/Paint.png" below it, and returns where the .gltf file is.
	 */
	std::filesystem::path WriteSquareWithExternalFiles(const std::string& Name) const
	{
		const FTestGltfBuffer Buffer = MakeTestSquareBuffer();
		WriteText(
			"Square.bin", std::string_view(reinterpret_cast<const char*>(Buffer.Bytes.data()), Buffer.Bytes.size()));
		WritePicture("Textures/Paint.png");

		FTestGltf Gltf;
		Gltf.More = R"("images": [{"uri": "Textures/Paint.png"}], "textures": [{"source": 0}], )";
		Gltf.Materials = R"([{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}])";
		return WriteText(
			Name, Gltf.Build(std::format(R"({{"byteLength": {}, "uri": "Square.bin"}})", Buffer.Bytes.size())));
	}

	/** Gives the editor Asset.Import for a file, into a folder of the content directory or its top. */
	FCommandResult Import(const std::filesystem::path& Source, const std::string& Folder = std::string())
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Source", FFileHelper::PathToUtf8(Source));
		if (!Folder.empty())
		{
			Arguments.SetMember("Folder", Folder);
		}
		return Editor.ExecuteCommand("Asset.Import", Arguments);
	}

	/** Gives the editor a command with the arguments written as JSON text. */
	FCommandResult Execute(std::string_view CommandName, std::string_view ArgumentText = "{}")
	{
		return Editor.ExecuteCommand(CommandName, ParseTestJson(ArgumentText));
	}

	FScopedEditorTest EditorTest;
	FScopedTempDirectory Directory;
	FEditor Editor;
};
