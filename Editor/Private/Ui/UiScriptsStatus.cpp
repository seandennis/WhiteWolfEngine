#include "Ui/UiScriptsStatus.h"

#include "Editor.h"
#include "Scripts/BuildDiagnostic.h"
#include "Scripts/BuildDiagnosticSeverity.h"
#include "Scripts/ScriptBuild.h"
#include "Scripts/ScriptBuildState.h"
#include "Scripts/ScriptsState.h"

#include <algorithm>
#include <cstddef>
#include <format>

namespace
{
	/** Says how many errors a build has that failed: one at least (FBuildDiagnostics::ParseFailure). */
	std::string DescribeErrors(const FScriptBuild& Build)
	{
		const std::ptrdiff_t Count =
			std::ranges::count(Build.GetDiagnostics(), EBuildDiagnosticSeverity::Error, &FBuildDiagnostic::Severity);
		return std::format("Scripts: {} {}", Count, Count == 1 ? "error" : "errors");
	}
}

std::optional<FUiScriptsStatus> FUiScriptsStatus::Find(const FEditor& Editor)
{
	const FScriptsState Files = Editor.GetScriptsState();
	const bool bHasScripts = Files.bHasSources || Editor.GetGameModule() != nullptr;
	if (Editor.GetProject() == nullptr || !bHasScripts)
	{
		return std::nullopt;
	}

	// Without a file of scripts no build can begin, and the entry of the menu cannot be chosen: nobody is sent to it.
	const bool bCanBuild = Files.bHasSources;
	if (const FScriptBuild* const Build = Editor.GetScriptBuild())
	{
		if (Build->GetState() == EScriptBuildState::Failed)
		{
			return FUiScriptsStatus{DescribeErrors(*Build), ELogVerbosity::Error, std::string(), bCanBuild};
		}
		// It was ended because it took too long, and what it had an error of is that alone.
		if (Build->GetState() == EScriptBuildState::TimedOut)
		{
			return FUiScriptsStatus{"Scripts not built", ELogVerbosity::Error, std::string(), bCanBuild};
		}
	}
	if (Editor.AreScriptsWaiting())
	{
		if (Editor.IsPlaying())
		{
			return FUiScriptsStatus{
				"Scripts built: loaded when the game stops", ELogVerbosity::Warning, std::string(), false};
		}
		// Without a game they wait for the end of a step, which ends with the gesture that holds it open, or of another
		// build, which ends by itself: the user has nothing to do for them, as a game has to be stopped.
		return FUiScriptsStatus{"Scripts built", std::nullopt, std::string(), false};
	}
	if (!Editor.GetScriptLoadError().empty())
	{
		return FUiScriptsStatus{"Scripts not loaded", ELogVerbosity::Warning, Editor.GetScriptLoadError(), bCanBuild};
	}
	if (Files.bIsStale)
	{
		return FUiScriptsStatus{"Scripts changed", ELogVerbosity::Warning, std::string(), bCanBuild};
	}
	return FUiScriptsStatus{"Scripts built", std::nullopt, std::string(), false};
}
