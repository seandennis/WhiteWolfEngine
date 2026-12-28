#include "Rendering/TextureClears.h"

namespace
{
	/**
	 * Has an open command list keep a texture until the graphics card has carried the list out.
	 *
	 * NVRHI's setTextureState adds the texture to what the command buffer keeps. It is given the state that the clear
	 * after it asks for, so that the clear finds its state and the card is told nothing that it was not told before.
	 * That the call keeps the texture is how NVRHI's Vulkan backend is written at the pinned commit and no promise of
	 * its interface, so it is checked: with an NVRHI that keeps nothing here, the first clear ends the program.
	 */
	void KeepForCommandList(
		nvrhi::ICommandList& CommandList, nvrhi::ITexture* Texture, const nvrhi::TextureSubresourceSet& Subresources)
	{
		WW_CHECK(Texture != nullptr);

		const uint64 ReferenceCountBefore = Texture->GetRefCount();
		CommandList.setTextureState(Texture, Subresources, nvrhi::ResourceStates::CopyDest);
		const uint64 ReferenceCountAfter = Texture->GetRefCount();
		WW_CHECKF(ReferenceCountAfter > ReferenceCountBefore,
			"the command list does not keep a texture that it is to clear: it is not open, or NVRHI's "
			"setTextureState no longer keeps the texture that it is given");
	}
}

void FTextureClears::ClearColor(nvrhi::ICommandList& CommandList,
	nvrhi::ITexture* Texture,
	const nvrhi::TextureSubresourceSet& Subresources,
	const nvrhi::Color& Color)
{
	KeepForCommandList(CommandList, Texture, Subresources);
	CommandList.clearTextureFloat(Texture, Subresources, Color);
}

void FTextureClears::ClearDepth(nvrhi::ICommandList& CommandList,
	nvrhi::ITexture* Texture,
	const nvrhi::TextureSubresourceSet& Subresources,
	float Depth)
{
	KeepForCommandList(CommandList, Texture, Subresources);

	const bool bClearDepth = true;
	const bool bClearStencil = false;
	const uint8 UnusedStencil = 0;
	CommandList.clearDepthStencilTexture(Texture, Subresources, bClearDepth, Depth, bClearStencil, UnusedStencil);
}
