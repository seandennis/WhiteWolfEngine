#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <utility>

/**
 * A library that was loaded so that it can be unloaded again: what FNativeLibrary::LoadUnloadable gives and
 * FNativeLibrary::Unload takes. It can be moved and not copied, so a library is unloaded once for each time that it
 * was loaded.
 *
 * Destroying a handle, or moving another into it, unloads nothing: the library stays loaded until the process ends.
 * Unloading runs code of the library and takes away what may still be in use, so it happens only where it is asked for.
 */
class FNativeLibraryHandle
{
public:
	/** Takes over the library of another handle, which is then empty. */
	FNativeLibraryHandle(FNativeLibraryHandle&& Other) noexcept
		: Module(std::exchange(Other.Module, nullptr))
		, Path(std::move(Other.Path))
	{
	}

	FNativeLibraryHandle& operator=(FNativeLibraryHandle&& Other) noexcept
	{
		Module = std::exchange(Other.Module, nullptr);
		Path = std::move(Other.Path);
		return *this;
	}

	FNativeLibraryHandle(const FNativeLibraryHandle&) = delete;
	FNativeLibraryHandle& operator=(const FNativeLibraryHandle&) = delete;
	~FNativeLibraryHandle() = default;

private:
	friend class FNativeLibrary;

	FNativeLibraryHandle(void* InModule, std::filesystem::path InPath)
		: Module(InModule)
		, Path(std::move(InPath))
	{
	}

	/** What the system knows the loaded library by: an HMODULE on Windows, what dlopen gave elsewhere. */
	void* Module = nullptr;

	/** The whole path that the library was loaded from. */
	std::filesystem::path Path;
};
