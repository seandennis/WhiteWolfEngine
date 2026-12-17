#include "EditorApplication.h"

#include "Agent/AgentServer.h"
#include "Audio/AudioDeviceBackends.h"
#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Editor.h"
#include "EditorWindow.h"
#include "EditorWindowDescription.h"
#include "Logging/Log.h"
#include "Logging/StreamLogSink.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Platform/Platform.h"
#include "Platform/PlatformMode.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Rendering/RenderTarget.h"
#include "Settings/EditorSettings.h"
#include "Ui/EditorUi.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{
	constexpr std::string_view Usage =
		"White Wolf Engine editor\n"
		"\n"
		"  WhiteWolfEditor                      Open the editor. It asks which project to work on.\n"
		"  WhiteWolfEditor --mcp                Serve an AI agent: a Model Context Protocol server on standard\n"
		"                                       input and output, in which every command of the editor is a tool.\n"
		"                                       No window is opened.\n"
		"  WhiteWolfEditor --screenshot <file>  Draw the editor without opening a window and save the picture as\n"
		"                                       a PNG file: the editor before a project is opened. Needs no\n"
		"                                       display.\n"
		"  WhiteWolfEditor --help               Print this help.\n";

	/** How many frames are drawn before a screenshot is taken: a new layout takes a few to settle. */
	constexpr int32 ScreenshotFrameCount = 4;

	/** The time between two frames of a screenshot, which nobody watches: that of a display at 60 pictures a second. */
	constexpr double ScreenshotFrameSeconds = 1.0 / 60.0;

	/** How long the editor rests between looks at a window that is minimised, where nothing paces it. */
	constexpr std::chrono::milliseconds MinimisedWait(50);

	/**
	 * Runs the editor in a window that is already open: frame after frame, until the user closes the window or,
	 * if a number of frames is given, that many have been drawn.
	 *
	 * @param FixedFrameSeconds The time each frame is taken to last; the time that really passed if not given.
	 * @return False, having written the reason to ErrorOutput, if a frame could not be drawn.
	 */
	bool RunFrames(FEditorWindow& Window,
		std::optional<int32> MaxFrameCount,
		std::optional<double> FixedFrameSeconds,
		std::ostream& ErrorOutput)
	{
		std::chrono::steady_clock::time_point LastFrameTime = std::chrono::steady_clock::now();
		int32 FrameCount = 0;
		while (!Window.ShouldClose() && (!MaxFrameCount.has_value() || FrameCount < *MaxFrameCount))
		{
			FPlatform::PollEvents();

			const std::chrono::steady_clock::time_point Now = std::chrono::steady_clock::now();
			const double ElapsedSeconds = std::chrono::duration<double>(Now - LastFrameTime).count();
			const double DeltaSeconds = FixedFrameSeconds.value_or(ElapsedSeconds);
			LastFrameTime = Now;

			std::string Error;
			if (!Window.RunFrame(DeltaSeconds, Error))
			{
				ErrorOutput << "The editor could not draw: " << Error << ".\n";
				return false;
			}
			// Objects that were destroyed since the last frame are collected a little at a time.
			FGarbageCollector::Tick(DeltaSeconds);
			++FrameCount;

			if (!Window.HasArea())
			{
				// Showing a picture is what paces the editor to the display. A minimised window is shown none.
				std::this_thread::sleep_for(MinimisedWait);
			}
		}
		return true;
	}

	/** Saves what the editor's window shows as a PNG file. */
	bool SavePicture(const FEditorWindow& Window, const std::filesystem::path& Path, std::ostream& ErrorOutput)
	{
		const FRenderTarget* const Picture = Window.GetPicture();
		FImage Image;
		std::string Error;
		const bool bSaved =
			Picture != nullptr && Picture->ReadPixels(Image, Error) && FImageFile::SavePng(Image, Path, Error);
		if (!bSaved)
		{
			ErrorOutput << "The picture of the editor was not saved: "
						<< (Picture != nullptr ? Error : "no frame was drawn") << ".\n";
		}
		return bSaved;
	}

	/**
	 * Opens the editor's window and runs the editor in it.
	 *
	 * @param ScreenshotPath If given, the window exists in memory only, a few frames are drawn and the picture is
	 * saved there. Otherwise the window is on the desktop and the editor runs until the user closes it.
	 */
	int32 RunInWindow(const std::optional<std::filesystem::path>& ScreenshotPath, std::ostream& ErrorOutput)
	{
		const std::shared_ptr<FStreamLogSink> LogSink =
			std::make_shared<FStreamLogSink>(ErrorOutput, ELogVerbosity::Warning);
		FLog::AddSink(LogSink);

		const bool bIsScreenshot = ScreenshotPath.has_value();
		int32 ExitCode = FEditorApplication::FailureExitCode;
		std::string Error;
		if (!FPlatform::Initialize(bIsScreenshot ? EPlatformMode::Headless : EPlatformMode::Windowed, Error))
		{
			ErrorOutput << "The editor could not open a window: " << Error << ".\n";
		}
		else
		{
			{
				FEditor Editor;
				if (!bIsScreenshot)
				{
					// The editor that a person works in remembers from one run to the next which projects were
					// opened and how its panels were laid out. It is told where before its window is made, which
					// is laid out as it was left. A screenshot is the same whoever takes it.
					Editor.SetSettingsFile(FEditorSettings::GetUserFile());
					// And hears the games that it plays. A screenshot plays none, and an agent's session hears
					// nothing, so that neither depends on the sound of the machine.
					Editor.OpenAudioDevice(EAudioDeviceBackends::System);
				}

				// On the desktop the editor takes the whole screen, as a program to work in does. A screenshot has
				// the size the window is restored to.
				FEditorWindowDescription Description;
				Description.bMaximized = !bIsScreenshot;
				const std::unique_ptr<FEditorWindow> Window = FEditorWindow::Create(Editor, Description, Error);
				if (Window == nullptr)
				{
					ErrorOutput << "The editor could not open its window: " << Error << ".\n";
				}
				else if (bIsScreenshot)
				{
					const bool bSucceeded =
						RunFrames(*Window, ScreenshotFrameCount, ScreenshotFrameSeconds, ErrorOutput) &&
						SavePicture(*Window, *ScreenshotPath, ErrorOutput);
					ExitCode = bSucceeded ? FEditorApplication::SuccessExitCode : FEditorApplication::FailureExitCode;
				}
				else
				{
					// The editor that a person works in begins by asking which project to work on: a game is made in
					// a project.
					Window->GetUi().AskForProject();

					const bool bSucceeded = RunFrames(*Window, std::nullopt, std::nullopt, ErrorOutput);
					ExitCode = bSucceeded ? FEditorApplication::SuccessExitCode : FEditorApplication::FailureExitCode;
				}
			}
			// The editor's scene is destroyed with the editor; this returns its memory before the process ends.
			CollectGarbage();
			FPlatform::Shutdown();
		}

		FLog::RemoveSink(LogSink);
		return ExitCode;
	}

	/** Serves an agent on the given streams until the input ends. */
	void ServeAgent(std::istream& Input, std::ostream& Output, std::ostream& ErrorOutput)
	{
		// Standard output belongs to the protocol, so what the log has to say goes to the error stream.
		const std::shared_ptr<FStreamLogSink> LogSink =
			std::make_shared<FStreamLogSink>(ErrorOutput, ELogVerbosity::Warning);
		FLog::AddSink(LogSink);
		{
			FEditor Editor;
			FAgentServer Server(Editor);
			Server.Run(Input, Output);
		}
		// The editor's scene is destroyed with the editor; this returns its memory before the process ends.
		CollectGarbage();
		FLog::RemoveSink(LogSink);
	}
}

int32 FEditorApplication::Run(
	const std::vector<std::string>& Arguments, std::istream& Input, std::ostream& Output, std::ostream& ErrorOutput)
{
	// A path made of what can be read of an argument that is not text would name another file (D-099).
	const auto NotUtf8 =
		std::ranges::find_if(Arguments, [](const std::string& Argument) { return !FUtf8::IsValid(Argument); });
	if (NotUtf8 != Arguments.end())
	{
		ErrorOutput << std::format(
			"The editor cannot read its command line: \"{}\" is not UTF-8.\n", FUtf8::MakeValid(*NotUtf8));
		return UsageErrorExitCode;
	}

	if (Arguments.empty())
	{
		return RunInWindow(std::nullopt, ErrorOutput);
	}
	if (Arguments.size() == 1 && Arguments[0] == "--mcp")
	{
		ServeAgent(Input, Output, ErrorOutput);
		return SuccessExitCode;
	}
	if (Arguments.size() == 2 && Arguments[0] == "--screenshot")
	{
		return RunInWindow(FFileHelper::PathFromUtf8(Arguments[1]), ErrorOutput);
	}
	if (Arguments.size() == 1 && Arguments[0] == "--help")
	{
		Output << Usage;
		return SuccessExitCode;
	}

	ErrorOutput << "The editor does not understand its command line.\n\n" << Usage;
	return UsageErrorExitCode;
}

int32 FEditorApplication::RunUtf16(
	const std::vector<std::u16string>& Arguments, std::istream& Input, std::ostream& Output, std::ostream& ErrorOutput)
{
	std::vector<std::string> Utf8Arguments;
	Utf8Arguments.reserve(Arguments.size());
	for (const std::u16string& Argument : Arguments)
	{
		std::optional<std::string> Converted = FUtf8::FromUtf16(Argument);
		if (!Converted.has_value())
		{
			ErrorOutput << std::format("The editor cannot read its command line: \"{}\" holds half of a surrogate pair "
									   "without the other half.\n",
				FUtf8::FromUtf16Mended(Argument));
			return UsageErrorExitCode;
		}
		Utf8Arguments.push_back(std::move(*Converted));
	}
	return Run(Utf8Arguments, Input, Output, ErrorOutput);
}
