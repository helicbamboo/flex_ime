#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace private_ime {

enum class CandidateKind {
    Character,
    UserPhrase,
};

struct CandidateDefinition {
    QString text;
    QString pinyin;
    int basePriority = 50;
    int sortOrder = 0;
    int standardLevel = 0;
};

struct UserCandidateStats {
    int selectionCount = 0;
    int rejectionCount = 0;
    qint64 lastSelectedMs = 0;
};

struct UserPhrase {
    QString text;
    QString pinyin;
    int basePriority = 50;
    int selectionCount = 0;
    qint64 lastSelectedMs = 0;
};

struct InputRule {
    QString from;
    QString to;
    bool enabled = true;
    bool useRegex = true;
};

struct RankedCandidate {
    CandidateDefinition definition;
    CandidateKind kind = CandidateKind::Character;
    double score = 0.0;
    double matchScore = 0.0;
    int selectionCount = 0;
    qint64 lastSelectedMs = 0;
    int routeSelectionCount = 0;
    qint64 routeLastSelectedMs = 0;
    int consumedRawLength = 0;
    int syllableCount = 1;
    int completedSyllableCount = 0;
    int missingLetterCount = 0;
    QString readingGroup;
};

}  // namespace private_ime

