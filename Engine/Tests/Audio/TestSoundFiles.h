#pragma once

#include "CoreMinimal.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

/** What a WAV file that a test writes says of its samples, in its header. */
struct FTestWavFormat
{
	/** 1 for samples that are whole numbers, 3 for floats, 0x55 for MP3. */
	uint16 FormatTag = 1;

	uint16 ChannelCount = 1;
	uint32 SampleRate = 48000;
	uint16 BitsPerSample = 16;
};

/** Adds a number to bytes, its lowest byte first, as a WAV file has its numbers. */
inline void AppendTestLittleEndian(std::string& Bytes, uint64 Value, int32 ByteCount)
{
	for (int32 Index = 0; Index < ByteCount; ++Index)
	{
		Bytes.push_back(static_cast<char>((Value >> (8 * Index)) & 0xFF));
	}
}

/**
 * Returns the bytes of a WAV file: its header, as the format says, and its samples as they are given.
 *
 * @param Data The bytes of the samples, the channels of a frame one after the other.
 * @param SaidDataSize How many bytes of samples the header says there are. By default as many as there are.
 */
inline std::string MakeTestWav(const FTestWavFormat& Format, const std::string& Data, int64 SaidDataSize = -1)
{
	const uint64 DataSize = SaidDataSize >= 0 ? static_cast<uint64>(SaidDataSize) : Data.size();
	const uint32 BlockAlign = static_cast<uint32>(Format.ChannelCount) * Format.BitsPerSample / 8;
	std::string Bytes = "RIFF";
	AppendTestLittleEndian(Bytes, 36 + DataSize, 4);
	Bytes += "WAVEfmt ";
	AppendTestLittleEndian(Bytes, 16, 4);
	AppendTestLittleEndian(Bytes, Format.FormatTag, 2);
	AppendTestLittleEndian(Bytes, Format.ChannelCount, 2);
	AppendTestLittleEndian(Bytes, Format.SampleRate, 4);
	AppendTestLittleEndian(Bytes, static_cast<uint64>(Format.SampleRate) * BlockAlign, 4);
	AppendTestLittleEndian(Bytes, BlockAlign, 2);
	AppendTestLittleEndian(Bytes, Format.BitsPerSample, 2);
	Bytes += "data";
	AppendTestLittleEndian(Bytes, DataSize, 4);
	return Bytes + Data;
}

/** Adds a number to bytes, its highest byte first, as an AIFF file has its numbers. */
inline void AppendTestBigEndian(std::string& Bytes, uint64 Value, int32 ByteCount)
{
	for (int32 Index = ByteCount - 1; Index >= 0; --Index)
	{
		Bytes.push_back(static_cast<char>((Value >> (8 * Index)) & 0xFF));
	}
}

/**
 * Returns the bytes of a Wave64 file, which miniaudio reads as a WAV file: 16-bit samples of one channel at 48 kHz,
 * and before them a chunk that means nothing.
 *
 * @param SaidJunkSize How many bytes the chunk that means nothing says it has, a whole number of 8.
 * @param Junk The bytes that it has.
 */
inline std::string MakeTestWave64(const std::vector<int16>& Samples, uint64 SaidJunkSize, const std::string& Junk)
{
	// A chunk is known by a GUID, and its size counts the 24 bytes of the GUID and the size.
	const std::string GuidEnd("\xF3\xAC\xD3\x11\x8C\xD1\x00\xC0\x4F\x8E\xDB\x8A", 12);
	constexpr uint64 HeaderSize = 24;
	std::string Format;
	AppendTestLittleEndian(Format, 1, 2);
	AppendTestLittleEndian(Format, 1, 2);
	AppendTestLittleEndian(Format, 48000, 4);
	AppendTestLittleEndian(Format, 96000, 4);
	AppendTestLittleEndian(Format, 2, 2);
	AppendTestLittleEndian(Format, 16, 2);
	std::string Data;
	for (const int16 Sample : Samples)
	{
		AppendTestLittleEndian(Data, static_cast<uint16>(Sample), 2);
	}

	std::string Chunks = "fmt " + GuidEnd;
	AppendTestLittleEndian(Chunks, HeaderSize + Format.size(), 8);
	Chunks += Format + "junk" + GuidEnd;
	AppendTestLittleEndian(Chunks, HeaderSize + SaidJunkSize, 8);
	Chunks += Junk + "data" + GuidEnd;
	AppendTestLittleEndian(Chunks, HeaderSize + Data.size(), 8);
	Chunks += Data;

	std::string Bytes = std::string("riff\x2E\x91\xCF\x11\xA5\xD6\x28\xDB\x04\xC1\x00\x00", 16);
	AppendTestLittleEndian(Bytes, HeaderSize + 16 + Chunks.size(), 8);
	return Bytes + "wave" + GuidEnd + Chunks;
}

/**
 * Returns the bytes of an AIFF file, which miniaudio reads as a WAV file: 16-bit samples of one channel at 48 kHz,
 * its numbers highest byte first.
 *
 * @param SaidOffset How many bytes after the start of the samples' chunk, past its offset and size of a block, the
 * file says that the samples begin. They are written there only where this is 0.
 */
inline std::string MakeTestAiff(const std::vector<int16>& Samples, uint32 SaidOffset)
{
	std::string Common = "COMM";
	AppendTestBigEndian(Common, 18, 4);
	AppendTestBigEndian(Common, 1, 2);
	AppendTestBigEndian(Common, Samples.size(), 4);
	AppendTestBigEndian(Common, 16, 2);
	// 48000 as an 80-bit float: an exponent of 15 and the bits of 48000 at the top of the significand.
	Common += std::string("\x40\x0E\xBB\x80\x00\x00\x00\x00\x00\x00", 10);
	std::string Data;
	for (const int16 Sample : Samples)
	{
		AppendTestBigEndian(Data, static_cast<uint16>(Sample), 2);
	}
	std::string Sound = "SSND";
	AppendTestBigEndian(Sound, 8 + Data.size(), 4);
	AppendTestBigEndian(Sound, SaidOffset, 4);
	AppendTestBigEndian(Sound, 0, 4);
	Sound += Data;

	std::string Bytes = "FORM";
	AppendTestBigEndian(Bytes, 4 + Common.size() + Sound.size(), 4);
	return Bytes + "AIFF" + Common + Sound;
}

/** Returns the bytes of a WAV file of 16-bit samples, the channels of a frame one after the other. */
inline std::string MakeTestWav16(int32 ChannelCount, int32 SampleRate, const std::vector<int16>& Samples)
{
	FTestWavFormat Format;
	Format.ChannelCount = static_cast<uint16>(ChannelCount);
	Format.SampleRate = static_cast<uint32>(SampleRate);
	std::string Data;
	for (const int16 Sample : Samples)
	{
		AppendTestLittleEndian(Data, static_cast<uint16>(Sample), 2);
	}
	return MakeTestWav(Format, Data);
}

/** Returns the bytes of a WAV file of 32-bit float samples, the channels of a frame one after the other. */
inline std::string MakeTestWavFloat(int32 ChannelCount, int32 SampleRate, const std::vector<float>& Samples)
{
	FTestWavFormat Format;
	Format.FormatTag = 3;
	Format.ChannelCount = static_cast<uint16>(ChannelCount);
	Format.SampleRate = static_cast<uint32>(SampleRate);
	Format.BitsPerSample = 32;
	std::string Data;
	for (const float Sample : Samples)
	{
		uint32 Bits = 0;
		std::memcpy(&Bits, &Sample, sizeof(Bits));
		AppendTestLittleEndian(Data, Bits, 4);
	}
	return MakeTestWav(Format, Data);
}

/**
 * Writes a FLAC file of 16-bit samples bit by bit, as the format lays it out: the highest bit first, and every frame
 * with the checksums of its header and of itself. A frame holds its samples as they are (verbatim), or one value
 * for all of them (constant), which is how a FLAC file of a few kilobytes holds hours of silence.
 */
class FTestFlacWriter
{
public:
	/**
	 * Begins the file with its stream information.
	 *
	 * @param MaxBlockSize The most frames that a frame of the file holds, from 1 to 65535.
	 * @param SaidLength How many frames the file says it has; 0 says nothing.
	 */
	FTestFlacWriter(int32 InChannelCount, int32 SampleRate, int32 MaxBlockSize, uint64 SaidLength)
		: ChannelCount(InChannelCount)
	{
		Bytes = "fLaC";
		// The one block of metadata, and the last: the stream information, of 34 bytes.
		WriteBits(1, 1);
		WriteBits(0, 7);
		WriteBits(34, 24);
		WriteBits(static_cast<uint64>(MaxBlockSize), 16);
		WriteBits(static_cast<uint64>(MaxBlockSize), 16);
		WriteBits(0, 24);
		WriteBits(0, 24);
		WriteBits(static_cast<uint64>(SampleRate), 20);
		WriteBits(static_cast<uint64>(ChannelCount - 1), 3);
		WriteBits(16 - 1, 5);
		WriteBits(SaidLength, 36);
		for (int32 Index = 0; Index < 16; ++Index)
		{
			WriteBits(0, 8);
		}
	}

	/** Adds a frame that holds its samples as they are, the channels of a frame one after the other. */
	void AddVerbatimFrame(const std::vector<int16>& Samples, std::size_t FirstFrame, int32 FrameCount)
	{
		BeginFrame(FrameCount);
		for (int32 Channel = 0; Channel < ChannelCount; ++Channel)
		{
			WriteBits(0x02, 8);
			for (int32 Frame = 0; Frame < FrameCount; ++Frame)
			{
				const std::size_t Index =
					(FirstFrame + static_cast<std::size_t>(Frame)) * static_cast<std::size_t>(ChannelCount) +
					static_cast<std::size_t>(Channel);
				WriteBits(static_cast<uint16>(Samples[Index]), 16);
			}
		}
		EndFrame();
	}

	/** Adds a frame in which every sample of every channel is one value. */
	void AddConstantFrame(int16 Value, int32 FrameCount)
	{
		BeginFrame(FrameCount);
		for (int32 Channel = 0; Channel < ChannelCount; ++Channel)
		{
			WriteBits(0x00, 8);
			WriteBits(static_cast<uint16>(Value), 16);
		}
		EndFrame();
	}

	const std::string& GetBytes() const
	{
		return Bytes;
	}

private:
	void WriteBits(uint64 Value, int32 BitCount)
	{
		for (int32 Bit = BitCount - 1; Bit >= 0; --Bit)
		{
			PendingByte = static_cast<uint8>((static_cast<uint64>(PendingByte) << 1) | ((Value >> Bit) & 1));
			++PendingBitCount;
			if (PendingBitCount == 8)
			{
				Bytes.push_back(static_cast<char>(PendingByte));
				PendingByte = 0;
				PendingBitCount = 0;
			}
		}
	}

	/** Writes the header of a frame, which says its number and its size and takes the rest from the stream. */
	void BeginFrame(int32 FrameCount)
	{
		FrameStart = Bytes.size();
		WriteBits(0x3FFE, 14);
		WriteBits(0, 1);
		WriteBits(0, 1);
		WriteBits(0x7, 4);
		WriteBits(0x0, 4);
		WriteBits(static_cast<uint64>(ChannelCount - 1), 4);
		WriteBits(0x0, 3);
		WriteBits(0, 1);
		WriteFrameNumber(FrameNumber);
		++FrameNumber;
		WriteBits(static_cast<uint64>(FrameCount - 1), 16);
		WriteBits(ComputeCrc8(FrameStart), 8);
	}

	/** Fills the last byte of a frame with zeros and ends the frame with its checksum. */
	void EndFrame()
	{
		while (PendingBitCount != 0)
		{
			WriteBits(0, 1);
		}
		WriteBits(ComputeCrc16(FrameStart), 16);
	}

	/** Writes the number of a frame as FLAC does, in the way that UTF-8 writes a character. */
	void WriteFrameNumber(uint32 Number)
	{
		if (Number < 0x80)
		{
			WriteBits(Number, 8);
		}
		else if (Number < 0x800)
		{
			WriteBits(0xC0 | (Number >> 6), 8);
			WriteBits(0x80 | (Number & 0x3F), 8);
		}
		else
		{
			// Three bytes hold the numbers below 2^16, which is more frames than a test writes.
			REQUIRE(Number < 0x10000);
			WriteBits(0xE0 | (Number >> 12), 8);
			WriteBits(0x80 | ((Number >> 6) & 0x3F), 8);
			WriteBits(0x80 | (Number & 0x3F), 8);
		}
	}

	/** The checksum of a frame's header: polynomial x^8 + x^2 + x + 1. */
	uint8 ComputeCrc8(std::size_t Start) const
	{
		uint8 Crc = 0;
		for (std::size_t Index = Start; Index < Bytes.size(); ++Index)
		{
			Crc = static_cast<uint8>(Crc ^ static_cast<uint8>(Bytes[Index]));
			for (int32 Bit = 0; Bit < 8; ++Bit)
			{
				Crc = static_cast<uint8>((Crc & 0x80) != 0 ? (Crc << 1) ^ 0x07 : Crc << 1);
			}
		}
		return Crc;
	}

	/** The checksum of a whole frame: polynomial x^16 + x^15 + x^2 + 1. */
	uint16 ComputeCrc16(std::size_t Start) const
	{
		uint16 Crc = 0;
		for (std::size_t Index = Start; Index < Bytes.size(); ++Index)
		{
			Crc = static_cast<uint16>(Crc ^ (static_cast<uint8>(Bytes[Index]) << 8));
			for (int32 Bit = 0; Bit < 8; ++Bit)
			{
				Crc = static_cast<uint16>((Crc & 0x8000) != 0 ? (Crc << 1) ^ 0x8005 : Crc << 1);
			}
		}
		return Crc;
	}

	int32 ChannelCount = 0;
	std::string Bytes;
	uint8 PendingByte = 0;
	int32 PendingBitCount = 0;
	std::size_t FrameStart = 0;
	uint32 FrameNumber = 0;
};

/**
 * Returns the bytes of a FLAC file of 16-bit samples, held as they are, in frames of BlockSize frames and a last one
 * that holds what is left. The file says how long it is.
 */
inline std::string MakeTestFlac(
	int32 ChannelCount, int32 SampleRate, const std::vector<int16>& Samples, int32 BlockSize = 1000)
{
	const std::size_t FrameCount = Samples.size() / static_cast<std::size_t>(ChannelCount);
	FTestFlacWriter Writer(ChannelCount, SampleRate, BlockSize, FrameCount);
	for (std::size_t First = 0; First < FrameCount; First += static_cast<std::size_t>(BlockSize))
	{
		const std::size_t Count = std::min(static_cast<std::size_t>(BlockSize), FrameCount - First);
		Writer.AddVerbatimFrame(Samples, First, static_cast<int32>(Count));
	}
	return Writer.GetBytes();
}

/**
 * Returns the bytes of a FLAC file of silence in one channel, in frames of 65535 frames each: a few bytes for
 * every second and a third at 48 kHz.
 *
 * @param FrameCount How many frames of silence the file holds at least. It holds whole frames of the file, as many
 * as it takes to reach that: a number that is no whole number of 65535 is rounded up to one.
 * @param SaidLength How many frames the file says it has; 0 says nothing.
 */
inline std::string MakeTestSilentFlac(int32 SampleRate, uint64 FrameCount, uint64 SaidLength)
{
	constexpr int32 BlockSize = 65535;
	FTestFlacWriter Writer(1, SampleRate, BlockSize, SaidLength);
	for (uint64 Written = 0; Written < FrameCount; Written += BlockSize)
	{
		Writer.AddConstantFrame(0, BlockSize);
	}
	return Writer.GetBytes();
}
