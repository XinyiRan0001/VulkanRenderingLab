#include "Buffer.h"

#include <stdexcept>
#include <cstring>

Buffer::Buffer(const PhysicalDevice& physicalDevice,
    const LogicalDevice& logicalDevice,
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    VkMemoryPropertyFlags properties)
    : m_PhysicalDevice(physicalDevice),
    m_LogicalDevice(logicalDevice),
    m_Size(size)
{
    CreateBuffer(size, usage, properties);
}

Buffer::~Buffer()
{
    VkDevice device = m_LogicalDevice.GetHandle();

    if (m_Buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device, m_Buffer, nullptr);

    if (m_Memory != VK_NULL_HANDLE)
        vkFreeMemory(device, m_Memory, nullptr);
}

void Buffer::CreateBuffer(VkDeviceSize size,
                          VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags properties)
{
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkDevice device = m_LogicalDevice.GetHandle();

    if (vkCreateBuffer(device, &bufferInfo, nullptr, &m_Buffer) != VK_SUCCESS)
    {
        throw std::runtime_error("Failed to create buffer.");
    }

    VkMemoryRequirements memRequirements{};
    vkGetBufferMemoryRequirements(device, m_Buffer, &memRequirements);

    VkMemoryAllocateInfo allocInfo{};
    VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    if(usage&VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)allocInfo.pNext=&flags;
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = FindMemoryType(
        memRequirements.memoryTypeBits,
        properties
    );

    m_MemoryTypeIndex = allocInfo.memoryTypeIndex;

    if (vkAllocateMemory(device, &allocInfo, nullptr, &m_Memory) != VK_SUCCESS)
    {
        throw std::runtime_error("Failed to allocate buffer memory.");
    }

    vkBindBufferMemory(device, m_Buffer, m_Memory, 0);
}

VkDeviceAddress Buffer::Address() const {
    VkBufferDeviceAddressInfo info{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};info.buffer=m_Buffer;
    return vkGetBufferDeviceAddress(m_LogicalDevice.GetHandle(),&info);
}

uint32_t Buffer::FindMemoryType(uint32_t typeFilter,
                                VkMemoryPropertyFlags properties)
{
    VkPhysicalDeviceMemoryProperties memProperties{};
    vkGetPhysicalDeviceMemoryProperties(
        m_PhysicalDevice.GetHandle(),
        &memProperties
    );

    for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++)
    {
        if ((typeFilter & (1 << i)) &&
            (memProperties.memoryTypes[i].propertyFlags & properties) == properties)
        {
            return i;
        }
    }

    throw std::runtime_error("Failed to find suitable memory type.");
}

void Buffer::UploadData(const void* data, VkDeviceSize size)
{
    void* mappedData = nullptr;

    vkMapMemory(
        m_LogicalDevice.GetHandle(),
        m_Memory,
        0,
        size,
        0,
        &mappedData
    );

    std::memcpy(mappedData, data, static_cast<size_t>(size));

    vkUnmapMemory(
        m_LogicalDevice.GetHandle(),
        m_Memory
    );
}
void Buffer::DownloadData(void* data, VkDeviceSize size) const {
    if (size > m_Size) throw std::runtime_error("Readback exceeds buffer size");
    void* mapped = nullptr;
    if (vkMapMemory(m_LogicalDevice.GetHandle(), m_Memory, 0, size, 0, &mapped) != VK_SUCCESS)
        throw std::runtime_error("Cannot map readback buffer");
    std::memcpy(data, mapped, static_cast<size_t>(size));
    vkUnmapMemory(m_LogicalDevice.GetHandle(), m_Memory);
}

void Buffer::CopyTo(const Buffer& destination, VkDeviceSize size) const
{
    if (size == 0 || size > m_Size || size > destination.m_Size || size % 4 != 0 ||
        m_LogicalDevice.GetHandle() != destination.m_LogicalDevice.GetHandle() || this == &destination)
        throw std::runtime_error("Invalid synchronous buffer copy range or destination");
    const auto check = [](VkResult result) {
        if (result != VK_SUCCESS)
            throw std::runtime_error("Buffer copy Vulkan operation failed: " + std::to_string(result));
    };
    const auto device = m_LogicalDevice.GetHandle();
    VkCommandPool pool = VK_NULL_HANDLE;
    try {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = m_PhysicalDevice.FindQueueFamilies().graphicsFamily.value();
        check(vkCreateCommandPool(device, &poolInfo, nullptr, &pool));
        VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocation.commandPool = pool;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        VkCommandBuffer cmd;
        check(vkAllocateCommandBuffers(device, &allocation, &cmd));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd, &begin));
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        VkBufferCopy copy{0, 0, size};
        vkCmdCopyBuffer(cmd, m_Buffer, destination.m_Buffer, 1, &copy);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
            0, 1, &barrier, 0, nullptr, 0, nullptr);
        check(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        check(vkQueueSubmit(m_LogicalDevice.GetGraphicsQueue(), 1, &submit, VK_NULL_HANDLE));
        check(vkQueueWaitIdle(m_LogicalDevice.GetGraphicsQueue()));
        vkDestroyCommandPool(device, pool, nullptr);
    } catch (...) {
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        throw;
    }
}
