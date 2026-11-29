#include "Ui/UiDraggedContent.h"

#include "Ui/ImGuiLibrary.h"

#include <cstddef>
#include <string_view>

void FUiDraggedContent::SetAsPayload() const
{
	// One byte of what the tile is, and the bytes of its path after it.
	std::string Data(1, static_cast<char>(Kind));
	Data += Path;
	ImGui::SetDragDropPayload(PayloadType, Data.data(), Data.size());
}

std::optional<FUiDraggedContent> FUiDraggedContent::FindDragged()
{
	const ImGuiPayload* const Payload = ImGui::GetDragDropPayload();
	if (Payload == nullptr || !Payload->IsDataType(PayloadType))
	{
		return std::nullopt;
	}

	// Only SetAsPayload gives such a payload: anything else in it is a mistake in the code.
	const std::string_view Data(static_cast<const char*>(Payload->Data), static_cast<std::size_t>(Payload->DataSize));
	const uint8 KindByte = Data.empty() ? 0xFF : static_cast<uint8>(Data.front());
	WW_CHECKF(KindByte <= static_cast<uint8>(EContentKind::Scene),
		"A dragged tile of the Content Browser carries no kind of content: {} bytes",
		Data.size());
	FUiDraggedContent Dragged;
	Dragged.Kind = static_cast<EContentKind>(KindByte);
	Dragged.Path = std::string(Data.substr(1));
	return Dragged;
}
