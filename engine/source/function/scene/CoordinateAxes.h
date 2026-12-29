#pragma once

#include <vsg/core/ref_ptr.h>
#include <vsg/io/Options.h>
#include <vsg/nodes/Node.h>

/// 原点处的 XYZ 箭头：X 红、Y 绿、Z 蓝。圆柱作杆、圆锥作箭头，几何来自 vsgaxes 示例。
/// 锚点不进启动时的 ComputeBounds。
vsg::ref_ptr<vsg::Node> createCoordinateAxes(vsg::ref_ptr<vsg::Options> options);
