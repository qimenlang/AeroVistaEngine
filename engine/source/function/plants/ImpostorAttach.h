#pragma once

#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/nodes/Group.h>

/// 对照场景：在已装配的 Field_01 高模旁挂对应八面体卡片。失败返回 false，不留下半成品节点。
/// 锚点不进启动时的 ComputeBounds。
bool attachOriginImpostorSideBySide(vsg::Group& scene, vsg::ref_ptr<vsg::Options> options);
