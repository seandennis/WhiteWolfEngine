#include "Ui/UiItems.h"

#include "Ui/ImGuiLibrary.h"

#include <utility>

void FUiItems::BeginFrame()
{
	Rectangles.clear();
}

void FUiItems::NameLastItem(std::string Name)
{
	if (!ImGui::IsItemVisible())
	{
		return;
	}

	const ImVec2 Min = ImGui::GetItemRectMin();
	const ImVec2 Max = ImGui::GetItemRectMax();
	FUiRectangle Rectangle;
	Rectangle.Left = Min.x;
	Rectangle.Top = Min.y;
	Rectangle.Right = Max.x;
	Rectangle.Bottom = Max.y;
	NamePart(std::move(Name), Rectangle);
}

void FUiItems::NamePart(std::string Name, const FUiRectangle& Rectangle)
{
	// What is at the edge of a scrolled panel is cut off there.
	ImRect Visible(ImVec2(Rectangle.Left, Rectangle.Top), ImVec2(Rectangle.Right, Rectangle.Bottom));
	Visible.ClipWith(ImGui::GetCurrentWindowRead()->ClipRect);
	if (Visible.GetWidth() <= 0.0f || Visible.GetHeight() <= 0.0f)
	{
		return;
	}

	FUiRectangle Seen;
	Seen.Left = Visible.Min.x;
	Seen.Top = Visible.Min.y;
	Seen.Right = Visible.Max.x;
	Seen.Bottom = Visible.Max.y;
	Add(std::move(Name), Seen);
}

void FUiItems::Add(std::string Name, const FUiRectangle& Rectangle)
{
	Rectangles.insert_or_assign(std::move(Name), Rectangle);
}

std::optional<FUiRectangle> FUiItems::Find(std::string_view Name) const
{
	const auto Found = Rectangles.find(Name);
	if (Found == Rectangles.end())
	{
		return std::nullopt;
	}
	return Found->second;
}
