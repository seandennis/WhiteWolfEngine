// Entry point of WhiteWolfEditor, the editor's executable. Everything it does is in the Editor module, where the
// unit tests can reach it; see FEditorApplication.
#include "Core/FileHelper.h"
#include "Core/ProcessDiagnostics.h"
#include "EditorApplication.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
// Windows keeps a command line in UTF-16. main would be given it in the code page of the system, in which a path of
// other letters is lost, so the editor reads it as Windows keeps it and makes UTF-8 of it, as of a path.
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
		ArgumentList.push_back(FFileHelper::PathToUtf8(std::filesystem::path(Arguments[Index])));
	}

	return FEditorApplication::Run(ArgumentList, std::cin, std::cout, std::cerr);
}
