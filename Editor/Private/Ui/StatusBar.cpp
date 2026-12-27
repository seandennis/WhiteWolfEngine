#include "Ui/StatusBar.h"

#include "Editor.h"
#include "Logging/LogMessage.h"
#include "Logging/MemoryLogSink.h"
#include "Math/Color.h"
#include "Scripts/ScriptBuild.h"
#include "Ui/ImGuiLibrary.h"
#include "Ui/ImportQueue.h"
#include "Ui/Panels/OutputLogPanel.h"
#include "Ui/UiFrame.h"
#include "Ui/UiItems.h"
#include "Ui/UiProgress.h"
#include "Ui/UiRectangle.h"
#include "Ui/UiRequests.h"
#include "Ui/UiScriptsStatus.h"
#include "Ui/UiText.h"
#include "Ui/UiThumbnails.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** How wide a tooltip of the bar is at most, in heights of a letter. */
	constexpr float TooltipWidth = 40.0f;

	/** The problem is shown on one line. */
	constexpr int32 ShownLineCount = 1;

	/** How wide the bar that shows how far the work being done has got is, in heights of a letter. */
	constexpr float ProgressBarWidth = 6.0f;

	/**
	 * How far what the bar says of the scripts is from the work beside it, in heights of a letter: more than a blank,
	 * so that the two do not read as one phrase.
	 */
	constexpr float ScriptsGapWidth = 1.0f;

	/** Returns how wide a text is as the bar draws it. */
	float MeasureText(std::string_view Text)
	{
		return ImGui::CalcTextSize(Text.data(), Text.data() + Text.size()).x;
	}

	/** Writes a text over an item that has none of its own, in the colour that the Output Log gives its problems. */
	void DrawColoredText(const ImVec2& Corner, std::string_view Text, ELogVerbosity Verbosity)
	{
		const std::optional<FColor> Color = FOutputLogPanel::GetLineColor(Verbosity);
		WW_CHECK(Color.has_value());
		ImGui::GetWindowDrawList()->AddText(
			Corner, IM_COL32(Color->R, Color->G, Color->B, Color->A), Text.data(), Text.data() + Text.size());
	}

	/** Work that goes on while the user interface is drawn, as the bar says it. */
	struct FTask
	{
		/** What the item of the work is named after: "Importing", "Scripts" or "Pictures". */
		std::string_view Name;
		std::string Text;

		/** How far it has got, or nothing where nobody knows how much of it there is. */
		std::optional<FUiProgress> Progress;
	};

	/**
	 * Returns the work that is being done: the files that were dropped, which are imported first, or else a build of
	 * the scripts, or else the pictures of the tiles of the Content Browser. Nothing while there is none.
	 */
	std::optional<FTask> FindTask(const FUiFrame& Frame)
	{
		if (const std::optional<FUiProgress> Imports = Frame.Imports.GetProgress())
		{
			return FTask{"Importing", Imports->Describe("Importing"), *Imports};
		}
		if (const FScriptBuild* const Build = Frame.Editor.GetScriptBuild(); Build != nullptr && Build->IsRunning())
		{
			return FTask{"Scripts", "Building scripts", std::nullopt};
		}
		if (const std::optional<FUiProgress> Pictures = Frame.Thumbnails.GetProgress())
		{
			return FTask{"Pictures", Pictures->Describe("Drawing pictures"), *Pictures};
		}
		return std::nullopt;
	}
}

void FStatusBar::Draw(FUiFrame& Frame)
{
	// As high as a line of text with the room of a field around it, and as wide as the main window.
	const ImGuiStyle& Style = ImGui::GetStyle();
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Style.WindowPadding.x, Style.FramePadding.y));
	constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings;
	// The bar shows no title. The name is what the list of windows calls it that Ctrl+Tab goes through.
	const bool bIsVisible = ImGui::BeginViewportSideBar(
		"Status Bar###StatusBar", ImGui::GetMainViewport(), ImGuiDir_Down, ImGui::GetFrameHeight(), Flags);
	ImGui::PopStyleVar();
	if (bIsVisible)
	{
		const ImVec2 Corner = ImGui::GetWindowPos();
		const ImVec2 Size = ImGui::GetWindowSize();
		FUiRectangle Bar;
		Bar.Left = Corner.x;
		Bar.Top = Corner.y;
		Bar.Right = Corner.x + Size.x;
		Bar.Bottom = Corner.y + Size.y;
		Frame.Items.Add("StatusBar", Bar);

		// The work that is being done has the right end of the bar, how it stands with the scripts the room left of
		// that, and the problem the room that the two leave.
		Refresh(Frame.Editor);
		const ImVec2 Start = ImGui::GetCursorScreenPos();
		const float Room = ImGui::GetContentRegionAvail().x;
		const std::optional<FTask> Task = FindTask(Frame);
		float TasksStart = Room;
		if (Task.has_value())
		{
			TasksStart -= MeasureText(Task->Text);
			if (Task->Progress.has_value())
			{
				TasksStart -= Style.ItemSpacing.x + ImGui::GetFontSize() * ProgressBarWidth;
			}
		}
		const std::optional<FUiScriptsStatus> Scripts = FUiScriptsStatus::Find(Frame.Editor);
		float ScriptsStart = TasksStart;
		if (Scripts.has_value())
		{
			ScriptsStart -=
				MeasureText(Scripts->Text) + (Task.has_value() ? ImGui::GetFontSize() * ScriptsGapWidth : 0.0f);
		}
		const bool bIsRoomTaken = Task.has_value() || Scripts.has_value();
		DrawProblem(Frame, bIsRoomTaken ? std::max(0.0f, ScriptsStart - Style.ItemSpacing.x) : Room);
		if (Scripts.has_value())
		{
			ImGui::SetCursorScreenPos(ImVec2(Start.x + ScriptsStart, Start.y));
			DrawScripts(Frame, *Scripts);
		}
		if (Task.has_value())
		{
			ImGui::SetCursorScreenPos(ImVec2(Start.x + TasksStart, Start.y));
			DrawTasks(Frame, Task->Name, Task->Text, Task->Progress);
		}
	}
	ImGui::End();
}

void FStatusBar::DrawTasks(
	FUiFrame& Frame, std::string_view Name, const std::string& Text, const std::optional<FUiProgress>& Progress)
{
	ImGui::BeginGroup();
	ImGui::TextUnformatted(Text.c_str());
	if (Progress.has_value())
	{
		ImGui::SameLine();
		const float Fraction = static_cast<float>(Progress->DoneCount) / static_cast<float>(Progress->Count);
		ImGui::ProgressBar(Fraction, ImVec2(ImGui::GetFontSize() * ProgressBarWidth, ImGui::GetTextLineHeight()), "");
	}
	ImGui::EndGroup();
	Frame.Items.NameLastItem(std::format("StatusBar/Tasks/{}", Name));
}

void FStatusBar::DrawScripts(FUiFrame& Frame, const FUiScriptsStatus& Status)
{
	// The text is written over the item, as that of the problem is, so that the item is as wide as the text and has
	// the colour that says how it stands.
	const ImVec2 TextCorner = ImGui::GetCursorScreenPos();
	const bool bWasClicked =
		ImGui::Selectable("##Scripts", false, ImGuiSelectableFlags_None, ImVec2(MeasureText(Status.Text), 0.0f));
	Frame.Items.NameLastItem("StatusBar/Scripts");
	if (Status.Severity.has_value())
	{
		DrawColoredText(TextCorner, Status.Text, *Status.Severity);
	}
	else
	{
		ImGui::GetWindowDrawList()->AddText(TextCorner, ImGui::GetColorU32(ImGuiCol_Text), Status.Text.c_str());
	}

	if (ImGui::BeginItemTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
		if (!Status.Reason.empty())
		{
			ImGui::TextUnformatted(Status.Reason.data(), Status.Reason.data() + Status.Reason.size());
			Frame.Items.NameLastItem("StatusBar/Scripts/Why");
		}
		if (Status.bAsksForBuild)
		{
			ImGui::TextUnformatted(FUiScriptsStatus::HowToBuild);
			Frame.Items.NameLastItem("StatusBar/Scripts/Build");
		}
		ImGui::PopTextWrapPos();
		ImGui::TextDisabled("Click to show the Output Log");
		ImGui::EndTooltip();
	}

	if (bWasClicked)
	{
		Frame.Requests.bShowOutputLog = true;
	}
}

void FStatusBar::Refresh(const FEditor& Editor)
{
	// The log is looked into when something was logged or forgotten since, and not in every frame.
	const FMemoryLogSink& Log = Editor.GetLog();
	const int64 Revision = Log.GetRevision();
	if (Revision == FetchedRevision)
	{
		return;
	}
	FetchedRevision = Revision;

	int64 Number = 0;
	const std::optional<FLogMessage> Newest = Log.FindNewest(ELogVerbosity::Warning, Number);
	if (!Newest.has_value() || Number <= SeenNumber)
	{
		Problem.reset();
		return;
	}
	Problem = FProblem{Number, Newest->Verbosity, FOutputLogPanel::MakeLineText(*Newest)};
}

void FStatusBar::DrawProblem(FUiFrame& Frame, float Width)
{
	if (!Problem.has_value())
	{
		return;
	}

	// As much of the beginning of the line as fits, which says what went wrong, and where it ends, an ellipsis.
	const float FontSize = ImGui::GetFontSize();
	if (Problem->Number != ShownNumber || Width != ShownWidth || FontSize != ShownFontSize)
	{
		// A line is never empty, as it begins with what the message is about and a colon, and a text that is not
		// empty is fitted to one line at least.
		const std::vector<std::string> Lines = FUiText::FitLines(Problem->Line, Width, ShownLineCount, MeasureText);
		WW_CHECK(!Lines.empty());
		ShownLine = Lines.front();
		ShownNumber = Problem->Number;
		ShownWidth = Width;
		ShownFontSize = FontSize;
	}

	// The item has no text of its own, because a message may have in it what the library takes for the end of a
	// label (D-076): the line is written over it, in the colour that the Output Log writes it in. The bar shows
	// warnings and errors only, which have colours of their own.
	const ImVec2 TextCorner = ImGui::GetCursorScreenPos();
	const bool bWasClicked =
		ImGui::Selectable("##Problem", false, ImGuiSelectableFlags_None, ImVec2(MeasureText(ShownLine), 0.0f));
	Frame.Items.NameLastItem("StatusBar/Problem");
	DrawColoredText(TextCorner, ShownLine, Problem->Verbosity);

	// The whole of it while the mouse is over it, also where it is cut short.
	if (ImGui::BeginItemTooltip())
	{
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * TooltipWidth);
		ImGui::TextUnformatted(Problem->Line.data(), Problem->Line.data() + Problem->Line.size());
		Frame.Items.NameLastItem("StatusBar/Problem/Whole");
		ImGui::PopTextWrapPos();
		ImGui::TextDisabled("Click to show it in the Output Log");
		ImGui::EndTooltip();
	}

	if (bWasClicked)
	{
		Frame.Requests.bShowOutputLog = true;
		SeenNumber = Problem->Number;
		Problem.reset();
	}
}
