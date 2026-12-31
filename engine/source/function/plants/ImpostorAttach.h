#pragma once

#include "function/plants/PlantConfig.h"

#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/io/Path.h>
#include <vsg/maths/vec3.h>
#include <vsg/nodes/Group.h>
#include <vsg/nodes/Node.h>

/// 按物种目录和 impostor 配置建一张朝向相机的卡片。枢轴是调用方量好的第一档网格中心。
/// 图集路径相对 speciesDirectory。失败返回空，不留下半成品节点。
vsg::ref_ptr<vsg::Node> createPlantImpostor(const vsg::Path& speciesDirectory, const aerovista::PlantImpostorConfig& config,
                                            const vsg::dvec3& pivot, vsg::ref_ptr<vsg::Options> options);

/// 单张卡片套单位位姿。树林划片由 createPlantLods 另套该片的位姿。
vsg::ref_ptr<vsg::Node> wrapPlantImpostor(vsg::ref_ptr<vsg::Node> card);

/// 对照场景：在已装配的 Field_01 高模旁挂对应八面体卡片。失败返回 false，不留下半成品节点。
/// 锚点不进启动时的 ComputeBounds。
bool attachOriginImpostorSideBySide(vsg::Group& scene, vsg::ref_ptr<vsg::Options> options);
