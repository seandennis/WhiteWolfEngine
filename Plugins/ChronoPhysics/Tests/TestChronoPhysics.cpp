#include "TestChronoPhysics.h"

#include "Core/FileHelper.h"

#include <cstdio>
#include <filesystem>
#include <iostream>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace
{
	/** The file descriptor of standard output. */
	constexpr int StandardOutput = 1;

	/** The file descriptor of standard error. */
	constexpr int StandardError = 2;

	/** Returns the file that what is written goes into, in the capture's directory. */
	std::filesystem::path GetCaptureFile(const std::filesystem::path& Directory)
	{
		return Directory / "Captured.txt";
	}

	/** Writes out what the C and C++ streams of standard output and standard error hold, to where they go now. */
	void FlushStandardStreams()
	{
		std::cout.flush();
		std::cerr.flush();
		std::fflush(stdout);
		std::fflush(stderr);
	}

	/** Opens a file to write to, empty, and returns its file descriptor, or -1 if it cannot be opened. */
	int OpenToWrite(const std::filesystem::path& Path)
	{
#if defined(_WIN32)
		int Descriptor = -1;
		const errno_t Error = _wsopen_s(
			&Descriptor, Path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _SH_DENYNO, _S_IREAD | _S_IWRITE);
		return Error == 0 ? Descriptor : -1;
#else
		return open(Path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR);
#endif
	}

	/** Returns a new file descriptor of what a file descriptor refers to, or -1. */
	int DuplicateDescriptor(int Descriptor)
	{
#if defined(_WIN32)
		return _dup(Descriptor);
#else
		return dup(Descriptor);
#endif
	}

	/** Makes a file descriptor refer to what another refers to, and returns whether it does. */
	bool RedirectDescriptor(int Source, int Target)
	{
#if defined(_WIN32)
		return _dup2(Source, Target) == 0;
#else
		return dup2(Source, Target) == Target;
#endif
	}

	/** Closes a file descriptor. */
	void CloseDescriptor(int Descriptor)
	{
#if defined(_WIN32)
		_close(Descriptor);
#else
		close(Descriptor);
#endif
	}
}

FScopedStandardStreamsCapture::FScopedStandardStreamsCapture()
{
	// What the streams hold from before goes where it was meant to.
	FlushStandardStreams();
	const int File = OpenToWrite(GetCaptureFile(Directory.GetPath()));
	if (File < 0)
	{
		return;
	}
	SavedOutput = DuplicateDescriptor(StandardOutput);
	SavedError = DuplicateDescriptor(StandardError);
	bIsCapturing = SavedOutput >= 0 && SavedError >= 0 && RedirectDescriptor(File, StandardOutput) &&
		RedirectDescriptor(File, StandardError);
	// Standard output and standard error keep the file open while they refer to it.
	CloseDescriptor(File);
	if (!bIsCapturing)
	{
		Restore();
	}
}

FScopedStandardStreamsCapture::~FScopedStandardStreamsCapture()
{
	Restore();
}

bool FScopedStandardStreamsCapture::IsCapturing() const
{
	return bIsCapturing;
}

std::optional<std::string> FScopedStandardStreamsCapture::Finish()
{
	if (!bIsCapturing)
	{
		return std::nullopt;
	}
	Restore();

	std::string Captured;
	std::string Error;
	if (!FFileHelper::LoadFileToString(GetCaptureFile(Directory.GetPath()), Captured, Error))
	{
		return std::nullopt;
	}
	return Captured;
}

void FScopedStandardStreamsCapture::Restore()
{
	// What the streams hold goes into the file before they are sent back.
	FlushStandardStreams();
	// A test run whose output goes nowhere cannot go on: what it reports would be lost.
	if (SavedOutput >= 0)
	{
		const bool bIsSentBack = RedirectDescriptor(SavedOutput, StandardOutput);
		WW_CHECKF(bIsSentBack, "Standard output cannot be sent back to where it went before it was captured");
		CloseDescriptor(SavedOutput);
		SavedOutput = -1;
	}
	if (SavedError >= 0)
	{
		const bool bIsSentBack = RedirectDescriptor(SavedError, StandardError);
		WW_CHECKF(bIsSentBack, "Standard error cannot be sent back to where it went before it was captured");
		CloseDescriptor(SavedError);
		SavedError = -1;
	}
	bIsCapturing = false;
}
