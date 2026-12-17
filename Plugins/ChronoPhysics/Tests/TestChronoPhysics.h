#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectGlobals.h"
#include "TestSupport/ScopedTempDirectory.h"

#include <optional>
#include <string>

/**
 * Collects garbage before and after a test of the ChronoPhysics plugin, so that the objects of one test cannot affect
 * another and none is left for the report of leaked objects at the end of the run.
 *
 * It does for the plugin's tests what FScopedObjectTest does for the engine's: that one lives beside reflected classes
 * of EngineTests and cannot be linked into another test executable.
 */
class FScopedChronoPhysicsTest
{
public:
	FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	~FScopedChronoPhysicsTest()
	{
		CollectGarbage();
	}

	FScopedChronoPhysicsTest(const FScopedChronoPhysicsTest&) = delete;
	FScopedChronoPhysicsTest& operator=(const FScopedChronoPhysicsTest&) = delete;
};

/**
 * Sends what the process writes to standard output and standard error into a file of its own while it captures, so
 * that a test can see whether a library wrote anything there: through std::cout and std::cerr, through printf, or to
 * the file descriptors 1 and 2 themselves, which is where all of those end.
 *
 * doctest reports a failed CHECK or REQUIRE on standard output, where the capture would take it from the person who
 * reads the report: check what was written once the capture is finished.
 */
class FScopedStandardStreamsCapture
{
public:
	/**
	 * Begins to capture. Where the process's standard output or standard error cannot be sent elsewhere, it captures
	 * nothing and leaves both as they were (IsCapturing).
	 */
	FScopedStandardStreamsCapture();

	/** Ends the capture if Finish has not ended it, and sends standard output and standard error back. */
	~FScopedStandardStreamsCapture();

	FScopedStandardStreamsCapture(const FScopedStandardStreamsCapture&) = delete;
	FScopedStandardStreamsCapture& operator=(const FScopedStandardStreamsCapture&) = delete;

	/** Returns whether it captures. */
	bool IsCapturing() const;

	/**
	 * Ends the capture, sends standard output and standard error back to where they went before, and returns what was
	 * written to the two while it captured.
	 *
	 * @return What was written, or nothing if it did not capture or the file of what was written cannot be read.
	 */
	std::optional<std::string> Finish();

private:
	/** Sends standard output and standard error back to where they went before, and closes what it opened. */
	void Restore();

	/** The directory of the file that what is written goes into. */
	FScopedTempDirectory Directory;

	/** A file descriptor of where standard output went before, or -1. */
	int SavedOutput = -1;

	/** A file descriptor of where standard error went before, or -1. */
	int SavedError = -1;

	/** Whether standard output and standard error go into the file. */
	bool bIsCapturing = false;
};
