#pragma once

#include "CoreMinimal.h"

#include "Ui/Clipboard.h"

#include <string>
#include <string_view>

/**
 * The clipboard of the platform layer (FPlatform::GetClipboardText): the system's, which every program of the user
 * shares, or in the platform layer's headless mode one that it keeps in memory. The platform layer has to be running
 * whenever it is read or changed.
 */
class FPlatformClipboard final : public IClipboard
{
public:
	std::string GetText() const override;
	void SetText(std::string_view Text) override;
};
