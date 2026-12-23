#include "Scripting/TestGameModules.h"

#include "Core/FileHelper.h"
#include "Core/FileStamp.h"
#include "Object/GarbageCollector.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModuleStamp.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <optional>

std::filesystem::path FTestGameModules::GetBuiltDirectory(std::string_view Name)
{
	const std::filesystem::path Directory =
		FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestGameModules" / FFileHelper::PathFromUtf8(Name);
	REQUIRE_MESSAGE(std::filesystem::is_regular_file(GetStampFile(Directory)), "the test game modules are not built");
	return Directory;
}

std::filesystem::path FTestGameModules::GetLibraryFile(const std::filesystem::path& Directory)
{
	return Directory / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(FGameModule::LibraryName));
}

std::filesystem::path FTestGameModules::GetStampFile(const std::filesystem::path& Directory)
{
	return Directory / "WhiteWolfGame.wwmodule";
}

void FTestGameModules::CopyBuilt(std::string_view Name, const std::filesystem::path& Directory)
{
	const std::filesystem::path BuiltDirectory = GetBuiltDirectory(Name);
	std::filesystem::create_directories(Directory);
	std::filesystem::copy_file(GetLibraryFile(BuiltDirectory), GetLibraryFile(Directory));
	std::filesystem::copy_file(GetStampFile(BuiltDirectory), GetStampFile(Directory));
	std::filesystem::last_write_time(
		GetLibraryFile(Directory), std::filesystem::last_write_time(GetLibraryFile(BuiltDirectory)));
}

FGameModuleStamp FTestGameModules::ReadStamp(const std::filesystem::path& Directory)
{
	std::string Error;
	const std::optional<FGameModuleStamp> Stamp = FGameModuleStamp::LoadFromFile(GetStampFile(Directory), Error);
	REQUIRE_MESSAGE(Stamp.has_value(), Error);
	return *Stamp;
}

void FTestGameModules::WriteStamp(const FGameModuleStamp& Stamp, const std::filesystem::path& Directory)
{
	std::string Error;
	const bool bIsWritten = FFileHelper::SaveStringToFile(Stamp.ToText(), GetStampFile(Directory), Error);
	REQUIRE_MESSAGE(bIsWritten, Error);
}

void FTestGameModules::StampLibrary(const std::filesystem::path& Directory)
{
	const FFileStamp LibraryStamp = FFileStamp::Read(GetLibraryFile(Directory));
	FGameModuleStamp Stamp = ReadStamp(Directory);
	Stamp.LibrarySize = LibraryStamp.Size;
	Stamp.LibraryWriteTimeSeconds = LibraryStamp.GetWriteTimeSeconds();
	WriteStamp(Stamp, Directory);
}

FScopedGameModule::FScopedGameModule(
	const std::filesystem::path& BuiltDirectory, const std::filesystem::path& LoadDirectory)
{
	std::string Error;
	Module = FGameModule::Load(BuiltDirectory, LoadDirectory, Error);
	REQUIRE_MESSAGE(Module != nullptr, Error);
	CHECK(Error.empty());
}

FScopedGameModule::~FScopedGameModule()
{
	if (!Module->GetClasses().empty())
	{
		Module->LetGo();
		FGarbageCollector::CollectGarbage();
		std::string Error;
		const bool bIsUnloaded = Module->Unload(Error);
		CHECK_MESSAGE(bIsUnloaded, Error);
	}
}

void FScopedGameModule::Unload()
{
	std::string Error;
	const bool bIsUnloaded = Module->Unload(Error);
	REQUIRE_MESSAGE(bIsUnloaded, Error);
	CHECK(Error.empty());
}

std::string FScopedGameModule::FindUnloadError() const
{
	std::string Error;
	const std::size_t ClassCount = Module->GetClasses().size();
	const bool bIsUnloaded = Module->Unload(Error);
	REQUIRE_FALSE(bIsUnloaded);
	CHECK(Module->GetClasses().size() == ClassCount);
	return Error;
}
