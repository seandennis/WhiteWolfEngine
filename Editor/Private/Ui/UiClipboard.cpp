#include "Ui/UiClipboard.h"

#include "Ui/Clipboard.h"
#include "Ui/ImGuiLibrary.h"

void FUiClipboard::Attach()
{
	ImGuiPlatformIO& PlatformIo = ImGui::GetPlatformIO();
	PlatformIo.Platform_GetClipboardTextFn = &FUiClipboard::ReadForLibrary;
	PlatformIo.Platform_SetClipboardTextFn = &FUiClipboard::WriteForLibrary;
	PlatformIo.Platform_ClipboardUserData = this;
}

void FUiClipboard::SetClipboard(IClipboard* InClipboard)
{
	Clipboard = InClipboard;
}

std::string FUiClipboard::GetText() const
{
	return Clipboard != nullptr ? Clipboard->GetText() : OwnText;
}

void FUiClipboard::SetText(std::string_view Text)
{
	if (Clipboard != nullptr)
	{
		Clipboard->SetText(Text);
	}
	else
	{
		OwnText = Text;
	}
}

const char* FUiClipboard::ReadForLibrary(ImGuiContext* Context)
{
	FUiClipboard* const Self = static_cast<FUiClipboard*>(Context->PlatformIO.Platform_ClipboardUserData);
	// The library reads the text after this returns, so it is kept here until it asks again.
	Self->LibraryText = Self->GetText();
	return Self->LibraryText.c_str();
}

void FUiClipboard::WriteForLibrary(ImGuiContext* Context, const char* Text)
{
	FUiClipboard* const Self = static_cast<FUiClipboard*>(Context->PlatformIO.Platform_ClipboardUserData);
	Self->SetText(Text);
}
