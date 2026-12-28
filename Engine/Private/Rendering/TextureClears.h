#pragma once

#include "CoreMinimal.h"

#include <nvrhi/nvrhi.h>

/**
 * The clears of textures. NVRHI keeps for a command list what a draw, a write or a copy names until the graphics
 * card has carried it out, but not the texture that one of its clears of textures names: a texture whose last
 * handle went before the card had cleared it was destroyed under a command that named it, which Vulkan forbids
 * (D-216). These functions have the command list keep the texture and then clear it. Every clear of a texture goes
 * through them: NVRHI's clearTextureFloat, clearTextureUInt and clearDepthStencilTexture are called nowhere else,
 * nor are its helpers that call them (ClearColorAttachment and ClearDepthStencilAttachment of nvrhi::utils).
 *
 * A null texture is a fatal error, and so is a texture that the command list did not keep, as a list that was
 * never opened keeps none, and as an NVRHI would keep none whose setTextureState no longer kept what it is given.
 */
class FTextureClears
{
public:
	/**
	 * Clears mip levels and array slices of a texture of colours to one colour.
	 *
	 * @param CommandList An open command list, which keeps the texture until the graphics card has carried it out.
	 * @param Texture The texture.
	 * @param Subresources The mip levels and array slices that are cleared.
	 * @param Color The colour that they are cleared to.
	 */
	static void ClearColor(nvrhi::ICommandList& CommandList,
		nvrhi::ITexture* Texture,
		const nvrhi::TextureSubresourceSet& Subresources,
		const nvrhi::Color& Color);

	/**
	 * Clears the depth of mip levels and array slices of a depth texture to one depth, and leaves its stencil.
	 *
	 * @param CommandList An open command list, which keeps the texture until the graphics card has carried it out.
	 * @param Texture The texture.
	 * @param Subresources The mip levels and array slices that are cleared.
	 * @param Depth The depth that they are cleared to.
	 */
	static void ClearDepth(nvrhi::ICommandList& CommandList,
		nvrhi::ITexture* Texture,
		const nvrhi::TextureSubresourceSet& Subresources,
		float Depth);
};
