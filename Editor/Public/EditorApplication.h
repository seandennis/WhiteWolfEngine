#pragma once

#include "CoreMinimal.h"

#include <iosfwd>
#include <string>
#include <vector>

/**
 * What the editor's executable does, as a function that tests can call with streams of their own.
 *
 * WhiteWolfEditor                      opens the editor's window, asks which project to work on and runs until
 *                                      the window is closed
 * WhiteWolfEditor --mcp                serves an AI agent on standard input and output (FAgentServer) until the
 *                                      input ends, without a window
 * WhiteWolfEditor --screenshot <file>  draws the editor without a window or a display and saves the picture as a
 *                                      PNG file, of the size the editor's window opens with
 * WhiteWolfEditor --help               prints how to start the editor
 *
 * Only the editor in its window on the desktop reads and writes the settings of the person who is logged in
 * (FEditorSettings::GetUserFile), which is where the projects that were opened last and the layout of the panels
 * are remembered. An agent's session and a screenshot leave them alone, and are the same whoever starts them.
 */
class FEditorApplication
{
public:
	/** The exit code of the process when the editor did what was asked. */
	static constexpr int32 SuccessExitCode = 0;

	/**
	 * The exit code of the process when the editor could not do what was asked, for example because the machine has
	 * no display or no graphics card that the engine can draw with.
	 */
	static constexpr int32 FailureExitCode = 1;

	/** The exit code of the process for a command line that the editor does not understand, or cannot read. */
	static constexpr int32 UsageErrorExitCode = 2;

	/**
	 * Runs the editor.
	 *
	 * @param Arguments The command line without the name of the program, in UTF-8. An argument that is not UTF-8 is
	 * refused, with nothing done: a path made of what can be read of it would name another file (D-099).
	 * @param Input Where an agent's messages are read from.
	 * @param Output Where the answers to an agent, or the help, are written. With --mcp nothing else is written
	 * here: the protocol allows only its own messages on this stream.
	 * @param ErrorOutput Where errors are written, with the warnings and errors of the log.
	 * @return The exit code of the process: SuccessExitCode, FailureExitCode, or UsageErrorExitCode.
	 */
	EDITOR_API static int32 Run(const std::vector<std::string>& Arguments,
		std::istream& Input,
		std::ostream& Output,
		std::ostream& ErrorOutput);

	/**
	 * Runs the editor with a command line of UTF-16, as Windows keeps it and gives it to wmain: Run, once every
	 * argument is UTF-8. An argument that holds half of a surrogate pair without the other half, which no text can hold
	 * and Windows lets a name hold, is refused with UsageErrorExitCode and nothing done: a path made of what can be
	 * read of it would name another file (D-099).
	 */
	EDITOR_API static int32 RunUtf16(const std::vector<std::u16string>& Arguments,
		std::istream& Input,
		std::ostream& Output,
		std::ostream& ErrorOutput);
};
