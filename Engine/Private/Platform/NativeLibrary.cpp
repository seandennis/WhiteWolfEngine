#include "Platform/NativeLibrary.h"

#include "Core/FileHelper.h"
#include "Core/Utf8.h"
#include "Platform/Platform.h"
#include "Platform/SystemError.h"

#include <format>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#include <windows.h>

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
	/** Returns the file of a module that is loaded, as the system names it, or nothing if the system does not say. */
	std::optional<std::filesystem::path> FindModuleFile(HMODULE Module)
	{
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
	}
#else
	/** Returns the file of a module that is loaded, as the system names it, or nothing if the system does not say. */
	std::optional<std::filesystem::path> FindModuleFile(const link_map& Map)
	{
		std::error_code Error;
		// The program itself has no name in the list of what is loaded; the system names it in /proc.
		if (Map.l_name == nullptr || Map.l_name[0] == '\0')
		{
			const std::filesystem::path Program = std::filesystem::read_symlink("/proc/self/exe", Error);
			return Error ? std::nullopt : std::optional<std::filesystem::path>(Program);
		}
		const std::filesystem::path Library = std::filesystem::absolute(Map.l_name, Error);
		return Error ? std::nullopt : std::optional<std::filesystem::path>(Library.lexically_normal());
	}
#endif
}

bool FNativeLibrary::Load(const std::filesystem::path& Path, std::string& OutError)
{
	// The handle does nothing when it is dropped, so the library stays loaded until the process ends.
	return LoadUnloadable(Path, OutError).has_value();
}

std::optional<FNativeLibraryHandle> FNativeLibrary::LoadUnloadable(
	const std::filesystem::path& Path, std::string& OutError)
{
	if (!Path.is_absolute())
	{
		OutError = std::format(
			"cannot load the library '{}': a library is loaded from a whole path", FFileHelper::PathToUtf8(Path));
		return std::nullopt;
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
			FSystemError::Describe(Error, FFileHelper::PathToUtf8(NormalPath.filename())));
		return std::nullopt;
	}
#else
	// The libraries it needs are found through the paths that the build wrote into it, which lead beside it.
	void* const Module = dlopen(NormalPath.c_str(), RTLD_NOW | RTLD_LOCAL);
	if (Module == nullptr)
	{
		const char* const Reason = dlerror();
		OutError = std::format("cannot load the library '{}': {}",
			FFileHelper::PathToUtf8(NormalPath),
			Reason != nullptr ? FUtf8::MakeValid(Reason) : std::string("the system gives no reason"));
		return std::nullopt;
	}
#endif
	return FNativeLibraryHandle(Module, NormalPath);
}

bool FNativeLibrary::Unload(FNativeLibraryHandle&& Handle, std::string& OutError)
{
	WW_CHECKF(Handle.Module != nullptr, "A library cannot be unloaded by an empty handle");
#if defined(_WIN32)
	if (FreeLibrary(static_cast<HMODULE>(Handle.Module)) == FALSE)
	{
		const DWORD Error = GetLastError();
		OutError = std::format("cannot unload the library '{}': {}",
			FFileHelper::PathToUtf8(Handle.Path),
			FSystemError::Describe(Error, FFileHelper::PathToUtf8(Handle.Path.filename())));
		return false;
	}
#else
	if (dlclose(Handle.Module) != 0)
	{
		const char* const Reason = dlerror();
		OutError = std::format("cannot unload the library '{}': {}",
			FFileHelper::PathToUtf8(Handle.Path),
			Reason != nullptr ? FUtf8::MakeValid(Reason) : std::string("the system gives no reason"));
		return false;
	}
#endif
	const FNativeLibraryHandle Unloaded = std::move(Handle);
	if (IsLoaded(Unloaded.Path))
	{
		WW_LOG(LogPlatform,
			Warning,
			"The library '{}' was unloaded and is still loaded: something else holds it",
			FFileHelper::PathToUtf8(Unloaded.Path));
	}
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
	return FindModuleFile(Module);
#else
	Dl_info Info{};
	link_map* Map = nullptr;
	if (dladdr1(Address, &Info, reinterpret_cast<void**>(&Map), RTLD_DL_LINKMAP) == 0 || Map == nullptr)
	{
		return std::nullopt;
	}
	return FindModuleFile(*Map);
#endif
}

std::optional<std::filesystem::path> FNativeLibrary::FindFile(const FNativeLibraryHandle& Handle)
{
	WW_CHECKF(Handle.Module != nullptr, "An empty handle is of no library, whose file could be found");
#if defined(_WIN32)
	return FindModuleFile(static_cast<HMODULE>(Handle.Module));
#else
	link_map* Map = nullptr;
	if (dlinfo(Handle.Module, RTLD_DI_LINKMAP, &Map) != 0 || Map == nullptr)
	{
		return std::nullopt;
	}
	return FindModuleFile(*Map);
#endif
}

std::filesystem::path FNativeLibrary::GetEngineLibraryPath()
{
	const std::optional<std::filesystem::path> Path = FindModuleOfAddress(&EngineLibraryMarker);
	WW_CHECKF(Path.has_value(), "The file of the engine's own library cannot be found");
	return *Path;
}
