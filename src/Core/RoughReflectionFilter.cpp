#include "RoughReflectionFilter.h"
#include "ShaderUtils.h"
#include "ReflectionMotion.h"
#include "ReflectionHistorySampling.h"
#include "ReflectionVariance.h"
#include <array>
#include <stdexcept>
#include <cmath>
#include <iostream>
#include <vector>
#include <algorithm>
#include <fstream>
namespace {
void Check(VkResult r){if(r!=VK_SUCCESS)throw std::runtime_error("Cannot create rough reflection filter: "+std::to_string(r));}
struct Camera { glm::mat4 inverseProjection,inverseView;glm::ivec4 size,sequence;glm::mat4 previousViewProjection;glm::ivec4 temporal;glm::vec4 displayRegion,hitMotion,previousCamera;glm::ivec4 sampling;glm::vec4 reconstruction; };
static_assert(sizeof(Camera)==320,"Reflection camera std140 mismatch");
VkPipeline Pipeline(VkDevice d,VkPipelineLayout layout,const char* path){
    auto bytes=ReadFile(path);
    VkShaderModuleCreateInfo module{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    module.codeSize=bytes.size();module.pCode=reinterpret_cast<const uint32_t*>(bytes.data());
    VkShaderModule shader;Check(vkCreateShaderModule(d,&module,nullptr,&shader));
    VkComputePipelineCreateInfo create{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    create.layout=layout;create.stage.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    create.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;create.stage.module=shader;create.stage.pName="main";
    VkPipeline result;auto status=vkCreateComputePipelines(d,VK_NULL_HANDLE,1,&create,nullptr,&result);
    vkDestroyShaderModule(d,shader,nullptr);Check(status);return result;
}
}
RoughReflectionFilter::RoughReflectionFilter(const PhysicalDevice& physical,const LogicalDevice& device,
    VkExtent2D extent,VkDescriptorSetLayout cameraLayout,VkDescriptorSetLayout rayLayout,
    VkImageView normal,VkImageView depth,VkSampler sampler,bool verify):m_Device(device),m_Extent(extent){
    auto d=device.GetHandle();
    VkFormatProperties props;vkGetPhysicalDeviceFormatProperties(physical.GetHandle(),VK_FORMAT_R32G32B32A32_SFLOAT,&props);
    const auto needed=VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if((props.optimalTilingFeatures&needed)!=needed)throw std::runtime_error("Rough reflection filtering requires sampled/storage/transfer RGBA32F");
    try {
        const auto image=[&]{return std::make_unique<Image>(physical,device,extent.width,extent.height,VK_FORMAT_R32G32B32A32_SFLOAT,VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,VK_IMAGE_ASPECT_COLOR_BIT);};
        m_Moments=image();m_PreviousMoments=image();m_Sampling=image();m_Raw=image();m_Ping=image();m_Filtered=image();m_HitGuide=image();m_Accumulated=image();m_HistoryImage=image();m_Geometry=image();m_PreviousGeometry=image();m_PreviousHitGuide=image();m_Status=image();m_SpatialOnly=image();m_Presentation=image();m_HitPosition=image();m_PreviousHitPosition=image();
        m_ExpectedHitPosition=image();
        if(verify)m_Readback=std::make_unique<Buffer>(physical,device,VkDeviceSize(extent.width)*extent.height*192,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        m_Camera=std::make_unique<Buffer>(physical,device,sizeof(Camera),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        VkDescriptorSetLayoutBinding bindings[21]{};
        for(int i=0;i<21;++i){bindings[i].binding=i;bindings[i].descriptorCount=1;bindings[i].stageFlags=VK_SHADER_STAGE_COMPUTE_BIT;
            bindings[i].descriptorType=(i<3 || i==6 || i==9 || i==11 || i==12 || i==13 || i==19 || i==20)?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:i==5?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;}
        VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};set.bindingCount=21;set.pBindings=bindings;
        Check(vkCreateDescriptorSetLayout(d,&set,nullptr,&m_SetLayout));
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,10},{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,10},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1}};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.maxSets=1;pool.poolSizeCount=3;pool.pPoolSizes=sizes;
        Check(vkCreateDescriptorPool(d,&pool,nullptr,&m_Pool));
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};alloc.descriptorPool=m_Pool;alloc.descriptorSetCount=1;alloc.pSetLayouts=&m_SetLayout;
        Check(vkAllocateDescriptorSets(d,&alloc,&m_Set));
        VkDescriptorImageInfo images[]={{VK_NULL_HANDLE,m_Raw->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Ping->GetView(),VK_IMAGE_LAYOUT_GENERAL},{VK_NULL_HANDLE,m_Filtered->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,normal,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},{sampler,depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
            {},{VK_NULL_HANDLE,m_HitGuide->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_HitGuide->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_Accumulated->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_SpatialOnly->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_Status->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Presentation->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_HitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Sampling->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_HistoryImage->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousGeometry->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousHitGuide->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousHitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousMoments->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Moments->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_ExpectedHitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL}};
        VkDescriptorBufferInfo buffer{m_Camera->GetHandle(),0,sizeof(Camera)};
        VkWriteDescriptorSet writes[21]{};
        for(int i=0;i<21;++i){writes[i].sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;writes[i].dstSet=m_Set;writes[i].dstBinding=i;
            writes[i].descriptorCount=1;writes[i].descriptorType=bindings[i].descriptorType;
            if(i!=5)writes[i].pImageInfo=&images[i];else writes[i].pBufferInfo=&buffer;}
        vkUpdateDescriptorSets(d,21,writes,0,nullptr);
        VkDescriptorSetLayout layouts[]={cameraLayout,rayLayout,m_SetLayout};
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layout.setLayoutCount=3;layout.pSetLayouts=layouts;
        Check(vkCreatePipelineLayout(d,&layout,nullptr,&m_TraceLayout));
        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,4};
        layout.setLayoutCount=1;layout.pSetLayouts=&m_SetLayout;layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&push;
        Check(vkCreatePipelineLayout(d,&layout,nullptr,&m_FilterLayout));
        m_Trace=Pipeline(d,m_TraceLayout,"build/shaders/rough_trace.comp.spv");
        m_Filter=Pipeline(d,m_FilterLayout,"build/shaders/rough_filter.comp.spv");
        VkDescriptorSetLayoutBinding temporalBindings[]={
            {0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {2,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {3,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {4,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {5,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {6,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {7,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {8,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {9,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {10,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {11,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr},
            {12,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr}};
        set.bindingCount=13;set.pBindings=temporalBindings;
        Check(vkCreateDescriptorSetLayout(d,&set,nullptr,&m_TemporalSetLayout));
        VkDescriptorPoolSize temporalSizes[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,9},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,3},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1}};
        pool.pPoolSizes=temporalSizes;
        Check(vkCreateDescriptorPool(d,&pool,nullptr,&m_TemporalPool));
        alloc.descriptorPool=m_TemporalPool;alloc.pSetLayouts=&m_TemporalSetLayout;
        Check(vkAllocateDescriptorSets(d,&alloc,&m_TemporalSet));
        VkDescriptorImageInfo temporalImages[]={
            {sampler,m_Raw->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_HistoryImage->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Accumulated->GetView(),VK_IMAGE_LAYOUT_GENERAL},{},
            {sampler,depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
            {sampler,m_HitGuide->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousHitGuide->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousGeometry->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Geometry->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {VK_NULL_HANDLE,m_Status->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_HitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_PreviousHitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL},
            {sampler,m_ExpectedHitPosition->GetView(),VK_IMAGE_LAYOUT_GENERAL}};
        VkWriteDescriptorSet temporalWrites[13]{};
        for(int i=0;i<13;++i){
            auto& w=temporalWrites[i];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet=m_TemporalSet;w.dstBinding=i;w.descriptorCount=1;w.descriptorType=temporalBindings[i].descriptorType;
            if(i!=3)w.pImageInfo=&temporalImages[i];else w.pBufferInfo=&buffer;
        }
        vkUpdateDescriptorSets(d,13,temporalWrites,0,nullptr);
        layout.pSetLayouts=&m_TemporalSetLayout;layout.pushConstantRangeCount=0;layout.pPushConstantRanges=nullptr;
        Check(vkCreatePipelineLayout(d,&layout,nullptr,&m_TemporalLayout));
        m_Temporal=Pipeline(d,m_TemporalLayout,"build/shaders/rough_temporal.comp.spv");
        InitializeHistory(physical);
    }catch(...){Release();throw;}
}
RoughReflectionFilter::~RoughReflectionFilter(){Release();}
void RoughReflectionFilter::Release(){
    auto d=m_Device.GetHandle();
    if(m_Temporal)vkDestroyPipeline(d,m_Temporal,nullptr);
    if(m_TemporalLayout)vkDestroyPipelineLayout(d,m_TemporalLayout,nullptr);
    if(m_TemporalPool)vkDestroyDescriptorPool(d,m_TemporalPool,nullptr);
    if(m_TemporalSetLayout)vkDestroyDescriptorSetLayout(d,m_TemporalSetLayout,nullptr);
    if(m_Trace)vkDestroyPipeline(d,m_Trace,nullptr);if(m_Filter)vkDestroyPipeline(d,m_Filter,nullptr);
    if(m_TraceLayout)vkDestroyPipelineLayout(d,m_TraceLayout,nullptr);if(m_FilterLayout)vkDestroyPipelineLayout(d,m_FilterLayout,nullptr);
    if(m_Pool)vkDestroyDescriptorPool(d,m_Pool,nullptr);if(m_SetLayout)vkDestroyDescriptorSetLayout(d,m_SetLayout,nullptr);
}
void RoughReflectionFilter::Update(const UniformBufferObject& ubo,glm::vec4 pose,glm::ivec4 renderState){
    m_PreparedAdaptive=m_Adaptive;m_PreparedAdaptiveTemporal=m_AdaptiveTemporal;
    m_PreparedSamples=m_Samples;m_PreparedFurnace=m_Furnace;m_PreparedHitGuidance=m_HitGuidance;
    m_PreparedTimingTag=m_TimingTag;
    m_PreparedBoundaryFilter=m_BoundaryFilter;
    m_PreparedVariance={m_VarianceEnabled?1.f:0.f,m_VarianceStrength,m_VarianceFloor,m_VarianceNoiseAware?1.f:0.f};
    m_LastCamera=ubo;
    m_PreparedReprojection=m_Reprojection;
    m_PreparedHistoryBilinear=m_HistoryBilinear;
    m_PreparedSupport=SupportEnabled();m_PreparedSupportPolicy=m_HistorySupport;
    m_PreparedFixedPhase=m_FixedPhase;m_PreparedDumpPath=m_DumpPath;
    if(m_Adaptive && m_Samples>4)throw std::runtime_error("Adaptive sampling budget must be 1..4");
    m_PreparedTranslation=m_Translation;
    m_PreparedHitMotion=glm::vec4(m_Translation-m_PreviousTranslation,m_HitReprojection && m_Reprojection?(m_SkinnedHitMotion?2.f:1.f):0.f);
    m_PreparedDisplay=m_Display;
    m_PreparedDisplayRegion=m_DisplayRegion.z>0?m_DisplayRegion:glm::vec4(0,0,m_Extent.width,m_Extent.height);
    ReflectionHistoryState::Snapshot snapshot{};
    size_t index=0;
    const auto append=[&](glm::vec4 v){for(int i=0;i<4;++i)snapshot[index++]=v[i];};
    for(auto matrix:{ubo.model,m_Reprojection?glm::mat4(1):ubo.view,ubo.proj,ubo.lightViewProj})
        for(int column=0;column<4;++column)append(matrix[column]);
    append(glm::vec4(ubo.shadowSettings));append(ubo.pointLight.position);append(ubo.pointLight.color);
    append(m_Reprojection?glm::vec4(0):ubo.cameraPosition);append(ubo.lightingSettings);
    append(ubo.rayShadowSettings);
    if(m_Reprojection)pose.y=0;
    append(pose);
    append(glm::vec4(float(m_Samples),m_Furnace?1.f:0.f,m_HitGuidance?1.f:0.f,m_History.Enabled()?1.f:0.f));
    renderState.w=(m_Reprojection?1:0)+(m_HitReprojection?2:0)+(m_HistoryBilinear?4:0)+(m_PreparedSupport?8:0)+(m_FixedPhase?16:0)+(m_Adaptive?32:0)+(m_Adaptive && m_AdaptiveTemporal?64:0)+(m_VarianceEnabled?128:0);
    append(glm::vec4(renderState));
    if(index!=snapshot.size())throw std::runtime_error("Reflection history signature size mismatch");
    const auto frame=m_History.Prepare(snapshot);
    m_PreparedSamplingPhase=m_FixedPhase?0:frame.phase;
    Camera camera{glm::inverse(ubo.proj),glm::inverse(ubo.view),
        glm::ivec4(m_Extent.width,m_Extent.height,m_HitGuidance?1:0,m_Furnace?-m_Samples:m_Samples),
        glm::ivec4(m_PreparedSamplingPhase,frame.enabled?1:0,frame.previous,frame.reset?1:0),
        m_PreviousViewProjection,glm::ivec4(m_Reprojection?1:0,m_Display,m_HistoryBilinear?1:0,m_PreparedSupport?1:0),m_PreparedDisplayRegion,m_PreparedHitMotion,m_PreviousCamera,glm::ivec4(m_Adaptive?1:0,m_AdaptiveTemporal?1:0,m_BoundaryFilter?1:0,0),m_PreparedVariance};
    m_Camera->UploadData(&camera,sizeof(camera));
}
void RoughReflectionFilter::Record(VkCommandBuffer cmd,VkDescriptorSet camera,VkDescriptorSet rays,VkQueryPool pool) const{
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,pool,22);
    std::array<VkImageMemoryBarrier,13> images{};
    const VkImage handles[]={m_Raw->GetHandle(),m_Ping->GetHandle(),m_Filtered->GetHandle(),m_HitGuide->GetHandle(),m_Accumulated->GetHandle(),m_Geometry->GetHandle(),m_Status->GetHandle(),m_SpatialOnly->GetHandle(),m_Presentation->GetHandle(),m_HitPosition->GetHandle(),m_Sampling->GetHandle(),m_Moments->GetHandle(),m_ExpectedHitPosition->GetHandle()};
    for(int i=0;i<13;++i){
        auto& b=images[i];b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        b.srcAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_TRANSFER_READ_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        b.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;b.newLayout=VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=handles[i];b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    }
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,13,images.data());
    VkDescriptorSet sets[]={camera,rays,m_Set};
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_Trace);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_TraceLayout,0,3,sets,0,nullptr);
    vkCmdDispatch(cmd,(m_Extent.width+7)/8,(m_Extent.height+7)/8,1);
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT|VK_ACCESS_SHADER_READ_BIT;
    barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
    const auto sync=[&](VkPipelineStageFlags dst){vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,dst,0,1,&barrier,0,nullptr,0,nullptr);};
    sync(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,23);
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,pool,26);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_Temporal);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_TemporalLayout,0,1,&m_TemporalSet,0,nullptr);
    vkCmdDispatch(cmd,(m_Extent.width+7)/8,(m_Extent.height+7)/8,1);
    VkImageMemoryBarrier copies[10]{};
    // Command buffers are cached. ConfigureVariance/Adaptive changes re-record
    // this copy policy from live controls, not the last prepared frame.
    const int historyImageCount=(m_Adaptive && m_AdaptiveTemporal) || m_VarianceEnabled?10:8;
    const VkImage historyImages[]={m_Accumulated->GetHandle(),m_HistoryImage->GetHandle(),
        m_Geometry->GetHandle(),m_PreviousGeometry->GetHandle(),m_HitGuide->GetHandle(),m_PreviousHitGuide->GetHandle(),m_HitPosition->GetHandle(),m_PreviousHitPosition->GetHandle(),m_Moments->GetHandle(),m_PreviousMoments->GetHandle()};
    for(int i=0;i<historyImageCount;++i){
        auto& b=copies[i];b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        b.srcAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT;
        b.dstAccessMask=i%2==0?VK_ACCESS_TRANSFER_READ_BIT:VK_ACCESS_TRANSFER_WRITE_BIT;
        b.oldLayout=VK_IMAGE_LAYOUT_GENERAL;
        b.newLayout=i%2==0?VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=historyImages[i];b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    }
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,historyImageCount,copies);
    VkImageCopy copy{};copy.srcSubresource=copy.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.extent={m_Extent.width,m_Extent.height,1};
    for(int i=0;i<historyImageCount;i+=2)vkCmdCopyImage(cmd,historyImages[i],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,historyImages[i+1],VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    for(int i=0;i<historyImageCount;++i){
        auto& b=copies[i];std::swap(b.oldLayout,b.newLayout);b.srcAccessMask=b.dstAccessMask;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    }
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,historyImageCount,copies);
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,27);
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,pool,24);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_Filter);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,m_FilterLayout,0,1,&m_Set,0,nullptr);
    for(int step:{-1,-2,-4,1,2,4}){
        vkCmdPushConstants(cmd,m_FilterLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,4,&step);
        vkCmdDispatch(cmd,(m_Extent.width+7)/8,(m_Extent.height+7)/8,1);
        sync(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    }
    sync(VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,25);
    if(m_Readback){
        const VkImage outputs[]={m_Raw->GetHandle(),m_Filtered->GetHandle(),m_HitGuide->GetHandle(),m_Accumulated->GetHandle(),m_Geometry->GetHandle(),m_Status->GetHandle(),m_SpatialOnly->GetHandle(),m_Presentation->GetHandle(),m_HitPosition->GetHandle(),m_Sampling->GetHandle(),m_Moments->GetHandle(),m_ExpectedHitPosition->GetHandle()};
        for(int i=0;i<12;++i){
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
            b.oldLayout=VK_IMAGE_LAYOUT_GENERAL;b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            b.image=outputs[i];b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
            VkBufferImageCopy copy{};copy.bufferOffset=VkDeviceSize(i)*m_Extent.width*m_Extent.height*16;
            copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={m_Extent.width,m_Extent.height,1};
            vkCmdCopyImageToBuffer(cmd,outputs[i],VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,m_Readback->GetHandle(),1,&copy);
            b.srcAccessMask=VK_ACCESS_TRANSFER_READ_BIT;b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            b.oldLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;b.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);
        }
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};host.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;host.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,nullptr,0,nullptr);
    }
}

void RoughReflectionFilter::ReadCompleted(){
    if(!m_Pending)return;m_Pending=false;
    const size_t count=size_t(m_Extent.width)*m_Extent.height;
    std::vector<glm::vec4> data(count*12);
    m_Readback->DownloadData(data.data(),m_Readback->GetSize());
    const auto previousSurface=[&](size_t i){
        return m_LastHitMotion.w>1.5f?glm::vec3(data[count*11+i]):glm::vec3(data[count*8+i])-glm::vec3(m_LastHitMotion);
    };
    const auto nearDynamicHit=[&](size_t i){
        for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
            const int qx=std::clamp(int(i%m_Extent.width)+x*4,0,int(m_Extent.width)-1);
            const int qy=std::clamp(int(i/m_Extent.width)+y*4,0,int(m_Extent.height)-1);
            if(data[count*8+size_t(qy)*m_Extent.width+qx].w>=2)return true;
        }
        return false;
    };
    const auto reconstructionVariance=[&](size_t i){
        const auto m=data[count*10+i];
        float sum=0,second=0,samples=0,localVariance=0,localCount=0;
        if(m.z<4 || m_LastVariance.w>.5f){
            for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
                const int qx=std::clamp(int(i%m_Extent.width)+x,0,int(m_Extent.width)-1);
                const int qy=std::clamp(int(i/m_Extent.width)+y,0,int(m_Extent.height)-1);
                const size_t q=size_t(qy)*m_Extent.width+qx;
                if(std::abs(std::abs(data[q].a)-std::abs(data[i].a))>.001f || data[count*8+q].w!=data[count*8+i].w)continue;
                if(data[count*2+i].w>0 && glm::dot(glm::vec3(data[count*2+q]),glm::vec3(data[count*2+i]))<.8f)continue;
                const auto neighborMoments=data[count*10+q];
                if(m.z>=4 && m_LastVariance.w>.5f && neighborMoments.z>=4){
                    localVariance+=std::max(0.f,neighborMoments.y-neighborMoments.x*neighborMoments.x)/std::min(neighborMoments.z,8.f);localCount+=1;
                }
                const float l=glm::dot(glm::max(glm::vec3(data[q]),glm::vec3(0)),glm::vec3(.2126f,.7152f,.0722f));
                sum+=l;second+=l*l;samples+=1;
            }
        }
        const float mean=sum/std::max(samples,1.f);
        if(m.z>=4 && m_LastVariance.w>.5f)
            return std::max(ReflectionResidualVariance(m.x,m.y,m.z,0,m_LastVariance.z),localVariance/std::max(localCount,1.f));
        return ReflectionResidualVariance(m.x,m.y,m.z,std::max(0.f,second/std::max(samples,1.f)-mean*mean),m_LastVariance.z);
    };
    size_t geometry=0,sky=0;
    size_t sharp=0,rough=0,invalid=0,pairs=0;float sharpError=0;
    double rawVariation=0,filteredVariation=0;
    for(size_t i=0;i<count;++i){
        const auto raw=data[i],filtered=data[count+i];
        for(int k=0;k<4;++k)if(!std::isfinite(raw[k]) || !std::isfinite(filtered[k]))
            throw std::runtime_error("Nonfinite reflection output");
        const auto guide=data[count*2+i];
        for(int k=0;k<4;++k)if(!std::isfinite(guide[k]))throw std::runtime_error("Nonfinite reflection hit guide");
        if(raw.a==0){
            if(glm::length(guide)!=0)throw std::runtime_error("Hit guide outside receiver");
        }else if(guide.w>0){
            ++geometry;
            if(std::abs(glm::length(glm::vec3(guide))-1.f)>.002f)throw std::runtime_error("Nonunit reflected hit normal");
        }else{
            ++sky;
            if(guide.w!=-1 || glm::length(glm::vec3(guide))!=0)throw std::runtime_error("Invalid reflection environment guide");
        }
        if(raw.a!=filtered.a)throw std::runtime_error("Reflection receiver tag changed");
        if(raw.a==0){
            ++invalid;
            if(glm::length(glm::vec3(filtered))!=0)throw std::runtime_error("Reflection leaked outside receiver");
        }else if(std::abs(raw.a)<.1f){
            ++sharp;for(int k=0;k<3;++k)sharpError=std::max(sharpError,std::abs(raw[k]-filtered[k]));
        }else {
            ++rough;
            if(i%m_Extent.width+1<m_Extent.width && std::abs(std::abs(data[i+1].a)-std::abs(raw.a))<.001f){
                rawVariation+=glm::length(glm::vec3(raw-data[i+1]));
                filteredVariation+=glm::length(glm::vec3(filtered-data[count+i+1]));++pairs;
            }
        }
    }
    size_t momentReused=0,momentReset=0,varianceMature=0,varianceBootstrap=0;
    const glm::vec3 momentCamera=glm::inverse(m_LastCamera.view)[3];
    for(size_t i=0;i<count;++i){
        const auto raw=data[i],moments=data[count*10+i];
        for(int k=0;k<4;++k)if(!std::isfinite(moments[k]))throw std::runtime_error("Nonfinite reflection moments");
        if(!(((m_LastAdaptive && m_LastAdaptiveTemporal) || m_LastVariance.x>.5f) && std::abs(raw.a)>.1f)){
            if(moments!=glm::vec4(0))throw std::runtime_error("Moments outside temporal sampling experiment");
            continue;
        }
        if(moments.z<1 || moments.z>32 || moments.w<0 || moments.w>count || moments.w!=std::floor(moments.w))
            throw std::runtime_error("Invalid reflection moment age/index");
        if(m_LastVariance.x>.5f){if(moments.z>=4)++varianceMature;else ++varianceBootstrap;}
        const float luminance=glm::dot(glm::max(glm::vec3(raw),glm::vec3(0)),glm::vec3(.2126f,.7152f,.0722f));
        glm::vec2 expected(luminance,luminance*luminance);float age=1;
        if(moments.w>0){
            if(m_LastTemporal.reset || !m_LastTemporal.enabled || m_PreviousMomentData.size()!=count)
                throw std::runtime_error("Moment history reused across reset");
            const size_t j=size_t(moments.w)-1;
            const auto old=m_PreviousMomentData[j];
            if(old.z<=0)throw std::runtime_error("Moment history reused without statistics");
            const auto world=glm::vec3(data[count*4+i]);
            const auto surface=data[count*8+i],hit=data[count*2+i];
            glm::vec2 uv(0);glm::vec3 expectedReceiver=world;
            const bool rigid=m_LastHitMotion.w>.5f && surface.w>=2;
            bool projected;
            if(rigid)projected=ProjectReflectionHistory(previousSurface(i),glm::vec3(0),glm::vec3(m_LastPreviousCamera),m_LastPreviousViewProjection,uv,expectedReceiver);
            else{
                const auto clip=m_LastPreviousViewProjection*glm::vec4(world,1);
                uv=glm::vec2(clip)/clip.w*.5f+.5f;
                projected=clip.w>0 && clip.z>=0 && clip.z<=clip.w && glm::all(glm::greaterThanEqual(uv,glm::vec2(0))) && glm::all(glm::lessThan(uv,glm::vec2(1)));
            }
            const glm::vec2 location=uv*glm::vec2(m_Extent.width,m_Extent.height);
            const glm::ivec2 actual(int(j%m_Extent.width),int(j/m_Extent.width)),nearest(location);
            if(!projected || ((actual.x!=nearest.x || actual.y!=nearest.y) &&
               (std::abs(location.x-std::round(location.x))>.002f && std::abs(location.y-std::round(location.y))>.002f ||
                std::abs(actual.x-nearest.x)>1 || std::abs(actual.y-nearest.y)>1)))
                throw std::runtime_error("Moment history projection mismatch");
            const auto oldGeometry=m_PreviousGeometryData[j],oldHit=m_PreviousGuideData[j],oldSurface=m_PreviousHitData[j];
            const float distance=glm::length(world-momentCamera);
            if(oldGeometry.w<=0 || glm::distance(expectedReceiver,glm::vec3(oldGeometry))>.02f+.002f*distance+2e-6f ||
               std::abs(std::abs(m_PreviousMean[j].a)-std::abs(raw.a))>=.001f || oldSurface.w!=surface.w)
                throw std::runtime_error("Moment history receiver/material mismatch");
            bool sameHit;
            if(rigid)sameHit=glm::dot(glm::vec3(hit),glm::vec3(oldHit))>.95f-2e-6f &&
                glm::distance(previousSurface(i),glm::vec3(oldSurface))<.03f+.005f*distance+2e-6f;
            else sameHit=(hit.w<0 && oldHit.w<0) || (hit.w>0 && oldHit.w>0 &&
                glm::dot(glm::vec3(hit),glm::vec3(oldHit))>.95f-2e-6f && std::abs(hit.w-oldHit.w)<.03f*std::max(1.f,hit.w)+2e-6f);
            if(!sameHit)throw std::runtime_error("Moment history reflected-hit mismatch");
            age=std::min(old.z+1,32.f);expected=glm::mix(glm::vec2(old),expected,1.f/age);++momentReused;
        }else ++momentReset;
        if(moments.z!=age)throw std::runtime_error("Moment history age mismatch");
        for(int k=0;k<2;++k)if(std::abs(moments[k]-expected[k])>2e-5f*std::max(1.f,std::abs(expected[k])))
            throw std::runtime_error("Reflection moment recurrence mismatch");
    }
    std::cout<<"[Reflection Moments Verify] reused="<<momentReused<<" reset="<<momentReset<<" recurrence=OK geometry=OK"<<std::endl;
    std::cout<<"[Reflection Variance Verify] enabled="<<(m_LastVariance.x>.5f)<<" mature="<<varianceMature<<" bootstrap="<<varianceBootstrap<<std::endl;
    size_t allocated=0,eligibleCount=0;int maximum=0;
    for(uint32_t y=0;y<m_Extent.height;y+=8)for(uint32_t x=0;x<m_Extent.width;x+=8){
        int tileSamples=0,tilePixels=0;
        for(uint32_t dy=0;dy<8 && y+dy<m_Extent.height;++dy)for(uint32_t dx=0;dx<8 && x+dx<m_Extent.width;++dx){
            size_t i=size_t(y+dy)*m_Extent.width+x+dx;auto budget=data[count*9+i];
            bool eligible=std::abs(data[i].a)>.1f;
            if(!std::isfinite(budget.x) || !std::isfinite(budget.y) || !std::isfinite(budget.z) || !std::isfinite(budget.w) ||
               budget.y<0 || budget.y>16 || budget.y!=std::floor(budget.y) ||
               budget.z!=(eligible?1.f:0.f) || budget.w!=m_LastSamples ||
               budget.x!=std::floor(budget.x) || budget.x<(eligible?1:0) || budget.x>256 || (!eligible && budget.x!=0))
                throw std::runtime_error("Invalid adaptive sampling budget");
            if(!m_LastAdaptive && eligible && budget.x!=m_LastSamples)throw std::runtime_error("Fixed sampling changed");
            tileSamples+=int(budget.x);tilePixels+=eligible;maximum=std::max(maximum,int(budget.x));
        }
        if(tileSamples!=tilePixels*m_LastSamples)throw std::runtime_error("Adaptive tile budget not conserved");
        allocated+=tileSamples;eligibleCount+=tilePixels;
    }
    std::cout<<"[Reflection Sampling Verify] adaptive="<<m_LastAdaptive<<" eligible="<<eligibleCount<<" samples="<<allocated<<" maximum="<<maximum<<" budget=OK"<<std::endl;
    float temporalError=0;size_t reused=0,rejected=0,hitRejected=0,boundary=0,hitAttempts=0,hitReused=0,validTaps=0,partialSupport=0,thresholdBoundaries=0,boundaryFallbacks=0;
    if(m_LastTemporal.previous && m_PreviousMean.size()!=count)
        throw std::runtime_error("Temporal history accepted without a completed predecessor");
    for(size_t i=0;i<count;++i){
        const auto raw=data[i],mean=data[count*3+i];
        glm::vec3 expected(raw);
        if(!m_LastReprojection && m_LastTemporal.enabled && m_LastTemporal.previous && std::abs(raw.a)>.1f &&
           std::abs(std::abs(m_PreviousMean[i].a)-std::abs(raw.a))<.001f)
            expected=glm::mix(glm::vec3(m_PreviousMean[i]),glm::vec3(raw),1.f/float(m_LastTemporal.previous+1));
        int expectedStatus=raw.a==0?0:std::abs(raw.a)<=.1f?1:!m_LastTemporal.enabled?2:3;
        if(!m_LastReprojection && m_LastTemporal.enabled && m_LastTemporal.previous && std::abs(raw.a)>.1f)
            expectedStatus=std::abs(std::abs(m_PreviousMean[i].a)-std::abs(raw.a))<.001f?8:6;
        float samplingMargin=1;
        bool motionAccepted=false;
        bool usedHitPath=false;
        bool projectionBoundary=false;
        const auto surface=data[count*8+i];
        const auto predicted=data[count*11+i];
        for(int k=0;k<4;++k)if(!std::isfinite(predicted[k]))throw std::runtime_error("Nonfinite previous-pose hit guide");
        if(predicted.w!=surface.w)throw std::runtime_error("Previous-pose hit identity mismatch");
        for(int k=0;k<4;++k)if(!std::isfinite(surface[k]))throw std::runtime_error("Nonfinite reflection hit position");
        const auto geometryValue=data[count*4+i];
        for(int k=0;k<4;++k)if(!std::isfinite(geometryValue[k]))throw std::runtime_error("Nonfinite reflection receiver history");
        if(m_LastReprojection && std::abs(raw.a)>.1f){
            bool accepted=false;float age=1;
            const bool bilinear=m_LastHistoryBilinear;
            auto clip=m_LastPreviousViewProjection*glm::vec4(glm::vec3(geometryValue),1);
            auto uv=glm::vec2(clip)/clip.w*.5f+.5f;
            glm::vec3 expectedReceiver(geometryValue);
            bool projected=true;
            usedHitPath=m_LastHitMotion.w>.5f && surface.w>=2 && m_LastTemporal.enabled && m_LastTemporal.previous;
            if(usedHitPath){
                ++hitAttempts;
                projected=ProjectReflectionHistory(previousSurface(i),glm::vec3(0),glm::vec3(m_LastPreviousCamera),m_LastPreviousViewProjection,uv,expectedReceiver);
            }
            if(m_LastTemporal.enabled && m_LastTemporal.previous)expectedStatus=4;
            if(m_LastTemporal.enabled && m_LastTemporal.previous && projected && (usedHitPath || (clip.w>0 && clip.z>=0 && clip.z<=clip.w)) &&
               uv.x>=0 && uv.y>=0 && uv.x<1 && uv.y<1){
                const auto location=uv*glm::vec2(m_Extent.width,m_Extent.height);
                const auto fraction=glm::fract(location);
                // CPU/GPU fused operations may select either texel within .002 pixel of an edge.
                projectionBoundary=std::min({fraction.x,fraction.y,1-fraction.x,1-fraction.y})<.002f;
                if(projectionBoundary)++boundary;
                const int x=int(location.x),y=int(location.y);
                const size_t old=size_t(y)*m_Extent.width+x;
                if(m_PreviousGeometryData.size()!=count || m_PreviousGuideData.size()!=count)
                    throw std::runtime_error("Missing reflection geometry predecessor");
                const auto oldGeometry=m_PreviousGeometryData[old],hit=data[count*2+i],oldHit=m_PreviousGuideData[old];
                const float tolerance=.02f+.002f*glm::length(glm::vec3(geometryValue)-glm::vec3(glm::inverse(m_LastCamera.view)[3]));
                bool sameHit=(hit.w<0 && oldHit.w<0) || (hit.w>0 && oldHit.w>0 &&
                    glm::dot(glm::vec3(hit),glm::vec3(oldHit))>.95f && std::abs(hit.w-oldHit.w)<.03f*std::max(1.f,hit.w));
                if(usedHitPath){
                    if(m_PreviousHitData.size()!=count)throw std::runtime_error("Missing previous reflected hit positions");
                    const auto oldSurface=m_PreviousHitData[old];
                    const float hitTolerance=.03f+.005f*glm::length(glm::vec3(geometryValue)-glm::vec3(glm::inverse(m_LastCamera.view)[3]));
                    sameHit=oldSurface.w==surface.w && glm::dot(glm::vec3(hit),glm::vec3(oldHit))>.95f &&
                        glm::distance(previousSurface(i),glm::vec3(oldSurface))<hitTolerance;
                }
                if(!sameHit)++hitRejected;
                accepted=oldGeometry.w>0 && glm::distance(expectedReceiver,glm::vec3(oldGeometry))<tolerance &&
                    std::abs(std::abs(m_PreviousMean[old].a)-std::abs(raw.a))<.001f && sameHit;
                expectedStatus=oldGeometry.w<=0 || glm::distance(expectedReceiver,glm::vec3(oldGeometry))>=tolerance?5:
                    std::abs(std::abs(m_PreviousMean[old].a)-std::abs(raw.a))>=.001f?6:!sameHit?7:8;
                glm::vec3 historyColor(m_PreviousMean[old]);float historyAge=oldGeometry.w;
                if(usedHitPath && (bilinear || m_LastSupport)){
                    const float hitTolerance=.03f+.005f*glm::length(glm::vec3(geometryValue)-glm::vec3(glm::inverse(m_LastCamera.view)[3]));
                    ReflectionHistoryQuery query{uv,glm::ivec2(m_Extent.width,m_Extent.height),expectedReceiver,
                        previousSurface(i),glm::vec3(hit),std::abs(raw.a),surface.w,tolerance,hitTolerance};
                    const auto gathered=GatherReflectionHistory(query,[&](glm::ivec2 p){
                        const auto j=size_t(p.y)*m_Extent.width+p.x;
                        return ReflectionHistoryTap{m_PreviousMean[j],m_PreviousGeometryData[j],m_PreviousGuideData[j],m_PreviousHitData[j]};
                    },m_LastSupport);
                    samplingMargin=gathered.margin;
                    // Discontinuous validity tests can differ by an ulp across CPU/GPU.
                    // Count these narrow cutoffs separately; quality metrics still use every pixel.
                    if(samplingMargin<2e-6f){projectionBoundary=true;++thresholdBoundaries;}
                    if(bilinear){
                        accepted=gathered.support>1e-6f;expectedStatus=gathered.reason;
                        historyColor=gathered.color;historyAge=gathered.age-1;
                    }else if(accepted)historyAge*=gathered.support;
                    validTaps+=gathered.taps;
                    if(accepted && gathered.support<.999f)++partialSupport;
                }
                if(accepted){
                    glm::vec3 low(raw),high(raw);
                    for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
                        const int qx=std::clamp(int(i%m_Extent.width)+dx,0,int(m_Extent.width)-1);
                        const int qy=std::clamp(int(i/m_Extent.width)+dy,0,int(m_Extent.height)-1);
                        const auto v=data[size_t(qy)*m_Extent.width+qx];
                        if(std::abs(std::abs(v.a)-std::abs(raw.a))<.001f){low=glm::min(low,glm::vec3(v));high=glm::max(high,glm::vec3(v));}
                    }
                    age=std::min(historyAge+1,8.f);
                    expected=glm::mix(glm::clamp(historyColor,low,high),glm::vec3(raw),1.f/age);
                }
            }
            motionAccepted=accepted;
            if(usedHitPath && (geometryValue.w<1 || geometryValue.w>8))throw std::runtime_error("Hit history age outside bounds");
            if(!projectionBoundary && std::abs(geometryValue.w-age)>(usedHitPath && (bilinear || m_LastSupport)?2e-3f:0.f))throw std::runtime_error("Reflection reprojection age/rejection mismatch pixel="+std::to_string(i)+" expected="+std::to_string(age)+" actual="+std::to_string(geometryValue.w)+" reason="+std::to_string(expectedStatus)+" actual_reason="+std::to_string(data[count*5+i].x)+" margin="+std::to_string(samplingMargin));
            if(accepted)++reused;else ++rejected;
        }
        const auto status=data[count*5+i];
        if(usedHitPath && status.x==8)++hitReused;
        if(usedHitPath && (m_LastHistoryBilinear || m_LastSupport) && !projectionBoundary && !motionAccepted && glm::vec3(mean)!=glm::vec3(raw))
            throw std::runtime_error("All-invalid bilinear history must copy current RGB exactly");
        if(!projectionBoundary && status.x!=float(expectedStatus))throw std::runtime_error("Reflection rejection reason mismatch");
        if(status.y!=geometryValue.w || status.z!=float(usedHitPath) || status.w!=raw.w)
            throw std::runtime_error("Reflection diagnostic age/tag mismatch");
        if(!m_LastReprojection && expectedStatus==8 && geometryValue.w!=float(m_LastTemporal.previous+1))
            throw std::runtime_error("Static diagnostic age mismatch");
        const auto presented=data[count*7+i];
        glm::vec4 expectedPresentation=data[count+i];
        if(m_LastDisplay==1){
            const float cap=m_LastReprojection?8.f:64.f;
            expectedPresentation=glm::vec4(status.x==8?glm::mix(glm::vec3(.02f,.12f,.8f),glm::vec3(1,.85f,.05f),
                std::clamp((status.y-1)/(cap-1),0.f,1.f)):glm::vec3(.08f),raw.a);
        }else if(m_LastDisplay==2){
            const glm::vec3 colors[]={{0,0,0},{.08f,.08f,.08f},{.25f,.25f,.25f},{.15f,.35f,1},
                {1,.7f,.05f},{1,.05f,.08f},{.85f,.05f,1},{1,.3f,.02f},{.05f,.8f,.25f}};
            if(status.x<0 || status.x>8 || !std::isfinite(status.x))throw std::runtime_error("Invalid diagnostic reason");
            expectedPresentation=glm::vec4(colors[int(status.x)],raw.a);
        }else if(m_LastDisplay==9){
            const auto m=data[count*10+i];
            const float variation=m_LastVariance.x>.5f && std::abs(raw.a)>.1f?std::clamp(std::sqrt(reconstructionVariance(i))/(m.x+.02f),0.f,1.f):0.f;
            expectedPresentation=glm::vec4(m.z>0?glm::mix(glm::vec3(.02f,.12f,.8f),glm::vec3(1,.85f,.05f),variation):glm::vec3(.08f),raw.a);
        }else if(m_LastDisplay==10){
            const float age=data[count*10+i].z;
            expectedPresentation=glm::vec4(age<=0?glm::vec3(.08f):age<4?glm::vec3(.1f,.3f,1):glm::vec3(.05f,.85f,.3f),raw.a);
        }else if(m_LastDisplay==6){
            expectedPresentation=glm::vec4(raw.a==0 || surface.w==0?glm::vec3(0):surface.w>=2?glm::vec3(1,.45f,.06f):surface.w>0?glm::vec3(.55f):glm::vec3(.05f,.25f,.85f),raw.a);
        }else if(m_LastDisplay==7){
            const float confidence=status.x==8?1.f-1.f/std::max(status.y,1.f):0.f;
            expectedPresentation=glm::vec4(glm::mix(glm::vec3(.08f),glm::vec3(.05f,.85f,.3f),confidence),raw.a);
        }else if(m_LastDisplay==8){
            expectedPresentation=glm::vec4(status.x==5 || status.x==7?glm::vec3(1,.25f,.03f):glm::vec3(.05f),raw.a);
        }else if(m_LastDisplay==5){
            const auto moments=data[count*10+i];
            const float squared=moments.x*moments.x;
            const float variation=std::clamp(std::sqrt(std::max(0.f,moments.y-squared))/(moments.x+.02f),0.f,1.f);
            expectedPresentation=glm::vec4(moments.z>0?glm::mix(glm::vec3(.02f,.12f,.8f),glm::vec3(1,.85f,.05f),variation):glm::vec3(.08f),raw.a);
        }else if(m_LastDisplay==4){
            const float samples=data[count*9+i].x;
            expectedPresentation=glm::vec4(samples==0?glm::vec3(.02f):glm::mix(glm::vec3(.03f,.12f,.8f),glm::vec3(1,.15f,.02f),std::clamp((samples-1)/7,0.f,1.f)),raw.a);
        }else if(m_LastDisplay==3){
            const auto spatial=data[count*6+i];
            if(spatial.a!=raw.a)throw std::runtime_error("Spatial-only receiver tag mismatch");
            for(int k=0;k<4;++k)if(!std::isfinite(spatial[k]))throw std::runtime_error("Nonfinite spatial-only output");
            if(!m_LastTemporal.enabled && glm::length(spatial-data[count+i])>1e-5f)
                throw std::runtime_error("Spatial-only differs from temporal-disabled filter");
            const float x=(float(i%m_Extent.width)+.5f-m_LastDisplayRegion.x)/m_LastDisplayRegion.z;
            expectedPresentation=x<1.f/3?raw:x<2.f/3?spatial:data[count+i];
        }
        for(int k=0;k<4;++k)if(!std::isfinite(presented[k]) || std::abs(presented[k]-expectedPresentation[k])>2e-5f)
            throw std::runtime_error("Reflection diagnostic presentation mismatch");
        if(m_LastBoundaryFilter && m_LastReprojection && m_LastTemporal.enabled && m_LastTemporal.previous && (status.x==5 || status.x==7) && nearDynamicHit(i)){
            ++boundaryFallbacks;
            if(data[count+i]!=data[count*6+i])throw std::runtime_error("Discontinuous history must use the current-frame spatial fallback exactly");
        }
        if(mean.a!=raw.a)throw std::runtime_error("Temporal receiver tag changed");
        for(int k=0;k<3;++k){
            if(!std::isfinite(mean[k]))throw std::runtime_error("Nonfinite reflection history");
            const float error=std::abs(mean[k]-expected[k]);if(!projectionBoundary)temporalError=std::max(temporalError,error);
            if(!projectionBoundary && error>(usedHitPath && (m_LastHistoryBilinear || m_LastSupport)?1e-4f:2e-5f)*std::max(1.f,std::abs(expected[k])))throw std::runtime_error("Temporal mean or reset mismatch at pixel "+std::to_string(i)+" channel "+std::to_string(k)+" expected "+std::to_string(expected[k])+" got "+std::to_string(mean[k])+" age "+std::to_string(geometryValue.w));
        }
    }
    m_PreviousGeometryData.assign(data.begin()+count*4,data.begin()+count*5);
    std::cout<<"[Reflection Boundary Verify] configured="<<m_LastBoundaryFilter<<" active="<<(m_LastBoundaryFilter && m_LastReprojection && m_LastTemporal.enabled && m_LastTemporal.previous>0)<<" fallbacks="<<boundaryFallbacks<<" current_frame_only=OK"<<std::endl;
    m_PreviousGuideData.assign(data.begin()+count*2,data.begin()+count*3);
    m_PreviousMean.assign(data.begin()+count*3,data.begin()+count*4);
    std::cout<<"[Reflection Temporal Verify] enabled="<<m_LastTemporal.enabled<<" previous="<<m_LastTemporal.previous
             <<" phase="<<m_LastTemporal.phase<<" reset="<<m_LastTemporal.reset<<" max_error="<<temporalError
             <<" mode="<<(m_LastReprojection?"motion":"static")<<" reused="<<reused<<" rejected="<<rejected<<" hit_rejected="<<hitRejected<<" boundary="<<boundary
             <<std::endl;
    std::cout<<"[Reflection Display Verify] mode="<<m_LastDisplay<<" pixels="<<count<<" status=OK colors=OK split=OK"<<std::endl;
    std::cout<<"[Reflection Hit Motion Verify] enabled="<<(m_LastHitMotion.w>.5f)<<" attempted="<<hitAttempts<<" reused="<<hitReused<<" sampling="<<(m_LastHistoryBilinear?"bilinear":"nearest")<<" support="<<m_LastSupport<<" valid_taps="<<validTaps<<" partial="<<partialSupport<<" threshold_boundary="<<thresholdBoundaries<<" mode="<<(m_LastHitMotion.w>1.5f?"skinned":"rigid")<<std::endl;
    if(sharpError!=0)throw std::runtime_error("Sharp reflection was filtered");
    if(!m_LastDumpPath.empty()){
        for(int output=0;output<2;++output){
            std::ofstream file(m_LastDumpPath+(output==0?".raw.f32":".filtered.f32"),std::ios::binary);
            file.write(reinterpret_cast<const char*>(data.data()+output*count),std::streamsize(count*sizeof(glm::vec4)));
            if(!file)throw std::runtime_error("Cannot write reflection HDR dump");
        }
        std::ofstream temporalFile(m_LastDumpPath+".temporal.f32",std::ios::binary);
        temporalFile.write(reinterpret_cast<const char*>(data.data()+count*3),std::streamsize(count*sizeof(glm::vec4)));
        if(!temporalFile)throw std::runtime_error("Cannot write reflection temporal dump");
        for(int output:{5,6,7,8,9,10,11}){
            if(output==6 && m_LastDisplay!=3 && !(m_LastBoundaryFilter && m_LastReprojection && m_LastTemporal.enabled && m_LastTemporal.previous))continue;
            const char* suffix=output==5?".status.f32":output==6?".spatial.f32":output==7?".presentation.f32":output==8?".hit.f32":output==9?".sampling.f32":output==10?".moments.f32":".expected-hit.f32";
            std::ofstream file(m_LastDumpPath+suffix,std::ios::binary);
            file.write(reinterpret_cast<const char*>(data.data()+count*output),std::streamsize(count*sizeof(glm::vec4)));
            if(!file)throw std::runtime_error("Cannot write reflection diagnostic dump");
        }
        {
            std::ofstream file(m_LastDumpPath+".previous-hit.f32",std::ios::binary);
            if(m_PreviousHitData.size()==count){
                file.write(reinterpret_cast<const char*>(m_PreviousHitData.data()),std::streamsize(count*sizeof(glm::vec4)));
            }else{
                // Reusing a dump prefix for a first frame must not leave an old guide.
                const std::vector<glm::vec4> empty(count,glm::vec4(0));
                file.write(reinterpret_cast<const char*>(empty.data()),std::streamsize(count*sizeof(glm::vec4)));
            }
            if(!file)throw std::runtime_error("Cannot write previous reflection hit dump");
        }
        std::ofstream meta(m_LastDumpPath+".json");
        meta<<"{\"width\":"<<m_Extent.width<<",\"height\":"<<m_Extent.height
            <<",\"adaptive_score\":\""<<(m_LastAdaptiveTemporal?"temporal":"spatial")<<"\""<<",\"adaptive_sampling\":"<<(m_LastAdaptive?"true":"false")<<",\"samples\":"<<m_LastSamples<<",\"channels\":4,\"type\":\"float32-little-endian\",\"model\":\"GGX-NDF-Smith-correlated-Schlick-single-scatter\"}";
        // Extend the metadata with the matrices used by this completed frame.
        meta.seekp(-1,std::ios::cur);
        meta<<",\"furnace\":"<<(m_LastFurnace?"true":"false")
            <<",\"temporal_enabled\":"<<(m_LastTemporal.enabled?"true":"false")
            <<",\"support_policy\":\""<<(m_LastSupportPolicy<0?"auto":m_LastSupportPolicy?"on":"off")<<"\""
            <<",\"support_enabled\":"<<(m_LastSupport?"true":"false")
            <<",\"fixed_phase\":"<<(m_LastFixedPhase?"true":"false")
            <<",\"history_sampling\":\""<<(m_LastHistoryBilinear?"bilinear":"nearest")<<"\""
            <<",\"hit_reprojection\":"<<(m_LastHitMotion.w>.5f?"true":"false")
            <<",\"boundary_filter\":"<<(m_LastBoundaryFilter?"true":"false")
            <<",\"variance_filter\":"<<(m_LastVariance.x>.5f?"true":"false")<<",\"variance_strength\":"<<m_LastVariance.y<<",\"variance_floor\":"<<m_LastVariance.z
            <<",\"variance_noise_aware\":"<<(m_LastVariance.w>.5f?"true":"false")
            <<",\"skinned_hit_reprojection\":"<<(m_LastHitMotion.w>1.5f?"true":"false")
            <<",\"previous_hit_valid\":"<<(m_PreviousHitData.size()==count?"true":"false")
            <<",\"object_offset\":"<<m_LastTranslation.x<<",\"object_delta\":"<<m_LastHitMotion.x
            <<",\"display_mode\":"<<m_LastDisplay
            <<",\"temporal_reprojection\":"<<(m_LastReprojection?"true":"false")
            <<",\"temporal_previous\":"<<m_LastTemporal.previous<<",\"phase\":"<<m_LastSamplingPhase<<",\"history_phase\":"<<m_LastTemporal.phase;
        const glm::mat4 matrices[]={glm::inverse(m_LastCamera.proj),glm::inverse(m_LastCamera.view)};
        const char* names[]={"inverseProjection","inverseView"};
        for(int matrix=0;matrix<2;++matrix){
            meta<<",\""<<names[matrix]<<"\":[";
            meta.precision(10);
            for(int i=0;i<16;++i){if(i)meta<<",";meta<<matrices[matrix][i/4][i%4];}
            meta<<"]";
        }
        meta<<"}";
        if(!meta)throw std::runtime_error("Cannot write reflection dump metadata");
    }
    std::cout<<"[Reflection Hit Guide Verify] finite=OK normals=OK geometry="<<geometry<<" sky="<<sky
             <<" enabled="<<m_LastHitGuidance<<std::endl;
    std::cout<<"[Reflection Spatial Verify] finite=OK tags=OK invalid="<<invalid<<" sharp="<<sharp
             <<" sharp_error="<<sharpError<<" rough="<<rough<<" pairs="<<pairs
             <<" variation_raw="<<rawVariation/std::max(size_t(1),pairs)
             <<" variation_filtered="<<filteredVariation/std::max(size_t(1),pairs)<<std::endl;
    m_PreviousHitData.assign(data.begin()+count*8,data.begin()+count*9);
    m_PreviousMomentData.assign(data.begin()+count*10,data.begin()+count*11);
}

void RoughReflectionFilter::SetSamples(int samples){
    if(samples<1 || samples>256)throw std::runtime_error("Reflection samples must be 1..256");
    m_Samples=samples;
}

void RoughReflectionFilter::InitializeHistory(const PhysicalDevice& physical){
    auto d=m_Device.GetHandle();VkCommandPool pool=VK_NULL_HANDLE;
    try{
        VkCommandPoolCreateInfo create{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        create.queueFamilyIndex=physical.FindQueueFamilies().graphicsFamily.value();
        Check(vkCreateCommandPool(d,&create,nullptr,&pool));
        VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocation.commandPool=pool;allocation.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;allocation.commandBufferCount=1;
        VkCommandBuffer cmd;Check(vkAllocateCommandBuffers(d,&allocation,&cmd));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        Check(vkBeginCommandBuffer(cmd,&begin));
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;barrier.newLayout=VK_IMAGE_LAYOUT_GENERAL;
        barrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        for(auto image:{m_HistoryImage->GetHandle(),m_PreviousGeometry->GetHandle(),m_PreviousHitGuide->GetHandle(),m_PreviousHitPosition->GetHandle(),m_PreviousMoments->GetHandle()}){
            barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;barrier.srcAccessMask=0;barrier.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.image=image;barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&barrier);
            VkClearColorValue clear{};vkCmdClearColorImage(cmd,barrier.image,VK_IMAGE_LAYOUT_GENERAL,&clear,1,&barrier.subresourceRange);
            barrier.oldLayout=VK_IMAGE_LAYOUT_GENERAL;barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,0,nullptr,0,nullptr,1,&barrier);
        }
        Check(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&cmd;
        Check(vkQueueSubmit(m_Device.GetGraphicsQueue(),1,&submit,VK_NULL_HANDLE));Check(vkQueueWaitIdle(m_Device.GetGraphicsQueue()));
    }catch(...){if(pool)vkDestroyCommandPool(d,pool,nullptr);throw;}
    vkDestroyCommandPool(d,pool,nullptr);
}

void RoughReflectionFilter::SetDisplay(int mode){
    if(mode<0 || mode>10)throw std::runtime_error("Reflection display must be 0..10");
    m_Display=mode;
}
void RoughReflectionFilter::ConfigureVariance(bool enabled,float strength,float floor,bool noiseAware){
    if(!std::isfinite(strength) || strength<.5f || strength>12.f || !std::isfinite(floor) || floor<.000001f || floor>.01f)
        throw std::runtime_error("Variance filter expects strength .5..12 and floor 1e-6..1e-2");
    m_VarianceEnabled=enabled;m_VarianceStrength=strength;m_VarianceFloor=floor;
    m_VarianceNoiseAware=noiseAware;
}
