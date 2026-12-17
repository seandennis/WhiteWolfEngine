#include "Audio/SoundDecoder.h"

#include "Audio/MiniaudioLibrary.h"
#include "Audio/Sound.h"
#include "Core/FileHelper.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace
{
	/** How many frames are decoded at a time. */
	constexpr ma_uint64 FramesPerPiece = 4096;

	/** Returns the format that the end of a file's name says the file is in, whatever the case of its letters. */
	std::optional<ma_encoding_format> FindEncodingFormat(const std::filesystem::path& Path)
	{
		std::string Extension = FFileHelper::PathToUtf8(Path.extension());
		std::ranges::transform(Extension,
			Extension.begin(),
			[](unsigned char Character) { return static_cast<char>(std::tolower(Character)); });

		if (Extension == ".wav")
		{
			return ma_encoding_format_wav;
		}
		if (Extension == ".flac")
		{
			return ma_encoding_format_flac;
		}
		return std::nullopt;
	}

	/** A sound file that miniaudio's decoder reads, and how many bytes it has, which no seek goes past. */
	struct FSoundFile
	{
		std::ifstream Stream;
		std::streamoff Size = 0;
	};

	/** Gives miniaudio's decoder the next bytes of the file, as many as it asks for or as are left. */
	ma_result ReadFromFile(ma_decoder* Decoder, void* Buffer, size_t ByteCount, size_t* OutBytesRead)
	{
		std::ifstream& Stream = static_cast<FSoundFile*>(Decoder->pUserData)->Stream;
		const std::size_t Largest = static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max());
		Stream.read(static_cast<char*>(Buffer), static_cast<std::streamsize>(std::min(ByteCount, Largest)));
		const std::size_t BytesRead = static_cast<std::size_t>(Stream.gcount());
		*OutBytesRead = BytesRead;
		if (Stream.bad())
		{
			return MA_IO_ERROR;
		}

		// A read that reaches the end of the file leaves the stream failed, and the decoder may still seek back.
		Stream.clear();
		return BytesRead == 0 && ByteCount > 0 ? MA_AT_END : MA_SUCCESS;
	}

	/**
	 * Moves the place in the file that miniaudio's decoder reads from next, to anywhere from its start to its end.
	 *
	 * A place past the end is refused. A chunk of a damaged or hostile file can say that it is exabytes long, and
	 * miniaudio steps over a chunk two gigabytes at a time for as long as each step is taken, which past the end of
	 * the file would be for hours; and a header can say that the samples are past the end. A place before the start
	 * the stream refuses by itself.
	 *
	 * A seek from the end is refused as well. miniaudio's decoders seek to the end only to ask there how long the file
	 * is, which they cannot ask a decoder that is given no way to tell where it reads (ma_decoder_init); refused, the
	 * seek leaves them where they were. Followed, it would leave the decoder of WAV files at the end of a file whose
	 * data is said to be 0xFFFFFFFF bytes long, as a file that is written while it is recorded says, and the decoder
	 * reads such data to the end of the file from where it is: from the end, as if there were none.
	 */
	ma_result SeekInFile(ma_decoder* Decoder, ma_int64 ByteOffset, ma_seek_origin Origin)
	{
		FSoundFile& File = *static_cast<FSoundFile*>(Decoder->pUserData);
		File.Stream.clear();
		std::streamoff Base = 0;
		switch (Origin)
		{
			case ma_seek_origin_end:
				return MA_BAD_SEEK;
			case ma_seek_origin_current:
				Base = File.Stream.tellg();
				break;
			case ma_seek_origin_start:
			default:
				Base = 0;
				break;
		}
		const std::streamoff Offset = static_cast<std::streamoff>(ByteOffset);
		// tellg gives -1 where the stream cannot say where it is.
		if (Base < 0 || Offset > File.Size - Base)
		{
			return MA_BAD_SEEK;
		}
		File.Stream.seekg(Base + Offset, std::ios_base::beg);
		return File.Stream.fail() ? MA_BAD_SEEK : MA_SUCCESS;
	}

	/** miniaudio's decoder over a file, taken down however the decoding ends. */
	class FFileDecoder
	{
	public:
		explicit FFileDecoder(FSoundFile& InFile)
			: File(InFile)
		{
		}

		~FFileDecoder()
		{
			if (bIsOpen)
			{
				ma_decoder_uninit(&Decoder);
			}
		}

		FFileDecoder(const FFileDecoder&) = delete;
		FFileDecoder& operator=(const FFileDecoder&) = delete;

		/**
		 * Reads the header of the file as a file of the given format and nothing else: a .wav file that is not a
		 * WAV file is not tried as a FLAC file.
		 *
		 * The samples come out as 32-bit floats with the channels and the rate of the file.
		 */
		bool Open(ma_encoding_format Format)
		{
			ma_decoder_config Config = ma_decoder_config_init(ma_format_f32, 0, 0);
			Config.encodingFormat = Format;
			bIsOpen = ma_decoder_init(ReadFromFile, SeekInFile, &File, &Config, &Decoder) == MA_SUCCESS;
			return bIsOpen;
		}

		ma_decoder& Get()
		{
			return Decoder;
		}

	private:
		FSoundFile& File;

		/** Refers to itself once it is open, so it stays where it is. */
		ma_decoder Decoder{};

		bool bIsOpen = false;
	};

	/** Says why a file whose header could not be read is refused. */
	std::string DescribeUnreadableHeader(ma_encoding_format Format)
	{
		return Format == ma_encoding_format_wav ? "it is not a WAV file, or its header is damaged"
												: "it is not a FLAC file, or its header is damaged";
	}
}

bool FSoundDecoder::IsSoundFile(const std::filesystem::path& Path)
{
	return FindEncodingFormat(Path).has_value();
}

bool FSoundDecoder::Decode(const std::filesystem::path& Path, WSound& Sound, std::string& OutError)
{
	const std::optional<ma_encoding_format> Format = FindEncodingFormat(Path);
	WW_CHECKF(Format.has_value(), "'{}' is not the name of a sound file", FFileHelper::PathToUtf8(Path));

	// Opened at its end, to learn its size; tellg gives -1 where it cannot be read.
	FSoundFile File;
	File.Stream.open(Path, std::ios::binary | std::ios::ate);
	File.Size = File.Stream.is_open() ? static_cast<std::streamoff>(File.Stream.tellg()) : -1;
	if (File.Size < 0)
	{
		OutError = "the file cannot be opened";
		return false;
	}
	if (File.Size == 0)
	{
		OutError = "the file is empty";
		return false;
	}
	File.Stream.seekg(0, std::ios_base::beg);

	FFileDecoder FileDecoder(File);
	if (!FileDecoder.Open(*Format))
	{
		OutError = DescribeUnreadableHeader(*Format);
		return false;
	}
	ma_decoder& Decoder = FileDecoder.Get();

	// The format of the samples is the 32-bit floats that the decoder was opened for. A file of no channels it does
	// not open: miniaudio refuses a WAV file of none, and FLAC has from one to eight.
	ma_uint32 ChannelCount = 0;
	ma_uint32 SampleRate = 0;
	ma_decoder_get_data_format(&Decoder, nullptr, &ChannelCount, &SampleRate, nullptr, 0);
	if (ChannelCount > static_cast<ma_uint32>(WSound::MaxChannelCount))
	{
		OutError = std::format("it has {} channels, and a sound has one or two", ChannelCount);
		return false;
	}
	if (SampleRate == 0 || SampleRate > static_cast<ma_uint32>(WSound::MaxSampleRate))
	{
		OutError =
			std::format("it has {} frames a second, and a sound has from 1 to {}", SampleRate, WSound::MaxSampleRate);
		return false;
	}

	// The length is 0 where the file does not say it, which a FLAC file need not; such a file is read to its end. A
	// length that a file does say is only a bound on what is read: a small file can say anything, and a FLAC file
	// of a few kilobytes can hold hours.
	ma_uint64 Length = 0;
	ma_decoder_get_length_in_pcm_frames(&Decoder, &Length);
	const ma_uint64 MaxFrameCount = static_cast<ma_uint64>(WSound::MaxFrameCount);
	if (Length > MaxFrameCount)
	{
		OutError =
			std::format("it says it is {} frames long, and a sound has at most {}", Length, WSound::MaxFrameCount);
		return false;
	}
	const bool bHasLength = Length > 0;
	const ma_uint64 FrameLimit = bHasLength ? Length : MaxFrameCount;

	const std::size_t Channels = static_cast<std::size_t>(ChannelCount);
	std::vector<float> Piece(static_cast<std::size_t>(FramesPerPiece) * Channels);
	std::vector<float> Samples;
	ma_uint64 FrameCount = 0;
	for (;;)
	{
		ma_uint64 FramesRead = 0;
		const ma_result Result = ma_decoder_read_pcm_frames(&Decoder, Piece.data(), FramesPerPiece, &FramesRead);
		if (FramesRead > FrameLimit - FrameCount)
		{
			OutError = bHasLength
				? std::format("it holds more than the {} frames that it says it has", Length)
				: std::format("it is longer than the {} frames that a sound can have", WSound::MaxFrameCount);
			return false;
		}
		const std::size_t SampleCount = static_cast<std::size_t>(FramesRead) * Channels;
		Samples.insert(Samples.end(), Piece.begin(), Piece.begin() + static_cast<std::ptrdiff_t>(SampleCount));
		FrameCount += FramesRead;

		if (Result == MA_AT_END)
		{
			break;
		}
		if (Result != MA_SUCCESS)
		{
			OutError = std::format(
				"it could not be decoded after its first {} frames: {}", FrameCount, ma_result_description(Result));
			return false;
		}
	}

	if (bHasLength && FrameCount != Length)
	{
		OutError = std::format("it says it is {} frames long, and only {} could be decoded: it is cut short or "
							   "damaged, or its samples are of a kind that cannot be decoded",
			Length,
			FrameCount);
		return false;
	}
	if (FrameCount == 0)
	{
		OutError = "it holds no frames";
		return false;
	}
	return Sound.SetSamples(
		static_cast<int32>(ChannelCount), static_cast<int32>(SampleRate), std::move(Samples), OutError);
}
