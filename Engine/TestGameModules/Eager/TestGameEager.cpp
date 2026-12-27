#include "TestGameEager.h"

#include "Logging/Log.h"
#include "Logging/LogMessage.h"
#include "Logging/LogSink.h"

#include <memory>

namespace
{
	/** A sink that keeps nothing of what it is given. */
	class FTestEagerSink final : public ILogSink
	{
	public:
		~FTestEagerSink() override
		{
			// This is code of the module: the line is how a test sees that the sink was destroyed while it was there.
			WW_LOG(LogCore, Display, "A sink of the game module Eager is gone");
		}

		void Write(const FLogMessage& /*Message*/) override
		{
		}
	};

	/** Gives the log what a script must not give it as soon as an object of this type is made. */
	struct FTestEagerGift
	{
		FTestEagerGift()
		{
			FLog::AddSink(std::make_shared<FTestEagerSink>());
			FLog::AddSink(std::make_shared<FTestEagerSink>());
			FLog::SetFatalErrorHandler([](const FLogMessage& /*Message*/) {});
		}
	};

	/** Of static storage, so that it is made while the system loads the library. */
	const FTestEagerGift EagerGift;
}
