#pragma once

#include "CoreMinimal.h"

#include "Commands/CommandResult.h"
#include "Json/JsonValue.h"

#include <filesystem>
#include <string>
#include <string_view>

class FCommandArguments;
class FEditor;
class FImage;

/**
 * What a command that takes a picture does with it, as Viewport.Capture and Asset.Capture do: returns it as a PNG
 * image after what the command returns, or writes it to a PNG file that the command's argument Path names.
 */
class FCommandPicture
{
public:
	/** What the parameter Path of such a command is described as. */
	static constexpr std::string_view PathDescription =
		"A whole path to a PNG file, such as C:/Pictures/Level1.png, to write the picture to instead of returning it. "
		"Folders that are not there are made, and a file that is there is replaced.";

	/**
	 * Reads the argument Path of such a command, which may be left out.
	 *
	 * @param OutFile Receives the file, or an empty path if Path was left out.
	 * @param OutError Receives the command's failure, a whole sentence, if Path is not a whole path to a PNG file: a
	 * picture is no file of the project, and a relative path would be taken as one.
	 * @return False if Path was given and is not such a path.
	 */
	static bool ReadPath(const FCommandArguments& Arguments, std::filesystem::path& OutFile, std::string& OutError);

	/**
	 * Returns what a command that took a picture returns: the picture as a PNG image after Value or, if a file was
	 * asked for, Value with "Path" and no picture, once the picture is written there. A file that is written may be
	 * one of the project's content, which the editor is told of (FEditor::NoteContentChange).
	 *
	 * @param File The file that ReadPath gave; empty to return the picture.
	 * @return A failure that says why, if the picture could not be written or encoded.
	 */
	static FCommandResult Finish(
		FEditor& Editor, const FImage& Picture, const std::filesystem::path& File, FJsonValue Value);
};
