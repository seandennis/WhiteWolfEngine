#include "Audio/Sound.h"

#include "Assets/AssetManager.h"
#include "Assets/AssetPackage.h"
#include "Assets/TestAssets.h"
#include "Audio/TestSoundFiles.h"
#include "Core/FileStamp.h"
#include "Object/ObjectGlobals.h"
#include "Object/TestObjects.h"
#include "Object/WeakObjectPtr.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** A rate that no sound of the engine is given by default, so that a test sees the rate of the file. */
	constexpr int32 TestRate = 44100;

	/** Where in a WAV file that MakeTestWav writes the size of the whole file is, and where that of its data is. */
	constexpr std::size_t RiffSizeOffset = 4;
	constexpr std::size_t DataSizeOffset = 40;

	/**
	 * Returns the samples of a sound of two channels that are all unlike their neighbours: the left channel rises
	 * from the lowest number that 16 bits hold, the right channel falls from the highest.
	 */
	std::vector<int16> MakeStereoSamples(int32 FrameCount)
	{
		std::vector<int16> Samples;
		for (int32 Frame = 0; Frame < FrameCount; ++Frame)
		{
			Samples.push_back(static_cast<int16>(Frame * 37 % 65536 - 32768));
			Samples.push_back(static_cast<int16>(32767 - Frame * 11 % 65536));
		}
		return Samples;
	}

	/** Returns 16-bit samples as a sound has them: each a whole number over 32768. */
	std::vector<float> ToSoundSamples(const std::vector<int16>& Samples)
	{
		std::vector<float> Converted;
		for (const int16 Sample : Samples)
		{
			Converted.push_back(static_cast<float>(Sample) / 32768.0f);
		}
		return Converted;
	}

	bool HaveSameSamples(std::span<const float> Samples, const std::vector<float>& Expected)
	{
		return std::ranges::equal(Samples, Expected);
	}

	/** Loads a sound of the content directory and returns why it could not be, or nothing where it could. */
	std::string LoadFailure(std::string_view File)
	{
		std::string Error;
		const WSound* const Sound = FAssetManager::Load<WSound>(File, Error);
		CHECK(Sound == nullptr);
		return Error;
	}
}

TEST_SUITE("WSound")
{
	TEST_CASE("A sound made in code has no channels, no rate and no frames")
	{
		const FScopedObjectTest ObjectTest;
		const WSound* const Sound = NewObject<WSound>();

		CHECK(Sound->GetChannelCount() == 0);
		CHECK(Sound->GetSampleRate() == 0);
		CHECK(Sound->GetFrameCount() == 0);
		CHECK(Sound->GetSamples().empty());
	}

	TEST_CASE("SetSamples gives a sound the samples, the channels and the rate it is given")
	{
		const FScopedObjectTest ObjectTest;
		WSound* const Sound = NewObject<WSound>();
		const std::vector<float> Samples = {0.0f, 1.0f, -1.0f, 0.5f, -2.5f, 3.0f};
		std::string Error;

		REQUIRE(Sound->SetSamples(2, 22050, Samples, Error));

		CHECK(Sound->GetChannelCount() == 2);
		CHECK(Sound->GetSampleRate() == 22050);
		CHECK(Sound->GetFrameCount() == 3);
		CHECK(HaveSameSamples(Sound->GetSamples(), Samples));

		REQUIRE(Sound->SetSamples(1, WSound::MaxSampleRate, Samples, Error));

		CHECK(Sound->GetChannelCount() == 1);
		CHECK(Sound->GetSampleRate() == WSound::MaxSampleRate);
		CHECK(Sound->GetFrameCount() == 6);
	}

	TEST_CASE("SetSamples refuses what is no sound, and leaves the sound as it was")
	{
		const FScopedObjectTest ObjectTest;
		WSound* const Sound = NewObject<WSound>();
		const std::vector<float> Before = {0.25f, -0.25f};
		std::string Error;
		REQUIRE(Sound->SetSamples(2, 48000, Before, Error));
		int32 ChannelCount = 1;
		int32 SampleRate = 48000;
		std::vector<float> Samples = {0.0f, 0.5f, 1.0f};
		std::string ExpectedError;

		SUBCASE("No channels")
		{
			ChannelCount = 0;
			ExpectedError = "a sound has one channel or two, not 0";
		}
		SUBCASE("Three channels")
		{
			ChannelCount = 3;
			ExpectedError = "a sound has one channel or two, not 3";
		}
		SUBCASE("No rate")
		{
			SampleRate = 0;
			ExpectedError = "a sound has from 1 to 384000 frames a second, not 0";
		}
		SUBCASE("A rate below zero")
		{
			SampleRate = -48000;
			ExpectedError = "a sound has from 1 to 384000 frames a second, not -48000";
		}
		SUBCASE("A rate above a sound's")
		{
			SampleRate = WSound::MaxSampleRate + 1;
			ExpectedError = "a sound has from 1 to 384000 frames a second, not 384001";
		}
		SUBCASE("No samples")
		{
			Samples.clear();
			ExpectedError = "a sound has at least one frame, and no samples were given";
		}
		SUBCASE("Samples that are no whole number of frames")
		{
			ChannelCount = 2;
			ExpectedError = "3 samples are no whole number of frames of 2 channels";
		}
		SUBCASE("A sample that is not a number")
		{
			Samples[1] = std::numeric_limits<float>::quiet_NaN();
			ExpectedError = "sample 1 is nan, which is no amount of sound";
		}
		SUBCASE("A sample that is infinite")
		{
			Samples[2] = -std::numeric_limits<float>::infinity();
			ExpectedError = "sample 2 is -inf, which is no amount of sound";
		}

		CHECK_FALSE(Sound->SetSamples(ChannelCount, SampleRate, Samples, Error));

		CHECK(Error == ExpectedError);
		CHECK(Sound->GetChannelCount() == 2);
		CHECK(Sound->GetSampleRate() == 48000);
		CHECK(HaveSameSamples(Sound->GetSamples(), Before));
	}

	TEST_CASE("SetSamples refuses more frames than a sound can have, and takes as many as it can")
	{
		const FScopedObjectTest ObjectTest;
		WSound* const Sound = NewObject<WSound>();
		std::vector<float> Samples(static_cast<std::size_t>(WSound::MaxFrameCount) + 1, 0.0f);
		std::string Error;

		CHECK_FALSE(Sound->SetSamples(1, 48000, Samples, Error));

		CHECK(Error == "33554433 frames are more than the 33554432 that a sound can have");
		CHECK(Sound->GetFrameCount() == 0);

		Samples.pop_back();
		CHECK(Sound->SetSamples(1, 48000, std::move(Samples), Error));
		CHECK(Sound->GetFrameCount() == WSound::MaxFrameCount);
	}
}

TEST_SUITE("WSound files")
{
	TEST_CASE("A 16-bit WAV file loads as a sound with its channels, its rate and its samples")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = MakeStereoSamples(3000);
		Content.WriteSound("Sounds/Steps.wav", 2, TestRate, Samples);
		std::string Error;

		const WSound* const Sound = FAssetManager::Load<WSound>("Sounds/Steps.wav", Error);

		INFO("Error: ", Error);
		REQUIRE(Sound != nullptr);
		CHECK(Sound->GetAssetPath() == "Sounds/Steps.wav");
		CHECK(Sound->GetChannelCount() == 2);
		CHECK(Sound->GetSampleRate() == TestRate);
		CHECK(Sound->GetFrameCount() == 3000);
		CHECK(HaveSameSamples(Sound->GetSamples(), ToSoundSamples(Samples)));
	}

	TEST_CASE("A 32-bit float WAV file loads with its samples as they are, also those louder than one")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<float> Samples = {0.0f, 0.1f, -0.7f, 1.0f, -1.0f, 1.5f, -2.25f, 1e-30f};
		Content.WriteText("Loud.wav", MakeTestWavFloat(1, 48000, Samples));
		std::string Error;

		const WSound* const Sound = FAssetManager::Load<WSound>("Loud.wav", Error);

		INFO("Error: ", Error);
		REQUIRE(Sound != nullptr);
		CHECK(Sound->GetChannelCount() == 1);
		CHECK(Sound->GetSampleRate() == 48000);
		CHECK(HaveSameSamples(Sound->GetSamples(), Samples));
	}

	TEST_CASE("A FLAC file loads with the samples of the WAV file it was made from")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = MakeStereoSamples(2500);
		Content.WriteSound("Steps.wav", 2, TestRate, Samples);
		Content.WriteFlacSound("Steps.flac", 2, TestRate, Samples);
		std::string Error;

		const WSound* const Wav = FAssetManager::Load<WSound>("Steps.wav", Error);
		const WSound* const Flac = FAssetManager::Load<WSound>("Steps.flac", Error);

		INFO("Error: ", Error);
		REQUIRE(Wav != nullptr);
		REQUIRE(Flac != nullptr);
		CHECK(Flac->GetChannelCount() == 2);
		CHECK(Flac->GetSampleRate() == TestRate);
		CHECK(Flac->GetFrameCount() == 2500);
		CHECK(HaveSameSamples(Flac->GetSamples(), ToSoundSamples(Samples)));
		CHECK(std::ranges::equal(Flac->GetSamples(), Wav->GetSamples()));
	}

	TEST_CASE("A FLAC file of one channel that does not say how long it is loads with all its frames")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		std::vector<int16> Samples;
		for (int32 Index = 0; Index < 1500; ++Index)
		{
			Samples.push_back(static_cast<int16>(Index * 40 - 30000));
		}
		FTestFlacWriter Writer(1, 8000, 1000, 0);
		Writer.AddVerbatimFrame(Samples, 0, 1000);
		Writer.AddVerbatimFrame(Samples, 1000, 500);
		Content.WriteText("Ramp.flac", Writer.GetBytes());
		std::string Error;

		const WSound* const Sound = FAssetManager::Load<WSound>("Ramp.flac", Error);

		INFO("Error: ", Error);
		REQUIRE(Sound != nullptr);
		CHECK(Sound->GetChannelCount() == 1);
		CHECK(Sound->GetSampleRate() == 8000);
		CHECK(HaveSameSamples(Sound->GetSamples(), ToSoundSamples(Samples)));
	}

	TEST_CASE("A sound file is known by the end of its name in capitals as well")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = MakeStereoSamples(10);
		Content.WriteSound("Click.WAV", 2, TestRate, Samples);
		Content.WriteFlacSound("Theme.Flac", 2, TestRate, Samples);
		std::string Error;

		const WSound* const Click = FAssetManager::Load<WSound>("Click.WAV", Error);
		const WSound* const Theme = FAssetManager::Load<WSound>("Theme.Flac", Error);

		INFO("Error: ", Error);
		REQUIRE(Click != nullptr);
		REQUIRE(Theme != nullptr);
		CHECK(HaveSameSamples(Click->GetSamples(), ToSoundSamples(Samples)));
		CHECK(HaveSameSamples(Theme->GetSamples(), ToSoundSamples(Samples)));
	}

	TEST_CASE("A file under the name of a sound that is no sound, or is empty, is refused with a sentence")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		Content.WriteText("Notes.wav", "These are notes, not a sound.");
		Content.WriteText("Notes.flac", "These are notes, not a sound.");
		Content.WriteText("Empty.wav", "");
		Content.WriteText("Empty.flac", "");
		// A WAV file is not taken for a FLAC file because it is one, and a FLAC file not for a WAV file.
		Content.WriteSound("Wav.flac", 1, TestRate, {1, 2, 3});
		Content.WriteFlacSound("Flac.wav", 1, TestRate, {1, 2, 3});

		CHECK(LoadFailure("Notes.wav") ==
			"the sound \"Notes.wav\" cannot be read: it is not a WAV file, or its header "
			"is damaged");
		CHECK(LoadFailure("Notes.flac") ==
			"the sound \"Notes.flac\" cannot be read: it is not a FLAC file, or its "
			"header is damaged");
		CHECK(LoadFailure("Empty.wav") == "the sound \"Empty.wav\" cannot be read: the file is empty");
		CHECK(LoadFailure("Empty.flac") == "the sound \"Empty.flac\" cannot be read: the file is empty");
		CHECK(LoadFailure("Wav.flac") ==
			"the sound \"Wav.flac\" cannot be read: it is not a FLAC file, or its "
			"header is damaged");
		CHECK(LoadFailure("Flac.wav") ==
			"the sound \"Flac.wav\" cannot be read: it is not a WAV file, or its "
			"header is damaged");
	}

	TEST_CASE("A WAV file of no frames is refused with a sentence, though miniaudio opens it")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		Content.WriteSound("Silent.wav", 2, TestRate, {});

		CHECK(LoadFailure("Silent.wav") == "the sound \"Silent.wav\" cannot be read: it holds no frames");
	}

	TEST_CASE("A FLAC file cut short or damaged is refused with a sentence, though miniaudio opens it")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		// Three frames of the file, of 1000, 1000 and 500 frames.
		const std::string Whole = MakeTestFlac(2, TestRate, MakeStereoSamples(2500));
		Content.WriteText("Cut.flac", Whole.substr(0, Whole.size() / 2));
		std::string Damaged = Whole;
		// A bit of a sample of the second frame, whose checksum then fails: the frame is left out.
		Damaged[Whole.size() / 2] = static_cast<char>(Damaged[Whole.size() / 2] ^ 0x10);
		Content.WriteText("Damaged.flac", Damaged);

		CHECK(LoadFailure("Cut.flac") ==
			"the sound \"Cut.flac\" cannot be read: it says it is 2500 frames long, and only 1000 could be decoded: it "
			"is cut short or damaged, or its samples are of a kind that cannot be decoded");
		CHECK(LoadFailure("Damaged.flac") ==
			"the sound \"Damaged.flac\" cannot be read: it says it is 2500 frames long, and only 1500 could be "
			"decoded: "
			"it is cut short or damaged, or its samples are of a kind that cannot be decoded");
	}

	TEST_CASE("A WAV file cut short in its data is refused, as a FLAC file cut short is")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::string Whole = MakeTestWav16(1, TestRate, std::vector<int16>(1000, 7));
		// The header, and the bytes of 500 of its 1000 frames.
		Content.WriteText("Cut.wav", Whole.substr(0, Whole.size() - 1000));

		CHECK(LoadFailure("Cut.wav") ==
			"the sound \"Cut.wav\" cannot be read: it says it is 1000 frames long, and only 500 could be decoded: it "
			"is cut short or damaged, or its samples are of a kind that cannot be decoded");
	}

	TEST_CASE("A WAV file whose data is said to be 0xFFFFFFFF bytes long, as while it is recorded, loads to its end")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = {100, -200, 300};
		// A program that writes a WAV file while it records does not know how long the file and its data will be,
		// and says the most that four bytes can.
		std::string Recording = MakeTestWav16(1, TestRate, Samples);
		const std::string Unknown(4, '\xFF');
		Recording.replace(RiffSizeOffset, Unknown.size(), Unknown);
		Recording.replace(DataSizeOffset, Unknown.size(), Unknown);
		Content.WriteText("Recording.wav", Recording);
		std::string Error;

		const WSound* const Sound = FAssetManager::Load<WSound>("Recording.wav", Error);

		INFO("Error: ", Error);
		REQUIRE(Sound != nullptr);
		CHECK(Sound->GetSampleRate() == TestRate);
		CHECK(HaveSameSamples(Sound->GetSamples(), ToSoundSamples(Samples)));
	}

	TEST_CASE("A WAV file whose samples are MP3 is refused with a sentence, though miniaudio opens it")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		FTestWavFormat Format;
		Format.FormatTag = 0x55;
		Content.WriteText("Song.wav", MakeTestWav(Format, std::string(2000, '\x5A')));

		CHECK(LoadFailure("Song.wav") ==
			"the sound \"Song.wav\" cannot be read: it says it is 1000 frames long, and only 0 could be decoded: it is "
			"cut short or damaged, or its samples are of a kind that cannot be decoded");
	}

	TEST_CASE("A WAV file whose header says that its samples begin past its end is refused as damaged")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = {100, -200, 300};
		// miniaudio reads an AIFF file as a WAV file, and an AIFF file says where in its chunk its samples begin.
		Content.WriteText("Here.wav", MakeTestAiff(Samples, 0));
		Content.WriteText("Beyond.wav", MakeTestAiff(Samples, 1 << 20));
		std::string Error;

		const WSound* const Here = FAssetManager::Load<WSound>("Here.wav", Error);

		INFO("Error: ", Error);
		REQUIRE(Here != nullptr);
		CHECK(HaveSameSamples(Here->GetSamples(), ToSoundSamples(Samples)));
		CHECK(LoadFailure("Beyond.wav") ==
			"the sound \"Beyond.wav\" cannot be read: it is not a WAV file, or its header is damaged");
	}

	TEST_CASE("A Wave64 file with a chunk that says it is exabytes long is refused, not stepped over for hours")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const std::vector<int16> Samples = {100, -200, 300};
		// miniaudio reads a Wave64 file as a WAV file, and steps over a chunk that it does not know two gigabytes at
		// a time: over this one, more than four billion times.
		Content.WriteText("Bytes.wav", MakeTestWave64(Samples, 8, std::string(8, '\0')));
		Content.WriteText("Exabytes.wav", MakeTestWave64(Samples, 0x7FFF'FFFF'FFFF'FF00ull, std::string(8, '\0')));
		std::string Error;

		const WSound* const Bytes = FAssetManager::Load<WSound>("Bytes.wav", Error);

		INFO("Error: ", Error);
		REQUIRE(Bytes != nullptr);
		CHECK(HaveSameSamples(Bytes->GetSamples(), ToSoundSamples(Samples)));
		CHECK(LoadFailure("Exabytes.wav") ==
			"the sound \"Exabytes.wav\" cannot be read: it is not a WAV file, or its header is damaged");
	}

	TEST_CASE("A file of more than two channels, of no rate or of a rate above a sound's is refused")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		Content.WriteSound("Surround.wav", 3, TestRate, std::vector<int16>(30, 1));
		Content.WriteText("Surround.flac", MakeTestFlac(3, TestRate, std::vector<int16>(30, 1)));
		Content.WriteSound("NoRate.wav", 1, 0, std::vector<int16>(10, 1));
		Content.WriteFlacSound("NoRate.flac", 1, 0, std::vector<int16>(10, 1));
		Content.WriteSound("Fast.wav", 1, WSound::MaxSampleRate + 1, std::vector<int16>(10, 1));
		Content.WriteFlacSound("Fast.flac", 1, WSound::MaxSampleRate + 1, std::vector<int16>(10, 1));

		CHECK(LoadFailure("Surround.wav") ==
			"the sound \"Surround.wav\" cannot be read: it has 3 channels, and a sound has one or two");
		CHECK(LoadFailure("Surround.flac") ==
			"the sound \"Surround.flac\" cannot be read: it has 3 channels, and a sound has one or two");
		// miniaudio refuses the header of a WAV file of no rate or of a rate above 384000, and takes any of a FLAC
		// file.
		CHECK(LoadFailure("NoRate.wav") ==
			"the sound \"NoRate.wav\" cannot be read: it is not a WAV file, or its header is damaged");
		CHECK(LoadFailure("NoRate.flac") ==
			"the sound \"NoRate.flac\" cannot be read: it has 0 frames a second, and a sound has from 1 to 384000");
		CHECK(LoadFailure("Fast.wav") ==
			"the sound \"Fast.wav\" cannot be read: it is not a WAV file, or its header is damaged");
		CHECK(LoadFailure("Fast.flac") ==
			"the sound \"Fast.flac\" cannot be read: it has 384001 frames a second, and a sound has from 1 to 384000");
	}

	TEST_CASE("A float WAV file with a sample that is not finite is refused")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		Content.WriteText(
			"Broken.wav", MakeTestWavFloat(1, 48000, {0.0f, 0.5f, std::numeric_limits<float>::infinity(), 0.0f}));
		Content.WriteText(
			"Nothing.wav", MakeTestWavFloat(2, 48000, {0.0f, 0.5f, std::numeric_limits<float>::quiet_NaN(), 0.0f}));

		CHECK(LoadFailure("Broken.wav") ==
			"the sound \"Broken.wav\" cannot be read: sample 2 is inf, which is no amount of sound");
		CHECK(LoadFailure("Nothing.wav") ==
			"the sound \"Nothing.wav\" cannot be read: sample 2 is nan, which is no amount of sound");
	}

	TEST_CASE("A FLAC file that says it is hours long is refused before anything is decoded")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		// Three hours at 48 kHz, said by a file of one frame.
		Content.WriteText("Hours.flac", MakeTestSilentFlac(48000, 65535, 3ull * 60 * 60 * 48000));

		CHECK(LoadFailure("Hours.flac") ==
			"the sound \"Hours.flac\" cannot be read: it says it is 518400000 frames long, and a sound has at most "
			"33554432");
	}

	TEST_CASE("A FLAC file that holds more frames than it says is refused as soon as it has given more")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		// An hour of silence at 48 kHz in a few kilobytes, which says it is one frame of the file long.
		const std::string Hour = MakeTestSilentFlac(48000, 60ull * 60 * 48000, 65535);
		CHECK(Hour.size() < 64 * 1024);
		Content.WriteText("Hour.flac", Hour);

		CHECK(LoadFailure("Hour.flac") ==
			"the sound \"Hour.flac\" cannot be read: it holds more than the 65535 frames that it says it has");

		// Far fewer than a sound can have, and still more than it says: refused for that before its end is reached,
		// where it would be said to be other than it says.
		Content.WriteText("Ten.flac", MakeTestSilentFlac(48000, 10ull * 65535, 65535));
		CHECK(LoadFailure("Ten.flac") ==
			"the sound \"Ten.flac\" cannot be read: it holds more than the 65535 frames that it says it has");
	}

	TEST_CASE("A FLAC file of silence longer than a sound, that does not say how long it is, is refused")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		const uint64 FrameCount = (static_cast<uint64>(WSound::MaxFrameCount) / 65535 + 1) * 65535;
		Content.WriteText("Long.flac", MakeTestSilentFlac(48000, FrameCount, 0));

		CHECK(LoadFailure("Long.flac") ==
			"the sound \"Long.flac\" cannot be read: it is longer than the 33554432 frames that a sound can have");
	}

	TEST_CASE("A sound file that another program writes again is not read again while the sound is used")
	{
		const FScopedObjectTest ObjectTest;
		const FScopedContentDirectory Content;
		Content.WriteSound("Click.wav", 1, TestRate, {100, 200});
		const std::filesystem::path File = Content.GetPath() / "Click.wav";
		const FFileStamp Written = FFileStamp::Read(File);
		std::string Error;
		const TWeakObjectPtr<WSound> First = FAssetManager::Load<WSound>("Click.wav", Error);
		REQUIRE(First.IsValid());

		Content.WriteSound("Click.wav", 2, 48000, {300, 400, 500, 600});
		std::filesystem::last_write_time(File, Written.WriteTime + std::chrono::seconds(2));

		CHECK(FAssetManager::Load<WSound>("Click.wav", Error) == First.Get());
		CHECK(First.Get()->GetPackage()->GetFileStamp() == Written);
		CHECK(HaveSameSamples(First.Get()->GetSamples(), ToSoundSamples({100, 200})));

		// Once nothing uses the sound, the file is read as it is now.
		CollectGarbage();
		REQUIRE_FALSE(First.IsValid());
		const WSound* const Second = FAssetManager::Load<WSound>("Click.wav", Error);
		REQUIRE(Second != nullptr);
		CHECK(Second->GetChannelCount() == 2);
		CHECK(Second->GetSampleRate() == 48000);
		CHECK(HaveSameSamples(Second->GetSamples(), ToSoundSamples({300, 400, 500, 600})));
	}
}
