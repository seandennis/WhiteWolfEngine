#include "Logging/Log.h"

#include "Core/Assert.h"
#include "Logging/LogSink.h"
#include "Logging/LogState.h"
#include "Platform/NativeLibrary.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <utility>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

constinit FLogCategory LogCore("LogCore", ELogVerbosity::Log);

namespace
{
	/** Returns the file of the module that holds an address, or nothing if it is in none. */
	std::filesystem::path FindModuleFile(const void* Address)
	{
		return FNativeLibrary::FindModuleOfAddress(Address).value_or(std::filesystem::path());
	}
}

/**
 * The address in the code that called the function in which this stands, to which the function returns.
 *
 * That is an address of whoever gave the log something because no compiler makes the call of FLog::AddSink or
 * FLog::SetFatalErrorHandler a jump, not even where it is the last thing that a function does: both take what they are
 * given by value, a std::shared_ptr and a std::function, which by the calling conventions of Windows and of Linux the
 * caller makes in its own frame, so that it cannot leave that frame before the call returns. The two parameters
 * therefore stay values.
 */
#if defined(_MSC_VER)
#define WW_RETURN_ADDRESS() _ReturnAddress()
#else
#define WW_RETURN_ADDRESS() __builtin_return_address(0)
#endif

/**
 * Keeps a function from being made a part of the one that calls it, for the functions that use WW_RETURN_ADDRESS:
 * within a function of the engine they would note the caller of that one, which gave the log nothing.
 */
#if defined(_MSC_VER)
#define WW_NEVER_INLINE __declspec(noinline)
#else
#define WW_NEVER_INLINE __attribute__((noinline))
#endif

WW_NEVER_INLINE void FLog::AddSink(std::shared_ptr<ILogSink> Sink)
{
	WW_CHECK(Sink != nullptr);

	// Asked before the log is locked, as finding a module may log.
	const std::filesystem::path ModuleFile = FindModuleFile(WW_RETURN_ADDRESS());

	FLogState& State = FLogState::Get();
	const std::scoped_lock Lock(State.Mutex);

	const bool bAlreadyRegistered =
		std::ranges::find(State.Sinks, Sink, &FLogState::FRegisteredSink::Sink) != State.Sinks.end();
	if (!bAlreadyRegistered)
	{
		State.Sinks.push_back({std::move(Sink), ModuleFile});
	}
}

void FLog::RemoveSink(const std::shared_ptr<ILogSink>& Sink)
{
	FLogState& State = FLogState::Get();
	const std::scoped_lock Lock(State.Mutex);

	std::erase_if(
		State.Sinks, [&Sink](const FLogState::FRegisteredSink& Registered) { return Registered.Sink == Sink; });
}

void FLog::Write(const FLogCategory& Category, ELogVerbosity Verbosity, std::string Text)
{
	const FLogMessage Message{
		.Time = std::chrono::system_clock::now(),
		.Verbosity = Verbosity,
		.Category = std::string(Category.GetName()),
		.Text = std::move(Text),
	};

	FLogState& State = FLogState::Get();
	FFatalErrorHandler FatalErrorHandler;
	{
		const std::scoped_lock Lock(State.Mutex);

		for (const FLogState::FRegisteredSink& Registered : State.Sinks)
		{
			Registered.Sink->Write(Message);
		}

		FatalErrorHandler = State.FatalErrorHandler;
	}

	if (Verbosity != ELogVerbosity::Fatal)
	{
		return;
	}

	// The handler runs outside the lock so that it may log, or throw, without leaving the log locked.
	if (FatalErrorHandler)
	{
		FatalErrorHandler(Message);
	}
	else
	{
		const std::string Line = Message.ToString() + "\n";
		std::fputs(Line.c_str(), stderr);
		std::fflush(stderr);
	}

	std::abort();
}

WW_NEVER_INLINE FLog::FFatalErrorHandler FLog::SetFatalErrorHandler(FFatalErrorHandler Handler)
{
	const std::filesystem::path ModuleFile = FindModuleFile(WW_RETURN_ADDRESS());

	FLogState& State = FLogState::Get();
	const std::scoped_lock Lock(State.Mutex);

	// The default handler is nobody's, whoever puts it back.
	State.FatalErrorHandlerModuleFile = Handler ? ModuleFile : std::filesystem::path();
	return std::exchange(State.FatalErrorHandler, std::move(Handler));
}
