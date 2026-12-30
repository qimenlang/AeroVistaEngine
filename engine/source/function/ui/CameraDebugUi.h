#pragma once

#include <vsg/app/Camera.h>
#include <vsg/app/EllipsoidModel.h>
#include <vsg/app/RecordTraversal.h>
#include <vsg/core/ref_ptr.h>
#include <vsg/maths/vec3.h>
#include <vsg/nodes/Node.h>

#include <cstddef>

/// ImGui 面板节点：窗口标题 editor。stats 与 camera 同级可折叠，camera 在 stats 下面。挂在 vsg::Switch 下由 F3 显隐。
class CameraDebugUi : public vsg::Inherit<vsg::Node, CameraDebugUi>
{
public:
    vsg::ref_ptr<vsg::Camera> camera;
    vsg::ref_ptr<vsg::EllipsoidModel> ellipsoidModel;
    const double* lastFrameSeconds = nullptr;
    std::size_t entityCount = 0;
    std::size_t instanceCount = 0;

    void accept(vsg::RecordTraversal& recordTraversal) const override;

private:
    void drawCameraUi(vsg::LookAt& lookAt) const;

    mutable vsg::dvec3 _editPosition;
    mutable vsg::dvec3 _editRotation;
    mutable vsg::dvec3 _editCenter;
    mutable double _editFov = 30.0;
    mutable double _editAspect = 1.0;
    mutable double _editNear = 0.1;
    mutable double _editFar = 100.0;
};
