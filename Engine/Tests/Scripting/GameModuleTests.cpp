#include "Scripting/GameModule.h"

#include "Assets/AssetReferenceContext.h"
#include "Core/FileHelper.h"
#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Logging/Log.h"
#include "Logging/LogMessage.h"
#include "Logging/LogSink.h"
#include "Logging/MemoryLogSink.h"
#include "Object/Class.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Object/WeakObjectPtr.h"
#include "Platform/NativeLibrary.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Reflection/Function.h"
#include "Reflection/ObjectProperties.h"
#include "Reflection/Property.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "Scripting/GameModuleStamp.h"
#include "Scripting/TestGameModules.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"
#include "TestSupport/TestDirectoryListing.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace
{
	/** The classes of the game module First. */
	const std::vector<std::string>& GetFirstClassNames()
	{
		static const std::vector<std::string> Names = {"WTestGameCounter",
			"WTestGameFastMover",
			"WTestGameMover",
			"WTestGameOnlyFirst",
			"WTestGameRootedObject",
			"WTestGameRooter"};
		return Names;
	}

	/** Returns the names of a module's classes, in order. */
	std::vector<std::string> FindClassNames(const FGameModule& Module)
	{
		std::vector<std::string> Names;
		for (const WClass* const Class : Module.GetClasses())
		{
			Names.push_back(Class->GetName());
		}
		std::ranges::sort(Names);
		return Names;
	}

	/** Returns whether a registered class has one of some names. */
	bool IsAnyClassRegistered(const std::vector<std::string>& Names)
	{
		return std::ranges::any_of(Names, [](const std::string& Name) { return WClass::FindByName(Name) != nullptr; });
	}

	/** Returns the saved properties of a new object of the class with a name, as compact JSON. */
	std::string DescribeNewObject(std::string_view ClassName)
	{
		WClass* const Class = WClass::FindByName(ClassName);
		REQUIRE(Class != nullptr);
		FAssetReferenceContext Context;
		return FJsonWriter::Write(FObjectProperties::Export(*NewObject(Class), Context), EJsonFormat::Compact);
	}

	/** Calls a function without parameters of an object's class by its name, as a node calls it. */
	void CallFunction(WObject& Target, std::string_view Name, void* ReturnValue = nullptr)
	{
		const FFunction* const Function = Target.GetClass()->FindFunction(Name);
		REQUIRE(Function != nullptr);
		Function->Invoke(&Target, {}, ReturnValue);
	}

	/** Returns how many messages the sinks that a WTestGameRooter added have been given. */
	int32 CountSinkMessages(WObject& Rooter)
	{
		int32 Count = -1;
		CallFunction(Rooter, "CountSinkMessages", &Count);
		return Count;
	}

	/** Returns how many objects a module let go of, and of which class, as "2 of WTestGameMover (1 rooted)". */
	std::vector<std::string> DescribeObjects(const FGameModuleRemains& Remains, const FGameModule& Module)
	{
		REQUIRE(Remains.Objects.size() == Module.GetClasses().size());
		std::vector<std::string> Texts;
		for (std::size_t Index = 0; Index < Remains.Objects.size(); ++Index)
		{
			if (Remains.Objects[Index].ObjectCount > 0)
			{
				Texts.push_back(std::format("{} of {} ({} rooted)",
					Remains.Objects[Index].ObjectCount,
					Module.GetClasses()[Index]->GetName(),
					Remains.Objects[Index].RootedObjectCount));
			}
		}
		return Texts;
	}

	/** Returns the number that the directory of a loaded module's copy is called. */
	int64 GetCopyNumber(const FGameModule& Module)
	{
		return std::stoll(Module.GetLoadedFile().parent_path().filename().string());
	}

	void WriteText(const std::filesystem::path& File, std::string_view Text)
	{
		std::string Error;
		const bool bIsWritten = FFileHelper::SaveStringToFile(Text, File, Error);
		REQUIRE_MESSAGE(bIsWritten, Error);
	}

	/**
	 * Writes the descriptor of a plugin that names classes, in the order given, into a directory of descriptors, and a
	 * file of text where its library belongs, in the directory above, which the system cannot load.
	 */
	void WritePluginWithClasses(const std::filesystem::path& Directory,
		std::string_view PluginName,
		const std::vector<std::string_view>& ClassNames)
	{
		std::string Classes;
		for (const std::string_view ClassName : ClassNames)
		{
			Classes += std::format("{}\"{}\"", Classes.empty() ? "" : ", ", ClassName);
		}
		WriteText(Directory / FFileHelper::PathFromUtf8(std::format("{}.wwplugin", PluginName)),
			std::format(R"({{"Format": "WhiteWolfPlugin", "Version": 1, "Name": "{}", "PluginVersion": "1.0.0", )"
						R"("Dependencies": [], "Classes": [{}]}})",
				PluginName,
				Classes));
		WriteText(Directory.parent_path() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName(PluginName)),
			"This is no library.\n");
	}

	/** Writes such a plugin that names one class. */
	void WritePluginWithClass(
		const std::filesystem::path& Directory, std::string_view PluginName, std::string_view ClassName)
	{
		WritePluginWithClasses(Directory, PluginName, {ClassName});
	}

	std::string ReadText(const std::filesystem::path& File)
	{
		std::string Text;
		std::string Error;
		const bool bIsRead = FFileHelper::LoadFileToString(File, Text, Error);
		REQUIRE_MESSAGE(bIsRead, Error);
		return Text;
	}

	/** The texts of the warnings that a capture saw logged to LogGameModule, in order. */
	std::vector<std::string> FindModuleWarnings(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Warnings;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogGameModule" && Message.Verbosity == ELogVerbosity::Warning)
			{
				Warnings.push_back(Message.Text);
			}
		}
		return Warnings;
	}

	/** Returns how many sinks of the game module Eager a capture saw destroyed: each logs a line as it goes. */
	std::ptrdiff_t CountSinksGone(const FScopedLogCapture& Capture)
	{
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		return std::ranges::count(Messages, "A sink of the game module Eager is gone", &FLogMessage::Text);
	}

#if defined(_WIN32)
	/** The texts of the messages that a capture saw logged of the removal of copies, in order. */
	std::vector<std::string> FindRemovalMessages(const FScopedLogCapture& Capture)
	{
		std::vector<std::string> Texts;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Category == "LogGameModule" &&
				Message.Text.find("copy of a game module in '") != std::string::npos)
			{
				Texts.push_back(Message.Text);
			}
		}
		return Texts;
	}

	/** Returns how the message begins that says that the removal of a copy waits. */
	std::string DescribeWaiting(const std::filesystem::path& Directory)
	{
		return std::format("Waiting to remove the copy of a game module in '{}': ", FFileHelper::PathToUtf8(Directory));
	}

	/** Closes a file as soon as the log says that a removal waits, as the program does that had it open. */
	class FTestFileClosingSink final : public ILogSink
	{
	public:
		explicit FTestFileClosingSink(std::ifstream& InFile)
			: File(InFile)
		{
		}

		void Write(const FLogMessage& Message) override
		{
			if (Message.Category == "LogGameModule" && Message.Text.starts_with("Waiting to remove "))
			{
				File.close();
			}
		}

	private:
		std::ifstream& File;
	};

	/** A sink that is in the log for as long as this object lives. */
	class FScopedLogSink
	{
	public:
		explicit FScopedLogSink(std::shared_ptr<ILogSink> InSink)
			: Sink(std::move(InSink))
		{
			FLog::AddSink(Sink);
		}

		~FScopedLogSink()
		{
			FLog::RemoveSink(Sink);
		}

		FScopedLogSink(const FScopedLogSink&) = delete;
		FScopedLogSink& operator=(const FScopedLogSink&) = delete;

	private:
		std::shared_ptr<ILogSink> Sink;
	};
#endif

	/**
	 * A temporary directory with a built module to change, "Built", and a load directory, "Load", that holds what an
	 * earlier copy left in it.
	 */
	struct FModulePlace
	{
		explicit FModulePlace(std::string_view ModuleName = "First")
		{
			FTestGameModules::CopyBuilt(ModuleName, Built);
			WriteText(FTestGameModules::GetLibraryFile(Load / "2"), "earlier");
		}

		FScopedTempDirectory Directory;
		std::filesystem::path Built = Directory.GetPath() / "Built";
		std::filesystem::path Load = Directory.GetPath() / "Load";
	};

	/**
	 * Loads the module of a place, which has to be refused with nothing registered that was not and the load directory
	 * as it was, and returns the reason.
	 */
	std::string FindLoadError(const FModulePlace& Place)
	{
		const std::vector<std::string> EntriesBefore = ListTestDirectory(Place.Load);
		const std::size_t ClassCountBefore = WClass::GetAllClasses().size();
		std::string Error;

		const std::unique_ptr<FGameModule> Module = FGameModule::Load(Place.Built, Place.Load, Error);

		if (Module != nullptr)
		{
			// Not to leave the classes for the tests after this one.
			std::string UnloadError;
			Module->Unload(UnloadError);
		}
		REQUIRE(Module == nullptr);
		CHECK(ListTestDirectory(Place.Load) == EntriesBefore);
		CHECK(WClass::GetAllClasses().size() == ClassCountBefore);
		return Error;
	}

	/** Returns the reason why CheckBuild refuses the module in a directory, or nothing if it does not. */
	std::string FindCheckError(const std::filesystem::path& BuiltDirectory, const FGameModule* Replaced = nullptr)
	{
		std::string Error;
		const bool bIsFit = FGameModule::CheckBuild(BuiltDirectory, Replaced, Error);
		CHECK(bIsFit == Error.empty());
		return Error;
	}

	/** Changes the stamp of the module of a place. */
	void ChangeStamp(const FModulePlace& Place, const std::function<void(FGameModuleStamp&)>& Change)
	{
		FGameModuleStamp Stamp = FTestGameModules::ReadStamp(Place.Built);
		Change(Stamp);
		FTestGameModules::WriteStamp(Stamp, Place.Built);
	}
}

TEST_SUITE("FGameModule")
{
	TEST_CASE("Load registers the classes of a module from a copy with its files, whose objects can be made")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Built = FTestGameModules::GetBuiltDirectory("First");
		const std::filesystem::path LoadDirectory = Directory.GetPath() / "New" / "Load";
		REQUIRE_FALSE(IsAnyClassRegistered(GetFirstClassNames()));

		const FScopedGameModule Module(Built, LoadDirectory);

		CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
		const std::filesystem::path LoadedFile = Module.Get().GetLoadedFile();
		CHECK(LoadedFile.parent_path().parent_path() == LoadDirectory);
		CHECK(FNativeLibrary::IsLoaded(LoadedFile));
		CHECK_FALSE(FNativeLibrary::IsLoaded(FTestGameModules::GetLibraryFile(Built)));
		CHECK(std::filesystem::equivalent(WClass::FindByName("WTestGameMover")->GetModuleFile(), LoadedFile));
		CHECK(DescribeNewObject("WTestGameMover") == R"({"StepLength":1.0})");
		CHECK(DescribeNewObject("WTestGameFastMover") == R"({"StepLength":10.0})");

		// The copy has the files that a debugger and another load take, and nothing else.
		std::vector<std::string> ExpectedFiles = {
			FFileHelper::PathToUtf8(LoadedFile.filename()), std::string(FGameModuleStamp::FileName)};
		if (std::filesystem::is_regular_file(Built / "WhiteWolfGame.pdb"))
		{
			ExpectedFiles.push_back("WhiteWolfGame.pdb");
		}
		std::ranges::sort(ExpectedFiles);
		CHECK(ListTestDirectory(LoadedFile.parent_path()) == ExpectedFiles);
		CHECK(ReadText(LoadedFile) == ReadText(FTestGameModules::GetLibraryFile(Built)));
	}

	TEST_CASE("The program database is copied beside the library where there is one, and none is asked for")
	{
		const FModulePlace Place;
		{
			const FScopedGameModule Module(Place.Built, Place.Load);
			CHECK_FALSE(std::filesystem::exists(Module.Get().GetLoadedFile().parent_path() / "WhiteWolfGame.pdb"));
		}
		WriteText(Place.Built / "WhiteWolfGame.pdb", "a program database");

		const FScopedGameModule Module(Place.Built, Place.Load);

		CHECK(ReadText(Module.Get().GetLoadedFile().parent_path() / "WhiteWolfGame.pdb") == "a program database");
	}

	TEST_CASE("Unload is refused while an object of a class exists, with the numbers of each class")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		WObject* const Mover = NewObject(WClass::FindByName("WTestGameMover"));
		WObject* const Rooted = NewObject(WClass::FindByName("WTestGameRootedObject"));
		NewObject(WClass::FindByName("WTestGameRootedObject"));
		Rooted->AddToRoot();
		const std::string Expected = "the game module cannot be unloaded: objects of its classes exist: 1 of "
									 "WTestGameMover (0 in the root set), "
									 "2 of WTestGameRootedObject (1 in the root set)";

		CHECK(Module.FindUnloadError() == Expected);

		// The module goes on working, and an object that is destroyed is there until it is collected.
		CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
		CHECK(FNativeLibrary::IsLoaded(Module.Get().GetLoadedFile()));
		CHECK(DescribeNewObject("WTestGameFastMover") == R"({"StepLength":10.0})");
		CHECK(IsValid(Mover));
		FGarbageCollector::CollectGarbage();
		CHECK(Module.FindUnloadError() ==
			"the game module cannot be unloaded: objects of its classes exist: 1 of WTestGameRootedObject "
			"(1 in the root set)");
		Rooted->Destroy();
		CHECK(Module.FindUnloadError() ==
			"the game module cannot be unloaded: objects of its classes exist: 1 of WTestGameRootedObject "
			"(0 in the root set)");
		FGarbageCollector::CollectGarbage();
		Module.Unload();
	}

	TEST_CASE("Unload is refused while the log has a sink that the module's code added, of whichever type")
	{
		for (const std::string_view FunctionName : {"AddOwnSink", "AddMemorySink", "AddMemberSink"})
		{
			CAPTURE(FunctionName);
			const FScopedObjectTest ObjectTest;
			const FModulePlace Place;
			FScopedGameModule Module(Place.Built, Place.Load);
			// The sinks of the program are not the module's.
			const FScopedLogCapture Capture;
			WObject* const Rooter = NewObject(WClass::FindByName("WTestGameRooter"));
			CallFunction(*Rooter, FunctionName);
			WW_LOG(LogCore, Display, "A message for every sink");
			CHECK(CountSinkMessages(*Rooter) == 1);
			Rooter->Destroy();
			FGarbageCollector::CollectGarbage();

			CHECK(Module.FindUnloadError() ==
				"the game module cannot be unloaded: sinks that its code added are in the log: 1");

			CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
			CHECK(DescribeNewObject("WTestGameMover") == R"({"StepLength":1.0})");
			FGarbageCollector::CollectGarbage();
			const FGameModuleRemains Remains = Module.Get().LetGo();
			CHECK(Remains.SinkCount == 1);
			CHECK_FALSE(Remains.bHadFatalErrorHandler);
			CHECK(DescribeObjects(Remains, Module.Get()).empty());
			Module.Unload();
			WW_LOG(LogCore, Display, "A message after the module");
			CHECK(Capture.GetMessages().back().Text == "A message after the module");
		}
	}

	TEST_CASE(
		"What the module's code gave the log is found also where the load directory is not written the shortest way")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		const std::filesystem::path Longer = Place.Load / ".." / "Load";
		std::vector<std::filesystem::path> LoadDirectories = {Longer};
#if defined(_WIN32)
		LoadDirectories.emplace_back(Longer.generic_wstring());
#endif
		for (const std::filesystem::path& LoadDirectory : LoadDirectories)
		{
			CAPTURE(LoadDirectory);
			FScopedGameModule Module(Place.Built, LoadDirectory);

			CallFunction(*NewObject(WClass::FindByName("WTestGameRooter")), "AddOwnSink");
			FGarbageCollector::CollectGarbage();
			CHECK(Module.FindUnloadError() ==
				"the game module cannot be unloaded: sinks that its code added are in the log: 1");
			CHECK(Module.Get().LetGo().SinkCount == 1);

			CallFunction(*NewObject(WClass::FindByName("WTestGameRooter")), "SetFatalErrorHandler");
			FGarbageCollector::CollectGarbage();
			CHECK(Module.FindUnloadError() ==
				"the game module cannot be unloaded: the handler of fatal errors in force is one that its code set");
			CHECK(Module.Get().LetGo().bHadFatalErrorHandler);

			Module.Unload();
			CHECK_FALSE(IsAnyClassRegistered(GetFirstClassNames()));
		}
	}

	TEST_CASE("Unload is refused while the handler of fatal errors is one that the module's code set")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		CallFunction(*NewObject(WClass::FindByName("WTestGameRooter")), "SetFatalErrorHandler");
		FGarbageCollector::CollectGarbage();

		CHECK(Module.FindUnloadError() ==
			"the game module cannot be unloaded: the handler of fatal errors in force is one that its code set");

		// A handler that the program sets in its place is not the module's, nor is the default one.
		const FLog::FFatalErrorHandler ModuleHandler = FLog::SetFatalErrorHandler([](const FLogMessage&) {});
		CHECK(static_cast<bool>(ModuleHandler));
		CHECK_FALSE(Module.Get().LetGo().bHadFatalErrorHandler);
		const FLog::FFatalErrorHandler ProgramHandler = FLog::SetFatalErrorHandler(nullptr);
		CHECK(static_cast<bool>(ProgramHandler));

		// The default handler is in the place of the module's then, not the one that was there before it.
		FLog::SetFatalErrorHandler(ProgramHandler);
		CallFunction(*NewObject(WClass::FindByName("WTestGameRooter")), "SetFatalErrorHandler");
		FGarbageCollector::CollectGarbage();
		const FGameModuleRemains Remains = Module.Get().LetGo();
		CHECK(Remains.bHadFatalErrorHandler);
		CHECK(Remains.SinkCount == 0);
		CHECK_FALSE(static_cast<bool>(FLog::SetFatalErrorHandler(nullptr)));
	}

	TEST_CASE("What a script gives the log in a function that the engine calls is the module's")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		const FScopedTestScene Scene;
		WComponent* const Rooter = Scene->CreateEntity("Script")->AddComponent(WClass::FindByName("WTestGameRooter"));
		REQUIRE(Rooter != nullptr);
		const FProperty* const Property = Rooter->GetClass()->FindProperty("bGivesTheLogInPlay");
		REQUIRE(Property != nullptr);
		*static_cast<bool*>(Property->GetValuePtr(Rooter)) = true;

		Scene->BeginPlay();
		Scene->EndPlay();

		const FGameModuleRemains Remains = Module.Get().LetGo();
		CHECK(DescribeObjects(Remains, Module.Get()) == std::vector<std::string>{"1 of WTestGameRooter (0 rooted)"});
		CHECK(Remains.SinkCount == 1);
		CHECK(Remains.bHadFatalErrorHandler);
		CHECK_FALSE(static_cast<bool>(FLog::SetFatalErrorHandler(nullptr)));
		FGarbageCollector::CollectGarbage();
		Module.Unload();
	}

	TEST_CASE("LetGo lets go of everything that keeps a module, says what it was and collects nothing")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		WObject* const Rooted = NewObject(WClass::FindByName("WTestGameRootedObject"));
		Rooted->AddToRoot();
		WObject* const Referred = NewObject(WClass::FindByName("WTestGameRootedObject"));
		WObject* const Destroyed = NewObject(WClass::FindByName("WTestGameRootedObject"));
		Destroyed->Destroy();
		// An object of the program's that keeps one of the module's.
		WTestDerivedObject* const Keeper = NewObject<WTestDerivedObject>();
		Keeper->AddToRoot();
		Keeper->Extra = Referred;
		WObject* const Rooter = NewObject(WClass::FindByName("WTestGameRooter"));
		CallFunction(*Rooter, "AddOwnSink");
		CallFunction(*Rooter, "AddMemorySink");
		const std::shared_ptr<FMemoryLogSink> ProgramSink = std::make_shared<FMemoryLogSink>();
		FLog::AddSink(ProgramSink);
		CallFunction(*Rooter, "SetFatalErrorHandler");
		const TWeakObjectPtr<WObject> WeakRooted(Rooted);
		const TWeakObjectPtr<WObject> WeakReferred(Referred);
		REQUIRE(WeakRooted.Get() == Rooted);
		REQUIRE(WeakReferred.Get() == Referred);
		WW_LOG(LogCore, Display, "Before");
		const int32 SinkMessageCount = CountSinkMessages(*Rooter);
		CHECK(SinkMessageCount == 2);
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();

		const FGameModuleRemains Remains = Module.Get().LetGo();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		CHECK(DescribeObjects(Remains, Module.Get()) ==
			std::vector<std::string>{"2 of WTestGameRootedObject (1 rooted)", "1 of WTestGameRooter (0 rooted)"});
		CHECK(Remains.SinkCount == 2);
		CHECK(Remains.bHadFatalErrorHandler);
		CHECK(WeakRooted.Get() == nullptr);
		CHECK(WeakReferred.Get() == nullptr);
		CHECK(IsValid(Keeper));
		WW_LOG(LogCore, Display, "After");
		CHECK(CountSinkMessages(*Rooter) == SinkMessageCount);
		CHECK(ProgramSink->GetMessages().back().Text == "After");
		FLog::RemoveSink(ProgramSink);
		CHECK_FALSE(static_cast<bool>(FLog::SetFatalErrorHandler(nullptr)));

		// Nothing is found a second time, and after a collection nothing is in the way.
		const FGameModuleRemains Again = Module.Get().LetGo();
		CHECK(DescribeObjects(Again, Module.Get()).empty());
		CHECK(Again.SinkCount == 0);
		CHECK_FALSE(Again.bHadFatalErrorHandler);
		FGarbageCollector::CollectGarbage();
		CHECK(Keeper->Extra == nullptr);
		Module.Unload();
		Keeper->RemoveFromRoot();
	}

	TEST_CASE("Unload is refused while a class that is not the module's derives from one of its classes")
	{
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		// No code returns the class, so it comes from no module.
		FNativeClassDescription Description = DescribeTestClass("WTestOutsideMover");
		Description.GetSuperClass = []
		{
			return WClass::FindByName("WTestGameMover");
		};
		const std::vector<WClass*> Outside = {WClass::RegisterNativeClass(Description)};

		const std::string Error = Module.FindUnloadError();
		const bool bIsRegistered = WClass::FindByName("WTestGameMover") != nullptr;
		WClass::UnregisterClasses(Outside);

		CHECK(Error ==
			"the game module cannot be unloaded: the class WTestOutsideMover, which is not its own, derives from its "
			"class WTestGameMover");
		CHECK(bIsRegistered);
		Module.Unload();
	}

	TEST_CASE("Unload takes the classes and the library away and leaves the copy")
	{
		const FScopedObjectTest ObjectTest;
		const FModulePlace Place;
		FScopedGameModule Module(Place.Built, Place.Load);
		const std::filesystem::path LoadedFile = Module.Get().GetLoadedFile();
		const std::vector<std::string> EntriesBefore = ListTestDirectory(Place.Load);
		NewObject(WClass::FindByName("WTestGameMover"));
		FGarbageCollector::CollectGarbage();
		const uint64 RevisionBefore = WClass::GetRegistryRevision();
		const FScopedLogCapture Capture;

		Module.Unload();

		CHECK(Module.Get().GetClasses().empty());
		CHECK_FALSE(IsAnyClassRegistered(GetFirstClassNames()));
		for (const WClass* const Class : WClass::GetAllClasses())
		{
			CHECK(Class->GetModuleFile() != LoadedFile);
		}
		CHECK(WClass::GetRegistryRevision() != RevisionBefore);
		CHECK_FALSE(FNativeLibrary::IsLoaded(LoadedFile));
		CHECK(FindModuleWarnings(Capture).empty());
		CHECK(Module.Get().GetLoadedFile() == LoadedFile);
		CHECK(ListTestDirectory(Place.Load) == EntriesBefore);
		std::string Error;
		CHECK_THROWS_AS(Module.Get().Unload(Error), FFatalErrorException);
	}

	TEST_CASE("A module is loaded and unloaded again and again in one process, another one after it too")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedTempDirectory Directory;
		for (int32 Round = 0; Round < 3; ++Round)
		{
			CAPTURE(Round);
			FScopedGameModule Module(FTestGameModules::GetBuiltDirectory("First"), Directory.GetPath());
			CHECK(DescribeNewObject("WTestGameMover") == R"({"StepLength":1.0})");
			FGarbageCollector::CollectGarbage();
			Module.Unload();
			CHECK_FALSE(IsAnyClassRegistered(GetFirstClassNames()));
		}

		FScopedGameModule Second(FTestGameModules::GetBuiltDirectory("Second"), Directory.GetPath());

		CHECK(FindClassNames(Second.Get()) == std::vector<std::string>{"WTestGameMover", "WTestGameNew"});
		CHECK(DescribeNewObject("WTestGameMover") == R"({"StepLength":2.0,"bMovesUp":false})");
		CHECK(DescribeNewObject("WTestGameNew") == R"({"Number":7})");
	}

	TEST_CASE("A copy has a number of its own, and the other copies go once it is loaded")
	{
		const FModulePlace Place;
		WriteText(Place.Load / "100000" / "Leftover.txt", "of an earlier run");
		WriteText(Place.Load / "7", "a file");
		WriteText(Place.Load / "007" / "Kept.txt", "no number of a copy");
		WriteText(Place.Load / "7a" / "Kept.txt", "no number of a copy");
		int64 FirstNumber = 0;
		{
			const FScopedGameModule Module(Place.Built, Place.Load);
			FirstNumber = GetCopyNumber(Module.Get());
			CHECK(FirstNumber > 100000);
			const std::string Copy = std::to_string(FirstNumber);
			std::vector<std::string> Expected = {"007",
				"007/Kept.txt",
				"7",
				"7a",
				"7a/Kept.txt",
				Copy,
				Copy + "/" + std::string(FGameModuleStamp::FileName),
				Copy + "/" + FFileHelper::PathToUtf8(Module.Get().GetLoadedFile().filename())};
			std::ranges::sort(Expected);
			CHECK(ListTestDirectory(Place.Load) == Expected);
		}

		// Not a number again, also where nothing of the copy is left.
		const FScopedGameModule Elsewhere(Place.Built, Place.Directory.GetPath() / "Elsewhere");
		CHECK(GetCopyNumber(Elsewhere.Get()) > FirstNumber);
	}

	TEST_CASE("The directory of a copy is loaded from as one that was built is, under a number of its own")
	{
		const FModulePlace Place;
		std::filesystem::path FirstCopy;
		{
			const FScopedGameModule Module(Place.Built, Place.Load);
			FirstCopy = Module.Get().GetLoadedFile().parent_path();
		}
		REQUIRE(std::filesystem::is_directory(FirstCopy));

		const FScopedGameModule Module(FirstCopy, Place.Load);

		CHECK(Module.Get().GetLoadedFile().parent_path() != FirstCopy);
		CHECK_FALSE(std::filesystem::exists(FirstCopy));
		CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
	}

#if defined(_WIN32)
	TEST_CASE("A copy that cannot be removed is waited for, then warned about and left for the next load")
	{
		const FModulePlace Place;
		WriteText(Place.Load / "2" / "Notes.txt", "beside the library");
		const FScopedLogCapture Capture;
		{
			// Windows removes no file that a program has open without letting others remove it.
			const std::ifstream OpenLibrary(FTestGameModules::GetLibraryFile(Place.Load / "2"), std::ios::binary);
			REQUIRE(OpenLibrary.is_open());

			const FScopedGameModule Module(Place.Built, Place.Load);

			CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
			const std::vector<std::string> Warnings = FindModuleWarnings(Capture);
			REQUIRE(Warnings.size() == 1);
			CHECK(Warnings.front().starts_with(std::format(
				"The copy of a game module in '{}' cannot be removed: ", FFileHelper::PathToUtf8(Place.Load / "2"))));
			// It was tried many times, and the log says once that it waited.
			const std::vector<std::string> Removal = FindRemovalMessages(Capture);
			REQUIRE(Removal.size() == 2);
			CHECK(Removal.front().starts_with(DescribeWaiting(Place.Load / "2")));
			CHECK(Removal.back() == Warnings.front());
			// Whoever has the library loaded may need what is beside it.
			CHECK(std::filesystem::exists(Place.Load / "2" / "Notes.txt"));
		}

		const FScopedGameModule Module(Place.Built, Place.Load);

		CHECK_FALSE(std::filesystem::exists(Place.Load / "2"));
		CHECK(FindModuleWarnings(Capture).size() == 1);
	}

	TEST_CASE("A copy whose file another program has open for a moment is removed once it lets go of it")
	{
		const FModulePlace Place;
		std::ifstream OpenLibrary(FTestGameModules::GetLibraryFile(Place.Load / "2"), std::ios::binary);
		REQUIRE(OpenLibrary.is_open());
		const FScopedLogCapture Capture;
		// Lets go inside the first try, so that the next one can remove the copy.
		const FScopedLogSink ClosingSink(std::make_shared<FTestFileClosingSink>(OpenLibrary));

		const FScopedGameModule Module(Place.Built, Place.Load);

		CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
		CHECK_FALSE(std::filesystem::exists(Place.Load / "2"));
		CHECK(FindModuleWarnings(Capture).empty());
		const std::vector<std::string> Removal = FindRemovalMessages(Capture);
		REQUIRE(Removal.size() == 1);
		CHECK(Removal.front().starts_with(DescribeWaiting(Place.Load / "2")));
	}

	TEST_CASE("Load refuses a module whose library cannot be copied")
	{
		const FModulePlace Place;
		const std::filesystem::path LibraryFile = FTestGameModules::GetLibraryFile(Place.Built);
		const HANDLE File =
			CreateFileW(LibraryFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		REQUIRE(File != INVALID_HANDLE_VALUE);

		const std::string Error = FindLoadError(Place);
		CloseHandle(File);

		CHECK(Error.starts_with(std::format("cannot copy '{}' into '", FFileHelper::PathToUtf8(LibraryFile))));
		CHECK(FindCheckError(Place.Built).empty());
	}

	TEST_CASE("Load refuses a module whose program database cannot be copied, and takes the copy of its library away")
	{
		const FModulePlace Place;
		const std::filesystem::path DatabaseFile = Place.Built / "WhiteWolfGame.pdb";
		WriteText(DatabaseFile, "a program database");
		const HANDLE File =
			CreateFileW(DatabaseFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		REQUIRE(File != INVALID_HANDLE_VALUE);

		const std::string Error = FindLoadError(Place);
		CloseHandle(File);

		CHECK(Error.starts_with(std::format(
			"cannot copy '{}' into '{}", FFileHelper::PathToUtf8(DatabaseFile), FFileHelper::PathToUtf8(Place.Load))));
	}

	TEST_CASE("Load refuses a module whose copy cannot be given a stamp, and takes the copy away")
	{
		// A path of Windows has at most 259 characters for a program that does not ask for more, which the test
		// programs do not. The directory of the copy adds a separator and a number of at most ten digits, so that the
		// path of its library, eighteen longer, still fits, and that of the file that the stamp is first written to,
		// WhiteWolfGame.wwmodule.saving, thirty longer, does not.
		constexpr std::size_t LoadPathLength = 230;
		FModulePlace Place;
		const std::size_t DirectoryLength = Place.Directory.GetPath().native().size();
		REQUIRE(DirectoryLength < LoadPathLength - 2);
		Place.Load = Place.Directory.GetPath() / std::string(LoadPathLength - DirectoryLength - 1, 'L');
		REQUIRE(Place.Load.native().size() == LoadPathLength);
		std::filesystem::create_directory(Place.Load);

		const std::string Error = FindLoadError(Place);

		CHECK(Error.starts_with(std::format("cannot write '{}", FFileHelper::PathToUtf8(Place.Load))));
		CHECK(Error.ends_with("WhiteWolfGame.wwmodule'"));
	}
#endif

	TEST_CASE("Load refuses a module without a stamp that can be read, and says what is wrong with it")
	{
		const FModulePlace Place;
		const std::filesystem::path StampFile = FTestGameModules::GetStampFile(Place.Built);
		const std::string StampText = ReadText(StampFile);
		const std::string StampPath = FFileHelper::PathToUtf8(StampFile);

		FJsonValue Json;
		std::string ReaderError;
		REQUIRE_FALSE(FJsonReader::Parse("no JSON", Json, ReaderError));
		WriteText(StampFile, "no JSON");
		CHECK(FindLoadError(Place) == StampPath + ": the stamp of a game module is not valid JSON: " + ReaderError);
		WriteText(StampFile, R"({"Format": "WhiteWolfPlugin", "Version": 1})");
		CHECK(FindLoadError(Place) ==
			StampPath + ": this is not the stamp of a game module: \"Format\" must be \"WhiteWolfGameModule\"");
		WriteText(StampFile, R"({"Format": "WhiteWolfGameModule", "Version": 2})");
		CHECK(FindLoadError(Place) ==
			StampPath + ": the stamp of the game module is of format version 2, and this build reads version 1");
		std::filesystem::remove(StampFile);
		CHECK(FindLoadError(Place) == std::format("cannot open '{}' for reading", StampPath));

		WriteText(StampFile, StampText);
		CHECK(FindCheckError(Place.Built).empty());
	}

	TEST_CASE("Load refuses a module that was not built as the engine was, and names what differs")
	{
		const FModulePlace Place;
		const FGameModuleStamp Stamp = FTestGameModules::ReadStamp(Place.Built);
		const std::string Start = std::format(
			"the game module in '{}' was not built as the engine was: ", FFileHelper::PathToUtf8(Place.Built));

		ChangeStamp(Place, [](FGameModuleStamp& Changed) { Changed.CompilerId = "Other"; });
		CHECK(FindLoadError(Place) ==
			std::format("{}its compiler is \"Other\" and the engine's \"{}\"", Start, Stamp.CompilerId));
		ChangeStamp(Place,
			[&Stamp](FGameModuleStamp& Changed)
			{
				Changed.CompilerId = Stamp.CompilerId;
				Changed.CompilerVersion = "1.2";
			});
		CHECK(FindLoadError(Place) ==
			std::format(
				"{}the version of its compiler is \"1.2\" and the engine's \"{}\"", Start, Stamp.CompilerVersion));
		ChangeStamp(Place,
			[&Stamp](FGameModuleStamp& Changed)
			{
				Changed.CompilerVersion = Stamp.CompilerVersion;
				Changed.Configuration = "Fast";
				Changed.Sanitizers = "odd";
			});
		CHECK(FindLoadError(Place) ==
			std::format(
				"{}its configuration is \"Fast\" and the engine's \"{}\", the list of its sanitizers is \"odd\" and "
				"the engine's \"{}\"",
				Start,
				Stamp.Configuration,
				Stamp.Sanitizers));

		FTestGameModules::WriteStamp(Stamp, Place.Built);
		CHECK(FindCheckError(Place.Built).empty());
	}

	TEST_CASE("Load refuses a module that was built for other headers of the engine")
	{
		const FModulePlace Place;
		ChangeStamp(Place, [](FGameModuleStamp& Changed) { Changed.EngineInterface = "0123456789abcdef"; });

		CHECK(FindLoadError(Place) ==
			std::format("the game module in '{}' was built for other headers of the engine: build it again",
				FFileHelper::PathToUtf8(Place.Built)));
	}

	TEST_CASE("Load refuses a library that is not the one that the stamp was written for")
	{
		const FModulePlace Place;
		const std::filesystem::path LibraryFile = FTestGameModules::GetLibraryFile(Place.Built);
		const std::filesystem::file_time_type WriteTime = std::filesystem::last_write_time(LibraryFile);
		const std::uintmax_t Size = std::filesystem::file_size(LibraryFile);
		const std::string Expected =
			std::format("the library '{}' is not the one that its stamp WhiteWolfGame.wwmodule was written for: "
						"build it again",
				FFileHelper::PathToUtf8(LibraryFile));

		// A byte longer, at the same time.
		std::ofstream(LibraryFile, std::ios::binary | std::ios::app) << '!';
		std::filesystem::last_write_time(LibraryFile, WriteTime);
		CHECK(FindLoadError(Place) == Expected);
		CHECK(FindCheckError(Place.Built) == Expected);

		// A minute later, at the same size.
		std::filesystem::resize_file(LibraryFile, Size);
		std::filesystem::last_write_time(LibraryFile, WriteTime + std::chrono::minutes(1));
		CHECK(FindLoadError(Place) == Expected);

		// A stamp has whole seconds, and a time within the second is the same.
		const std::chrono::file_time<std::chrono::seconds> Second = std::chrono::floor<std::chrono::seconds>(WriteTime);
		std::filesystem::last_write_time(LibraryFile, Second + std::chrono::milliseconds(900));
		CHECK(FindCheckError(Place.Built).empty());
		std::filesystem::last_write_time(LibraryFile, Second);
		CHECK(FindCheckError(Place.Built).empty());
		std::filesystem::last_write_time(LibraryFile, Second - std::chrono::milliseconds(100));
		CHECK(FindCheckError(Place.Built) == Expected);

		std::filesystem::remove(LibraryFile);
		CHECK(FindLoadError(Place) ==
			std::format("the library of the game module, '{}', is not there", FFileHelper::PathToUtf8(LibraryFile)));
	}

	TEST_CASE("Load refuses a module with a class whose name a class of a plugin has, active or not")
	{
		const FScopedTestPlugins Plugins;
		std::string Error;
		REQUIRE(FPluginManager::Activate({"TestPluginBase"}, Error));
		const FModulePlace Place("Clashing");
		const std::string Expected =
			std::format("the game module in '{}' has a class WTestPluginComponent, and there is a class of that name "
						"in {} already",
				FFileHelper::PathToUtf8(Place.Built),
				FPluginManager::GetLibraryFileName("TestPluginBase"));

		CHECK(FindLoadError(Place) == Expected);

		// The registry takes no second class of a name that is hidden either.
		REQUIRE(FPluginManager::Activate({}, Error));
		REQUIRE(WClass::FindByName("WTestPluginComponent") == nullptr);
		CHECK(FindLoadError(Place) == Expected);
		CHECK(FindCheckError(Place.Built) == Expected);
	}

	TEST_CASE("Load refuses a module with a class whose name a class of no library has")
	{
		const FModulePlace Place;
		// No code returns the class, so it comes from no module.
		const std::vector<WClass*> Described = {WClass::RegisterNativeClass(DescribeTestClass("WTestGameMover"))};

		const std::string Error = FindLoadError(Place);
		WClass::UnregisterClasses(Described);

		CHECK(Error ==
			std::format("the game module in '{}' has a class WTestGameMover, and there is a class of that name already",
				FFileHelper::PathToUtf8(Place.Built)));
	}

	TEST_CASE(
		"A plugin with a class of the name of one of the loaded scripts' is refused, and not once they are unloaded")
	{
		const FModulePlace Place;
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WritePluginWithClass(PluginDirectory, "Taken", "WTestGameMover");
		const FScopedTestPlugins Plugins;
		std::string Error;
		{
			const FScopedGameModule First(Place.Built, Place.Load);
			FPluginManager::SetDirectory(PluginDirectory);

			CHECK_FALSE(FPluginManager::Activate({"Taken"}, Error));

			CHECK(Error ==
				std::format(
					"the plugin Taken cannot be activated: it has a class WTestGameMover, and there is a class of "
					"that name in {} already",
					FFileHelper::PathToUtf8(First.Get().GetLoadedFile().filename())));
			CHECK(FPluginManager::GetActive().empty());
			CHECK_FALSE(FPluginManager::IsLoaded("Taken"));
			CHECK(WClass::FindByName("WTestGameMover") != nullptr);
		}

		// Nothing is in the way but its library, which is none.
		CHECK_FALSE(FPluginManager::Activate({"Taken"}, Error));
		CHECK(Error.starts_with("the plugin Taken cannot be activated: cannot load the library '"));
	}

	TEST_CASE("CheckBuild and Load refuse a module with a class whose name the descriptor of a plugin has")
	{
		const FModulePlace Place;
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		// Taken is between two other plugins, whose classes are in no script's way, and names the class that is taken
		// between two others, and the module has classes before and after that class: a check that asked the first or
		// the last of any of the three alone would let the module through.
		const std::vector<std::string_view> TakenClasses = {"WTestTakenBefore", "WTestGameMover", "WTestTakenAfter"};
		WritePluginWithClass(PluginDirectory, "Another", "WTestAnother");
		WritePluginWithClasses(PluginDirectory, "Taken", TakenClasses);
		WritePluginWithClass(PluginDirectory, "Yonder", "WTestYonder");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
		REQUIRE(Available.size() == 3);
		REQUIRE(Available[1].Name == "Taken");
		REQUIRE(std::ranges::equal(Available[1].Classes, TakenClasses));
		const std::vector<std::string> ModuleClasses = FTestGameModules::ReadStamp(Place.Built).Classes;
		REQUIRE(ModuleClasses.size() > 2);
		REQUIRE(ModuleClasses.front() != "WTestGameMover");
		REQUIRE(ModuleClasses.back() != "WTestGameMover");
		REQUIRE_FALSE(FPluginManager::IsLoaded("Taken"));
		const std::string Expected = std::format("the game module in '{}' has a class WTestGameMover, and so has the "
												 "plugin Taken, whether or not it is active",
			FFileHelper::PathToUtf8(Place.Built));

		CHECK(FindCheckError(Place.Built) == Expected);
		CHECK(FindLoadError(Place) == Expected);

		// A class that the module does not have, and one of another name, as names in other capitals are.
		WritePluginWithClass(PluginDirectory, "Taken", "WTestGameNew");
		FPluginManager::SetDirectory(PluginDirectory);
		REQUIRE(FPluginManager::GetAvailable().size() == 3);
		CHECK(FindCheckError(Place.Built).empty());
		WritePluginWithClass(PluginDirectory, "Taken", "WTESTGAMEMOVER");
		FPluginManager::SetDirectory(PluginDirectory);
		REQUIRE(FPluginManager::GetAvailable().size() == 3);
		CHECK(FindCheckError(Place.Built).empty());
	}

	TEST_CASE("CheckBuild refuses a class of the module that is to be replaced where a plugin's descriptor names it")
	{
		const FModulePlace Place;
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WritePluginWithClass(PluginDirectory, "Taken", "WTestGameMover");
		const FScopedTestPlugins Plugins;
		const FScopedGameModule First(Place.Built, Place.Load);
		const std::filesystem::path Second = FTestGameModules::GetBuiltDirectory("Second");
		REQUIRE(FindCheckError(Second, &First.Get()).empty());
		FPluginManager::SetDirectory(PluginDirectory);

		CHECK(FindCheckError(Second, &First.Get()) ==
			std::format("the game module in '{}' has a class WTestGameMover, and so has the plugin Taken, whether or "
						"not it is active",
				FFileHelper::PathToUtf8(Second)));
	}

	TEST_CASE("CheckBuild takes the classes of the module that is to be replaced as gone")
	{
		const FModulePlace Place;
		const FScopedGameModule First(Place.Built, Place.Load);
		const std::filesystem::path Second = FTestGameModules::GetBuiltDirectory("Second");
		const std::vector<std::string> EntriesBefore = ListTestDirectory(Place.Directory.GetPath());

		CHECK(FindCheckError(Second) ==
			std::format("the game module in '{}' has a class WTestGameMover, and there is a class of that name "
						"in {} already",
				FFileHelper::PathToUtf8(Second),
				FFileHelper::PathToUtf8(First.Get().GetLoadedFile().filename())));
		CHECK(FindCheckError(Second, &First.Get()).empty());

		// Only its classes: one of a class that is not the module's is still in the way.
		const FScopedTestPlugins Plugins;
		std::string Error;
		REQUIRE(FPluginManager::Activate({"TestPluginBase"}, Error));
		CHECK_FALSE(FindCheckError(FTestGameModules::GetBuiltDirectory("Clashing"), &First.Get()).empty());

		CHECK(FindClassNames(First.Get()) == GetFirstClassNames());
		CHECK(ListTestDirectory(Place.Directory.GetPath()) == EntriesBefore);
	}

	TEST_CASE("A library whose classes are not those of its stamp is unloaded again, and removes no copy")
	{
		const FModulePlace Place;
		ChangeStamp(Place,
			[](FGameModuleStamp& Changed)
			{
				std::ranges::replace(Changed.Classes, "WTestGameCounter", "WTestGameAbsent");
				Changed.Classes.emplace_back("WTestGameMissing");
			});

		CHECK(FindLoadError(Place) ==
			"the library of the game module and its stamp do not agree on its classes: the stamp alone has "
			"WTestGameAbsent, WTestGameMissing, and the library alone WTestGameCounter");
		CHECK_FALSE(IsAnyClassRegistered(GetFirstClassNames()));

		ChangeStamp(Place,
			[](FGameModuleStamp& Changed)
			{
				Changed.Classes = GetFirstClassNames();
				Changed.Classes.pop_back();
			});
		CHECK(FindLoadError(Place) ==
			"the library of the game module and its stamp do not agree on its classes: the stamp alone has "
			"nothing, and the library alone WTestGameRooter");

		// The order of the classes says nothing.
		ChangeStamp(Place, [](FGameModuleStamp& Changed) { Changed.Classes = GetFirstClassNames(); });
		const FScopedGameModule Module(Place.Built, Place.Load);
		CHECK(FindClassNames(Module.Get()) == GetFirstClassNames());
	}

	TEST_CASE("A library that is refused for its classes has what its code gave the log as it was loaded taken out")
	{
		const FModulePlace Place("Eager");
		ChangeStamp(Place, [](FGameModuleStamp& Changed) { Changed.Classes.emplace_back("WTestGameMissing"); });
		// Puts the program's handler of fatal errors back at the end, in whose place the module's code sets its own.
		const FScopedLogCapture Capture;

		CHECK(FindLoadError(Place) ==
			"the library of the game module and its stamp do not agree on its classes: the stamp alone has "
			"WTestGameMissing, and the library alone nothing; sinks that its code had added to the log were taken out "
			"of it: 2; the handler of fatal errors that its code had set was taken out");

		// Before the handler is asked for: one that was left there is code that is gone, and ends the process.
		CHECK(CountSinksGone(Capture) == 2);
		CHECK_FALSE(static_cast<bool>(FLog::SetFatalErrorHandler(nullptr)));
		WW_LOG(LogCore, Display, "A message after the module");
		CHECK(Capture.GetMessages().back().Text == "A message after the module");
		CHECK_FALSE(IsAnyClassRegistered({"WTestGameEager"}));
	}

	TEST_CASE("What a module's code gives the log as it is loaded is the module's")
	{
		const FModulePlace Place("Eager");
		// Puts the program's handler of fatal errors back once the module is gone.
		const FScopedLogCapture Capture;
		FScopedGameModule Module(Place.Built, Place.Load);
		CHECK(FindClassNames(Module.Get()) == std::vector<std::string>{"WTestGameEager"});

		CHECK(Module.FindUnloadError() ==
			"the game module cannot be unloaded: sinks that its code added are in the log: 2");

		const FGameModuleRemains Remains = Module.Get().LetGo();
		CHECK(Remains.SinkCount == 2);
		CHECK(Remains.bHadFatalErrorHandler);
		CHECK(CountSinksGone(Capture) == 2);
		Module.Unload();
	}

	TEST_CASE("A load directory that was made for a module that is refused is taken away again")
	{
		const FModulePlace Place;
		WriteText(FTestGameModules::GetLibraryFile(Place.Built), "no library");
		FTestGameModules::StampLibrary(Place.Built);
		CHECK(FindLoadError(Place).starts_with(
			std::format("cannot load the library '{}", FFileHelper::PathToUtf8(Place.Load))));
		const std::filesystem::path NewLoad = Place.Directory.GetPath() / "New" / "Load";
		std::string Error;

		CHECK(FGameModule::Load(Place.Built, NewLoad, Error) == nullptr);

		CHECK(Error.starts_with(std::format("cannot load the library '{}", FFileHelper::PathToUtf8(NewLoad))));
		CHECK_FALSE(std::filesystem::exists(Place.Directory.GetPath() / "New"));
	}

	TEST_CASE("Load refuses paths that are not whole and a load directory that cannot be made")
	{
		const FModulePlace Place;
		std::string Error;
		CHECK(FGameModule::Load("Built", Place.Load, Error) == nullptr);
		CHECK(Error == "the directory of a game module must be a whole path, which 'Built' is not");
		CHECK(FGameModule::Load(Place.Built, "Load", Error) == nullptr);
		CHECK(Error == "a copy of a game module is made in a directory of a whole path, which 'Load' is not");
		CHECK_FALSE(std::filesystem::exists("Load"));

		WriteText(Place.Directory.GetPath() / "File", "in the way");
		CHECK(FGameModule::Load(Place.Built, Place.Directory.GetPath() / "File" / "Load", Error) == nullptr);
		CHECK(Error.starts_with("cannot make the directory '"));
		CHECK(ReadText(Place.Directory.GetPath() / "File") == "in the way");
		CHECK(FGameModule::Load(Place.Built, Place.Directory.GetPath() / "NUL" / "Load", Error) == nullptr);
		CHECK(Error.ends_with("the name \"NUL\" is the device NUL to Windows, which keeps no file or folder under it"));
		CHECK_FALSE(IsAnyClassRegistered(GetFirstClassNames()));
	}

	TEST_CASE("Nothing is loaded or unloaded while a collection is in progress")
	{
		const FModulePlace Place;
		FGarbageCollector::StartCollection();
		const std::string LoadError = FindLoadError(Place);
		FGarbageCollector::CollectGarbage();
		CHECK(LoadError == "a game module cannot be loaded while a collection is in progress");

		FScopedGameModule Module(Place.Built, Place.Load);
		FGarbageCollector::StartCollection();
		const std::string UnloadError = Module.FindUnloadError();
		FGarbageCollector::CollectGarbage();
		CHECK(UnloadError == "the game module cannot be unloaded while a collection is in progress");
		Module.Unload();
	}

	TEST_CASE("Loading a module while another is loaded is a fatal error")
	{
		const FModulePlace Place;
		const FScopedGameModule Module(Place.Built, Place.Load);
		const std::vector<std::string> EntriesBefore = ListTestDirectory(Place.Load);
		const FScopedLogCapture Capture;
		std::string Error;

		CHECK_THROWS_AS(
			FGameModule::Load(FTestGameModules::GetBuiltDirectory("Second"), Place.Load, Error), FFatalErrorException);

		REQUIRE_FALSE(Capture.GetMessages().empty());
		CHECK(Capture.GetMessages().back().Text.ends_with("A game module cannot be loaded while another is loaded"));
		CHECK(ListTestDirectory(Place.Load) == EntriesBefore);
	}
}
