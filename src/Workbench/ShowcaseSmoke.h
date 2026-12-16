#pragma once
#include "Showcase.h"
#include <string>

// Automated presentation checks are isolated from normal scene selection/UI.
void QueueShowcaseSmokeRequest(WorkbenchState&,int frame);
void ExerciseShowcaseSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
void ExerciseVisibilitySmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
void ExerciseRayAsSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
void ExerciseLightSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
void ExerciseMirrorToolSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);

void ExerciseRoughReflectionSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
void QueueReflectionLabSmokeRequest(WorkbenchState&,int frame);
void ExerciseReflectionLabSmokeFrame(VulkanContext&,WorkbenchState&,int frame,const std::string& capturePrefix);
