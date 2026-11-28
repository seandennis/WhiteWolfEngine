#include "Ui/ImportQueue.h"

#include "Commands/CommandResult.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Project/Project.h"
#include "Rendering/GltfImporter.h"
#include "Ui/UiCommands.h"
#include "Ui/UiRequests.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <system_error>

namespace
{
	/** Returns a path as it is compared with others: whole, and with what leads elsewhere followed where it can be. */
	std::filesystem::path MakeComparable(const std::filesystem::path& Path)
	{
		std::error_code ErrorCode;
		const std::filesystem::path Canonical = std::filesystem::weakly_canonical(Path, ErrorCode);
		return ErrorCode ? Path.lexically_normal() : Canonical;
	}

	/** Sorts paths in the order of their text, which is the same on every system. */
	void SortByText(std::vector<std::filesystem::path>& Paths)
	{
		std::ranges::sort(Paths,
			[](const std::filesystem::path& Left, const std::filesystem::path& Right)
			{ return FFileHelper::PathToUtf8(Left) < FFileHelper::PathToUtf8(Right); });
	}

	/** Says that files that waited are given up, because the project they were dropped for is no longer open. */
	void LogGivenUp(std::size_t Count)
	{
		WW_LOG(LogEditor,
			Warning,
			"{} of the files that were dropped were not imported: they were dropped for a project that is no longer "
			"open.",
			Count);
	}
}

void FImportQueue::Add(const FEditor& Editor, const std::vector<std::string>& Files, const std::string& Folder)
{
	const FProject* const Project = Editor.GetProject();
	WW_CHECKF(Project != nullptr, "Files are added to be imported only while a project is open");
	// What waits for another project is given up first: it would not be imported anyway.
	if (!Waiting.empty() && Project->GetContentDirectory() != ContentDirectory)
	{
		LogGivenUp(Waiting.size());
		Clear();
	}

	// Models first: a picture that a model brings along, imported before it by itself, would keep the model out.
	std::vector<std::filesystem::path> Models;
	std::vector<std::filesystem::path> Others;
	for (const std::string& File : Files)
	{
		const std::filesystem::path Source = FFileHelper::PathFromUtf8(File);
		std::error_code ErrorCode;
		if (std::filesystem::is_directory(Source, ErrorCode))
		{
			WW_LOG(LogEditor,
				Warning,
				"\"{}\" was not imported: it is a folder, and the files in it are imported by dropping them.",
				File);
			continue;
		}
		(FGltfImporter::IsGltfFile(Source) ? Models : Others).push_back(Source);
	}
	if (Models.empty() && Others.empty())
	{
		return;
	}
	SortByText(Models);
	SortByText(Others);

	if (Waiting.empty())
	{
		ContentDirectory = Project->GetContentDirectory();
	}
	for (const std::vector<std::filesystem::path>* const Group : {&Models, &Others})
	{
		for (const std::filesystem::path& Source : *Group)
		{
			Waiting.push_back({Source, Folder});
			++FileCount;
		}
	}
	bWaitsToBeShown = true;
}

void FImportQueue::ImportNext(FEditor& Editor, FUiRequests& Requests)
{
	if (Waiting.empty())
	{
		return;
	}
	const FProject* const Project = Editor.GetProject();
	if (Project == nullptr || Project->GetContentDirectory() != ContentDirectory)
	{
		LogGivenUp(Waiting.size());
		Clear();
		return;
	}
	// The frame after files were added shows how many wait, and the import that holds the window up comes in the next.
	if (bWaitsToBeShown)
	{
		bWaitsToBeShown = false;
		return;
	}

	const FImport Next = Waiting.front();
	Waiting.pop_front();
	++DoneCount;
	const FCommandResult Result = FUiCommands::ImportFile(Editor, FFileHelper::PathToUtf8(Next.Source), Next.Folder);
	if (Result.HasSucceeded())
	{
		// The command names the file in the project.
		const FJsonValue* const File = Result.GetValue().FindMember("File");
		WW_CHECK(File != nullptr && File->IsString());
		LastImported = File->GetString();
		LeaveOutBroughtAlong(Next);
	}

	if (Waiting.empty())
	{
		if (!LastImported.empty())
		{
			Requests.ImportedToSelect = LastImported;
		}
		Clear();
	}
}

std::optional<FImportQueue::FProgress> FImportQueue::GetProgress() const
{
	if (FileCount == 0)
	{
		return std::nullopt;
	}
	return FProgress{DoneCount, FileCount};
}

void FImportQueue::LeaveOutBroughtAlong(const FImport& Model)
{
	// The command read the model already, and copied what it names. It is read once more, in its own frame, only if it
	// is a glTF model (.gltf or .glb) and files wait for its folder: what else waits cannot be what it brought along.
	// One that cannot be read again, because it was changed since, leaves the files to be imported by themselves, each
	// with what the command says of it.
	const bool bHasFilesForFolder =
		std::ranges::any_of(Waiting, [&Model](const FImport& Import) { return Import.Folder == Model.Folder; });
	std::vector<std::string> ExternalFiles;
	std::string Error;
	if (!bHasFilesForFolder || !FGltfImporter::IsGltfFile(Model.Source) ||
		!FGltfImporter::GetExternalFiles(Model.Source, ExternalFiles, Error))
	{
		return;
	}
	std::vector<std::filesystem::path> BroughtAlong;
	for (const std::string& ExternalFile : ExternalFiles)
	{
		BroughtAlong.push_back(MakeComparable(Model.Source.parent_path() / FFileHelper::PathFromUtf8(ExternalFile)));
	}

	const std::size_t LeftOutCount = std::erase_if(Waiting,
		[&Model, &BroughtAlong](const FImport& Import)
		{
			return Import.Folder == Model.Folder &&
				std::ranges::find(BroughtAlong, MakeComparable(Import.Source)) != BroughtAlong.end();
		});
	DoneCount += static_cast<int32>(LeftOutCount);
}

void FImportQueue::Clear()
{
	Waiting.clear();
	DoneCount = 0;
	FileCount = 0;
	bWaitsToBeShown = false;
	LastImported.clear();
}
