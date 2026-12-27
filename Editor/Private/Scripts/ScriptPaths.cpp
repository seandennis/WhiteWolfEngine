#include "Scripts/ScriptPaths.h"

#include <algorithm>
#include <cstddef>

namespace
{
	/** Returns whether a name can be a part of a path: one name on every system, and no way up. */
	bool IsPlainName(std::string_view Name)
	{
		// A ":" would begin a drive of Windows, or name a second stream of a file.
		return !Name.empty() && Name != "." && Name != ".." && Name.find_first_of("\\:") == std::string_view::npos;
	}
}

bool FScriptPaths::HasPlainNames(std::string_view Path)
{
	std::size_t Begin = 0;
	for (std::size_t End = Path.find('/'); End != std::string_view::npos; End = Path.find('/', Begin))
	{
		if (!IsPlainName(Path.substr(Begin, End - Begin)))
		{
			return false;
		}
		Begin = End + 1;
	}
	return IsPlainName(Path.substr(Begin));
}

bool FScriptPaths::IsBelow(const std::filesystem::path& Path, const std::filesystem::path& Directory)
{
	const auto [PathPart, DirectoryPart] = std::mismatch(Path.begin(), Path.end(), Directory.begin(), Directory.end());
	return DirectoryPart == Directory.end() && PathPart != Path.end();
}
