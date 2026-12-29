#include "function/scene/CoordinateAxes.h"

#include <vsg/maths/transform.h>
#include <vsg/nodes/MatrixTransform.h>
#include <vsg/utils/Builder.h>
#include <vsg/utils/ComputeBounds.h>

#include <cmath>

namespace
{
    constexpr float kAxisLengthM = 2.0f;
    constexpr float kShaftRadius = 0.1f;
    constexpr float kHeadScale = 0.3f;

    class AxesAnchor : public vsg::Inherit<vsg::MatrixTransform, AxesAnchor>
    {
    public:
        AxesAnchor() = default;

        void accept(vsg::Visitor& visitor) override
        {
            visitor.apply(static_cast<vsg::MatrixTransform&>(*this));
        }

        // 启动包围盒不纳入坐标轴，避免改掉无 camera.pose 时的默认相机。
        void accept(vsg::ConstVisitor& visitor) const override
        {
            if (dynamic_cast<const vsg::ComputeBounds*>(&visitor))
                return;
            visitor.apply(static_cast<const vsg::MatrixTransform&>(*this));
        }

        void accept(vsg::RecordTraversal& visitor) const override
        {
            visitor.apply(static_cast<const vsg::MatrixTransform&>(*this));
        }
    };

    vsg::mat4 axisTransformFromZ(const vsg::vec3& dir)
    {
        vsg::mat4 transform = vsg::translate(0.0f, 0.0f, 0.5f);
        const vsg::vec3 zAxis{0.0f, 0.0f, 1.0f};
        if (vsg::length(vsg::cross(zAxis, dir)) <= 1.0e-4f)
            return transform;

        const vsg::vec3 axis = vsg::cross(zAxis, dir);
        const float angle = std::acos(vsg::dot(zAxis, dir));
        return vsg::rotate(angle, axis) * transform;
    }

    vsg::ref_ptr<vsg::Node> createAxisArrow(vsg::Builder& builder, const vsg::vec3& dir, const vsg::vec4& color)
    {
        auto arrow = vsg::Group::create();
        vsg::GeometryInfo geomInfo;
        vsg::StateInfo stateInfo;
        geomInfo.color = color;

        const vsg::mat4 axisTransform = axisTransformFromZ(dir);
        geomInfo.transform = axisTransform * vsg::scale(kShaftRadius, kShaftRadius, 1.0f);
        arrow->addChild(builder.createCylinder(geomInfo, stateInfo));

        geomInfo.transform =
            vsg::scale(kHeadScale, kHeadScale, kHeadScale) * axisTransform * vsg::translate(0.0f, 0.0f, 1.0f / kHeadScale);
        arrow->addChild(builder.createCone(geomInfo, stateInfo));
        return arrow;
    }
} // namespace

vsg::ref_ptr<vsg::Node> createCoordinateAxes(vsg::ref_ptr<vsg::Options> options)
{
    auto builder = vsg::Builder::create();
    builder->options = options;
    if (options)
        builder->sharedObjects = options->sharedObjects;

    auto gizmo = vsg::Group::create();
    gizmo->addChild(createAxisArrow(*builder, vsg::vec3{1.0f, 0.0f, 0.0f}, vsg::vec4{1.0f, 0.0f, 0.0f, 1.0f}));
    gizmo->addChild(createAxisArrow(*builder, vsg::vec3{0.0f, 1.0f, 0.0f}, vsg::vec4{0.0f, 1.0f, 0.0f, 1.0f}));
    gizmo->addChild(createAxisArrow(*builder, vsg::vec3{0.0f, 0.0f, 1.0f}, vsg::vec4{0.0f, 0.0f, 1.0f, 1.0f}));

    auto anchor = AxesAnchor::create();
    anchor->matrix = vsg::scale(static_cast<double>(kAxisLengthM), static_cast<double>(kAxisLengthM),
                                static_cast<double>(kAxisLengthM));
    anchor->addChild(gizmo);
    return anchor;
}
