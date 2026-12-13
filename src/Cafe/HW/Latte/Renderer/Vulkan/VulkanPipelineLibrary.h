#pragma once
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanAPI.h"

class VKRObjectPipeline;

// Fast pipeline linking via VK_EXT_graphics_pipeline_library
//
// A graphics pipeline is split into four parts which are compiled on their own ("libraries"):
// vertex input, pre-rasterization (vertex + geometry shader), fragment shader and fragment output.
// Each library is cached by a key made of the shader(s) and the state that part depends on.
// When a new pipeline only needs libraries which already exist, a working pipeline can be linked
// from them almost instantly, instead of skipping the drawcall (async compile) or stalling the render
// thread (sync compile). The fully optimized pipeline is still compiled in the background and replaces
// the linked one once it is ready.
namespace VulkanPipelineLibrary
{
	enum LIB_TYPE : uint8
	{
		VERTEX_INPUT = 0,
		PRE_RASTERIZATION = 1,
		FRAGMENT_SHADER = 2,
		FRAGMENT_OUTPUT = 3,
		LIB_TYPE_COUNT = 4
	};

	// FNV-1a, fields are added one by one so that struct padding never ends up in a key
	class KeyHasher
	{
	public:
		void AddBytes(const void* data, size_t size)
		{
			const uint8* p = (const uint8*)data;
			for (size_t i = 0; i < size; i++)
			{
				m_hash ^= p[i];
				m_hash *= 0x100000001b3ULL;
			}
		}
		template<typename T>
		void Add(const T& value)
		{
			static_assert(std::is_trivially_copyable_v<T>);
			AddBytes(&value, sizeof(T));
		}
		uint64 Get() const { return m_hash; }
	private:
		uint64 m_hash = 0xcbf29ce484222325ULL;
	};
}

struct PipelineLibrary
{
	enum class STATE : uint8
	{
		EMPTY, // not built yet, any compile thread may claim it
		BUILDING, // claimed by a compile thread
		READY,
		FAILED, // creation failed, pipelines depending on it are never linked
	};

	std::atomic<STATE> state{ STATE::EMPTY };
	VkPipeline pipeline{ VK_NULL_HANDLE }; // valid once state is READY
};

// the libraries one pipeline is made of. Owned by VKRObjectPipeline, the libraries themselves are owned by the cache
struct PipelineLibrarySet
{
	PipelineLibrary* libs[VulkanPipelineLibrary::LIB_TYPE_COUNT]{};
	std::atomic_bool linkAttempted{ false };

	bool AllReady() const
	{
		for (auto& lib : libs)
		{
			if (lib->state.load(std::memory_order_acquire) != PipelineLibrary::STATE::READY)
				return false;
		}
		return true;
	}
	bool AnyFailed() const
	{
		for (auto& lib : libs)
		{
			if (lib->state.load(std::memory_order_acquire) == PipelineLibrary::STATE::FAILED)
				return true;
		}
		return false;
	}
};

namespace VulkanPipelineLibrary
{
	// returns the cache entry for a key, creating an empty one if needed. Thread-safe
	PipelineLibrary* GetEntry(LIB_TYPE type, uint64 key);

	// claim an empty library for building. Returns false if it is already built, being built or failed
	bool TryClaim(PipelineLibrary* lib);
	// store the result of a claimed library. VK_NULL_HANDLE marks it as failed
	void FinishBuild(PipelineLibrary* lib, VkPipeline pipeline);

	// link the pipeline from its libraries if all of them are ready and no link was attempted yet
	// on success the linked pipeline is stored in the pipeline object. Cheap to call if the libraries are not ready
	bool TryLink(VKRObjectPipeline* pipelineObj);

	// destroy all libraries. Only call when no compile threads are running
	void Clear();

}
