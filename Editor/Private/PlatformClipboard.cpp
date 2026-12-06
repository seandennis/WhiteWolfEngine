#include "PlatformClipboard.h"

#include "Platform/Platform.h"

std::string FPlatformClipboard::GetText() const
{
	return FPlatform::GetClipboardText();
}

void FPlatformClipboard::SetText(std::string_view Text)
{
	FPlatform::SetClipboardText(Text);
}
