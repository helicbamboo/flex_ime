#pragma once

#include <QString>

namespace private_ime {

enum class PunctuationMode {
    FollowLanguage,
    Chinese,
    English,
};

enum class InputLanguageKind {
    Chinese,
    English,
    Custom,
};

struct InputLanguageState {
    InputLanguageKind kind = InputLanguageKind::Chinese;
    QString customGroupId;
    QString customGroupName;

    bool isChinese() const {
        return kind == InputLanguageKind::Chinese;
    }

    bool isCustom() const {
        return kind == InputLanguageKind::Custom;
    }

    QString displayName() const {
        switch (kind) {
        case InputLanguageKind::Chinese:
            return QStringLiteral("中文");
        case InputLanguageKind::English:
            return QStringLiteral("英文");
        case InputLanguageKind::Custom:
            return customGroupName.isEmpty()
                       ? QStringLiteral("自定义")
                       : customGroupName;
        }
        return QStringLiteral("中文");
    }
};

}  // namespace private_ime
