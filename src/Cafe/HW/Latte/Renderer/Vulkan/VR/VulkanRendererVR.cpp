#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"

#if ENABLE_OPENXR

#include "Cafe/HW/Latte/Renderer/Vulkan/SwapchainInfoVk.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VR/OpenXrManager.h"

// Copies the finished TV backbuffer into the XR swapchain image for the theater-mode
// quad layer. Recorded into the current command buffer, which SwapBuffer submits right
// after this returns — so the XR image is written before xrEndFrame runs.
void VulkanRenderer::RecordVRMirrorBlit(SwapchainInfoVk& chainInfo, VkImage xrImage, VkExtent2D xrExtent)
{
	draw_endRenderPass();

	VkCommandBuffer cmd = getCurrentCommandBuffer();
	VkImage srcImage = chainInfo.m_swapchainImages[chainInfo.swapchainImageIndex];
	const VkExtent2D srcExtent = chainInfo.getExtent();

	VkImageSubresourceRange colorRange{};
	colorRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	colorRange.levelCount = 1;
	colorRange.layerCount = 1;

	// backbuffer was left in PRESENT_SRC_KHR by the output render pass (or the clear
	// fallback); the XR image contents are undefined until we write them
	VkImageMemoryBarrier toTransfer[2]{};
	toTransfer[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	toTransfer[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
	toTransfer[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	toTransfer[0].oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	toTransfer[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	toTransfer[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	toTransfer[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	toTransfer[0].image = srcImage;
	toTransfer[0].subresourceRange = colorRange;
	toTransfer[1] = toTransfer[0];
	toTransfer[1].srcAccessMask = 0;
	toTransfer[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	toTransfer[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	toTransfer[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	toTransfer[1].image = xrImage;

	vkCmdPipelineBarrier(cmd,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, 0, nullptr, 0, nullptr, 2, toTransfer);

	VkImageBlit blit{};
	blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
	blit.srcOffsets[1] = { (sint32)srcExtent.width, (sint32)srcExtent.height, 1 };
	blit.dstSubresource = blit.srcSubresource;
	blit.dstOffsets[1] = { (sint32)xrExtent.width, (sint32)xrExtent.height, 1 };
	vkCmdBlitImage(cmd, srcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, xrImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);

	// restore the backbuffer for presentation; hand the XR image to the runtime in the
	// layout OpenXR expects for color swapchains
	VkImageMemoryBarrier fromTransfer[2]{};
	fromTransfer[0] = toTransfer[0];
	fromTransfer[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	fromTransfer[0].dstAccessMask = 0;
	fromTransfer[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	fromTransfer[0].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	fromTransfer[1] = toTransfer[1];
	fromTransfer[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	fromTransfer[1].dstAccessMask = 0;
	fromTransfer[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	fromTransfer[1].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	vkCmdPipelineBarrier(cmd,
		VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
		0, 0, nullptr, 0, nullptr, 2, fromTransfer);
}

#endif // ENABLE_OPENXR
