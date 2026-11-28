#pragma once

#include "Core/CoreTypes.h"
#include "Logging/LogMessage.h"
#include "Logging/LogSink.h"
#include "Logging/LogVerbosity.h"

#include <deque>
#include <mutex>
#include <optional>
#include <vector>

/**
 * Keeps the most recent log messages in memory.
 *
 * Used wherever the log has to be read back: the editor's Output Log, the agent interface and tests. Messages may be
 * read from any thread while other threads log.
 */
class ENGINE_API FMemoryLogSink final : public ILogSink
{
public:
	/** The number of messages kept when no capacity is given. */
	static constexpr int32 DefaultCapacity = 4096;

	/** @param InCapacity The number of messages to keep; older messages are discarded. Must be at least 1. */
	explicit FMemoryLogSink(int32 InCapacity = DefaultCapacity);

	FMemoryLogSink(const FMemoryLogSink&) = delete;
	FMemoryLogSink& operator=(const FMemoryLogSink&) = delete;

	void Write(const FLogMessage& Message) override;

	/** Returns a copy of the stored messages, oldest first. */
	std::vector<FLogMessage> GetMessages() const;

	/**
	 * Returns a copy of the stored messages, oldest first, and says which they are of all that were ever written.
	 *
	 * @param OutFirstNumber The number of the first of them, counted from zero through everything that was ever
	 * written to the sink; for a sink that stores nothing, the number that the next message will have. A message
	 * keeps its number for as long as it is stored, and the one after it has the next. Whoever shows the messages
	 * can so tell which of those that it showed before have been discarded since.
	 */
	std::vector<FLogMessage> GetMessages(int64& OutFirstNumber) const;

	/**
	 * Returns a number that is another one after every change to what is stored: a message that was written, and
	 * the messages being discarded. Whoever shows the messages keeps the number that went with its copy of them,
	 * and fetches them again only when the number is no longer that.
	 */
	int64 GetRevision() const;

	/**
	 * Returns the newest stored message that is at least as severe as a verbosity, without copying the others: what a
	 * bar that says what last went wrong shows.
	 *
	 * @param LeastSevere The least severe verbosity that is wanted: Warning wants warnings, errors and fatal errors.
	 * @param OutNumber Receives the message's number among all that were ever written (see GetMessages). Unchanged if
	 * there is no such message.
	 * @return The message, or nothing if no stored message is that severe.
	 */
	std::optional<FLogMessage> FindNewest(ELogVerbosity LeastSevere, int64& OutNumber) const;

	/** Discards every stored message. */
	void Clear();

private:
	mutable std::mutex Mutex;
	std::deque<FLogMessage> Messages;
	int32 Capacity;

	/** How many times what is stored has changed. */
	int64 Revision = 0;

	/** How many messages were ever written to the sink, those that have been discarded included. */
	int64 WrittenCount = 0;
};
