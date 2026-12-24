#include "Assets/SoundFacts.h"

#include "Audio/Sound.h"

#include <format>
#include <string>
#include <string_view>

namespace
{
	/** Returns a length as words, with at most three decimals. */
	std::string DescribeSeconds(double Seconds)
	{
		std::string Number = std::format("{:.3f}", Seconds);
		Number.erase(Number.find_last_not_of('0') + 1);
		if (Number.ends_with('.'))
		{
			Number.pop_back();
		}

		if (Number == "0")
		{
			return "less than 0.001 seconds";
		}
		// By what is shown and not by the length itself: a length that is shown as 1 is "1 second".
		const std::string_view Unit = Number == "1" ? "second" : "seconds";
		return std::format("{} {}", Number, Unit);
	}
}

double FSoundFacts::GetSeconds(const WSound& Sound)
{
	if (Sound.GetFrameCount() == 0)
	{
		// A sound without samples has no rate either.
		return 0.0;
	}
	return static_cast<double>(Sound.GetFrameCount()) / static_cast<double>(Sound.GetSampleRate());
}

std::string FSoundFacts::Describe(const WSound& Sound)
{
	if (Sound.GetFrameCount() == 0)
	{
		return "no samples";
	}
	const std::string_view Channels = Sound.GetChannelCount() == 1 ? "channel" : "channels";
	return std::format("{}, {} {}, {} Hz",
		DescribeSeconds(GetSeconds(Sound)),
		Sound.GetChannelCount(),
		Channels,
		Sound.GetSampleRate());
}
