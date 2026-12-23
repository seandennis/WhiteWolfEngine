#include "TestGameRooter.h"

#include "Logging/Log.h"
#include "Logging/LogMessage.h"
#include "Logging/LogSink.h"
#include "Logging/MemoryLogSink.h"
#include "Object/ObjectGlobals.h"

#include <cstddef>
#include <utility>

namespace
{
	/** A sink that counts the messages that it is given. */
	class FTestCountingSink final : public ILogSink
	{
	public:
		explicit FTestCountingSink(std::shared_ptr<int32> InMessageCount)
			: MessageCount(std::move(InMessageCount))
		{
		}

		void Write(const FLogMessage& /*Message*/) override
		{
			++*MessageCount;
		}

	private:
		std::shared_ptr<int32> MessageCount;
	};

	/** An object with a sink of a type of the engine in it. */
	struct FTestSinkHolder
	{
		FMemoryLogSink Sink;
	};
}

void WTestGameRooter::AddOwnSink()
{
	FLog::AddSink(std::make_shared<FTestCountingSink>(OwnSinkMessageCount));
}

void WTestGameRooter::AddMemorySink()
{
	MemorySink = std::make_shared<FMemoryLogSink>();
	FLog::AddSink(MemorySink);
}

void WTestGameRooter::AddMemberSink()
{
	const std::shared_ptr<FTestSinkHolder> Holder = std::make_shared<FTestSinkHolder>();
	MemorySink = std::shared_ptr<FMemoryLogSink>(Holder, &Holder->Sink);
	FLog::AddSink(MemorySink);
}

void WTestGameRooter::SetFatalErrorHandler()
{
	FLog::SetFatalErrorHandler([](const FLogMessage& /*Message*/) {});
}

int32 WTestGameRooter::CountSinkMessages() const
{
	const std::size_t MemoryCount = MemorySink != nullptr ? MemorySink->GetMessages().size() : 0;
	return *OwnSinkMessageCount + static_cast<int32>(MemoryCount);
}

void WTestGameRooter::BeginPlay()
{
	Super::BeginPlay();

	if (bRootsAnObject)
	{
		RootedObject = NewObject<WTestGameRootedObject>();
		RootedObject->AddToRoot();
	}
	if (bGivesTheLogInPlay)
	{
		AddOwnSink();
	}
}

void WTestGameRooter::EndPlay(EEndPlayReason Reason)
{
	Super::EndPlay(Reason);

	if (bGivesTheLogInPlay)
	{
		SetFatalErrorHandler();
	}
}
