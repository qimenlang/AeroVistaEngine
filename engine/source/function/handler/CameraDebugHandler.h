#pragma once

#include <vsg/nodes/Switch.h>
#include <vsg/ui/KeyEvent.h>

/// 窗口热键：F3 切换相机调试面板显隐。
class CameraDebugHandler : public vsg::Inherit<vsg::Visitor, CameraDebugHandler>
{
public:
    vsg::ref_ptr<vsg::Switch> visibility;

    void apply(vsg::KeyPressEvent& keyPress) override;
};
