#pragma once

#include <QPoint>

#include <cstdint>
#include <optional>

namespace private_ime {

class CaretLocator {
public:
    // Returns a point in physical screen pixels for the window that owns the
    // current composition.
    static std::optional<QPoint> locateForWindow(
        std::uintptr_t targetWindow);

    // Used only when no caret or focused text area can be located.
    static QPoint fallbackNearCursor();
};

}  // namespace private_ime

