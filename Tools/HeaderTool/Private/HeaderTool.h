#pragma once

#include "Core/CoreTypes.h"

#include <iosfwd>
#include <span>
#include <string>

/**
 * The header tool as a whole. It reads every header under a module's source directories and writes the source file that
 * registers the module's reflected classes, and, where it is asked to, the names of those classes. Or it writes a hash
 * of the headers that a module gives to others (FInterfaceHash).
 */
class FHeaderTool
{
public:
	/**
	 * Runs the tool.
	 *
	 * @param Arguments The command line, without the program name. To write the source file of a module:
	 *
	 *     --output <file>   The source file to write.
	 *     --classes <file>  Optional: a file to write the names of the module's reflected classes to, as JSON, in the
	 *                       order in which the source file registers them: {"Classes": ["WDoor", "WHinge"]}.
	 *     --root <dir>      A directory to search for headers (*.h), with its subdirectories. Give one for each
	 *                       include directory of the module; a header is included by its path below its root.
	 *
	 * And to write the hash of a module's headers, which are read as bytes and not looked into:
	 *
	 *     --interface-hash <file>  The file to write: the 16 digits of the hash and nothing else.
	 *     --root <dir>             As above.
	 *
	 * The directory of a file that is written is created if needed, and a file that holds already what would be written
	 * is left as it is, with the time at which it was written.
	 *
	 * @param ErrorStream Receives every problem, one per line, as "file(line): error: message".
	 * @return 0 if the files were written, 1 if a header has an error, 2 if the arguments are wrong or a file could
	 * not be read or written. With 1, and where a header or a directory could not be read, nothing is written.
	 */
	static int32 Run(std::span<const std::string> Arguments, std::ostream& ErrorStream);
};
