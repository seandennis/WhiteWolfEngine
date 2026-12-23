#pragma once

#include "CoreMinimal.h"

#include "Object/ObjectMacros.h"
#include "Object/ObjectPtr.h"
#include "Scripting/Script.h"
#include "TestGameRootedObject.h"

#include <memory>

class FMemoryLogSink;

/**
 * A script of the game module First that can do what a script must not: put an object into the root set and leave it
 * there after the game, so that the module's classes still have an object once every scene is gone, and give the log
 * sinks and a handler of fatal errors that go on being called.
 */
WCLASS()
class WTestGameRooter : public WScript
{
	WW_DECLARE_CLASS(WTestGameRooter, WScript)

public:
	/** Whether the script makes an object and roots it when it begins play. */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	bool bRootsAnObject = false;

	/**
	 * Whether the script adds a sink of its own to the log as the last thing that it does when it begins play, and sets
	 * a handler of fatal errors as the last thing when it ends play. The engine's code calls both functions, where the
	 * code that calls a reflected function is this module's.
	 */
	WPROPERTY(BlueprintReadWrite, Category = "Test")
	bool bGivesTheLogInPlay = false;

	/** The object that the script has rooted, or null. Whoever has it made takes it out of the root set again. */
	WPROPERTY(Transient)
	TObjectPtr<WTestGameRootedObject> RootedObject;

	// Each of the functions that give the log something does it as the last thing, the place where a compiler may turn
	// a call into a jump that never comes back to the script. That it does not is what the log's note of whose code
	// called it rests on, and follows from what the two functions of the log take: their arguments by value (D-138).

	/** Adds a sink of a type of this module to the log. */
	WFUNCTION(BlueprintCallable, Category = "Test")
	void AddOwnSink();

	/** Adds a sink of a type of the engine, which the script makes, to the log. */
	WFUNCTION(BlueprintCallable, Category = "Test")
	void AddMemorySink();

	/**
	 * Adds a sink of a type of the engine that is a member of an object of the script's to the log. Its table of
	 * virtual functions is the engine's for every compiler, where MSVC gives one that is made by itself a table of this
	 * module.
	 */
	WFUNCTION(BlueprintCallable, Category = "Test")
	void AddMemberSink();

	/** Makes a handler of this module the handler of fatal errors. */
	WFUNCTION(BlueprintCallable, Category = "Test")
	void SetFatalErrorHandler();

	/** Returns how many messages the sinks that this script added have been given. */
	WFUNCTION(BlueprintPure, Category = "Test")
	int32 CountSinkMessages() const;

protected:
	void BeginPlay() override;
	void EndPlay(EEndPlayReason Reason) override;

private:
	/** The messages that a sink of AddOwnSink was given, which the sink counts for as long as it is in the log. */
	std::shared_ptr<int32> OwnSinkMessageCount = std::make_shared<int32>(0);

	/** The sink of AddMemorySink or AddMemberSink, whichever was called last, or null. */
	std::shared_ptr<FMemoryLogSink> MemorySink;
};
