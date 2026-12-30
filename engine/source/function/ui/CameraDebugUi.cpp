#include "CameraDebugUi.h"

#include <vsgImGui/imgui.h>

#include <vsg/app/ProjectionMatrix.h>
#include <vsg/maths/common.h>
#include <vsg/maths/quat.h>

#include <algorithm>
#include <cmath>

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    double rad2deg(double radians)
    {
        return radians * (180.0 / kPi);
    }

    double clampd(double value, double lo, double hi)
    {
        return value < lo ? lo : (value > hi ? hi : value);
    }

    vsg::dvec3 rotateYpr(const vsg::dvec3& eulerYprDeg, const vsg::dvec3& axis)
    {
        const vsg::dvec3 afterRoll =
            vsg::dquat(vsg::radians(eulerYprDeg.z), vsg::dvec3(0.0, 1.0, 0.0)) * axis;
        const vsg::dvec3 afterPitch =
            vsg::dquat(vsg::radians(eulerYprDeg.y), vsg::dvec3(1.0, 0.0, 0.0)) * afterRoll;
        return vsg::dquat(vsg::radians(eulerYprDeg.x), vsg::dvec3(0.0, 0.0, 1.0)) * afterPitch;
    }

    vsg::dvec3 extractYprDeg(const vsg::dvec3& forward, const vsg::dvec3& up)
    {
        const double yawRad = std::atan2(-forward.x, forward.y);
        const double pitchRad = std::asin(clampd(forward.z, -1.0, 1.0));
        const vsg::dvec3 afterPitchUp =
            vsg::dquat(pitchRad, vsg::dvec3(1.0, 0.0, 0.0)) * vsg::dvec3(0.0, 0.0, 1.0);
        const vsg::dvec3 afterPitchRight =
            vsg::dquat(pitchRad, vsg::dvec3(1.0, 0.0, 0.0)) * vsg::dvec3(1.0, 0.0, 0.0);
        const vsg::dvec3 expectedUp =
            vsg::normalize(vsg::dquat(yawRad, vsg::dvec3(0.0, 0.0, 1.0)) * afterPitchUp);
        const vsg::dvec3 expectedRight =
            vsg::normalize(vsg::dquat(yawRad, vsg::dvec3(0.0, 0.0, 1.0)) * afterPitchRight);
        const double rollRad = std::atan2(vsg::dot(up, expectedRight), vsg::dot(up, expectedUp));
        return {rad2deg(yawRad), rad2deg(pitchRad), rad2deg(rollRad)};
    }

    void worldBasisToLocal(const vsg::EllipsoidModel* ellipsoid, const vsg::dvec3& eye, vsg::dvec3& forward,
                           vsg::dvec3& up)
    {
        if (!ellipsoid)
            return;

        const vsg::dvec3 lla = ellipsoid->convertECEFToLatLongAltitude(eye);
        const vsg::dmat4 localToWorld = ellipsoid->computeLocalToWorldTransform(lla);
        const vsg::dvec3 east = vsg::normalize(vsg::dvec3(localToWorld(0, 0), localToWorld(0, 1), localToWorld(0, 2)));
        const vsg::dvec3 north = vsg::normalize(vsg::dvec3(localToWorld(1, 0), localToWorld(1, 1), localToWorld(1, 2)));
        const vsg::dvec3 sky = vsg::normalize(vsg::dvec3(localToWorld(2, 0), localToWorld(2, 1), localToWorld(2, 2)));
        forward = {vsg::dot(forward, east), vsg::dot(forward, north), vsg::dot(forward, sky)};
        up = {vsg::dot(up, east), vsg::dot(up, north), vsg::dot(up, sky)};
    }

    vsg::dvec3 localDirToWorld(const vsg::EllipsoidModel* ellipsoid, const vsg::dvec3& eye, const vsg::dvec3& localDir)
    {
        if (!ellipsoid)
            return localDir;

        const vsg::dvec3 lla = ellipsoid->convertECEFToLatLongAltitude(eye);
        const vsg::dmat4 localToWorld = ellipsoid->computeLocalToWorldTransform(lla);
        const vsg::dvec3 east = vsg::normalize(vsg::dvec3(localToWorld(0, 0), localToWorld(0, 1), localToWorld(0, 2)));
        const vsg::dvec3 north = vsg::normalize(vsg::dvec3(localToWorld(1, 0), localToWorld(1, 1), localToWorld(1, 2)));
        const vsg::dvec3 sky = vsg::normalize(vsg::dvec3(localToWorld(2, 0), localToWorld(2, 1), localToWorld(2, 2)));
        return vsg::normalize(localDir.x * east + localDir.y * north + localDir.z * sky);
    }

    bool dragDvec3(const char* label, vsg::dvec3& value, float speed)
    {
        double shown[3] = {value.x, value.y, value.z};
        if (!ImGui::DragScalarN(label, ImGuiDataType_Double, shown, 3, speed, nullptr, nullptr, "%.4f"))
            return false;
        value.set(shown[0], shown[1], shown[2]);
        return true;
    }

    bool sliderDouble(const char* label, double& value, double minValue, double maxValue, const char* format,
                      ImGuiSliderFlags flags = 0)
    {
        if (maxValue <= minValue)
            maxValue = minValue + 1.0e-6;
        return ImGui::SliderScalar(label, ImGuiDataType_Double, &value, &minValue, &maxValue, format, flags);
    }

    void drawProjectionUi(vsg::Camera& camera, double& fov, double& aspect, double& nearDistance, double& farDistance)
    {
        auto perspective = camera.projectionMatrix.cast<vsg::Perspective>();
        if (!perspective)
            return;

        if (!ImGui::IsAnyItemActive())
        {
            fov = perspective->fieldOfViewY;
            aspect = perspective->aspectRatio;
            nearDistance = perspective->nearDistance;
            farDistance = perspective->farDistance;
        }

        const bool fovChanged = sliderDouble("fov", fov, 1.0, 179.0, "%.2f deg");
        const bool aspectChanged = sliderDouble("aspect", aspect, 0.1, 5.0, "%.3f");
        const double nearMax = std::max(farDistance * 0.99, 1.0e-4);
        const double farMax = std::max(farDistance * 4.0, 1000.0);
        const bool nearChanged =
            sliderDouble("near", nearDistance, 1.0e-4, nearMax, "%.4f", ImGuiSliderFlags_Logarithmic);
        const bool farChanged = sliderDouble("far", farDistance, std::max(nearDistance * 1.01, 1.0e-3), farMax, "%.3f",
                                             ImGuiSliderFlags_Logarithmic);
        if (nearDistance <= 0.0)
            nearDistance = 1.0e-4;
        if (farDistance <= nearDistance)
            farDistance = nearDistance * 1.01;
        if (fovChanged)
            perspective->fieldOfViewY = fov;
        if (aspectChanged)
            perspective->aspectRatio = aspect;
        if (nearChanged)
            perspective->nearDistance = nearDistance;
        if (farChanged)
            perspective->farDistance = farDistance;
    }

    void drawStatsUi(const double* lastFrameSeconds, std::size_t entityCount, std::size_t instanceCount)
    {
        if (!ImGui::CollapsingHeader("stats", ImGuiTreeNodeFlags_DefaultOpen))
            return;

        const double frameSeconds = lastFrameSeconds ? *lastFrameSeconds : 0.0;
        if (frameSeconds > 0.0)
            ImGui::Text("FPS: %.1f  (%.2f ms)", 1.0 / frameSeconds, frameSeconds * 1000.0);
        else
            ImGui::TextUnformatted("FPS: ---");
        ImGui::Text("entities: %zu", entityCount);
        ImGui::Text("instances: %zu", instanceCount);
    }
} // namespace

void CameraDebugUi::drawCameraUi(vsg::LookAt& lookAt) const
{
    vsg::dvec3 position = lookAt.eye;
    vsg::dvec3 center = lookAt.center;
    vsg::dvec3 forward = lookAt.center - lookAt.eye;
    const double lookDistance = vsg::length(forward);
    if (lookDistance > 1.0e-9)
        forward /= lookDistance;
    else
        forward = {0.0, 1.0, 0.0};
    vsg::dvec3 up = lookAt.up;
    worldBasisToLocal(ellipsoidModel.get(), lookAt.eye, forward, up);
    vsg::dvec3 rotation = extractYprDeg(vsg::normalize(forward), vsg::normalize(up));

    if (!ImGui::IsAnyItemActive())
    {
        _editPosition = position;
        _editRotation = rotation;
        _editCenter = center;
    }

    const bool positionChanged = dragDvec3("pos", _editPosition, 0.1f);
    const bool rotationChanged = dragDvec3("rotation ypr", _editRotation, 0.2f);
    const bool centerChanged = dragDvec3("lookAt center", _editCenter, 0.1f);
    ImGui::SameLine();
    const bool resetCenter = ImGui::Button("Reset");

    if (positionChanged)
        lookAt.eye = _editPosition;
    if (resetCenter)
    {
        lookAt.center = vsg::dvec3(0.0, 0.0, 0.0);
        _editCenter = lookAt.center;
    }
    else if (centerChanged)
        lookAt.center = _editCenter;
    if (rotationChanged)
    {
        const double distance = vsg::length(lookAt.center - lookAt.eye);
        const double usedDistance = distance > 1.0e-6 ? distance : 1.0;
        const vsg::dvec3 newForward =
            localDirToWorld(ellipsoidModel.get(), lookAt.eye, rotateYpr(_editRotation, {0.0, 1.0, 0.0}));
        const vsg::dvec3 newUp =
            localDirToWorld(ellipsoidModel.get(), lookAt.eye, rotateYpr(_editRotation, {0.0, 0.0, 1.0}));
        lookAt.center = lookAt.eye + newForward * usedDistance;
        lookAt.up = newUp;
        _editCenter = lookAt.center;
    }

    drawProjectionUi(*camera, _editFov, _editAspect, _editNear, _editFar);
}

void CameraDebugUi::accept(vsg::RecordTraversal&) const
{
    if (!camera)
        return;

    auto lookAt = camera->viewMatrix.cast<vsg::LookAt>();
    if (!lookAt)
        return;

    ImGui::Begin("editor");

    drawStatsUi(lastFrameSeconds, entityCount, instanceCount);
    if (ImGui::CollapsingHeader("camera", ImGuiTreeNodeFlags_DefaultOpen))
        drawCameraUi(*lookAt);

    ImGui::End();
}
