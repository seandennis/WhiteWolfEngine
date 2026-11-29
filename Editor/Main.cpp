// Entry point of WhiteWolfEditor, the editor's executable. Everything it does is in the Editor module, where the
// unit tests can reach it; see FEditorApplication.
#include "Core/ProcessDiagnostics.h"
#include "Core/Utf8.h"
#include "EditorApplication.h"

#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
// Windows keeps a command line in UTF-16. main would be given it in the code page of the system, in which a path of
// other letters is lost, so the editor reads it as Windows keeps it and makes UTF-8 of it.
int wmain(int ArgumentCount, wchar_t** Arguments)
#else
int main(int ArgumentCount, char** Arguments)
#endif
{
	// An agent that starts the editor is not there to answer a dialog: a crash must end the process.
	FProcessDiagnostics::DisableErrorDialogs();
	FProcessDiagnostics::EnableMemoryLeakReport();

	std::vector<std::string> ArgumentList;
	for (int Index = 1; Index < ArgumentCount; ++Index)
	{
#if defined(_WIN32)
		// A wchar_t of Windows is one unit of UTF-16, taken by its value.
		const std::wstring_view Wide(Arguments[Index]);
		const std::u16string Units(Wide.begin(), Wide.end());
		const std::optional<std::string> Argument = FUtf8::FromUtf16(Units);
		if (!Argument.has_value())
		{
			// Windows lets a name hold half of a surrogate pair without the other half, which no text can hold: a path
			// made of what can be read of it would name another file (D-099).
			std::cerr << std::format("The editor cannot read its command line: \"{}\" holds half of a surrogate pair "
									 "without the other half.\n",
				FUtf8::FromUtf16Mended(Units));
			return FEditorApplication::UsageErrorExitCode;
		}
		ArgumentList.push_back(*Argument);
#else
		// The bytes of the command line as the system gives them, which FEditorApplication::Run refuses if they are
		// not UTF-8.
		ArgumentList.emplace_back(Arguments[Index]);
#endif
	}

	return FEditorApplication::Run(ArgumentList, std::cin, std::cout, std::cerr);
}
