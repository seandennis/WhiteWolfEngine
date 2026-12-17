#pragma once

#include "CoreMinimal.h"

#include <filesystem>
#include <string>

class WSound;

/**
 * Reads WAV and FLAC files into sounds, with miniaudio's decoder: whole, to 32-bit float samples with the channels
 * and the rate of the file.
 *
 * A file may come from anywhere and say anything about itself. It is read in pieces, and its samples are kept as
 * they are decoded: nothing is set aside because the file says how long it is, and decoding stops as soon as the
 * file has given more frames than it says it has, or than a sound can have. Nothing is looked for past the end of
 * the file: a header that says that a part is beyond it is a damaged header. A WAV file whose data is said to be
 * 0xFFFFFFFF bytes long, as a file that is written while it is recorded says, is read to its end.
 *
 * miniaudio's decoder of WAV files also reads the files that are kin to them, Wave64, RF64, RIFX and AIFF, and so
 * does Decode under the name of a WAV file.
 */
class FSoundDecoder
{
public:
	/** Returns true if the name of a file ends in .wav or .flac, in capitals or not: a file that Decode reads. */
	static bool IsSoundFile(const std::filesystem::path& Path);

	/**
	 * Decodes a sound file and gives a sound its samples.
	 *
	 * @param Path A file for which IsSoundFile is true.
	 * @param Sound The sound that is given the samples of the file.
	 * @param OutError Receives what is wrong with the file when it is refused: it cannot be opened, is empty, is not of
	 * the kind its name says or has a damaged header, one that points past the end of the file among them, has more
	 * channels than a sound or no rate or one above a sound's, says that it is or turns out to be longer than a sound
	 * can be, fails to decode part way, holds no frames, holds fewer frames than it says, because it is cut short,
	 * damaged or of a kind of samples that cannot be decoded, or more, or has a sample that is not finite.
	 * @return True if the sound now has the samples of the file. Otherwise it is left as it was.
	 */
	static bool Decode(const std::filesystem::path& Path, WSound& Sound, std::string& OutError);
};
