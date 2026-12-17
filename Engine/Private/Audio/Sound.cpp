#include "Audio/Sound.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <iterator>
#include <utility>

bool WSound::SetSamples(int32 InChannelCount, int32 InSampleRate, std::vector<float> InSamples, std::string& OutError)
{
	if (InChannelCount < 1 || InChannelCount > MaxChannelCount)
	{
		OutError = std::format("a sound has one channel or two, not {}", InChannelCount);
		return false;
	}
	if (InSampleRate < 1 || InSampleRate > MaxSampleRate)
	{
		OutError = std::format("a sound has from 1 to {} frames a second, not {}", MaxSampleRate, InSampleRate);
		return false;
	}
	if (InSamples.empty())
	{
		OutError = "a sound has at least one frame, and no samples were given";
		return false;
	}
	const std::size_t Channels = static_cast<std::size_t>(InChannelCount);
	if (InSamples.size() % Channels != 0)
	{
		OutError =
			std::format("{} samples are no whole number of frames of {} channels", InSamples.size(), InChannelCount);
		return false;
	}
	const std::size_t FrameCount = InSamples.size() / Channels;
	if (FrameCount > static_cast<std::size_t>(MaxFrameCount))
	{
		OutError = std::format("{} frames are more than the {} that a sound can have", FrameCount, MaxFrameCount);
		return false;
	}
	const auto NotFinite = std::ranges::find_if(InSamples, [](float Sample) { return !std::isfinite(Sample); });
	if (NotFinite != InSamples.end())
	{
		OutError = std::format(
			"sample {} is {}, which is no amount of sound", std::distance(InSamples.begin(), NotFinite), *NotFinite);
		return false;
	}

	ChannelCount = InChannelCount;
	SampleRate = InSampleRate;
	Samples = std::move(InSamples);
	// A vector that grew a piece at a time, as the decoder's does, has room set aside for more than it holds.
	Samples.shrink_to_fit();
	return true;
}

int32 WSound::GetChannelCount() const
{
	return ChannelCount;
}

int32 WSound::GetSampleRate() const
{
	return SampleRate;
}

int32 WSound::GetFrameCount() const
{
	return ChannelCount > 0 ? static_cast<int32>(Samples.size() / static_cast<std::size_t>(ChannelCount)) : 0;
}

std::span<const float> WSound::GetSamples() const
{
	return Samples;
}
