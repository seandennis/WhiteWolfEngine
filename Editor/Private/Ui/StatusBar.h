#pragma once

#include "CoreMinimal.h"

#include "Logging/LogVerbosity.h"
#include "Ui/UiProgress.h"

#include <optional>
#include <string>
#include <string_view>

class FEditor;
struct FUiFrame;
struct FUiScriptsStatus;

/**
 * The bar across the bottom of the editor's main window. It shows the newest warning or error that the editor's log
 * keeps (FEditor::GetLog), as the line of the Output Log says it and in its colour, cut short where it does not fit:
 * whatever went wrong, a command that failed or anything else, is in sight whichever panels are in front.
 *
 * A click on it brings the Output Log in front, opened if it was closed (FUiRequests::bShowOutputLog), and takes the
 * problem off the bar until a newer one is logged. Clearing the log clears the bar.
 *
 * While work is done a part in each frame, the right end of the bar says which part is next, with a bar whose part
 * that is done is in the accent, and the problem has the room that is left: the files that were dropped on the Content
 * Browser and wait to be imported (FImportQueue), as "Importing 2 of 5", or else the pictures of its tiles that wait to
 * be drawn (FUiThumbnails), as "Drawing pictures 3 of 12". While a build of the scripts runs, that is shown before the
 * pictures, as "Building scripts" and without a bar, as nobody knows how much of it there is.
 *
 * Left of that work, or at the right end without any, the bar says how it stands with the scripts of the project
 * (FUiScriptsStatus), in the colour of errors, of warnings or of any text, with what has to be done about it in the
 * tooltip. A click on it brings the Output Log in front.
 */
class FStatusBar
{
public:
	/**
	 * Lays the bar out across the bottom of the main window, and does what the user asked for in it. Call it before the
	 * panels are docked: they are docked in the room that it leaves.
	 */
	void Draw(FUiFrame& Frame);

private:
	/** A warning or an error as the bar shows it. */
	struct FProblem
	{
		/** The number of the message among all that were ever logged (FMemoryLogSink::FindNewest). */
		int64 Number = 0;

		ELogVerbosity Verbosity = ELogVerbosity::Warning;

		/** What the line of the message in the Output Log says (FOutputLogPanel::MakeLineText). */
		std::string Line;
	};

	/** Looks for the problem to show again if the log has changed since it was looked for. */
	void Refresh(const FEditor& Editor);

	/**
	 * Lays out the problem, if there is one to show.
	 *
	 * @param Width The room there is for it, in pixels.
	 */
	void DrawProblem(FUiFrame& Frame, float Width);

	/**
	 * Lays out how far the work that is being done has got: a text and, where that is known, a bar that fills, named
	 * "StatusBar/Tasks/<Name>" after the work, "Importing", "Scripts" or "Pictures".
	 */
	static void DrawTasks(
		FUiFrame& Frame, std::string_view Name, const std::string& Text, const std::optional<FUiProgress>& Progress);

	/** Lays out how it stands with the scripts, as wide as its text. */
	static void DrawScripts(FUiFrame& Frame, const FUiScriptsStatus& Status);

	/** The problem that is shown, or nothing. */
	std::optional<FProblem> Problem;

	/** What the log's revision was when the problem was looked for. */
	int64 FetchedRevision = -1;

	/**
	 * The number of the newest problem that the user went to the Output Log for: neither it nor the problems before it
	 * are shown again.
	 */
	int64 SeenNumber = -1;

	/**
	 * What is shown of the problem's line: as much of its beginning as fits. It is measured again for another
	 * problem, another width and another size of the letters, and not in every frame.
	 */
	std::string ShownLine;
	int64 ShownNumber = -1;
	float ShownWidth = 0.0f;
	float ShownFontSize = 0.0f;
};
