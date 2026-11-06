#include "core/CandidateRepository.h"
#include "core/RankingEngine.h"
#include "core/UserPreferenceStore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QTemporaryDir>

#include <cstdlib>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        qCritical("TEST FAILED: %s", message);
        std::exit(1);
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    QCoreApplication application(argc, argv);
    require(argc >= 2, "candidate dictionary path is required");
    const auto arguments = application.arguments();
    require(arguments.size() >= 2, "candidate dictionary path is required");

    private_ime::CandidateRepository repository;
    require(repository.load(arguments.at(1)),
            "bundled candidate dictionary must load");
    require(repository.candidates().size() >= 1000,
            "bundled dictionary should contain the full character set");

    QTemporaryDir temporaryDirectory;
    require(temporaryDirectory.isValid(), "temporary directory must be available");

    const auto preferencePath =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("user-state.json"));
    private_ime::UserPreferenceStore preferences;
    require(preferences.load(preferencePath), "new preference store must load");

    private_ime::RankingEngine ranking(repository, preferences);
    const auto now = QDateTime::currentMSecsSinceEpoch();
    auto matches = ranking.rank(QStringLiteral("ni"), now);
    require(!matches.isEmpty(), "full pinyin must produce candidates");
    require(matches.first().definition.pinyin == QStringLiteral("ni"),
            "exact pinyin match should rank first");

    matches = ranking.rank(QStringLiteral("nh"), now);
    require(matches.isEmpty(), "abbreviations must not produce candidates");

    preferences.recordSelection(QStringLiteral("你"), now);
    preferences.recordSelection(QStringLiteral("你"), now + 1000);
    require(preferences.statsFor(QStringLiteral("你")).selectionCount == 2,
            "selection count must update");
    require(preferences.save(), "preference store must save");

    private_ime::UserPreferenceStore reloadedPreferences;
    require(reloadedPreferences.load(preferencePath),
            "saved preference store must reload");
    require(reloadedPreferences.statsFor(QStringLiteral("你")).selectionCount == 2,
            "selection count must survive reload");

    private_ime::CandidateDefinition custom;
    custom.text = QStringLiteral("测试短语");
    custom.pinyin = QStringLiteral("ceshiduanyu");
    custom.basePriority = 75;
    repository.addCandidate(custom);

    const auto dictionaryPath =
        QDir(temporaryDirectory.path()).filePath(QStringLiteral("candidates.json"));
    require(repository.save(dictionaryPath), "candidate dictionary must save");

    private_ime::CandidateRepository reloadedRepository;
    require(reloadedRepository.load(dictionaryPath),
            "saved candidate dictionary must reload");
    require(reloadedRepository.candidates().size() == repository.candidates().size(),
            "candidate count must survive reload");

    private_ime::RankingEngine reloadedRanking(reloadedRepository, reloadedPreferences);
    matches = reloadedRanking.rank(QStringLiteral("ceshiduanyu"), now + 2000);
    require(!matches.isEmpty(), "custom full pinyin must produce candidates");
    require(matches.first().definition.text == QStringLiteral("测试短语"),
            "custom candidate should be ranked");

    qInfo("private_ime_core_tests passed");
    return 0;
}

