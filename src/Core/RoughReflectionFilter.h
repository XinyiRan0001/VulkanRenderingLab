#pragma once
#include "Image.h"
#include "Buffer.h"
#include "UniformBufferObject.h"
#include "ReflectionHistoryState.h"
#include <vector>
#include <memory>
#include <string>

// Full-resolution raw reflection and receiver-guided, three-scale spatial filtering.
// Owned per VulkanContext; the renderer fence protects the single output set.
class RoughReflectionFilter {
public:
    RoughReflectionFilter(const PhysicalDevice&,const LogicalDevice&,VkExtent2D,
                          VkDescriptorSetLayout cameraLayout,VkDescriptorSetLayout rayLayout,
                          VkImageView normal,VkImageView depth,VkSampler,bool verify=false);
    ~RoughReflectionFilter();
    void Update(const UniformBufferObject&,glm::vec4 pose,glm::ivec4 renderState);
    void SetHistorySupport(int policy){m_HistorySupport=policy;}
    int HistorySupport() const {return m_HistorySupport;}
    bool SupportEnabled() const {return m_HistorySupport<0?m_HistoryBilinear:m_HistorySupport!=0;}
    void SetFixedPhase(bool enabled){m_FixedPhase=enabled;}
    void SetAdaptive(bool enabled){m_Adaptive=enabled;}
    bool Adaptive() const {return m_Adaptive;}
    void SetAdaptiveTemporal(bool enabled){m_AdaptiveTemporal=enabled;}
    bool AdaptiveTemporal() const {return m_AdaptiveTemporal;}
    void SetTimingTag(uint32_t tag){m_TimingTag=tag;}
    uint32_t LastTimingTag() const {return m_LastTimingTag;}
    int LastSamples() const {return m_LastSamples;}
    int LastPolicy() const {return !m_LastAdaptive?0:m_LastAdaptiveTemporal?2:1;}
    bool FixedPhase() const {return m_FixedPhase;}
    void SetHistoryBilinear(bool enabled){m_HistoryBilinear=enabled;}
    bool HistoryBilinear() const {return m_HistoryBilinear;}
    void SetHitReprojection(bool enabled){m_HitReprojection=enabled;}
    bool HitReprojection() const {return m_HitReprojection;}
    void SetBoundaryFilter(bool enabled){m_BoundaryFilter=enabled;}
    bool BoundaryFilter() const{return m_BoundaryFilter;}
    void ConfigureVariance(bool enabled,float strength=4.f,float floor=.0001f,bool noiseAware=true);
    bool VarianceEnabled() const{return m_VarianceEnabled;}
    float VarianceStrength() const{return m_VarianceStrength;}
    float VarianceFloor() const{return m_VarianceFloor;}
    bool VarianceNoiseAware() const{return m_VarianceNoiseAware;}
    void SetSkinnedHitMotion(bool enabled){m_SkinnedHitMotion=enabled;}
    void SetRigidTranslation(glm::vec3 value){m_Translation=value;}
    void SetDisplay(int mode);
    int Display() const {return m_Display;}
    void SetDisplayRegion(glm::vec4 region){m_DisplayRegion=region;}
    void SetTemporal(bool enabled){m_History.SetEnabled(enabled);}
    void SetReprojection(bool enabled){m_Reprojection=enabled;}
    bool Reprojection() const {return m_Reprojection;}
    void ResetHistory(){m_History.Invalidate();}
    bool TemporalEnabled() const {return m_History.Enabled();}
    uint32_t HistoryFrames() const {return m_History.Frames();}
    const char* HistoryResetReason() const {
        if(!m_History.Enabled())return "Disabled";
        if(!m_History.Current().reset)return "Accumulating";
        const int field=m_History.ChangedField();
        return field<0?"Transition/seek":field<48?"Camera/geometry":field<88?"Lighting":field<92?"Animation": "Settings";
    }
    void SetSamples(int samples);
    int Samples() const {return m_Samples;}
    void SetFurnace(bool value){m_Furnace=value;}
    bool Furnace() const {return m_Furnace;}
    void SetDumpPath(const std::string& path){m_DumpPath=path;}
    void SetHitGuidance(bool enabled){m_HitGuidance=enabled;}
    bool HitGuidance() const {return m_HitGuidance;}
    void ReadCompleted();
    void MarkSubmitted(){
        m_LastVariance=m_PreparedVariance;
        m_LastBoundaryFilter=m_PreparedBoundaryFilter;
        m_LastReprojection=m_PreparedReprojection;
        m_LastHistoryBilinear=m_PreparedHistoryBilinear;
        m_LastSupport=m_PreparedSupport;m_LastSupportPolicy=m_PreparedSupportPolicy;
        m_LastSamplingPhase=m_PreparedSamplingPhase;m_LastFixedPhase=m_PreparedFixedPhase;
        m_LastDumpPath=m_PreparedDumpPath;
        m_LastAdaptive=m_PreparedAdaptive;
        m_LastAdaptiveTemporal=m_PreparedAdaptiveTemporal;
        m_LastTimingTag=m_PreparedTimingTag;
        m_LastHitMotion=m_PreparedHitMotion;m_LastTranslation=m_PreparedTranslation;
        m_PreviousTranslation=m_PreparedTranslation;
        m_LastPreviousCamera=m_PreviousCamera;
        m_PreviousCamera=glm::inverse(m_LastCamera.view)[3];
        m_LastDisplay=m_PreparedDisplay;m_LastDisplayRegion=m_PreparedDisplayRegion;
        m_LastPreviousViewProjection=m_PreviousViewProjection;
        m_PreviousViewProjection=m_LastCamera.proj*m_LastCamera.view;
        m_LastTemporal=m_History.Current();m_History.Submit();m_Pending=bool(m_Readback);
        m_LastSamples=m_PreparedSamples;m_LastFurnace=m_PreparedFurnace;m_LastHitGuidance=m_PreparedHitGuidance;
    }
    void Record(VkCommandBuffer,VkDescriptorSet camera,VkDescriptorSet rays,VkQueryPool) const;
    VkImageView RawView() const { return m_Raw->GetView(); }
    VkImageView FilteredView() const { return m_Filtered->GetView(); }
    VkImageView PresentationView() const { return m_Presentation->GetView(); }
private:
    const LogicalDevice& m_Device;
    VkExtent2D m_Extent;
    std::unique_ptr<Image> m_Raw,m_Ping,m_Filtered,m_HitGuide,m_Accumulated,m_HistoryImage,m_Geometry,m_PreviousGeometry,m_PreviousHitGuide,m_Status,m_SpatialOnly,m_Presentation,m_HitPosition,m_PreviousHitPosition;
    std::unique_ptr<Buffer> m_Camera,m_Readback;
    std::unique_ptr<Image> m_Sampling;
    bool m_Adaptive=false,m_LastAdaptive=false;
    bool m_PreparedAdaptive=false,m_PreparedAdaptiveTemporal=true,m_PreparedFurnace=false,m_PreparedHitGuidance=true;
    int m_PreparedSamples=8;
    uint32_t m_TimingTag=0,m_PreparedTimingTag=0,m_LastTimingTag=0;
    bool m_AdaptiveTemporal=true,m_LastAdaptiveTemporal=true;
    std::unique_ptr<Image> m_Moments,m_PreviousMoments;
    std::vector<glm::vec4> m_PreviousMomentData;
    int m_HistorySupport=-1,m_PreparedSupportPolicy=-1,m_LastSupportPolicy=-1;
    bool m_PreparedSupport=false,m_LastSupport=false,m_FixedPhase=false,m_PreparedFixedPhase=false,m_LastFixedPhase=false;
    uint32_t m_PreparedSamplingPhase=0,m_LastSamplingPhase=0;
    bool m_HitReprojection=false,m_HistoryBilinear=false,m_PreparedHistoryBilinear=false,m_LastHistoryBilinear=false;
    bool m_SkinnedHitMotion=false;
    bool m_VarianceEnabled=false;
    bool m_VarianceNoiseAware=true;
    float m_VarianceStrength=4.f,m_VarianceFloor=.0001f;
    glm::vec4 m_PreparedVariance{},m_LastVariance{};
    bool m_BoundaryFilter=false,m_PreparedBoundaryFilter=false,m_LastBoundaryFilter=false;
    std::unique_ptr<Image> m_ExpectedHitPosition;
    glm::vec3 m_Translation{},m_PreviousTranslation{},m_PreparedTranslation{},m_LastTranslation{};
    glm::vec4 m_PreparedHitMotion{},m_LastHitMotion{},m_PreviousCamera{},m_LastPreviousCamera{};
    int m_Display=0,m_PreparedDisplay=0,m_LastDisplay=0;
    glm::vec4 m_DisplayRegion{},m_PreparedDisplayRegion{},m_LastDisplayRegion{};
    bool m_Reprojection=false,m_PreparedReprojection=false,m_LastReprojection=false;
    glm::mat4 m_PreviousViewProjection{1},m_LastPreviousViewProjection{1};
    bool m_Pending=false,m_HitGuidance=true;
    int m_Samples=8,m_LastSamples=8;
    bool m_Furnace=false,m_LastFurnace=false,m_LastHitGuidance=true;
    UniformBufferObject m_LastCamera{};
    std::string m_DumpPath,m_PreparedDumpPath,m_LastDumpPath;
    VkDescriptorSetLayout m_SetLayout=VK_NULL_HANDLE;
    VkDescriptorPool m_Pool=VK_NULL_HANDLE;
    VkDescriptorSet m_Set=VK_NULL_HANDLE;
    VkPipelineLayout m_TraceLayout=VK_NULL_HANDLE,m_FilterLayout=VK_NULL_HANDLE;
    VkPipeline m_Trace=VK_NULL_HANDLE,m_Filter=VK_NULL_HANDLE;
    VkDescriptorSetLayout m_TemporalSetLayout=VK_NULL_HANDLE;
    VkDescriptorPool m_TemporalPool=VK_NULL_HANDLE;
    VkDescriptorSet m_TemporalSet=VK_NULL_HANDLE;
    VkPipelineLayout m_TemporalLayout=VK_NULL_HANDLE;
    VkPipeline m_Temporal=VK_NULL_HANDLE;
    ReflectionHistoryState m_History;
    ReflectionHistoryState::Frame m_LastTemporal{};
    std::vector<glm::vec4> m_PreviousMean,m_PreviousGeometryData,m_PreviousGuideData,m_PreviousHitData;
    void InitializeHistory(const PhysicalDevice&);
    void Release();
};
