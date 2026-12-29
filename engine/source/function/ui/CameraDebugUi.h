#pragma once

#include <vsg/app/Camera.h>
#include <vsg/app/EllipsoidModel.h>
#include <vsg/app/RecordTraversal.h>
#include <vsg/core/ref_ptr.h>
#include <vsg/maths/vec3.h>
#include <vsg/nodes/Node.h>

/// ImGui 面板节点：显示并可改主相机的位置、YPR、LookAt.center 和投影参数。挂在 vsg::Switch 下由 F3 显隐。
class CameraDebugUi : public vsg::Inherit<vsg::Node, CameraDebugUi>
{
public:
    vsg::ref_ptr<vsg::Camera> camera;
    vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel;
    const double* lastFrameSeconds = nullptr;

    void accept(vsg::RecordTraversal& recordTraversal) const override;

private:
    mutable vsg::dvec3 _editPosition;
    mutable vsg::dvec3 _editRotation;
    mutable vsg::dvec3 _editCenter;
    mutable double _editFov = 30.0;
    mutable double _editAspect = 1.0;
    mutable double _editNear = 0.1;
    mutable double _editFar = 100.0;
};
