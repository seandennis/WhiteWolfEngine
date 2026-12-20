#include "Ui/Dialogs/PluginsDialog.h"

#include "Commands/CommandResult.h"
#include "Core/Version.h"
#include "Editor.h"
#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Ui/Dialogs/UiDialog.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/UiCommands.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace
{
	constexpr const char* Title = "Plugins";

	/** Returns true if a list of names has a name, letter for letter, as a project names its plugins. */
	bool HasName(const std::vector<std::string>& Names, const std::string& Name)
	{
		return std::ranges::find(Names, Name) != Names.end();
	}

	/** Returns true if the build has a plugin of a name. */
	bool IsAvailable(const std::vector<FPluginDescriptor>& Available, const std::string& Name)
	{
		return std::ranges::any_of(
			Available, [&Name](const FPluginDescriptor& Descriptor) { return Descriptor.Name == Name; });
	}

	/** Returns the line that names the plugins that a plugin depends on, as "Depends on TestPluginBase, Wheels.". */
	std::string DescribeDependencies(const std::vector<std::string>& Dependencies)
	{
		std::string Line = "Depends on ";
		for (std::size_t Index = 0; Index < Dependencies.size(); ++Index)
		{
			if (Index > 0)
			{
				Line += ", ";
			}
			Line += Dependencies[Index];
		}
		return Line + ".";
	}
}

void FPluginsDialog::Open()
{
	bWantsToOpen = true;
	Error.clear();
}

void FPluginsDialog::Draw(FUiFrame& Frame)
{
	if (bWantsToOpen)
	{
		ImGui::OpenPopup(Title);
		bWantsToOpen = false;
	}
	if (!FUiDialog::Begin(Frame, Title))
	{
		return;
	}

	// The window opens only for a project, and nothing else is done while it is open. A project that is gone all the
	// same enables nothing, and a box that is ticked then is refused by its command, which says why.
	const FProject* const Project = Frame.Editor.GetProject();
	const std::vector<std::string> Enabled = Project != nullptr ? Project->GetPlugins() : std::vector<std::string>();
	const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
	const float FieldWidth = FUiDialog::GetFieldWidth();

	// Text is broken at the width of the fields of a window, which the window is as wide as. The window is as high as
	// its rows: Dear ImGui keeps it within the main window, where it can be scrolled if they are many.
	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + FieldWidth);
	ImGui::TextUnformatted(
		"A plugin that is ticked is enabled for this project. Ticking one enables the plugins that it depends on with "
		"it.");
	ImGui::Separator();

	// The box that the user clicked, and whether it is ticked now. Its command is given once the rows are laid out, so
	// that every row of this frame shows the project as it was before the click, but for the box itself.
	std::optional<std::string> ClickedPlugin;
	bool bIsClickedPluginTicked = false;

	// What is said of a plugin lines up with its name, after the box. The items of plugins have a word of their own
	// after "Plugins/", as a plugin may be called Close.
	const float NameIndent = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
	for (const FPluginDescriptor& Descriptor : Available)
	{
		// The box is known by the plugin's name and labelled by nothing (D-076); the name is written beside it.
		ImGui::PushID(Descriptor.Name.c_str());
		bool bIsEnabled = HasName(Enabled, Descriptor.Name);
		if (ImGui::Checkbox("##Enabled", &bIsEnabled))
		{
			ClickedPlugin = Descriptor.Name;
			bIsClickedPluginTicked = bIsEnabled;
		}
		Frame.Items.NameLastItem(std::format("Plugins/Box/{}", Descriptor.Name));
		ImGui::SameLine();
		ImGui::TextUnformatted(Descriptor.Name.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("%s", Descriptor.Version.ToString().c_str());
		Frame.Items.NameLastItem(std::format("Plugins/Version/{}", Descriptor.Name));

		ImGui::Indent(NameIndent);
		if (!Descriptor.Description.empty())
		{
			ImGui::TextUnformatted(Descriptor.Description.c_str());
			Frame.Items.NameLastItem(std::format("Plugins/Description/{}", Descriptor.Name));
		}
		if (!Descriptor.Dependencies.empty())
		{
			ImGui::TextDisabled("%s", DescribeDependencies(Descriptor.Dependencies).c_str());
			Frame.Items.NameLastItem(std::format("Plugins/Dependencies/{}", Descriptor.Name));
		}
		ImGui::Unindent(NameIndent);
		ImGui::PopID();
	}

	// A plugin that the project enables and this build lacks stays in the project's list (D-118). Nothing is known of
	// it but its name, and there is nothing of it to enable or disable here.
	bool bHasMissingPlugins = false;
	for (const std::string& Name : Enabled)
	{
		if (IsAvailable(Available, Name))
		{
			continue;
		}
		bHasMissingPlugins = true;
		ImGui::Indent(NameIndent);
		ImGui::BeginGroup();
		ImGui::TextUnformatted(Name.c_str());
		ImGui::TextDisabled("The project enables this plugin, which this build does not have. The components of its "
							"classes are kept with their data.");
		ImGui::EndGroup();
		Frame.Items.NameLastItem(std::format("Plugins/Missing/{}", Name));
		ImGui::Unindent(NameIndent);
	}

	if (Available.empty() && !bHasMissingPlugins)
	{
		ImGui::TextDisabled("This build has no plugins.");
		Frame.Items.NameLastItem("Plugins/None");
	}
	ImGui::PopTextWrapPos();
	ImGui::Separator();

	// The box shows what the project enables from the next frame on, also where the command was refused: what the user
	// is told then is the command's sentence, until the next box changes something.
	if (ClickedPlugin.has_value())
	{
		const FCommandResult Result = bIsClickedPluginTicked ? FUiCommands::EnablePlugin(Frame.Editor, *ClickedPlugin)
															 : FUiCommands::DisablePlugin(Frame.Editor, *ClickedPlugin);
		Error = Result.HasSucceeded() ? std::string() : Result.GetError();
	}

	if (!Error.empty())
	{
		FUiDialog::ShowError(Error);
		Frame.Items.NameLastItem("Plugins/Error");
	}

	// The window has no field and asks for the keyboard for none (D-114): what Close releases as it closes is nothing.
	const bool bWasCloseClicked = ImGui::Button("Close");
	Frame.Items.NameLastItem("Plugins/Close");
	if (bWasCloseClicked || FUiDialog::IsAnswerKeyPressed(ImGuiKey_Escape))
	{
		FUiDialog::Close(Frame, Title);
	}
	ImGui::EndPopup();
}
