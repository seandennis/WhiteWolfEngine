#pragma once

#include "CoreMinimal.h"

class FEditor;

/**
 * Says to an editor, while it exists, that its user interface is being laid out and drawn: FEditor::IsInUiFrame is
 * true. FEditorUi::Draw opens one for as long as it runs. What must not happen then, because panels up the stack hold
 * pointers into the scene, asks the editor; so FEditor::Update is a fatal error inside one (D-139). One inside another
 * is a fatal error too.
 */
class FScopedUiFrame
{
public:
	EDITOR_API explicit FScopedUiFrame(FEditor& InEditor);
	EDITOR_API ~FScopedUiFrame();

	FScopedUiFrame(const FScopedUiFrame&) = delete;
	FScopedUiFrame& operator=(const FScopedUiFrame&) = delete;

private:
	FEditor& Editor;
};
