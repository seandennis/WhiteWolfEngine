#pragma once

#include "CoreMinimal.h"

#include "Logging/LogVerbosity.h"

#include <optional>
#include <string>

class FEditor;

/**
 * How it stands with the scripts of the project, as the status bar says it in a few words: whether the last build
 * failed, whether what was built waits to be loaded or could not be loaded, whether files have changed since, or that
 * all is well. It is one of these and not all of them: the first that holds (D-140).
 */
struct FUiScriptsStatus
{
	/**
	 * Says how a person builds the scripts, wherever the user interface asks for it: the entry of a menu and its keys.
	 */
	static constexpr const char* HowToBuild = "Build > Build Scripts (Ctrl+Alt+F11) builds the scripts of the project.";

	/** What the status bar says, as "Scripts: 2 errors". */
	std::string Text;

	/** Error or Warning where it is written in the colour of those, and nothing for the colour of any text. */
	std::optional<ELogVerbosity> Severity;

	/** The sentence that says why the scripts were not loaded, or empty. */
	std::string Reason;

	/**
	 * Whether the user has to build the scripts for it to be well, and can, so that the bar says how that is done: only
	 * in a project that has files of scripts, as no build begins without one.
	 */
	bool bAsksForBuild = false;

	/**
	 * Finds how it stands with the scripts of an editor's project. Nothing is read from the disk: whether files have
	 * changed is as the editor found it last (FEditor::GetScriptsState). A build that runs is not looked at: the
	 * status bar shows it as the work that is being done, and beside it how it stands until the build has ended. Where
	 * scripts are loaded and every file of them is gone, it is said how it stands, and no build is asked for.
	 *
	 * @return Nothing without a project, and in one that has no scripts, neither files nor loaded ones.
	 */
	EDITOR_API static std::optional<FUiScriptsStatus> Find(const FEditor& Editor);
};
