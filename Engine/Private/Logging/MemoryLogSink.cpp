#include "Logging/MemoryLogSink.h"

#include "Core/Assert.h"

#include <cstddef>

FMemoryLogSink::FMemoryLogSink(int32 InCapacity)
	: Capacity(InCapacity)
{
	WW_CHECKF(InCapacity >= 1, "A memory log sink needs a capacity of at least 1, not {}", InCapacity);
}

void FMemoryLogSink::Write(const FLogMessage& Message)
{
	const std::scoped_lock Lock(Mutex);

	if (Messages.size() >= static_cast<std::size_t>(Capacity))
	{
		Messages.pop_front();
	}
	Messages.push_back(Message);
	++Revision;
	++WrittenCount;
}

std::vector<FLogMessage> FMemoryLogSink::GetMessages() const
{
	const std::scoped_lock Lock(Mutex);

	return std::vector<FLogMessage>(Messages.begin(), Messages.end());
}

std::vector<FLogMessage> FMemoryLogSink::GetMessages(int64& OutFirstNumber) const
{
	// The messages and their numbers are taken together: a message that another thread writes in between would
	// make the numbers those of other messages.
	const std::scoped_lock Lock(Mutex);

	OutFirstNumber = WrittenCount - static_cast<int64>(Messages.size());
	return std::vector<FLogMessage>(Messages.begin(), Messages.end());
}

int64 FMemoryLogSink::GetRevision() const
{
	const std::scoped_lock Lock(Mutex);

	return Revision;
}

std::optional<FLogMessage> FMemoryLogSink::FindNewest(ELogVerbosity LeastSevere, int64& OutNumber) const
{
	// From the newest back, under the lock, so that the message and its number are of the same moment.
	const std::scoped_lock Lock(Mutex);

	for (std::size_t Index = Messages.size(); Index > 0; --Index)
	{
		const FLogMessage& Message = Messages[Index - 1];
		if (Message.Verbosity <= LeastSevere)
		{
			OutNumber = WrittenCount - static_cast<int64>(Messages.size()) + static_cast<int64>(Index - 1);
			return Message;
		}
	}
	return std::nullopt;
}

void FMemoryLogSink::Clear()
{
	const std::scoped_lock Lock(Mutex);

	Messages.clear();
	++Revision;
}
