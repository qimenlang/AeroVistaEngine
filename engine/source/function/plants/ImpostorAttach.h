#pragma once

#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/nodes/Group.h>

/// 调试切片：在场景 (3, 0, 0) 挂一棵 Field_01 八面体卡片。失败返回 false，不留下半成品节点。
/// 锚点不进启动时的 ComputeBounds。
bool attachImpostorField01(vsg::Group& scene, vsg::ref_ptr<vsg::Options> options);
