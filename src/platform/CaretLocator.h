#pragma once

#include <QPoint>

namespace private_ime {

class CaretLocator {
public:
    // Returns a point in physical screen pixels.
    static QPoint locateNearCaret();
};

}  // namespace private_ime

