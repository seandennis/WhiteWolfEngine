#include "Platform/NativeLibrary.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"

#include <format>
#include <string>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>

#include <cstddef>
#include <utility>
#include <vector>
#else
#include <dlfcn.h>
#include <link.h>
#endif

namespace
{
	/** A byte of the engine's library, whose address says which file that library is. */
	constinit const char EngineLibraryMarker = 0;

#if defined(_WIN32)
	/**
	 * Returns a message of the system with a text in the place of its first insert, "%1", as in "%1 is not a valid
	 * Win32 application". A message is asked for without its inserts, because which inserts it has is not known, and
	 * the system leaves them as they are. Only the first is filled in: it is the file that a message about loading a
	 * library names.
	 */
	std::string FillFirstInsert(std::string Message, std::string_view Text)
	{
		std::size_t At = Message.find("%1");
		while (At != std::string::npos)
		{
			Message.replace(At, 2, Text);
			At = Message.find("%1", At + Text.size());
		}
		return Message;
	}

	/**
	 * Returns what Windows says of one of its error codes, without the full stop and the line break that it ends
	 * with, and with the name of what the error is about in the place of the insert that names it. The text is asked
	 * for as UTF-16, because the narrow text would be in the code page of the machine.
	 */
	std::string DescribeSystemError(DWORD Error, std::string_view Subject)
	{
		LPWSTR Buffer = nullptr;
		const DWORD Length =
			FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
				nullptr,
				Error,
				0,
				reinterpret_cast<LPWSTR>(&Buffer),
				0,
				nullptr);
		std::string Message;
		if (Length != 0 && Buffer != nullptr)
		{
			const std::wstring_view Wide(Buffer, Length);
			Message = FUtf8::FromUtf16Mended(std::u16string(Wide.begin(), Wide.end()));
		}
		LocalFree(Buffer);

		const std::size_t End = Message.find_last_not_of(". \t\r\n");
		Message.erase(End == std::string::npos ? 0 : End + 1);
		return Message.empty() ? std::format("error {}", Error) : FillFirstInsert(std::move(Message), Subject);
	}
#endif
}

bool FNativeLibrary::Load(const std::filesystem::path& Path, std::string& OutError)
{
	if (!Path.is_absolute())
	{
		OutError = std::format(
			"cannot load the library '{}': a library is loaded from a whole path", FFileHelper::PathToUtf8(Path));
		return false;
	}
	const std::filesystem::path NormalPath = Path.lexically_normal();

#if defined(_WIN32)
	// The library's own directory first, for the libraries it needs, then the program's directory and the system's.
	// Not the working directory, nor the PATH. And no window of the system, such as one about a file that is no
	// library, for this thread while it loads.
	DWORD PreviousErrorMode = 0;
	const bool bHasSetErrorMode = SetThreadErrorMode(SEM_FAILCRITICALERRORS, &PreviousErrorMode) != FALSE;
	const HMODULE Module = LoadLibraryExW(
		NormalPath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
	const DWORD Error = Module == nullptr ? GetLastError() : ERROR_SUCCESS;
	if (bHasSetErrorMode)
	{
		SetThreadErrorMode(PreviousErrorMode, nullptr);
	}
	if (Module == nullptr)
	{
		// The system's reason names the library by its file's name, as the sentence names it already by its path.
		OutError = std::format("cannot load the library '{}': {}",
			FFileHelper::PathToUtf8(NormalPath),
			DescribeSystemError(Error, FFileHelper::PathToUtf8(NormalPath.filename())));
		return false;
	}
#else
	// The handle is never closed: the library stays loaded until the process ends. The libraries it needs are found
	// through the paths that the build wrote into it, which lead beside it.
	if (dlopen(NormalPath.c_str(), RTLD_NOW | RTLD_LOCAL) == nullptr)
	{
		const char* const Reason = dlerror();
		OutError = std::format("cannot load the library '{}': {}",
			FFileHelper::PathToUtf8(NormalPath),
			Reason != nullptr ? FUtf8::MakeValid(Reason) : std::string("the system gives no reason"));
		return false;
	}
#endif
	return true;
}

bool FNativeLibrary::IsLoaded(const std::filesystem::path& Path)
{
	if (!Path.is_absolute())
	{
		return false;
	}
	const std::filesystem::path NormalPath = Path.lexically_normal();
#if defined(_WIN32)
	// Windows compares the whole path, with backslashes, with those of the modules it has loaded, ignoring case.
	HMODULE Module = nullptr;
	return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, NormalPath.c_str(), &Module) != FALSE;
#else
	// Asking with RTLD_NOLOAD loads nothing, and gives a handle only to a library that is loaded, whose count of
	// handles it raises: the handle is closed again at once.
	void* const Handle = dlopen(NormalPath.c_str(), RTLD_NOW | RTLD_NOLOAD);
	if (Handle == nullptr)
	{
		return false;
	}
	dlclose(Handle);
	return true;
#endif
}

std::optional<std::filesystem::path> FNativeLibrary::FindModuleOfAddress(const void* Address)
{
#if defined(_WIN32)
	HMODULE Module = nullptr;
	const DWORD Flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
	if (GetModuleHandleExW(Flags, static_cast<LPCWSTR>(Address), &Module) == FALSE)
	{
		return std::nullopt;
	}

	// The length of the name is not known beforehand: a buffer that is filled to its end may have cut it short.
	std::vector<wchar_t> Buffer(MAX_PATH);
	while (true)
	{
		const DWORD Length = GetModuleFileNameW(Module, Buffer.data(), static_cast<DWORD>(Buffer.size()));
		if (Length == 0)
		{
			return std::nullopt;
		}
		if (Length < Buffer.size())
		{
			return std::filesystem::path(std::wstring(Buffer.data(), Length));
		}
		Buffer.resize(Buffer.size() * 2);
	}
#else
	Dl_info Info{};
	link_map* Map = nullptr;
	if (dladdr1(Address, &Info, reinterpret_cast<void**>(&Map), RTLD_DL_LINKMAP) == 0 || Map == nullptr)
	{
		return std::nullopt;
	}
	// The program itself has no name in the list of what is loaded; the system names it in /proc.
	if (Map->l_name == nullptr || Map->l_name[0] == '\0')
	{
		std::error_code Error;
		const std::filesystem::path Program = std::filesystem::read_symlink("/proc/self/exe", Error);
		return Error ? std::nullopt : std::optional<std::filesystem::path>(Program);
	}
	std::error_code Error;
	const std::filesystem::path Library = std::filesystem::absolute(Map->l_name, Error);
	return Error ? std::nullopt : std::optional<std::filesystem::path>(Library.lexically_normal());
#endif
}

std::filesystem::path FNativeLibrary::GetEngineLibraryPath()
{
	const std::optional<std::filesystem::path> Path = FindModuleOfAddress(&EngineLibraryMarker);
	WW_CHECKF(Path.has_value(), "The file of the engine's own library cannot be found");
	return *Path;
}
