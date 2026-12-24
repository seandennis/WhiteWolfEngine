#include "Commands/AssetCommands.h"

#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/AssetPath.h"
#include "Assets/AssetPictureResult.h"
#include "Assets/AssetPictures.h"
#include "Assets/AssetReferenceContext.h"
#include "Assets/ContentIndex.h"
#include "Assets/ContentKind.h"
#include "Assets/EditedAssets.h"
#include "Assets/SoundFacts.h"
#include "Audio/Sound.h"
#include "Commands/AssetPlacement.h"
#include "Commands/CommandEffect.h"
#include "Commands/CommandPicture.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandTargets.h"
#include "Commands/CommandVectors.h"
#include "Commands/CommandWhilePlaying.h"
#include "Commands/SavedProperties.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Box.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Project/Project.h"
#include "Reflection/ObjectProperties.h"
#include "Rendering/EnvironmentMap.h"
#include "Rendering/GltfImporter.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
#include "Rendering/MaterialSerializer.h"
#include "Rendering/SkyLightComponent.h"
#include "Rendering/StaticMesh.h"
#include "Rendering/StaticMeshComponent.h"
#include "Rendering/Texture.h"
#include "Scene/Entity.h"
#include "Scene/Prefab.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TransformRule.h"
#include "Viewport/EntityMeshBounds.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view NoProjectError = "No project is open, and assets belong to a project. Create one with "
												"Project.New or open one with Project.Open.";

	/** The size of a picture that Asset.Capture is not given a size for, in pixels either way. */
	constexpr int64 DefaultAssetPictureSize = 256;

	/** Returns lines of text as a JSON array of strings. */
	FJsonValue MakeStringList(const std::vector<std::string>& Lines)
	{
		FJsonValue List = FJsonValue::MakeArray();
		for (const std::string& Line : Lines)
		{
			List.AddElement(Line);
		}
		return List;
	}

	/**
	 * Loads an asset file of the content directory and says what is in it: the path and class of each asset, and
	 * what was left out when the file was loaded.
	 *
	 * @param OutValue Receives {"File": ..., "Assets": [{"Path": ..., "Class": ...}], "Warnings": [...]}.
	 * @return False, with the reason in OutError, if the file cannot be loaded.
	 */
	bool DescribeAssetFile(const std::string& File, FJsonValue& OutValue, std::string& OutError)
	{
		const WAssetPackage* const Package = FAssetManager::LoadPackage(File, OutError);
		if (Package == nullptr)
		{
			return false;
		}
		// A file that is one asset, as a picture, a material or a sound is, is read now, to see that it can be.
		if (FAssetManager::IsOneAsset(File) && FAssetManager::Load(File, OutError) == nullptr)
		{
			return false;
		}

		FJsonValue Assets = FJsonValue::MakeArray();
		const auto AddAsset = [&Assets](const std::string& Path, const std::string& ClassName)
		{
			FJsonValue Asset = FJsonValue::MakeObject();
			Asset.SetMember("Path", Path);
			Asset.SetMember("Class", ClassName);
			Assets.AddElement(std::move(Asset));
		};
		for (const TObjectPtr<WAsset>& Asset : Package->GetAssets())
		{
			AddAsset(Asset->GetAssetPath(), Asset->GetClass()->GetName());
		}
		// A picture can also be had as a data texture, which exists only once it has been asked for.
		const bool bIsPicture = Cast<WTexture>(Package->FindAsset("")) != nullptr;
		if (bIsPicture && Package->FindAsset(FAssetManager::LinearTextureKey) == nullptr)
		{
			AddAsset(FAssetPath{File, std::string(FAssetManager::LinearTextureKey)}.ToString(),
				WTexture::StaticClass()->GetName());
		}

		OutValue = FJsonValue::MakeObject();
		OutValue.SetMember("File", File);
		OutValue.SetMember("Assets", std::move(Assets));
		OutValue.SetMember("Warnings", MakeStringList(Package->GetWarnings()));
		return true;
	}

	/**
	 * Returns why the file of a material or a prefab cannot be put at a path, if an asset of that path is still in use
	 * although its file is gone: loading the path gives that asset, not the new file. A path that differs from that
	 * one only in the case of its letters is refused too, being the same file where the file system does not tell
	 * capitals apart.
	 *
	 * @return The reason, or nothing if no such asset is in use.
	 */
	std::optional<std::string> FindAssetInUseWithoutFile(const std::string& File)
	{
		// The path itself first, and the other spellings in the order of their paths.
		std::vector<WAsset*> InUse = FAssetManager::FindLoadedIgnoringCase(File);
		std::ranges::stable_partition(InUse, [&File](const WAsset* Asset) { return Asset->GetAssetPath() == File; });
		for (const WAsset* const Asset : InUse)
		{
			// One whose file is there is another file, where capitals are told apart.
			const std::string& InUsePath = Asset->GetAssetPath();
			std::error_code ErrorCode;
			if (std::filesystem::exists(FAssetManager::GetPathOfAssetFile(InUsePath), ErrorCode))
			{
				continue;
			}
			if (InUsePath == File)
			{
				return std::format("\"{}\" is still in use although its file is gone", File);
			}
			return std::format(
				"\"{}\" differs only in capitals from \"{}\", which is still in use although its file is gone",
				File,
				InUsePath);
		}
		return std::nullopt;
	}

	/** Removes files that a command wrote and then could not use. What cannot be removed is left. */
	void RemoveFiles(const std::vector<std::filesystem::path>& Files)
	{
		for (const std::filesystem::path& File : Files)
		{
			std::error_code ErrorCode;
			std::filesystem::remove(File, ErrorCode);
		}
	}

	/**
	 * The folders of the content directory that a command is about to make by writing files into them, noted before
	 * it writes so that they can be removed again if the writing fails: a command that fails leaves the project as
	 * it was, folders included.
	 */
	class FNewFolders
	{
	public:
		/** Notes the folders above a file of the content directory that are not there yet. */
		void NoteFoldersOf(const std::filesystem::path& File)
		{
			NoteFolder(File.parent_path());
		}

		/** Notes a folder of the content directory, and the folders above it, that are not there yet. */
		void NoteFolder(const std::filesystem::path& Folder)
		{
			const std::filesystem::path ContentDirectory = FAssetManager::GetContentDirectory().lexically_normal();
			for (std::filesystem::path Current = Folder.lexically_normal(); IsBelow(Current, ContentDirectory);
				 Current = Current.parent_path())
			{
				// A folder that is there, or a link in its place, whatever the link leads to, is not the command's to
				// remove. Neither is one of which that cannot be told, but the folders above it are looked at all the
				// same: a name that no file system takes cannot be told about, and the folders above it can be made.
				std::error_code ErrorCode;
				const std::filesystem::file_status Status = std::filesystem::symlink_status(Current, ErrorCode);
				if (std::filesystem::exists(Status))
				{
					return;
				}
				const bool bIsMissing = Status.type() == std::filesystem::file_type::not_found;
				if (bIsMissing && std::ranges::find(Folders, Current) == Folders.end())
				{
					Folders.push_back(Current);
				}
			}
		}

		/** Removes the folders that were noted, the deepest first. One that is not empty, or cannot be removed, is
		 * left. */
		void Remove() const
		{
			std::vector<std::filesystem::path> DeepestFirst = Folders;
			std::ranges::sort(DeepestFirst,
				[](const std::filesystem::path& First, const std::filesystem::path& Second)
				{ return std::distance(First.begin(), First.end()) > std::distance(Second.begin(), Second.end()); });
			for (const std::filesystem::path& Folder : DeepestFirst)
			{
				std::error_code ErrorCode;
				std::filesystem::remove(Folder, ErrorCode);
			}
		}

	private:
		/** Returns true if a folder is inside the content directory, and not the content directory itself. */
		static bool IsBelow(const std::filesystem::path& Folder, const std::filesystem::path& ContentDirectory)
		{
			const std::filesystem::path Relative = Folder.lexically_relative(ContentDirectory);
			return !Relative.empty() && Relative != "." && *Relative.begin() != "..";
		}

		std::vector<std::filesystem::path> Folders;
	};

	FCommandResult ImportAsset(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (Editor.GetProject() == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}

		const std::filesystem::path Source = FFileHelper::PathFromUtf8(Arguments.GetString("Source"));
		const std::string SourceText = FFileHelper::PathToUtf8(Source);
		std::error_code ErrorCode;
		if (!std::filesystem::is_regular_file(Source, ErrorCode))
		{
			return FCommandResult::Failure(std::format("There is no file '{}'.", SourceText));
		}
		if (!FAssetManager::IsAssetFile(Source))
		{
			return FCommandResult::Failure(std::format(
				"'{}' is not a kind of file that can be imported: a model is a .gltf or .glb file, a picture "
				"a .png, .jpg or .jpeg file, an environment a .hdr file, a material a .wwmaterial file, a sound a "
				".wav or .flac file, and a prefab a .wwprefab file.",
				SourceText));
		}

		// Where the file goes: into the folder that was asked for, under its own name.
		const std::string FileName = FFileHelper::PathToUtf8(Source.filename());
		const std::string Folder = Arguments.Has("Folder") ? Arguments.GetString("Folder") : std::string();
		std::string Error;
		const std::optional<FAssetPath> Destination =
			FAssetPath::Parse(Folder.empty() ? FileName : Folder + "/" + FileName, Error);
		if (!Destination.has_value() || !Destination->Key.empty())
		{
			return FCommandResult::Failure(std::format(
				"The file cannot be imported into the folder \"{}\" as \"{}\": that is not a name a file of "
				"the content directory can have.",
				Folder,
				FileName));
		}

		// A model in a .gltf file keeps its data in files beside it, which have to come along.
		std::vector<std::string> ExternalFiles;
		if (FGltfImporter::IsGltfFile(Source) && !FGltfImporter::GetExternalFiles(Source, ExternalFiles, Error))
		{
			return FCommandResult::Failure(std::format("The file was not imported: {}.", Error));
		}

		/** A file that the import puts into the content directory: from where, to where, and as which file of it. */
		struct FCopy
		{
			std::filesystem::path From;
			std::filesystem::path To;
			std::string File;
		};
		const std::filesystem::path DestinationPath = FAssetManager::GetPathOfAssetFile(Destination->File);
		// The file itself, and then each that the model keeps its data in, at its place beside the model.
		std::vector<FCopy> Copies = {{Source, DestinationPath, Destination->File}};
		const std::string DestinationFolder = Destination->File.substr(0, Destination->File.rfind('/') + 1);
		for (const std::string& ExternalFile : ExternalFiles)
		{
			// Named like an asset file: relative, and not leading out of the directory of the model.
			const std::optional<FAssetPath> Relative = FAssetPath::Parse(ExternalFile, Error);
			if (!Relative.has_value() || !Relative->Key.empty())
			{
				return FCommandResult::Failure(
					std::format("The file was not imported: it keeps data in \"{}\", which is not beside or below it.",
						ExternalFile));
			}
			const std::filesystem::path RelativePath = FFileHelper::PathFromUtf8(Relative->File);
			Copies.push_back({Source.parent_path() / RelativePath,
				DestinationPath.parent_path() / RelativePath,
				DestinationFolder + Relative->File});
		}

		// Nothing is made under a name that Windows takes for a device, of which it would say that it is there (D-098).
		for (const FCopy& Copy : Copies)
		{
			if (!FFileHelper::IsFreeOfDeviceNames(Copy.To, Error))
			{
				return FCommandResult::Failure(std::format("The file was not imported: {}.", Error));
			}
		}
		// Nothing of the project is replaced. A file that the model keeps its data in may be there already, byte for
		// byte, as when the models of one kit share a picture: the model is imported with it, and it is left as it is.
		if (std::filesystem::exists(DestinationPath, ErrorCode))
		{
			return FCommandResult::Failure(
				std::format("The file was not imported: the project already has a file '{}'.",
					FFileHelper::PathToUtf8(DestinationPath)));
		}
		std::vector<FCopy> ToCopy = {Copies.front()};
		for (const FCopy& Copy : std::span(Copies).subspan(1))
		{
			if (!std::filesystem::exists(Copy.To, ErrorCode))
			{
				ToCopy.push_back(Copy);
				continue;
			}
			// What the project has is compared only with a file of the model's that is there, and only if it is a
			// file itself.
			if (!std::filesystem::is_regular_file(Copy.From, ErrorCode))
			{
				return FCommandResult::Failure(
					std::format("The file was not imported: '{}', which the model keeps its data in, is not there.",
						FFileHelper::PathToUtf8(Copy.From)));
			}
			if (!std::filesystem::is_regular_file(Copy.To, ErrorCode))
			{
				return FCommandResult::Failure(
					std::format("The file was not imported: the project already has '{}', which is not a file.",
						FFileHelper::PathToUtf8(Copy.To)));
			}
			if (!FFileHelper::HaveSameBytes(Copy.From, Copy.To))
			{
				return FCommandResult::Failure(std::format(
					"The file was not imported: the project already has a file '{}', which differs from the one that "
					"the model keeps its data in.",
					FFileHelper::PathToUtf8(Copy.To)));
			}
		}
		// The editor keeps and writes material files: a new one where one is still in use would be written over. What
		// nothing uses any more is let go of at the next collection, which is brought forward, as below.
		if (FMaterialSerializer::IsMaterialFile(Source))
		{
			if (const std::optional<std::string> InUse = FindAssetInUseWithoutFile(Destination->File))
			{
				FGarbageCollector::RequestCollection();
				return FCommandResult::Failure(std::format("The file was not imported: {}.", *InUse));
			}
		}
		// Assets that are still loaded from a file of the same name, which is gone, would be used in place of the new
		// file: loading its path gives them without reading it. A picture whose texture has not been asked for holds
		// none, and its texture is read from the new file when it is. What nothing uses any more is let go of at the
		// next collection, which is brought forward, so that the file can be imported soon after.
		for (const FCopy& Copy : ToCopy)
		{
			const WAssetPackage* const Loaded = FAssetManager::FindLoadedPackage(Copy.File);
			const bool bHoldsWhatWasRead =
				Loaded != nullptr && (!FAssetManager::IsOneAsset(Copy.File) || !Loaded->GetAssets().empty());
			if (bHoldsWhatWasRead)
			{
				FGarbageCollector::RequestCollection();
				return FCommandResult::Failure(std::format(
					"The file was not imported: \"{}\" is still loaded from a file of that name that is gone, "
					"and would be used in place of the new one. It can be imported once nothing uses it.",
					Copy.File));
			}
		}
		// Each file goes where the project spells its folders, so that the path it is imported under is the one it is
		// listed and loaded under, where the file system does not tell capitals apart as where it does.
		for (const FCopy& Copy : Copies)
		{
			if (!FAssetManager::HasFileSystemSpelling(Copy.File, Error))
			{
				return FCommandResult::Failure(std::format("The file was not imported: {}.", Error));
			}
		}

		// What is there already is the project's, and is left whatever happens to the rest.
		FNewFolders NewFolders;
		for (const FCopy& Copy : ToCopy)
		{
			NewFolders.NoteFoldersOf(Copy.To);
		}
		std::vector<std::filesystem::path> Copied;
		for (const FCopy& Copy : ToCopy)
		{
			std::filesystem::create_directories(Copy.To.parent_path(), ErrorCode);
			if (!ErrorCode)
			{
				std::filesystem::copy_file(Copy.From, Copy.To, ErrorCode);
			}
			if (ErrorCode)
			{
				RemoveFiles(Copied);
				NewFolders.Remove();
				return FCommandResult::Failure(
					std::format("The file was not imported: '{}' could not be copied to '{}': {}.",
						FFileHelper::PathToUtf8(Copy.From),
						FFileHelper::PathToUtf8(Copy.To),
						FFileHelper::DescribeError(ErrorCode)));
			}
			Copied.push_back(Copy.To);
		}

		FJsonValue Value;
		if (!DescribeAssetFile(Destination->File, Value, Error))
		{
			// A file that cannot be loaded is no asset, and is not left in the project. Neither is what loading it left
			// loaded: only a picture that cannot be read leaves a package, with nothing in it, which nothing uses, and
			// the next import of the name then reads its file anew.
			RemoveFiles(Copied);
			NewFolders.Remove();
			if (WAssetPackage* const Made = FAssetManager::FindLoadedPackage(Destination->File))
			{
				Made->Destroy();
			}
			return FCommandResult::Failure(std::format("The file was not imported: {}.", Error));
		}
		Editor.NoteContentChange();
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult ListAssets(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		// What the engine has built in is there with or without a project.
		std::vector<std::string> Files = FAssetManager::GetBuiltInFiles();

		const FProject* const Project = Editor.GetProject();
		if (Project != nullptr)
		{
			std::ranges::move(
				FContentIndex::Read(Project->GetContentDirectory()).GetAssetFiles(), std::back_inserter(Files));
		}
		std::ranges::sort(Files);
		return FCommandResult::Success(MakeStringList(Files));
	}

	FCommandResult ListFolders(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure("No project is open, and it is the folders of a project's content that are "
										   "listed. Create one with Project.New or open one with Project.Open.");
		}

		const FContentIndex Index = FContentIndex::Read(Project->GetContentDirectory());
		if (!Index.GetReadError().empty())
		{
			return FCommandResult::Failure(
				std::format("The folders of the project could not all be listed: {}.", Index.GetReadError()));
		}
		return FCommandResult::Success(MakeStringList(Index.GetFolders()));
	}

	FCommandResult DescribeAsset(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const std::string& File = Arguments.GetString("File");
		if (Editor.GetProject() == nullptr && !FAssetManager::IsBuiltInFile(File))
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}

		FJsonValue Value;
		std::string Error;
		if (!DescribeAssetFile(File, Value, Error))
		{
			return FCommandResult::Failure(std::format("The file cannot be described: {}.", Error));
		}
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult CreateMaterial(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (Editor.GetProject() == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}

		// Everything is checked before anything is written, and nothing of the project is replaced.
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The material was not created: {}.", Reason));
		};
		const std::string& Text = Arguments.GetString("Path");
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(Text, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		if (!Path->Key.empty())
		{
			return Refuse(
				std::format("\"{}\" names an asset inside a file, and a material is a file of its own", Text));
		}
		if (!FMaterialSerializer::IsMaterialFile(FFileHelper::PathFromUtf8(Path->File)))
		{
			return Refuse(std::format("the name of a material file ends in \"{}\", as in \"Materials/Brick{}\", "
									  "and \"{}\" does not",
				FMaterialSerializer::FileExtension,
				FMaterialSerializer::FileExtension,
				Text));
		}
		// Nothing is made under a name that Windows takes for a device, of which it would say that it is there (D-098).
		const std::filesystem::path FilePath = FAssetManager::GetPathOfAssetFile(Path->File);
		if (!FFileHelper::IsFreeOfDeviceNames(FilePath, Error))
		{
			return Refuse(Error);
		}
		// A folder that the project spells otherwise is the same folder where capitals are not told apart, and a
		// material file is loaded only under the name that its directory gives it: the path would not load.
		if (!FAssetManager::HasFileSystemSpelling(Path->File, Error))
		{
			return Refuse(Error);
		}
		std::error_code ErrorCode;
		if (std::filesystem::exists(FilePath, ErrorCode))
		{
			return Refuse(std::format("the project already has a file \"{}\"", Path->File));
		}
		if (const std::optional<std::string> InUse = FindAssetInUseWithoutFile(Path->File))
		{
			// What nothing uses any more is let go of at the next collection, which is brought forward, so that the
			// path is free soon after.
			FGarbageCollector::RequestCollection();
			return Refuse(*InUse);
		}

		// The file of a new material says what its class gives a new one. What writing it makes is taken away again
		// if it fails, the folders included.
		FNewFolders NewFolders;
		NewFolders.NoteFoldersOf(FilePath);
		const WMaterial* const Material = NewObject<WMaterial>();
		if (!FMaterialSerializer::SaveToFile(*Material, FilePath, Error))
		{
			NewFolders.Remove();
			return Refuse(Error);
		}

		FJsonValue Value;
		if (!DescribeAssetFile(Path->File, Value, Error))
		{
			// After the checks above, only a file that something else changed between the writing and the reading
			// fails here. It is no material, and is not left in the project.
			RemoveFiles({FilePath});
			NewFolders.Remove();
			return Refuse(Error);
		}
		Editor.NoteContentChange();
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult CreatePrefab(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (Editor.GetProject() == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}
		std::string Error;
		const WEntity* const Root = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Entity"), Error);
		if (Root == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		// Everything is checked before anything is written, and a file of the project is replaced only where Overwrite
		// says so.
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The prefab was not created: {}.", Reason));
		};
		const std::string& Text = Arguments.GetString("Path");
		const std::optional<FAssetPath> Path = FAssetPath::Parse(Text, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		if (!Path->Key.empty())
		{
			return Refuse(std::format("\"{}\" names an asset inside a file, and a prefab is a file of its own", Text));
		}
		if (!FSceneSerializer::IsPrefabFile(FFileHelper::PathFromUtf8(Path->File)))
		{
			return Refuse(std::format("the name of a prefab file ends in \"{}\", as in \"Prefabs/Crate{}\", "
									  "and \"{}\" does not",
				FSceneSerializer::PrefabFileExtension,
				FSceneSerializer::PrefabFileExtension,
				Text));
		}
		// Nothing is made under a name that Windows takes for a device, of which it would say that it is there (D-098).
		const std::filesystem::path FilePath = FAssetManager::GetPathOfAssetFile(Path->File);
		if (!FFileHelper::IsFreeOfDeviceNames(FilePath, Error))
		{
			return Refuse(Error);
		}
		// A folder that the project spells otherwise is the same folder where capitals are not told apart, and a
		// prefab file is loaded only under the name that its directory gives it: the path would not load.
		if (!FAssetManager::HasFileSystemSpelling(Path->File, Error))
		{
			return Refuse(Error);
		}
		const bool bOverwrite = Arguments.Has("Overwrite") && Arguments.GetBoolean("Overwrite");
		std::error_code ErrorCode;
		if (!bOverwrite && std::filesystem::exists(FilePath, ErrorCode))
		{
			return Refuse(
				std::format("the project already has a file \"{}\", and Overwrite was not given", Path->File));
		}
		// A prefab that is still in use although its file is gone would be what loading the path gives, and the new
		// file would not be read, whether or not it is written over a file.
		if (const std::optional<std::string> InUse = FindAssetInUseWithoutFile(Path->File))
		{
			// What nothing uses any more is let go of at the next collection, which is brought forward, so that the
			// path is free soon after.
			FGarbageCollector::RequestCollection();
			return Refuse(*InUse);
		}
		FJsonValue Document;
		std::vector<std::string> Warnings;
		if (!FSceneSerializer::SavePrefabToJson(*Root, Document, Error, &Warnings))
		{
			return Refuse(Error);
		}

		// Written as a scene file is. The save makes the folders that are not there and takes them away again if it
		// fails, and a file that was there is replaced in one step or left as it was.
		if (!FFileHelper::SaveStringToFile(FJsonWriter::Write(Document, EJsonFormat::Pretty) + "\n", FilePath, Error))
		{
			return Refuse(Error);
		}

		// A prefab that is loaded from the file is the file as it is now: what spawns it next spawns the new tree, with
		// the assets that the new tree names.
		if (WAssetPackage* const Package = FAssetManager::FindLoadedPackage(Path->File))
		{
			WPrefab* const LoadedPrefab = Cast<WPrefab>(Package->FindAsset(""));
			WW_CHECKF(LoadedPrefab != nullptr, "A prefab file held another asset: '{}'", Path->File);
			std::string DocumentError;
			const bool bIsTaken = LoadedPrefab->SetDocument(Document, DocumentError);
			WW_CHECKF(bIsTaken, "A prefab refused what the prefab writer wrote: '{}': {}", Path->File, DocumentError);
			FAssetManager::NoteFileWritten(*Package);
		}

		Editor.NoteContentChange();
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("File", Path->File);
		Value.SetMember("Warnings", MakeStringList(Warnings));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult CreateFolder(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (Editor.GetProject() == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}

		// Everything is checked before anything is made, and nothing of the project is replaced.
		const auto Refuse = [](std::string_view Reason)
		{
			return FCommandResult::Failure(std::format("The folder was not made: {}.", Reason));
		};
		const std::string& Text = Arguments.GetString("Path");
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(Text, Error);
		if (!Path.has_value())
		{
			return Refuse(Error);
		}
		if (!Path->Key.empty())
		{
			return Refuse(std::format("\"{}\" has a \"#\", which begins the key of an asset: nothing in such a folder "
									  "could be named by an asset path",
				Text));
		}
		// Nothing is made under a name that Windows takes for a device, of which it would say that it is there (D-098).
		const std::filesystem::path Folder = FAssetManager::GetPathOfAssetFile(Path->File);
		if (!FFileHelper::IsFreeOfDeviceNames(Folder, Error))
		{
			return Refuse(Error);
		}
		// A folder that the project spells otherwise is the same folder where capitals are not told apart, and what
		// is in it would be listed under another name than the one it was put there under.
		if (!FAssetManager::HasFileSystemSpelling(Path->File, Error))
		{
			return Refuse(Error);
		}

		// What is there of the path, from the top down: a file in the way of a folder, or the folder itself.
		std::filesystem::path Part = FAssetManager::GetContentDirectory();
		std::string PartText;
		for (const std::filesystem::path& Name : FFileHelper::PathFromUtf8(Path->File))
		{
			Part /= Name;
			PartText += (PartText.empty() ? "" : "/") + FFileHelper::PathToUtf8(Name);
			std::error_code ErrorCode;
			if (!std::filesystem::exists(Part, ErrorCode))
			{
				break;
			}
			if (!std::filesystem::is_directory(Part, ErrorCode))
			{
				return Refuse(std::format("the project has a file \"{}\" where a folder would be", PartText));
			}
			if (PartText == Path->File)
			{
				return Refuse(std::format("the project already has a folder \"{}\"", Path->File));
			}
		}

		// What making it makes is taken away again if it fails part of the way.
		FNewFolders NewFolders;
		NewFolders.NoteFolder(Folder);
		std::error_code ErrorCode;
		std::filesystem::create_directories(Folder, ErrorCode);
		if (ErrorCode)
		{
			NewFolders.Remove();
			return Refuse(std::format(
				"the file system could not make \"{}\": {}", Path->File, FFileHelper::DescribeError(ErrorCode)));
		}

		Editor.NoteContentChange();
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Folder", Path->File);
		return FCommandResult::Success(std::move(Value));
	}

	/**
	 * Finds the asset of an asset path for a command, loading its file if it is not loaded.
	 *
	 * @param OutError Receives the command's failure, a whole sentence, if there is no such asset.
	 * @return The asset, or null.
	 */
	WAsset* FindAsset(const FEditor& Editor, const std::string& AssetPath, std::string& OutError)
	{
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
		if (Path.has_value() && Editor.GetProject() == nullptr && !FAssetManager::IsBuiltInFile(Path->File))
		{
			OutError = NoProjectError;
			return nullptr;
		}
		WAsset* const Asset = FAssetManager::Load(AssetPath, Error);
		if (Asset == nullptr)
		{
			OutError = std::format("The asset could not be loaded: {}.", Error);
		}
		return Asset;
	}

	FCommandResult GetAssetProperties(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		const WAsset* const Asset = FindAsset(Editor, Arguments.GetString("Asset"), Error);
		if (Asset == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		// Every asset that the asset manager gives out is an asset of a package.
		const WAssetPackage* const Package = Asset->GetPackage();
		WW_CHECKF(Package != nullptr, "The asset '{}' has no package", Asset->GetAssetPath());

		FAssetReferenceContext Context;
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Path", Asset->GetAssetPath());
		Value.SetMember("Class", Asset->GetClass()->GetName());
		Value.SetMember("Unsaved", Editor.GetEditedAssets().HasUnsavedChanges(Asset->GetAssetPath()));
		Value.SetMember("Properties", FObjectProperties::Export(*Asset, Context));
		Value.SetMember("Warnings", MakeStringList(Package->GetWarnings()));
		if (const WSound* const Sound = Cast<WSound>(Asset))
		{
			FJsonValue Facts = FJsonValue::MakeObject();
			Facts.SetMember("Seconds", FSoundFacts::GetSeconds(*Sound));
			Facts.SetMember("ChannelCount", Sound->GetChannelCount());
			Facts.SetMember("SampleRate", Sound->GetSampleRate());
			Value.SetMember("Sound", std::move(Facts));
		}
		return FCommandResult::Success(std::move(Value));
	}

	/**
	 * Finds an asset that the editor can change and save for a command: a material that is a file of its own. Goes by
	 * the name first, so that nothing is loaded only to be refused.
	 *
	 * @param OutError Receives the command's failure, a whole sentence, if there is no such asset.
	 * @return The asset, or null.
	 */
	WAsset* FindChangeableAsset(const FEditor& Editor, const std::string& AssetPath, std::string& OutError)
	{
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
		if (!Path.has_value())
		{
			OutError = std::format("The asset could not be loaded: {}.", Error);
			return nullptr;
		}
		if (!FEditedAssets::CanChange(*Path))
		{
			OutError =
				std::format("\"{}\" cannot be changed: it is what its file says. Only a material that is a file of its "
							"own, whose name ends in \"{}\", is changed and saved by the editor.",
					AssetPath,
					FMaterialSerializer::FileExtension);
			return nullptr;
		}
		// A file whose name says that it is a material file holds a material and nothing else.
		return FindAsset(Editor, AssetPath, OutError);
	}

	FCommandResult SetAssetProperty(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		WAsset* const Asset = FindChangeableAsset(Editor, Arguments.GetString("Asset"), Error);
		if (Asset == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}
		const std::string& PropertyName = Arguments.GetString("Property");
		const FProperty* const Property = FSavedProperties::Find(*Asset, PropertyName, Error);
		if (Property == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		// Kept by the editor and changed in memory: the file is written by Asset.Save.
		if (!Editor.GetEditedAssets().SetProperty(*Asset, *Property, Arguments.GetJson("Value"), Error))
		{
			return FCommandResult::Failure(std::format("The property \"{}\" of the class {} was not changed: {}.",
				PropertyName,
				Asset->GetClass()->GetName(),
				Error));
		}
		return FCommandResult::Success(FJsonValue());
	}

	FCommandResult SaveAsset(FEditor& Editor, const FCommandArguments& Arguments)
	{
		std::string Error;
		WAsset* const Asset = FindChangeableAsset(Editor, Arguments.GetString("Asset"), Error);
		if (Asset == nullptr)
		{
			return FCommandResult::Failure(std::move(Error));
		}

		bool bWritten = false;
		if (!Editor.GetEditedAssets().Save(*Asset, bWritten, Error))
		{
			return FCommandResult::Failure(
				std::format("The material \"{}\" was not saved: {}.", Asset->GetAssetPath(), Error));
		}
		if (bWritten)
		{
			Editor.NoteContentChange();
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Path", Asset->GetAssetPath());
		Value.SetMember("Written", bWritten);
		return FCommandResult::Success(std::move(Value));
	}

	/** The sentence of Asset.Place for a picture, which is not placed. */
	std::string DescribePictureNotPlaced(std::string_view AssetPath)
	{
		return std::format(
			"\"{}\" is a picture, which is not placed: a material shows it, as one of its textures.", AssetPath);
	}

	/** The sentence of Asset.Place for a material, which is not placed. */
	std::string DescribeMaterialNotPlaced(std::string_view AssetPath)
	{
		return std::format("\"{}\" is a material, which is not placed: it is the Material of a WStaticMeshComponent, "
						   "which Object.SetProperty sets.",
			AssetPath);
	}

	/** What Asset.Place puts into a scene for an asset. */
	struct FPlaceable
	{
		/** A whole model, a mesh, an environment or a prefab. */
		EContentKind Kind = EContentKind::Model;

		/** The mesh, the environment or the prefab, loaded; null for a model, which is imported. */
		WAsset* Asset = nullptr;
	};

	/**
	 * Finds what Asset.Place puts into a scene for an asset: by the name of its file where that says, without loading
	 * anything, and otherwise by loading the asset.
	 *
	 * @return Nothing, with the command's failure in OutError, for an asset that is not placed or cannot be loaded.
	 */
	std::optional<FPlaceable> FindPlaceable(
		const FEditor& Editor, const std::string& AssetPath, const FAssetPath& Path, std::string& OutError)
	{
		const std::optional<EContentKind> FileKind = FContentIndex::FindKindOfFile(Path.File);
		if (FileKind == EContentKind::Scene)
		{
			OutError =
				std::format("\"{}\" is a scene, which is not placed in another: Scene.Open opens it.", Path.File);
			return std::nullopt;
		}
		if (FileKind == EContentKind::Picture)
		{
			OutError = DescribePictureNotPlaced(AssetPath);
			return std::nullopt;
		}
		if (FileKind == EContentKind::Material)
		{
			OutError = DescribeMaterialNotPlaced(AssetPath);
			return std::nullopt;
		}
		if (FileKind == EContentKind::Sound)
		{
			OutError = std::format(
				"\"{}\" is a sound, which is not placed: it is heard, and there is nothing of it to see.", AssetPath);
			return std::nullopt;
		}
		if (FileKind == EContentKind::Prefab)
		{
			// A prefab file holds one prefab and nothing else.
			WAsset* const Prefab = FindAsset(Editor, AssetPath, OutError);
			if (Prefab == nullptr)
			{
				return std::nullopt;
			}
			return FPlaceable{EContentKind::Prefab, Prefab};
		}
		if (Path.Key.empty() && FileKind == EContentKind::Model)
		{
			return FPlaceable{EContentKind::Model, nullptr};
		}
		// The one other file of several assets that is no model is a file that the engine has built in. A file that is
		// no kind of asset file at all is refused by the loader, which says so.
		if (Path.Key.empty() && FAssetManager::IsBuiltInFile(Path.File))
		{
			OutError = std::format(
				"\"{}\" holds several assets, and one of them is placed: give its path, as Asset.Describe lists them.",
				Path.File);
			return std::nullopt;
		}

		// An asset of a model, one that the engine has built in or an environment says what it is once it is loaded.
		WAsset* const Asset = FindAsset(Editor, AssetPath, OutError);
		if (Asset == nullptr)
		{
			return std::nullopt;
		}
		if (Cast<WStaticMesh>(Asset) != nullptr)
		{
			return FPlaceable{EContentKind::Mesh, Asset};
		}
		if (Cast<WEnvironmentMap>(Asset) != nullptr)
		{
			return FPlaceable{EContentKind::Environment, Asset};
		}
		if (Cast<WTexture>(Asset) != nullptr)
		{
			OutError = DescribePictureNotPlaced(AssetPath);
		}
		else if (Cast<WMaterial>(Asset) != nullptr)
		{
			OutError = DescribeMaterialNotPlaced(AssetPath);
		}
		else
		{
			// The asset manager loads no other class of asset today; one that it learns to load is refused here until
			// Asset.Place knows what to make of it.
			OutError = std::format(
				"\"{}\" cannot be placed: a model, a mesh, an environment or a prefab is what is placed in a scene.",
				AssetPath);
		}
		return std::nullopt;
	}

	FCommandResult PlaceAsset(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const std::string& AssetPath = Arguments.GetString("Asset");
		std::string Error;
		const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
		if (!Path.has_value())
		{
			return FCommandResult::Failure(std::format("The asset cannot be placed: {}.", Error));
		}
		if (Editor.GetProject() == nullptr && !FAssetManager::IsBuiltInFile(Path->File))
		{
			return FCommandResult::Failure(std::string(NoProjectError));
		}

		// Everything is checked before anything is made.
		const bool bHasNormal = Arguments.Has("Normal");
		if (bHasNormal && !Arguments.Has("Location"))
		{
			return FCommandResult::Failure(
				"Normal says which way the surface at Location faces, and is given only with Location.");
		}
		FVector Location(0.0);
		if (Arguments.Has("Location") && !FCommandVectors::ReadPosition(Arguments, "Location", Location, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}
		std::optional<FVector> Normal;
		if (bHasNormal)
		{
			FVector Direction(0.0);
			if (!FCommandVectors::ReadDirection(Arguments, "Normal", Direction, Error))
			{
				return FCommandResult::Failure(std::move(Error));
			}
			Normal = Direction;
		}
		WEntity* Parent = nullptr;
		if (Arguments.Has("Parent"))
		{
			Parent = FCommandTargets::FindEntity(Editor, Arguments.GetInteger("Parent"), Error);
			if (Parent == nullptr)
			{
				return FCommandResult::Failure(std::move(Error));
			}
		}
		const std::optional<FPlaceable> Placeable = FindPlaceable(Editor, AssetPath, *Path, Error);
		if (!Placeable.has_value())
		{
			return FCommandResult::Failure(std::move(Error));
		}

		// What is placed is made at the root of the scene at the origin, unturned and at its own size, or for a prefab
		// turned and sized as its root was saved, where the room that its meshes take up in the world is the box of
		// what it shows, and the box of a mesh is its own.
		WScene& Scene = Editor.GetScene();
		std::vector<std::string> Warnings;
		WEntity* Placed = nullptr;
		FBox Bounds;
		if (Placeable->Kind == EContentKind::Model)
		{
			Placed = FGltfImporter::Import(FAssetManager::GetPathOfAssetFile(Path->File), Scene, Error, &Warnings);
			if (Placed == nullptr)
			{
				return FCommandResult::Failure(std::format("The file was not placed: {}.", Error));
			}
			FEntityMeshBounds::Add(*Placed, Bounds);
		}
		else if (Placeable->Kind == EContentKind::Prefab)
		{
			const WPrefab* const Prefab = Cast<WPrefab>(Placeable->Asset);
			WW_CHECKF(Prefab != nullptr, "A prefab file held another asset: '{}'", AssetPath);
			// A prefab that was loaded has a document, and the scene and the identity are ones that a spawn takes.
			Placed = FSceneSerializer::SpawnPrefab(*Prefab, Scene, FTransform(), nullptr, Error, &Warnings);
			WW_CHECKF(Placed != nullptr, "A loaded prefab was refused a spawn: '{}': {}", AssetPath, Error);
			FEntityMeshBounds::Add(*Placed, Bounds);
		}
		else
		{
			Placed = Scene.CreateEntity(FAssetPlacement::GetEntityName(*Path, Placeable->Kind));
			WW_CHECKF(Placed != nullptr, "A scene refused an entity at its root: '{}'", AssetPath);
			if (WStaticMesh* const Mesh = Cast<WStaticMesh>(Placeable->Asset))
			{
				WStaticMeshComponent* const Component = Placed->AddComponent<WStaticMeshComponent>();
				WW_CHECKF(Component != nullptr, "An entity refused a static mesh component: '{}'", AssetPath);
				Component->Mesh = Mesh;
				const FBox3f& MeshBounds = Mesh->GetBounds();
				if (!MeshBounds.bIsEmpty)
				{
					Bounds.Add(FVector(MeshBounds.Min));
					Bounds.Add(FVector(MeshBounds.Max));
				}
			}
			else
			{
				WSkyLightComponent* const Component = Placed->AddComponent<WSkyLightComponent>();
				WW_CHECKF(Component != nullptr, "An entity refused a sky light component: '{}'", AssetPath);
				Component->Environment = Cast<WEnvironmentMap>(Placeable->Asset);
			}
		}

		FTransform Transform = Placed->GetRelativeTransform();
		Transform.Location = FAssetPlacement::FindRestingLocation(Bounds, Location, Normal);
		Placed->SetRelativeTransform(Transform);
		// The parent is of this scene, and the new entity is the ancestor of nothing.
		if (Parent != nullptr)
		{
			const bool bIsAttached = Placed->SetParent(Parent, ETransformRule::KeepRelative);
			WW_CHECKF(bIsAttached, "A new entity was refused the parent {}: '{}'", Parent->GetId(), AssetPath);
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Id", Placed->GetId());
		Value.SetMember("Warnings", MakeStringList(Warnings));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult CaptureAsset(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const std::string& AssetPath = Arguments.GetString("Asset");
		const int64 Size = Arguments.Has("Size") ? Arguments.GetInteger("Size") : DefaultAssetPictureSize;
		if (Size < 1 || Size > FAssetPictures::MaxSize)
		{
			return FCommandResult::Failure(
				std::format("Size must be from 1 to {} pixels, and {} was given.", FAssetPictures::MaxSize, Size));
		}
		std::filesystem::path File;
		std::string Error;
		if (!FCommandPicture::ReadPath(Arguments, File, Error))
		{
			return FCommandResult::Failure(std::move(Error));
		}

		// Without a project only what the engine has built in can be shown, and a scene, which is no asset, has no
		// picture of its own: both are said before anything is loaded.
		const std::optional<FAssetPath> Path = FAssetPath::Parse(AssetPath, Error);
		if (Path.has_value())
		{
			if (Editor.GetProject() == nullptr && !FAssetManager::IsBuiltInFile(Path->File))
			{
				return FCommandResult::Failure(std::string(NoProjectError));
			}
			if (FFileHelper::PathToUtf8(FFileHelper::PathFromUtf8(Path->File).extension()) ==
				FSceneSerializer::FileExtension)
			{
				return FCommandResult::Failure(
					std::format("\"{}\" is a scene, which has no picture of its own: open it with Scene.Open and take "
								"one with Viewport.Capture.",
						Path->File));
			}
		}

		FImage Picture;
		const EAssetPictureResult Result =
			Editor.GetAssetPictures().Draw(Editor.GetGraphics(), AssetPath, static_cast<int32>(Size), Picture, Error);
		// An agent that asks for a picture and gets none is told why, also where the asset shows nothing.
		if (Result != EAssetPictureResult::Drawn)
		{
			return FCommandResult::Failure(std::move(Error));
		}
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Asset", AssetPath);
		Value.SetMember("Width", Picture.GetWidth());
		Value.SetMember("Height", Picture.GetHeight());
		return FCommandPicture::Finish(Editor, Picture, File, std::move(Value));
	}
}

void FAssetCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Asset.Import",
			"Copies a model (.gltf, .glb), a picture (.png, .jpg, .jpeg), an environment (.hdr), a material "
			"(.wwmaterial), a sound (.wav, .flac) or a prefab (.wwprefab) into the content directory of the project, "
			"with the files a .gltf file keeps its data in, and loads it. A prefab is copied alone: the assets that "
			"it names are not copied with it. Replaces no file of the project: a file that a .gltf file "
			"keeps its data in and that the project has already, byte for byte, is shared with it. Returns the file's "
			"name in the project, the path and class of every asset in it, and what was left out, such as a texture "
			"of a material that the project does not have.",
			{FCommandParameter::Required(
				 "Source", ECommandArgumentType::String, "The file to import, anywhere on this machine."),
				FCommandParameter::Optional("Folder",
					ECommandArgumentType::String,
					"The folder of the content directory to put it in, for example \"Models\". The content directory "
					"itself if left out or empty.")},
			ECommandEffect::LeavesScene},
		ImportAsset);

	Registry.Register(
		{"Asset.List",
			"Returns the asset files of the project, every model, picture, environment, material, sound and prefab in "
			"its content directory, and the files of assets that the engine has built in, such as \"Engine/Shapes\" "
			"with a cube, a sphere and a plane. By name, in the order of the names. A file whose name no text can hold "
			"is left out, and a warning in the log says where it is. Without a project, the built-in ones alone.",
			{},
			ECommandEffect::LeavesScene},
		ListAssets);

	Registry.Register(
		{"Asset.ListFolders",
			"Returns the folders of the project's content directory, empty ones included, as paths relative to it with "
			"forward slashes, such as \"Models/Props\", in the order of the names: what Asset.Import's Folder and the "
			"paths of assets name. A link to a folder is neither listed nor followed, and a folder whose name no text "
			"can hold is left out with what is in it, which a warning in the log says.",
			{},
			ECommandEffect::LeavesScene},
		ListFolders);

	Registry.Register(
		{"Asset.Describe",
			"Returns the path and class of every asset in a file of the project or in a built-in file, and what was "
			"left out when the file was loaded. The paths are what the properties of components take, with "
			"Object.SetProperty: \"Engine/Shapes#Cube\" as the Mesh of a WStaticMeshComponent shows a cube.",
			{FCommandParameter::Required("File",
				ECommandArgumentType::String,
				"The file's name as Asset.List returns it, for example \"Models/Crate.glb\" or \"Engine/Shapes\".")},
			ECommandEffect::LeavesScene},
		DescribeAsset);

	Registry.Register(
		{"Asset.GetProperties",
			"Returns what an asset is: its path, its class, whether the editor has changes of it that are not saved "
			"yet (\"Unsaved\"), the values of its saved properties, and what was left out when its file was loaded. "
			"A texture is given as its asset path, and no texture as null. Any asset can be read: a material that is "
			"a file of its own, a material of a model, and without a project the shapes that the engine has "
			"built in. For a sound also how long it is in seconds, its channels and "
			"the samples of each in a second (\"Sound\").",
			{FCommandParameter::Required("Asset",
				ECommandArgumentType::String,
				"The asset's path, as Asset.Describe returns it, for example \"Materials/Brick.wwmaterial\" or "
				"\"Models/Crate.glb#Materials/0\".")},
			ECommandEffect::LeavesScene},
		GetAssetProperties);

	Registry.Register(
		{"Asset.CreateMaterial",
			"Makes a material in the project: a file of its own in the content directory, with the values of a new "
			"material (white, not a metal, roughness 0.5, no textures). Returns the file's name, which is the "
			"material's asset path, as Asset.Import returns it. That path is what the Material of a "
			"WStaticMeshComponent takes, with Object.SetProperty, and Asset.SetProperty changes its values. Nothing "
			"of the project is replaced, and Edit.Undo does not take the file away.",
			{FCommandParameter::Required("Path",
				ECommandArgumentType::String,
				"Where in the content directory the material's file is to be: a name that ends in \".wwmaterial\", "
				"for example \"Materials/Brick.wwmaterial\". Folders that are not there are made.")},
			ECommandEffect::LeavesScene},
		CreateMaterial);

	Registry.Register(
		{"Asset.CreatePrefab",
			"Makes a prefab in the project: a file of its own in the content directory that holds an entity with "
			"everything below it, which Asset.Place puts into a scene as often as it is wanted. The entity is the "
			"prefab's root, kept with the rotation and the scale that it has in the world and at no place. A reference "
			"to an entity or component outside the tree is kept as null, with a warning. A tree with a component whose "
			"class is missing is refused. Returns the file's name, which is the prefab's asset path, and the warnings "
			"(\"Warnings\"). Replaces a file of the project only with Overwrite, which gives a prefab that is loaded "
			"from the file what the file now holds; neither the making nor the writing over is undone by Edit.Undo, "
			"and what was placed from a prefab before stays as it is.",
			{FCommandParameter::Required("Entity",
				 ECommandArgumentType::Integer,
				 "The identifier of the entity that becomes the prefab's root."),
				FCommandParameter::Required("Path",
					ECommandArgumentType::String,
					"Where in the content directory the prefab's file is to be: a name that ends in \".wwprefab\", for "
					"example \"Prefabs/Crate.wwprefab\", spelt as the project spells the folders that are there. "
					"Folders that are not there are made."),
				FCommandParameter::Optional("Overwrite",
					ECommandArgumentType::Boolean,
					"True to write over a file that is there. False if left out: a file that is there is refused.")},
			ECommandEffect::LeavesScene,
			ECommandWhilePlaying::Refused},
		CreatePrefab);

	Registry.Register(
		{"Asset.CreateFolder",
			"Makes a folder in the content directory of the project, and the folders above it that are not there. "
			"Returns its path, which Asset.Import's Folder and the paths of assets take. Nothing of the project is "
			"replaced, and Edit.Undo does not take the folder away.",
			{FCommandParameter::Required("Path",
				ECommandArgumentType::String,
				"The folder to make, relative to the content directory with forward slashes, for example "
				"\"Models/Props\", spelt as the project spells the folders that are there.")},
			ECommandEffect::LeavesScene},
		CreateFolder);

	Registry.Register(
		{"Asset.SetProperty",
			"Changes the value of one property of a material that is a file of its own, as Asset.CreateMaterial "
			"makes it. Everything that uses the material shows the change at once. The change is kept in the editor "
			"until Asset.Save writes it to the material's file, and Edit.Undo takes it back.",
			{FCommandParameter::Required("Asset",
				 ECommandArgumentType::String,
				 "The asset path of a material that is a file of its own, for example \"Materials/Brick.wwmaterial\"."),
				FCommandParameter::Required("Property",
					ECommandArgumentType::String,
					"The name of the property, as Asset.GetProperties lists it."),
				FCommandParameter::Required("Value",
					ECommandArgumentType::Json,
					"The new value, in the form Asset.GetProperties returns it: a colour is [R, G, B, A] in linear "
					"light, a texture is the asset path of a picture, with \"#Linear\" for a data texture such as a "
					"normal map, and null is no texture.")},
			ECommandEffect::ChangesAssets,
			ECommandWhilePlaying::Refused},
		SetAssetProperty);

	Registry.Register(
		{"Asset.Save",
			"Writes a material to its file, if the file does not say what the material is: it was changed with "
			"Asset.SetProperty since it was last written, or its file is gone. Returns the material's path and "
			"whether the file was written (\"Written\"). It is no step of the history.",
			{FCommandParameter::Required(
				"Asset", ECommandArgumentType::String, "The asset path of a material that is a file of its own.")},
			ECommandEffect::LeavesScene},
		SaveAsset);

	Registry.Register(
		{"Asset.Place",
			"Puts an asset into the scene, or during a game into the game's copy, as a new entity, unturned and at its "
			"own size, or for a prefab turned and sized as its root was saved, and returns the entity's identifier and "
			"what was left out. A model, a .gltf or .glb file, is an entity named after the file, with the model's "
			"nodes as its descendants and its meshes and materials on their components; a mesh, of a model or one that "
			"the engine has built in, is an entity with a WStaticMeshComponent that shows it, named after the model's "
			"file or after the shape; an environment, an .hdr file, is an entity called \"Sky Light\" with a "
			"WSkyLightComponent whose Environment it is; a prefab, a .wwprefab file, is a copy of its tree of "
			"entities, whose root keeps the name, the rotation and the scale that the prefab saved it with, and its "
			"warnings are those of the copy. A scene is lit by the first of its sky lights that is visible, brighter "
			"than nothing and has an environment: placed after one that lights the scene already, the new one changes "
			"nothing, and Object.SetProperty gives that one the environment instead. The entity's origin goes to "
			"Location. With Normal as well, the entity rests on the surface there instead: it is moved along Normal "
			"until the box of what it shows touches the surface at Location, with the middle of the box over Location, "
			"as a thing put down on a floor, against a wall or below a ceiling is. Pictures, materials, sounds and "
			"scenes are not placed.",
			{FCommandParameter::Required("Asset",
				 ECommandArgumentType::String,
				 "The asset's path, as Asset.List and Asset.Describe give it: \"Models/Crate.glb\" for a whole model, "
				 "\"Models/Crate.glb#Meshes/0/Primitives/0\" or \"Engine/Shapes#Cube\" for a mesh, "
				 "\"Skies/Evening.hdr\" for an environment, \"Prefabs/Crate.wwprefab\" for a prefab. Without a "
				 "project, only what the engine has built in."),
				FCommandParameter::Optional("Parent",
					ECommandArgumentType::Integer,
					"The identifier of the entity to attach the new entity to; Location and Normal are then in that "
					"entity's space. At the root of the scene if left out."),
				FCommandParameter::Optional("Location",
					ECommandArgumentType::Json,
					"Where to put it, as [x, y, z] in metres, in the world or in the space of Parent: the new "
					"entity's origin, or with Normal the point of the surface that it rests on. The origin if left "
					"out."),
				FCommandParameter::Optional("Normal",
					ECommandArgumentType::Json,
					"Which way the surface at Location faces, as [x, y, z] of any length but zero: [0, 1, 0] for a "
					"floor, [0, -1, 0] for a ceiling, [1, 0, 0] for a wall that faces along X. Only with Location. "
					"What shows nothing, as a sky light, keeps its origin at Location.")}},
		PlaceAsset);

	Registry.Register(
		{"Asset.Capture",
			"Draws a picture of an asset and returns it as a PNG image, or writes it to Path instead. A picture or an "
			"environment is shown from its own pixels, flat and with its proportions, made smaller if it is larger "
			"than Size, and an environment with as much of its light as a display shows. A material is shown on a "
			"ball, a mesh in grey, a whole model as Asset.Place would place it and a prefab as a copy of its tree, its "
			"root with the rotation and the scale that the prefab saved, each lit on a stage of its own and "
			"seen from in front, to the side and above. A sound is shown as its waveform, Size wide and half as "
			"high: in each column a line from the lowest to the highest of the samples of the time that the column "
			"stands for, of all its channels, with 1 at the top edge and -1 at the bottom, so that silence is a "
			"line across the middle. It shows an asset without putting it into the scene, changes nothing, and works "
			"while a game plays. Returns the asset and the size of the picture. A material, a mesh, a model or a "
			"prefab needs Vulkan 1.3, on a graphics card or in software; the first such picture opens it, which takes "
			"a moment.",
			{FCommandParameter::Required("Asset",
				 ECommandArgumentType::String,
				 "The asset's path, as Asset.Describe returns it, or the file of a whole model: \"Models/Crate.glb\", "
				 "\"Models/Crate.glb#Materials/0\", \"Materials/Brick.wwmaterial\", \"Textures/Wood.png\", "
				 "\"Sounds/Click.wav\", \"Prefabs/Crate.wwprefab\" or \"Engine/Shapes#Cube\"."),
				FCommandParameter::Optional("Size",
					ECommandArgumentType::Integer,
					"How large the picture is at most either way, in pixels, from 1 to 1024. 256 if left out. A "
					"material, a mesh, a model and a copy of a prefab are drawn this size, square; a picture and an "
					"environment keep their proportions and are never enlarged; a sound is this wide and half as "
					"high."),
				FCommandParameter::Optional(
					"Path", ECommandArgumentType::String, std::string(FCommandPicture::PathDescription))},
			ECommandEffect::LeavesScene},
		CaptureAsset);
}
