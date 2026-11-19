#pragma once

#include <vsg/app/EllipsoidModel.h>
#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/io/Path.h>
#include <vsg/nodes/Group.h>

/// 把 fakeTreePose 的 100 棵挂进 scene。
/// speciesDirectory 里按 _LOD{n}.gltf 收集网格。读不到的档跳过。
/// 各片 LOD 直接挂在锚点下。没有 LOD 可挂时不增加节点。
void attachPlantsSystem(vsg::Group& scene, vsg::ref_ptr<vsg::EllipsoidModel> ellipsoid,
                        const vsg::Path& speciesDirectory, vsg::ref_ptr<vsg::Options> options);
