#include "ui/MascotAssets.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace mascot {
namespace {

const QHash<QString, Reaction>& reactions()
{
    static const QHash<QString, Reaction> names{
        {QStringLiteral("idle"), Reaction::Idle}, {QStringLiteral("newGame"), Reaction::NewGame},
        {QStringLiteral("thinking"), Reaction::Thinking}, {QStringLiteral("win"), Reaction::Win},
        {QStringLiteral("lose"), Reaction::Lose}, {QStringLiteral("draw"), Reaction::Draw},
        {QStringLiteral("undo"), Reaction::Undo}, {QStringLiteral("hardLoss"), Reaction::HardLoss},
        {QStringLiteral("winStreak"), Reaction::WinStreak}, {QStringLiteral("loseStreak"), Reaction::LoseStreak},
    };
    return names;
}

QString localFile(const QDir& assets, const QString& relativePath)
{
    if (relativePath.isEmpty() || QDir::isAbsolutePath(relativePath) || relativePath.contains(QLatin1Char('\\'))) {
        return {};
    }
    const auto normalized = QDir::cleanPath(relativePath);
    if (normalized == QStringLiteral("..") || normalized.startsWith(QStringLiteral("../"))) {
        return {};
    }
    const auto fullPath = assets.filePath(normalized);
    return QFile::exists(fullPath) ? fullPath : QString{};
}

} // namespace

Assets::Assets(const QString& directory, quint32 seed)
    : random_(seed)
{
    const QDir assets(directory);
    QFile manifest(assets.filePath(QStringLiteral("manifest.json")));
    if (!manifest.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto root = QJsonDocument::fromJson(manifest.readAll()).object();
    if (root.value(QStringLiteral("version")).toInt() != 1) {
        return;
    }
    QSet<QString> usedIds;
    const auto entries = root.value(QStringLiteral("clips")).toArray();
    for (const auto& value : entries) {
        const auto row = value.toObject();
        const auto state = reactions().constFind(row.value(QStringLiteral("state")).toString());
        const auto id = row.value(QStringLiteral("id")).toString();
        const auto role = row.value(QStringLiteral("role")).toString();
        if (state == reactions().cend() || id.isEmpty() || role.isEmpty() || usedIds.contains(id)
            || !row.value(QStringLiteral("redistributable")).toBool()
            || row.value(QStringLiteral("source")).toString().isEmpty()
            || row.value(QStringLiteral("license")).toString().isEmpty()) {
            continue;
        }
        const auto imagePath = row.value(QStringLiteral("image")).toString();
        const auto audioPath = row.value(QStringLiteral("audio")).toString();
        const auto image = localFile(assets, imagePath);
        const auto audio = localFile(assets, audioPath);
        const bool declaresMedia = !imagePath.isEmpty() || !audioPath.isEmpty();
        if (declaresMedia && image.isEmpty() && audio.isEmpty()) {
            continue;
        }
        const auto subtitle = image.isEmpty() && audio.isEmpty() ? QString{} : row.value(QStringLiteral("subtitle")).toString();
        const int duration = qBound(200, row.value(QStringLiteral("durationMs")).toInt(2800), 4000);
        entries_[*state].append({{id, role, image, audio, subtitle, duration},
                                 row.value(QStringLiteral("teasing")).toBool()});
        usedIds.insert(id);
    }
}

std::optional<Clip> Assets::pick(Reaction reaction, bool allowTeasing)
{
    const auto matches = entries_.constFind(reaction);
    if (matches == entries_.cend()) {
        return std::nullopt;
    }
    const auto previous = lastUsed_.value(reaction);
    QVector<const Clip*> choices;
    const Clip* last = nullptr;
    for (const auto& entry : *matches) {
        if (entry.teasing && !allowTeasing) {
            continue;
        }
        if (entry.clip.id == previous) {
            last = &entry.clip;
        } else {
            choices.push_back(&entry.clip);
        }
    }
    const Clip* selected = choices.isEmpty() ? last : choices[random_.bounded(static_cast<int>(choices.size()))];
    if (!selected) {
        return std::nullopt;
    }
    lastUsed_.insert(reaction, selected->id);
    return *selected;
}

} // namespace mascot
