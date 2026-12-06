#pragma once

#include "CoreMinimal.h"

#include "Ui/Clipboard.h"

#include <string>
#include <string_view>

/**
 * A clipboard of a test's own: what the user interface copied is read off it, what it is to paste is put on it, and
 * it counts how often it was read and written. Create it before the user interface that it is given to.
 */
class FTestClipboard final : public IClipboard
{
public:
	std::string GetText() const override
	{
		++ReadCount;
		return Text;
	}

	void SetText(std::string_view NewText) override
	{
		++WriteCount;
		Text = NewText;
	}

	/** What the clipboard holds. */
	std::string Text;

	/** How often the text was asked for, which is counted also through a clipboard that is only read. */
	mutable int32 ReadCount = 0;

	/** How often a text was put on it. */
	int32 WriteCount = 0;
};
