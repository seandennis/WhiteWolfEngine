#pragma once

#include "CoreMinimal.h"

#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Settings/EditorSettings.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/** Returns the settings that a file holds, which a test expects to be a settings file. */
inline FEditorSettings LoadTestSettings(const std::filesystem::path& File)
{
	std::string Error;
	const std::optional<FEditorSettings> Settings = FEditorSettings::Load(File, Error);
	INFO("Error: ", Error);
	REQUIRE(Settings.has_value());
	return *Settings;
}

/** Returns how many warnings that begin with the given words were logged. */
inline int32 CountWarnings(const FScopedLogCapture& Capture, std::string_view Beginning)
{
	const std::vector<FLogMessage> Messages = Capture.GetMessages();
	return static_cast<int32>(std::ranges::count_if(Messages,
		[Beginning](const FLogMessage& Message)
		{ return Message.Verbosity == ELogVerbosity::Warning && Message.Text.starts_with(Beginning); }));
}

/** Returns true if a warning that begins with the given words was logged. */
inline bool WasWarned(const FScopedLogCapture& Capture, std::string_view Beginning)
{
	return CountWarnings(Capture, Beginning) > 0;
}
