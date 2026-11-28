#include "Logging/MemoryLogSink.h"

#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace
{
	FLogMessage MakeMessage(const std::string& Text)
	{
		return FLogMessage{
			.Time = {},
			.Verbosity = ELogVerbosity::Log,
			.Category = "LogExample",
			.Text = Text,
		};
	}
}

TEST_SUITE("FMemoryLogSink")
{
	TEST_CASE("A new sink is empty")
	{
		const FMemoryLogSink Sink;

		CHECK(Sink.GetMessages().empty());
	}

	TEST_CASE("FindNewest finds the newest message that is at least as severe, with its number")
	{
		FMemoryLogSink Sink(4);
		int64 Number = -1;
		CHECK_FALSE(Sink.FindNewest(ELogVerbosity::Warning, Number).has_value());
		CHECK(Number == -1);

		const auto Write = [&Sink](const std::string& Text, ELogVerbosity Verbosity)
		{
			FLogMessage Message = MakeMessage(Text);
			Message.Verbosity = Verbosity;
			Sink.Write(Message);
		};
		Write("Ordinary", ELogVerbosity::Log);
		CHECK_FALSE(Sink.FindNewest(ELogVerbosity::Warning, Number).has_value());
		CHECK(Number == -1);

		Write("Odd", ELogVerbosity::Warning);
		Write("Broken", ELogVerbosity::Error);
		Write("Later", ELogVerbosity::Display);
		// The error is newer than the warning, and the display message is less severe than both.
		std::optional<FLogMessage> Found = Sink.FindNewest(ELogVerbosity::Warning, Number);
		REQUIRE(Found.has_value());
		CHECK(Found->Text == "Broken");
		CHECK(Number == 2);
		Found = Sink.FindNewest(ELogVerbosity::Error, Number);
		REQUIRE(Found.has_value());
		CHECK(Found->Text == "Broken");
		Found = Sink.FindNewest(ELogVerbosity::Display, Number);
		REQUIRE(Found.has_value());
		CHECK(Found->Text == "Later");
		CHECK(Number == 3);

		// Numbers go on through what is discarded, and what is discarded is not found.
		Write("Fifth", ELogVerbosity::Log);
		Write("Sixth", ELogVerbosity::Log);
		Write("Seventh", ELogVerbosity::Log);
		CHECK_FALSE(Sink.FindNewest(ELogVerbosity::Warning, Number).has_value());
		Write("Eighth", ELogVerbosity::Warning);
		Found = Sink.FindNewest(ELogVerbosity::Warning, Number);
		REQUIRE(Found.has_value());
		CHECK(Found->Text == "Eighth");
		CHECK(Number == 7);

		// Emptied, the sink finds nothing, whatever is wanted.
		Sink.Clear();
		CHECK_FALSE(Sink.FindNewest(ELogVerbosity::VeryVerbose, Number).has_value());
	}

	TEST_CASE("FindNewest takes every message at least as severe as the least that is wanted, and no other")
	{
		const std::vector<ELogVerbosity> MostSevereFirst = {ELogVerbosity::Fatal,
			ELogVerbosity::Error,
			ELogVerbosity::Warning,
			ELogVerbosity::Display,
			ELogVerbosity::Log,
			ELogVerbosity::Verbose,
			ELogVerbosity::VeryVerbose};
		const auto WriteAll = [](FMemoryLogSink& Sink, const std::vector<ELogVerbosity>& Verbosities)
		{
			for (const ELogVerbosity Verbosity : Verbosities)
			{
				FLogMessage Message = MakeMessage("Message");
				Message.Verbosity = Verbosity;
				Sink.Write(Message);
			}
		};

		// The most severe first: every message after one is less severe, so the newest that is wanted is the one of
		// exactly the least severity that is wanted.
		FMemoryLogSink Descending;
		WriteAll(Descending, MostSevereFirst);
		for (std::size_t Index = 0; Index < MostSevereFirst.size(); ++Index)
		{
			CAPTURE(Index);
			int64 Number = -1;
			const std::optional<FLogMessage> Found = Descending.FindNewest(MostSevereFirst[Index], Number);
			REQUIRE(Found.has_value());
			CHECK(Found->Verbosity == MostSevereFirst[Index]);
			CHECK(Number == static_cast<int64>(Index));
		}

		// The least severe first: the newest message, a fatal one, is wanted whatever the least severity is.
		FMemoryLogSink Ascending;
		WriteAll(Ascending, std::vector<ELogVerbosity>(MostSevereFirst.rbegin(), MostSevereFirst.rend()));
		for (const ELogVerbosity LeastSevere : MostSevereFirst)
		{
			int64 Number = -1;
			const std::optional<FLogMessage> Found = Ascending.FindNewest(LeastSevere, Number);
			REQUIRE(Found.has_value());
			CHECK(Found->Verbosity == ELogVerbosity::Fatal);
			CHECK(Number == static_cast<int64>(MostSevereFirst.size()) - 1);
		}
	}

	TEST_CASE("Messages are stored in the order they were written")
	{
		FMemoryLogSink Sink;

		Sink.Write(MakeMessage("First"));
		Sink.Write(MakeMessage("Second"));
		Sink.Write(MakeMessage("Third"));

		const std::vector<FLogMessage> Messages = Sink.GetMessages();
		REQUIRE(Messages.size() == 3);
		CHECK(Messages[0].Text == "First");
		CHECK(Messages[1].Text == "Second");
		CHECK(Messages[2].Text == "Third");
	}

	TEST_CASE("Every field of a message is stored")
	{
		FMemoryLogSink Sink;
		FLogMessage Message = MakeMessage("Text");
		Message.Verbosity = ELogVerbosity::Error;
		Message.Category = "LogOther";
		Message.Time = std::chrono::system_clock::time_point(std::chrono::seconds(1234));

		Sink.Write(Message);

		const std::vector<FLogMessage> Messages = Sink.GetMessages();
		REQUIRE(Messages.size() == 1);
		CHECK(Messages[0].Verbosity == ELogVerbosity::Error);
		CHECK(Messages[0].Category == "LogOther");
		CHECK(Messages[0].Text == "Text");
		CHECK(Messages[0].Time == Message.Time);
	}

	TEST_CASE("The oldest messages are discarded once the capacity is reached")
	{
		FMemoryLogSink Sink(3);

		for (int32 Index = 1; Index <= 5; ++Index)
		{
			Sink.Write(MakeMessage(std::to_string(Index)));
		}

		const std::vector<FLogMessage> Messages = Sink.GetMessages();
		REQUIRE(Messages.size() == 3);
		CHECK(Messages[0].Text == "3");
		CHECK(Messages[1].Text == "4");
		CHECK(Messages[2].Text == "5");
	}

	TEST_CASE("A sink with a capacity of one keeps only the latest message")
	{
		FMemoryLogSink Sink(1);

		Sink.Write(MakeMessage("First"));
		Sink.Write(MakeMessage("Second"));

		const std::vector<FLogMessage> Messages = Sink.GetMessages();
		REQUIRE(Messages.size() == 1);
		CHECK(Messages[0].Text == "Second");
	}

	TEST_CASE("A capacity below one is a fatal error")
	{
		const FScopedLogCapture Capture;

		CHECK_THROWS_AS(FMemoryLogSink(0), FFatalErrorException);
		CHECK_THROWS_AS(FMemoryLogSink(-5), FFatalErrorException);
	}

	TEST_CASE("Clear discards every message and the sink keeps working")
	{
		FMemoryLogSink Sink;
		Sink.Write(MakeMessage("First"));

		Sink.Clear();
		CHECK(Sink.GetMessages().empty());

		Sink.Write(MakeMessage("Second"));
		const std::vector<FLogMessage> Messages = Sink.GetMessages();
		REQUIRE(Messages.size() == 1);
		CHECK(Messages[0].Text == "Second");
	}

	TEST_CASE("The revision is another number after every change to what is stored, and only then")
	{
		FMemoryLogSink Sink(2);
		const int64 Empty = Sink.GetRevision();
		CHECK(Sink.GetRevision() == Empty);

		Sink.Write(MakeMessage("First"));
		const int64 AfterFirst = Sink.GetRevision();
		CHECK(AfterFirst != Empty);

		// Reading changes nothing.
		CHECK(Sink.GetMessages().size() == 1);
		CHECK(Sink.GetRevision() == AfterFirst);

		// A message that pushes the oldest one out is a change like any other.
		Sink.Write(MakeMessage("Second"));
		const int64 AfterSecond = Sink.GetRevision();
		Sink.Write(MakeMessage("Third"));
		const int64 AfterThird = Sink.GetRevision();
		CHECK(AfterSecond != AfterFirst);
		CHECK(AfterThird != AfterSecond);

		// So is discarding them, also when the same number of messages is stored afterwards as some time before.
		Sink.Clear();
		const int64 AfterClear = Sink.GetRevision();
		CHECK(AfterClear != AfterThird);
		CHECK(AfterClear != Empty);
	}

	TEST_CASE("Messages are numbered through everything that was ever written, whatever has been discarded since")
	{
		FMemoryLogSink Sink(2);
		int64 FirstNumber = -1;
		CHECK(Sink.GetMessages(FirstNumber).empty());
		CHECK(FirstNumber == 0);

		Sink.Write(MakeMessage("0"));
		Sink.Write(MakeMessage("1"));
		REQUIRE(Sink.GetMessages(FirstNumber).size() == 2);
		CHECK(FirstNumber == 0);

		// The third pushes the first out: what is stored begins with the message that has the number one.
		Sink.Write(MakeMessage("2"));
		const std::vector<FLogMessage> Messages = Sink.GetMessages(FirstNumber);
		REQUIRE(Messages.size() == 2);
		CHECK(Messages[0].Text == "1");
		CHECK(Messages[1].Text == "2");
		CHECK(FirstNumber == 1);

		// Emptied, the sink goes on counting where it was.
		Sink.Clear();
		CHECK(Sink.GetMessages(FirstNumber).empty());
		CHECK(FirstNumber == 3);
		Sink.Write(MakeMessage("3"));
		REQUIRE(Sink.GetMessages(FirstNumber).size() == 1);
		CHECK(FirstNumber == 3);
	}

	TEST_CASE("GetMessages returns a snapshot that later writes do not change")
	{
		FMemoryLogSink Sink;
		Sink.Write(MakeMessage("First"));

		const std::vector<FLogMessage> Snapshot = Sink.GetMessages();
		Sink.Write(MakeMessage("Second"));
		Sink.Clear();

		REQUIRE(Snapshot.size() == 1);
		CHECK(Snapshot[0].Text == "First");
	}
}
