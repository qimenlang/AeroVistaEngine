#include "CameraDebugHandler.h"

void CameraDebugHandler::apply(vsg::KeyPressEvent& keyPress)
{
    if (!visibility || keyPress.handled || keyPress.keyBase != vsg::KEY_F3)
        return;

    const bool visible = visibility->children.empty() ? false : visibility->children.front().mask != vsg::MASK_OFF;
    visibility->setAllChildren(!visible);
    keyPress.handled = true;
}
