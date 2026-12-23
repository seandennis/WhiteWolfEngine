#include "Ui/ScopedUiFrame.h"

#include "Editor.h"

FScopedUiFrame::FScopedUiFrame(FEditor& InEditor)
	: Editor(InEditor)
{
	WW_CHECKF(!Editor.bIsInUiFrame, "The user interface of an editor was drawn while it was being drawn");
	Editor.bIsInUiFrame = true;
}

FScopedUiFrame::~FScopedUiFrame()
{
	Editor.bIsInUiFrame = false;
}
