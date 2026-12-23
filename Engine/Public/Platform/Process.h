#pragma once

#include "CoreMinimal.h"

#include <memory>
#include <optional>
#include <string>

struct FProcessDescription;

/**
 * A program that this process started, with everything that it starts in turn. What it writes goes to a file, and it is
 * asked how it does, or waited for a part of a second at a time, so that no thread and no pipe is needed. It opens no
 * window of a console, reads nothing from its standard input, which is there and empty, and gets none of the files that
 * this process holds open.
 *
 * Nothing that it started outlives this object: when the object is destroyed, the program is ended if it still runs,
 * and so is everything that it started and that still runs, also where the program itself has ended long before. On
 * Windows the system counts none of them as running any more once the object is gone, but may keep a file that one of
 * them had open for a moment longer, so that whoever writes or removes such a file tries again; and they end with this
 * process too, in whatever way it ends. On Linux the destructor waits for the program alone: what the program started
 * has been sent the signal that ends it, and may take a moment longer.
 *
 * This is the only place in the engine that starts a program.
 */
class FProcess
{
private:
	/** The program as the system knows it. */
	struct FSystemProcess;

public:
	/** The exit code of a program that Terminate ended. */
	static constexpr int32 TerminatedExitCode = -1;

	/**
	 * Starts a program. It does not wait for it.
	 *
	 * Refused are: a path that is not a whole one; an executable, a working directory or a directory of the output file
	 * that is not there; on Windows a batch file, which would take its arguments for commands; an argument, or a name
	 * or value of a variable, that is not UTF-8 or holds U+0000; a variable whose name is empty or holds "="; an output
	 * file that cannot be made, or that would be made under a name that Windows takes for a device
	 * (FFileHelper::IsFreeOfDeviceNames); and a program that the system cannot start, as a file that is none. The
	 * output file is made last of all that is not the system's to refuse, and stays where the system then refuses.
	 *
	 * @param OutError Set to a sentence that names the program and says why it was not started, and emptied where it
	 * was.
	 * @return The program, or null if it was not started.
	 */
	ENGINE_API static std::unique_ptr<FProcess> Start(const FProcessDescription& Description, std::string& OutError);

	/** Takes a program that was started. For Start, which makes every object of this class: no one else has one. */
	explicit FProcess(std::unique_ptr<FSystemProcess> InSystem);

	/**
	 * Ends the program and what it started, where they still run, and waits until the program has ended, on Windows
	 * until the system counts nothing that it started as running either.
	 */
	ENGINE_API ~FProcess();

	FProcess(const FProcess&) = delete;
	FProcess& operator=(const FProcess&) = delete;

	/** Returns true until the program has ended. What it started may run on after it. */
	ENGINE_API bool IsRunning() const;

	/**
	 * Returns the exit code of the program, or nothing while it runs: the program's own, or TerminatedExitCode where
	 * Terminate ended it. On Linux, a program that a signal ended has 128 and the number of the signal, as in a shell.
	 */
	ENGINE_API std::optional<int32> GetExitCode() const;

	/**
	 * Waits until the program has ended, but no longer than a time.
	 *
	 * @param Seconds The time, zero to only ask. One below zero or not finite is a fatal error.
	 * @return True if the program has ended.
	 */
	ENGINE_API bool Wait(double Seconds) const;

	/**
	 * Ends the program, if it still runs, and everything that it started and that still runs. It does not wait for
	 * them: they end in a moment, and Wait says when the program has. One that has ended by itself keeps its exit code.
	 */
	ENGINE_API void Terminate();

private:
	std::unique_ptr<FSystemProcess> System;
};
