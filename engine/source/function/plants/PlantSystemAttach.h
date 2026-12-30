#pragma once

#include "function/plants/PlantConfig.h"

#include <vsg/app/EllipsoidModel.h>
#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/nodes/Group.h>

#include <vector>

/// 用传入的物种列表挂 fakeTreePose 的 100 棵。
/// 只挂位姿里出现的 type。同一 type 出现两次时只用先出现的那条。
/// speciesDirectory 与 file 按原文拼接。读不到的档连同占比跳过。
/// 各片 LOD 直接挂在锚点下。没有 LOD 可挂时不增加节点。
void attachPlantsSystem(vsg::Group& scene, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoid,
                        const std::vector<aerovista::PlantSpeciesConfig>& species, vsg::ref_ptr<vsg::Options> options);

/// 在原点挂一棵 type 0 的 LOD 树。锚点是单位矩阵。只读传入列表里先出现的 type 0。
/// 读不到的档连同占比跳过。没有可挂的 LOD 时不增加节点。锚点不进启动时的 ComputeBounds。
void attachOriginPlantLod(vsg::Group& scene, const std::vector<aerovista::PlantSpeciesConfig>& species,
                          vsg::ref_ptr<vsg::Options> options);
