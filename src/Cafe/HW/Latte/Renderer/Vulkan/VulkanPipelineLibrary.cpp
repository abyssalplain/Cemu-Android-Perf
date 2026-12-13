#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanPipelineLibrary.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"

namespace VulkanPipelineLibrary
{
	static std::mutex s_cacheMutex;
	static std::unordered_map<uint64, PipelineLibrary*> s_cache[LIB_TYPE_COUNT];
	static std::atomic_uint32_t s_linkedPipelineCount{ 0 };

	PipelineLibrary* GetEntry(LIB_TYPE type, uint64 key)
	{
		std::unique_lock _l(s_cacheMutex);
		PipelineLibrary*& entry = s_cache[type][key];
		if (!entry)
			entry = new PipelineLibrary();
		return entry;
	}

	bool TryClaim(PipelineLibrary* lib)
	{
		PipelineLibrary::STATE expected = PipelineLibrary::STATE::EMPTY;
		return lib->state.compare_exchange_strong(expected, PipelineLibrary::STATE::BUILDING, std::memory_order_acq_rel);
	}

	void FinishBuild(PipelineLibrary* lib, VkPipeline pipeline)
	{
		cemu_assert_debug(lib->state.load() == PipelineLibrary::STATE::BUILDING);
		lib->pipeline = pipeline;
		lib->state.store(pipeline != VK_NULL_HANDLE ? PipelineLibrary::STATE::READY : PipelineLibrary::STATE::FAILED, std::memory_order_release);
	}

	bool TryLink(VKRObjectPipeline* pipelineObj)
	{
		PipelineLibrarySet* librarySet = pipelineObj->m_librarySet;
		if (!librarySet || pipelineObj->m_linkedPipelineLayout == VK_NULL_HANDLE)
			return false;
		if (librarySet->linkAttempted.load(std::memory_order_acquire))
			return false;
		if (librarySet->AnyFailed())
		{
			librarySet->linkAttempted.store(true, std::memory_order_release);
			return false;
		}
		if (!librarySet->AllReady())
			return false; // try again later
		// only one thread links
		bool expected = false;
		if (!librarySet->linkAttempted.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
			return false;

		VkPipeline libraries[LIB_TYPE_COUNT];
		for (uint32 i = 0; i < LIB_TYPE_COUNT; i++)
			libraries[i] = librarySet->libs[i]->pipeline;

		VkPipelineLibraryCreateInfoKHR linkInfo{};
		linkInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR;
		linkInfo.libraryCount = LIB_TYPE_COUNT;
		linkInfo.pLibraries = libraries;

		// all state comes from the libraries. No VK_PIPELINE_CREATE_LINK_TIME_OPTIMIZATION_BIT_EXT, we want the fast path
		VkGraphicsPipelineCreateInfo pipelineInfo{};
		pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
		pipelineInfo.pNext = &linkInfo;
		pipelineInfo.layout = pipelineObj->m_linkedPipelineLayout;
		pipelineInfo.renderPass = VK_NULL_HANDLE;
		pipelineInfo.subpass = 0;
		pipelineInfo.basePipelineHandle = VK_NULL_HANDLE;
		pipelineInfo.basePipelineIndex = -1;

		VkPipeline pipeline = VK_NULL_HANDLE;
		VkResult result = vkCreateGraphicsPipelines(VulkanRenderer::GetInstance()->GetLogicalDevice(), VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline);
		if (result != VK_SUCCESS)
		{
			cemuLog_log(LogType::Force, "Vulkan: Failed to link graphics pipeline from libraries. Error {}", (sint32)result);
			return false;
		}
		pipelineObj->SetLinkedPipeline(pipeline);
		if (s_linkedPipelineCount.fetch_add(1) == 0)
			cemuLog_log(LogType::Force, "Vulkan: Using fast-linked pipelines while optimized pipelines compile");
		return true;
	}

	void Clear()
	{
		std::unique_lock _l(s_cacheMutex);
		VkDevice device = VulkanRenderer::GetInstance()->GetLogicalDevice();
		for (auto& cache : s_cache)
		{
			for (auto& it : cache)
			{
				PipelineLibrary* lib = it.second;
				if (lib->pipeline != VK_NULL_HANDLE)
					vkDestroyPipeline(device, lib->pipeline, nullptr);
				delete lib;
			}
			cache.clear();
		}
		s_linkedPipelineCount = 0;
	}

}
