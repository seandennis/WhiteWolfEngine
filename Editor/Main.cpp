// Entry point of WhiteWolfEditor, the editor's executable. Everything it does is in the Editor module, where the
// unit tests can reach it; see FEditorApplication.
#include "Core/ProcessDiagnostics.h"
#include "EditorApplication.h"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
// Windows keeps a command line in UTF-16. main would be given it in the code page of the system, in which a path of
// other letters is lost, so the editor reads it as Windows keeps it.
int wmain(int ArgumentCount, wchar_t** Arguments)
#else
int main(int ArgumentCount, char** Arguments)
#endif
{
	// An agent that starts the editor is not there to answer a dialog: a crash must end the process.
	FProcessDiagnostics::DisableErrorDialogs();
	FProcessDiagnostics::EnableMemoryLeakReport();

#if defined(_WIN32)
	// A wchar_t of Windows is one unit of UTF-16, taken by its value.
	std::vector<std::u16string> ArgumentList;
	for (int Index = 1; Index < ArgumentCount; ++Index)
	{
		const std::wstring_view Argument(Arguments[Index]);
		ArgumentList.emplace_back(Argument.begin(), Argument.end());
	}
	return FEditorApplication::RunUtf16(ArgumentList, std::cin, std::cout, std::cerr);
#else
	// The bytes of the command line as the system gives them, which FEditorApplication::Run refuses if they are not
	// UTF-8.
	std::vector<std::string> ArgumentList;
	for (int Index = 1; Index < ArgumentCount; ++Index)
	{
		ArgumentList.emplace_back(Arguments[Index]);
	}
	return FEditorApplication::Run(ArgumentList, std::cin, std::cout, std::cerr);
#endif
}
