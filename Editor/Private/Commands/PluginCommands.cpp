#include "Commands/PluginCommands.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandWhilePlaying.h"
#include "Core/Version.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	/** What a command that changes the plugins of the project says while no project is open. */
	constexpr std::string_view NoProjectSentence = "No project is open, and plugins are enabled for a project. Create "
												   "one with Project.New or open one with Project.Open.";

	/** Returns a list of names as a JSON array, in the order given. */
	FJsonValue MakeNameList(const std::vector<std::string>& Names)
	{
		FJsonValue List = FJsonValue::MakeArray();
		for (const std::string& Name : Names)
		{
			List.AddElement(Name);
		}
		return List;
	}

	/** Returns whether a list of names has a name. */
	bool HasName(const std::vector<std::string>& Names, std::string_view Name)
	{
		return std::ranges::find(Names, Name) != Names.end();
	}

	/** Returns whether a plugin of the name is available in this build (FPluginManager::GetAvailable). */
	bool IsAvailable(const std::vector<FPluginDescriptor>& Available, std::string_view Name)
	{
		return std::ranges::any_of(
			Available, [Name](const FPluginDescriptor& Descriptor) { return Descriptor.Name == Name; });
	}

	/** Returns names as a person writes them in a sentence: "A", "A and B" or "A, B and C". */
	std::string JoinNames(const std::vector<std::string>& Names)
	{
		std::string Joined;
		for (std::size_t Index = 0; Index < Names.size(); ++Index)
		{
			if (Index > 0)
			{
				const bool bIsLast = Index + 1 == Names.size();
				Joined += bIsLast ? " and " : ", ";
			}
			Joined += Names[Index];
		}
		return Joined;
	}

	/** Returns what Plugin.Enable and Plugin.Disable return: the plugins that the project enables now. */
	FJsonValue DescribeProjectPlugins(const FEditor& Editor)
	{
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Plugins", MakeNameList(Editor.GetProject()->GetPlugins()));
		return Value;
	}

	FCommandResult ListPlugins(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		const FProject* const Project = Editor.GetProject();
		const std::vector<std::string> Enabled =
			Project != nullptr ? Project->GetPlugins() : std::vector<std::string>();
		const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();

		FJsonValue PluginList = FJsonValue::MakeArray();
		for (const FPluginDescriptor& Descriptor : Available)
		{
			// The classes of a plugin that is not active are hidden from everything else, and are named here all the
			// same, so that whoever chooses plugins sees what each would add.
			std::vector<std::string> ClassNames;
			for (const WClass* const Class : WClass::GetClassesOfPlugin(Descriptor.Name))
			{
				ClassNames.push_back(Class->GetName());
			}

			FJsonValue Plugin = FJsonValue::MakeObject();
			Plugin.SetMember("Name", Descriptor.Name);
			Plugin.SetMember("Version", Descriptor.Version.ToString());
			Plugin.SetMember("Description", Descriptor.Description);
			Plugin.SetMember("Dependencies", MakeNameList(Descriptor.Dependencies));
			Plugin.SetMember("Enabled", HasName(Enabled, Descriptor.Name));
			Plugin.SetMember("Active", FPluginManager::IsActive(Descriptor.Name));
			Plugin.SetMember("Loaded", FPluginManager::IsLoaded(Descriptor.Name));
			Plugin.SetMember("Classes", MakeNameList(ClassNames));
			PluginList.AddElement(std::move(Plugin));
		}

		std::vector<std::string> NotInBuild;
		for (const std::string& Name : Enabled)
		{
			if (!IsAvailable(Available, Name))
			{
				NotInBuild.push_back(Name);
			}
		}

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("Plugins", std::move(PluginList));
		Value.SetMember("NotInBuild", MakeNameList(NotInBuild));
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult EnablePlugin(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const std::string& Name = Arguments.GetString("Name");
		if (!IsAvailable(FPluginManager::GetAvailable(), Name))
		{
			return FCommandResult::Failure(std::format(
				"There is no plugin named \"{}\" in this build. Plugin.List names the plugins that there are.", Name));
		}

		// The plugin comes with every plugin that it depends on, which the manager has, as it has the plugin.
		std::vector<std::string> WithDependencies;
		std::string Error;
		const bool bIsCollected = FPluginManager::CollectWithDependencies({Name}, WithDependencies, Error);
		WW_CHECKF(bIsCollected, "The dependencies of an available plugin are available: {}", Error);
		std::vector<std::string> Plugins = Project->GetPlugins();
		for (std::string& Plugin : WithDependencies)
		{
			if (!HasName(Plugins, Plugin))
			{
				Plugins.push_back(std::move(Plugin));
			}
		}

		// A plugin that is enabled with what it depends on already is enabled: nothing is written or loaded again.
		if (Plugins.size() != Project->GetPlugins().size() && !Editor.SetProjectPlugins(std::move(Plugins), Error))
		{
			return FCommandResult::Failure(std::format("The plugins of the project were not changed: {}.", Error));
		}
		return FCommandResult::Success(DescribeProjectPlugins(Editor));
	}

	FCommandResult DisablePlugin(FEditor& Editor, const FCommandArguments& Arguments)
	{
		const FProject* const Project = Editor.GetProject();
		if (Project == nullptr)
		{
			return FCommandResult::Failure(std::string(NoProjectSentence));
		}
		const std::string& Name = Arguments.GetString("Name");
		// A plugin that the project enables and this build does not have can be disabled as well, and so taken out of
		// the project's list.
		if (!HasName(Project->GetPlugins(), Name))
		{
			return FCommandResult::Failure(std::format(
				"The project does not enable a plugin named \"{}\". Plugin.List says which plugins it enables.", Name));
		}

		// What depends on the plugin would no longer find what it needs. Disabling does not take along what the
		// plugin depended on, which other plugins may need, or the user.
		const std::vector<std::string> Dependents = FPluginManager::FindDependents(Name, Project->GetPlugins());
		if (!Dependents.empty())
		{
			const bool bIsOne = Dependents.size() == 1;
			return FCommandResult::Failure(std::format("{} cannot be disabled while {}, which {} on it, {} enabled. "
													   "Disable {} first.",
				Name,
				JoinNames(Dependents),
				bIsOne ? "depends" : "depend",
				bIsOne ? "is" : "are",
				bIsOne ? "it" : "them"));
		}

		std::vector<std::string> Plugins = Project->GetPlugins();
		std::erase(Plugins, Name);
		std::string Error;
		if (!Editor.SetProjectPlugins(std::move(Plugins), Error))
		{
			return FCommandResult::Failure(std::format("The plugins of the project were not changed: {}.", Error));
		}
		return FCommandResult::Success(DescribeProjectPlugins(Editor));
	}
}

void FPluginCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Plugin.List",
			"Lists the plugins that this build has, in the order of their names, each with its \"Name\", \"Version\", "
			"\"Description\", the plugins it depends on (\"Dependencies\"), whether the project enables it "
			"(\"Enabled\"), whether it is active now (\"Active\"), whether its library is loaded (\"Loaded\") and the "
			"classes that its library has registered (\"Classes\", in the order they registered, a class after its "
			"base class, none before it is loaded). \"NotInBuild\" names the plugins that the project enables and this "
			"build does not have. Without "
			"a project, no plugin is enabled.",
			{},
			ECommandEffect::LeavesScene},
		ListPlugins);

	Registry.Register(
		{"Plugin.Enable",
			"Enables a plugin in the project, with every plugin that it depends on: they are written to the project "
			"file and are active from now on, and the components of their classes in the scene, which were kept with "
			"their data, are real again. The scene is loaded again for it, keeping what is selected, what is hidden, "
			"what was not saved and what can be undone and redone; enabling is no step of the history. A plugin that "
			"is enabled already is left as it is. Fails, and changes nothing, if this build has no plugin of that "
			"name, letter for letter, if a class of a plugin has a name that is taken, if a library cannot be loaded "
			"or if the project file cannot be written. Returns the plugins that the project enables (\"Plugins\").",
			{FCommandParameter::Required(
				"Name", ECommandArgumentType::String, "The plugin's name, as Plugin.List gives it.")},
			ECommandEffect::LeavesScene,
			ECommandWhilePlaying::Refused},
		EnablePlugin);

	Registry.Register(
		{"Plugin.Disable",
			"Disables a plugin in the project: it is taken out of the project file and is no longer active, and the "
			"components of its classes in the scene are kept, with their data, as components whose class is missing, "
			"which are saved as they were. The scene is loaded again for it, keeping what is selected, what is "
			"hidden, what was not saved and what can be undone and redone; disabling is no step of the history. The "
			"plugins that it depends on stay enabled. Fails, and changes nothing, if the project enables no plugin of "
			"that name, letter for letter, if another plugin that the project enables depends on it, if a class of a "
			"plugin that stays enabled has a name that is taken, if the library of a plugin that stays enabled cannot "
			"be loaded or if the project file cannot be written. Returns the plugins that the project enables "
			"(\"Plugins\").",
			{FCommandParameter::Required("Name",
				ECommandArgumentType::String,
				"The plugin's name, one that the project enables, also one that this build does not have.")},
			ECommandEffect::LeavesScene,
			ECommandWhilePlaying::Refused},
		DisablePlugin);
}
