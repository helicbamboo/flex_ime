#pragma once

#include <QString>

namespace private_ime {

class TextInjector {
public:
    static bool sendText(const QString& text);
    static bool replaceText(int backspaceCount, const QString& text);
};

}  // namespace private_ime

