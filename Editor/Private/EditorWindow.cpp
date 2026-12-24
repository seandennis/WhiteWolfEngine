#include "EditorWindow.h"

#include "Editor.h"
#include "Platform/Platform.h"
#include "Platform/Window.h"
#include "Platform/WindowDescription.h"
#include "PlatformClipboard.h"
#include "Project/Project.h"
#include "Rendering/RenderDevice.h"
#include "Rendering/RenderDeviceDescription.h"
#include "Rendering/RenderTarget.h"
#include "Rendering/SwapChain.h"
#include "Scene/Scene.h"
#include "Ui/EditorUi.h"

#include <format>
#include <utility>

namespace
{
	/** Returns what the title bar says: the scene, the project if there is one, and what the program is. */
	std::string MakeTitle(const FEditor& Editor)
	{
		const std::string& SceneName = Editor.GetScene().GetName();
		if (const FProject* const Project = Editor.GetProject())
		{
			return std::format("{} - {} - {}", SceneName, Project->GetName(), FEditorWindow::ApplicationName);
		}
		return std::format("{} - {}", SceneName, FEditorWindow::ApplicationName);
	}
}

std::unique_ptr<FEditorWindow> FEditorWindow::Create(
	FEditor& InEditor, const FEditorWindowDescription& Description, std::string& OutError)
{
	FWindowDescription WindowDescription;
	WindowDescription.Title = MakeTitle(InEditor);
	WindowDescription.Width = Description.Width;
	WindowDescription.Height = Description.Height;
	WindowDescription.bMaximized = Description.bMaximized;
	std::unique_ptr<FWindow> NewWindow = FWindow::Create(WindowDescription, OutError);
	if (NewWindow == nullptr)
	{
		return nullptr;
	}

	// The editor's own: the one render device there can be, which other things that draw for the editor share.
	FRenderDevice* const RenderDevice = InEditor.GetGraphics().Open(
		FRenderDeviceDescription{.bEnableValidation = Description.bValidateRendering}, OutError);
	if (RenderDevice == nullptr)
	{
		return nullptr;
	}

	// A window on the desktop has to be able to show what is drawn. One that exists in memory only shows nothing
	// in any case, so a graphics driver that cannot hand pictures to such a window is no obstacle.
	std::unique_ptr<FSwapChain> NewSwapChain;
	const bool bIsOnDesktop = FPlatform::GetMode() == EPlatformMode::Windowed;
	if (bIsOnDesktop || FSwapChain::IsSupported(*RenderDevice, *NewWindow))
	{
		NewSwapChain = FSwapChain::Create(*RenderDevice, *NewWindow, OutError);
		if (NewSwapChain == nullptr)
		{
			return nullptr;
		}
	}

	std::unique_ptr<FEditorUi> NewUi = FEditorUi::Create(InEditor, *RenderDevice, OutError);
	if (NewUi == nullptr)
	{
		return nullptr;
	}

	return std::make_unique<FEditorWindow>(
		InEditor, std::move(NewWindow), *RenderDevice, std::move(NewSwapChain), std::move(NewUi));
}

FEditorWindow::FEditorWindow(FEditor& InEditor,
	std::unique_ptr<FWindow> InWindow,
	FRenderDevice& InDevice,
	std::unique_ptr<FSwapChain> InSwapChain,
	std::unique_ptr<FEditorUi> InUi)
	: Editor(InEditor)
	, Window(std::move(InWindow))
	, Device(InDevice)
	, SwapChain(std::move(InSwapChain))
	, Clipboard(std::make_unique<FPlatformClipboard>())
	, Ui(std::move(InUi))
{
	Ui->SetClipboard(Clipboard.get());
}

FEditorWindow::~FEditorWindow() = default;

bool FEditorWindow::RunFrame(double DeltaSeconds, std::string& OutError)
{
	// Before anything of the frame holds an object of the scene, and for a minimised window too.
	Editor.Update();

	// The game plays what is due before the user interface is laid out, so that what is shown and what the user acts
	// on in this frame is the game as it is after it. A minimised window lets a game go on, as in Unreal.
	Editor.AdvancePlay(DeltaSeconds);

	if (!HasArea())
	{
		// Nothing is drawn, and the files that were dropped on the window go on being imported all the same, as a game
		// goes on, unless a drop waits to be taken or input waits to be taken in (FEditorUi::WorkWhileHidden): the user
		// may well have minimised the window to wait for them.
		Ui->WorkWhileHidden(Window->GetInput());
		return true;
	}

	// The title bar says which scene is being edited, and scenes are opened and renamed.
	std::string Title = MakeTitle(Editor);
	if (Title != Window->GetTitle())
	{
		Window->SetTitle(Title);
	}

	const int32 Width = Window->GetWidth();
	const int32 Height = Window->GetHeight();
	const bool bPictureFits = Picture != nullptr && Picture->GetWidth() == Width && Picture->GetHeight() == Height;
	if (!bPictureFits)
	{
		std::unique_ptr<FRenderTarget> NewPicture = Device.CreateRenderTarget(Width, Height, OutError);
		if (NewPicture == nullptr)
		{
			return false;
		}
		Picture = std::move(NewPicture);
	}

	// On a display that the user has set to show things larger, the user interface is as much larger.
	Ui->SetScale(Window->GetContentScale());
	if (!Ui->Draw(*Picture, Window->GetInput(), DeltaSeconds, OutError))
	{
		return false;
	}

	// While the user steers the viewport's camera, the mouse is the window's: hidden, and free to move without
	// end. Both calls do nothing when it is so already.
	if (Ui->WantsMouseCaptured())
	{
		Window->CaptureMouse();
	}
	else
	{
		Window->ReleaseMouse();
	}
	return SwapChain == nullptr || SwapChain->Present(*Picture, OutError);
}

bool FEditorWindow::ShouldClose() const
{
	return Window->ShouldClose();
}

bool FEditorWindow::HasArea() const
{
	return !Window->IsMinimized() && Window->GetWidth() > 0 && Window->GetHeight() > 0;
}

FWindow& FEditorWindow::GetWindow()
{
	return *Window;
}

FEditorUi& FEditorWindow::GetUi()
{
	return *Ui;
}

const FRenderTarget* FEditorWindow::GetPicture() const
{
	return Picture.get();
}

int64 FEditorWindow::GetShownFrameCount() const
{
	return SwapChain != nullptr ? SwapChain->GetPresentedCount() : 0;
}
