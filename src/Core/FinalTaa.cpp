#include "FinalTaa.h"
#include "FinalTaaMath.h"
#include "ShaderUtils.h"
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
namespace {
void Check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Final TAA Vulkan failure: "+std::to_string(r));}
void Transition(VkCommandBuffer cmd,VkImage image,VkImageLayout from,VkImageLayout to){
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};b.image=image;b.oldLayout=from;b.newLayout=to;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    b.srcAccessMask=from==VK_IMAGE_LAYOUT_UNDEFINED?0:VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);
}
}
FinalTaa::FinalTaa(const PhysicalDevice& physical,const LogicalDevice& device,const Swapchain& swap,
    VkImage motionImage,VkImageView motion,VkImageView depth,VkImageView normal,VkSampler sampler,bool rayScene,const std::string& dump)
    :m_Device(device),m_Extent(swap.GetExtent()),m_Format(swap.GetImageFormat()),m_Motion(motionImage),m_RayScene(rayScene),m_Dump(dump){
    if(!swap.SupportsCapture() || !swap.SupportsTransferDestination())throw std::runtime_error("TAA requires swapchain transfer source/destination support");
    if(m_Format!=VK_FORMAT_B8G8R8A8_SRGB && m_Format!=VK_FORMAT_R8G8B8A8_SRGB)throw std::runtime_error("Basic TAA requires an sRGB swapchain");
    VkFormatProperties props{};vkGetPhysicalDeviceFormatProperties(physical.GetHandle(),m_Format,&props);
    if(!(props.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT) || !(props.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))throw std::runtime_error("TAA swapchain format cannot be sampled/blitted");
    vkGetPhysicalDeviceFormatProperties(physical.GetHandle(),VK_FORMAT_R32G32B32A32_SFLOAT,&props);
    const auto required=VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if((props.optimalTilingFeatures&required)!=required)throw std::runtime_error("TAA requires RGBA32F storage/sampling/transfer/blit support");
    auto d=device.GetHandle();
    try{
        const auto make=[&]{return std::make_unique<Image>(physical,device,m_Extent.width,m_Extent.height,VK_FORMAT_R32G32B32A32_SFLOAT,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,VK_IMAGE_ASPECT_COLOR_BIT);};
        m_Input=std::make_unique<Image>(physical,device,m_Extent.width,m_Extent.height,m_Format,VK_IMAGE_TILING_OPTIMAL,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
        m_Output=make();m_Geometry=make();m_Raw=make();m_Status=make();m_History=make();m_PreviousGeometry=make();
        m_Uniform=std::make_unique<Buffer>(physical,device,sizeof(State),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if(!dump.empty())m_Readback=std::make_unique<Buffer>(physical,device,VkDeviceSize(m_Extent.width)*m_Extent.height*80,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        VkDescriptorSetLayoutBinding bindings[11]{};
        for(int i=0;i<11;++i)bindings[i]={uint32_t(i),i==10?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:i>=6?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};layout.bindingCount=11;layout.pBindings=bindings;Check(vkCreateDescriptorSetLayout(d,&layout,nullptr,&m_SetLayout));
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,6},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,4},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1}};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.maxSets=1;pool.poolSizeCount=3;pool.pPoolSizes=sizes;Check(vkCreateDescriptorPool(d,&pool,nullptr,&m_Pool));
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};allocate.descriptorPool=m_Pool;allocate.descriptorSetCount=1;allocate.pSetLayouts=&m_SetLayout;Check(vkAllocateDescriptorSets(d,&allocate,&m_Set));
        VkDescriptorImageInfo images[]={{sampler,m_Input->GetView(),VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},{sampler,motion,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {sampler,depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},{sampler,normal,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {sampler,m_History->GetView(),VK_IMAGE_LAYOUT_GENERAL},{sampler,m_PreviousGeometry->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Output->GetView(),VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,m_Geometry->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Raw->GetView(),VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,m_Status->GetView(),VK_IMAGE_LAYOUT_GENERAL}};
        VkDescriptorBufferInfo buffer{m_Uniform->GetHandle(),0,sizeof(State)};VkWriteDescriptorSet writes[11]{};
        for(int i=0;i<11;++i){writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};writes[i].dstSet=m_Set;writes[i].dstBinding=i;writes[i].descriptorCount=1;writes[i].descriptorType=bindings[i].descriptorType;if(i<10)writes[i].pImageInfo=&images[i];else writes[i].pBufferInfo=&buffer;}
        vkUpdateDescriptorSets(d,11,writes,0,nullptr);
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};pl.setLayoutCount=1;pl.pSetLayouts=&m_SetLayout;Check(vkCreatePipelineLayout(d,&pl,nullptr,&m_Layout));
        const auto bytes=ReadFile("build/shaders/final_taa.comp.spv");VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};sm.codeSize=bytes.size();sm.pCode=reinterpret_cast<const uint32_t*>(bytes.data());VkShaderModule module;Check(vkCreateShaderModule(d,&sm,nullptr,&module));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};cp.layout=m_Layout;cp.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};cp.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;cp.stage.module=module;cp.stage.pName="main";
        const auto result=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&cp,nullptr,&m_Pipeline);vkDestroyShaderModule(d,module,nullptr);Check(result);
        VkCommandPool commandPool=VK_NULL_HANDLE;
        try{
            VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pc.queueFamilyIndex=physical.FindQueueFamilies().graphicsFamily.value();Check(vkCreateCommandPool(d,&pc,nullptr,&commandPool));
            VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};ac.commandPool=commandPool;ac.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;ac.commandBufferCount=1;VkCommandBuffer cmd;Check(vkAllocateCommandBuffers(d,&ac,&cmd));
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};Check(vkBeginCommandBuffer(cmd,&begin));
            for(const auto* image:{m_Input.get(),m_Output.get(),m_Geometry.get(),m_Raw.get(),m_Status.get(),m_History.get(),m_PreviousGeometry.get()}){
                Transition(cmd,image->GetHandle(),VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);VkClearColorValue clear{};VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};vkCmdClearColorImage(cmd,image->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&clear,1,&range);
                Transition(cmd,image->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,image==m_Input.get()?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_GENERAL);
            }
            Check(vkEndCommandBuffer(cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;Check(vkQueueSubmit(device.GetGraphicsQueue(),1,&submit,VK_NULL_HANDLE));Check(vkQueueWaitIdle(device.GetGraphicsQueue()));
        }catch(...){if(commandPool)vkDestroyCommandPool(d,commandPool,nullptr);throw;}
        vkDestroyCommandPool(d,commandPool,nullptr);
    }catch(...){Release();throw;}
}
void FinalTaa::Release(){auto d=m_Device.GetHandle();if(m_Pipeline)vkDestroyPipeline(d,m_Pipeline,nullptr);if(m_Layout)vkDestroyPipelineLayout(d,m_Layout,nullptr);if(m_Pool)vkDestroyDescriptorPool(d,m_Pool,nullptr);if(m_SetLayout)vkDestroyDescriptorSetLayout(d,m_SetLayout,nullptr);}
FinalTaa::~FinalTaa(){Release();}
glm::vec2 FinalTaa::Jitter() const {return m_Enabled && m_Jitter?TaaJitter(m_Frame):glm::vec2(0);}
void FinalTaa::Update(const UniformBufferObject& ubo,bool active){
    const auto camera=glm::vec3(glm::inverse(ubo.view)[3]);
    if(m_Valid && (glm::distance(camera,m_PreviousCamera)>1.f || ubo.shadowSettings!=m_PreviousSettings || ubo.lightingSettings!=m_PreviousLighting || ubo.rayShadowSettings!=m_PreviousRayShadows ||
       std::abs(ubo.proj[0][0]-m_PreviousProjection[0][0])>1e-4f || std::abs(ubo.proj[1][1]-m_PreviousProjection[1][1])>1e-4f))Reset();
    m_PreparedReset=m_Reset;m_PreparedActive=active && m_Enabled;m_PreparedProjection=ubo.proj;
    m_State.settings=glm::ivec4(m_Extent.width,m_Extent.height,m_PreparedActive && m_Valid && m_PreparedReset==m_SubmittedReset?1:0,m_RayScene?1:0);
    m_State.jitter=glm::vec4(m_PreparedActive?Jitter():glm::vec2(0),m_PreviousJitter);
    m_Uniform->UploadData(&m_State,sizeof(m_State));m_PreparedCamera=camera;m_PreparedSettings=ubo.shadowSettings;m_PreparedLighting=ubo.lightingSettings;m_PreparedRayShadows=ubo.rayShadowSettings;
}
void FinalTaa::MarkSubmitted(){m_LastState=m_State;m_SubmittedReset=m_PreparedReset;m_Valid=m_PreparedActive;m_PreviousProjection=m_PreparedProjection;m_PreviousCamera=m_PreparedCamera;m_PreviousSettings=m_PreparedSettings;m_PreviousLighting=m_PreparedLighting;m_PreviousRayShadows=m_PreparedRayShadows;m_LastFrame=++m_Submissions;m_LastJitter=glm::vec2(m_State.jitter);m_PreviousJitter=m_LastJitter;if(m_PreparedActive)++m_Frame;m_Pending=bool(m_Readback);}
void FinalTaa::Record(VkCommandBuffer cmd,VkImage swap) const {
    Transition(cmd,swap,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);Transition(cmd,m_Input->GetHandle(),VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy copy{};copy.srcSubresource=copy.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.extent={m_Extent.width,m_Extent.height,1};
    vkCmdCopyImage(cmd,swap,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,m_Input->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    Transition(cmd,m_Input->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for(auto* image:{m_Output.get(),m_Geometry.get(),m_Raw.get(),m_Status.get()})Transition(cmd,image->GetHandle(),VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_GENERAL);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_Pipeline);vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_Layout,0,1,&m_Set,0,nullptr);vkCmdDispatch(cmd,(m_Extent.width+7)/8,(m_Extent.height+7)/8,1);
    for(auto pair:{std::pair<Image*,Image*>(m_Output.get(),m_History.get()),{m_Geometry.get(),m_PreviousGeometry.get()}}){
        Transition(cmd,pair.first->GetHandle(),VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);Transition(cmd,pair.second->GetHandle(),VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyImage(cmd,pair.first->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,pair.second->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
        Transition(cmd,pair.first->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);Transition(cmd,pair.second->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);
    }
    Transition(cmd,m_Output->GetHandle(),VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);Transition(cmd,swap,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit blit{};blit.srcSubresource=blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};blit.srcOffsets[1]=blit.dstOffsets[1]={int(m_Extent.width),int(m_Extent.height),1};
    vkCmdBlitImage(cmd,m_Output->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,swap,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_NEAREST);
    Transition(cmd,m_Output->GetHandle(),VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);Transition(cmd,swap,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    if(m_Readback){
        const VkImage sources[]={m_Raw->GetHandle(),m_Output->GetHandle(),m_Status->GetHandle(),m_Geometry->GetHandle(),m_Motion};
        for(int i=0;i<5;++i){const auto layout=i==4?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_GENERAL;
            Transition(cmd,sources[i],layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);VkBufferImageCopy transfer{};transfer.bufferOffset=VkDeviceSize(i)*m_Extent.width*m_Extent.height*16;transfer.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};transfer.imageExtent=copy.extent;
            vkCmdCopyImageToBuffer(cmd,sources[i],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,m_Readback->GetHandle(),1,&transfer);Transition(cmd,sources[i],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,layout);
        }
        VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&b,0,nullptr,0,nullptr);
    }
}
void FinalTaa::ReadCompleted(){
    if(!m_Pending)return;m_Pending=false;const size_t count=size_t(m_Extent.width)*m_Extent.height;std::vector<glm::vec4> data(count*5);m_Readback->DownloadData(data.data(),m_Readback->GetSize());
    size_t reused=0,reactive=0;
    for(size_t i=0;i<count;++i){const auto raw=data[i],result=data[count+i],status=data[count*2+i];
        for(int j=0;j<5;++j)for(int k=0;k<4;++k)if(!std::isfinite(data[count*j+i][k]))throw std::runtime_error("Nonfinite TAA output");
        if(status.x==4)++reused;else if(glm::vec3(raw)!=glm::vec3(result))throw std::runtime_error("Rejected TAA history must copy current exactly");
        if(status.x==5)++reactive;
        if(status.y<0 || status.y>.876f || status.z<1 || status.z>8)throw std::runtime_error("TAA confidence outside bounds");
    }
    const std::string base=m_Dump+".frame"+std::to_string(m_LastFrame);const char* suffixes[]={"raw","result","status","geometry","motion"};
    for(int j=0;j<5;++j){std::ofstream f(base+"."+suffixes[j]+".f32",std::ios::binary);f.write(reinterpret_cast<const char*>(data.data()+count*j),std::streamsize(count*16));if(!f)throw std::runtime_error("Cannot write TAA capture");}
    std::ofstream meta(base+".json");meta.precision(10);meta<<"{\"width\":"<<m_Extent.width<<",\"height\":"<<m_Extent.height<<",\"history_valid\":"<<m_LastState.settings.z<<",\"reactive_materials\":"<<m_LastState.settings.w<<",\"jitter\":["<<m_LastJitter.x<<','<<m_LastJitter.y<<"],\"previous_jitter\":["<<m_LastState.jitter.z<<','<<m_LastState.jitter.w<<"]}";
    std::cout<<"[TAA Verify] frame="<<m_LastFrame<<" reused="<<reused<<" reactive="<<reactive<<" finite=OK reset_copy=OK"<<std::endl;
}
