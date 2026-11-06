#pragma once

#include <QHash>
#include <QString>

namespace private_ime {

struct InputRouteStats {
    QString text;
    QString pinyin;
    QString rawInput;
    int selectionCount = 0;
    qint64 lastSelectedMs = 0;
};

class InputRouteStore {
public:
    bool load(const QString& path);
    bool save() const;
    bool reload();

    const InputRouteStats& statsForKey(const QString& key) const;
    void recordSelection(const QString& text, const QString& pinyin,
                         const QString& rawInput, qint64 selectedAtMs);

    static QString keyFor(const QString& text, const QString& pinyin,
                          const QString& rawInput);

    const QString& path() const;
    QString lastError() const;

private:
    static QString canonicalPinyin(const QString& value);
    static QString canonicalRawInput(const QString& value);

    QString path_;
    mutable QString lastError_;
    QHash<QString, InputRouteStats> routes_;
    InputRouteStats emptyStats_;
};

}  // namespace private_ime
