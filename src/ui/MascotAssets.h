#pragma once

#include "ui/MascotReactions.h"

#include <QHash>
#include <QRandomGenerator>
#include <QString>
#include <QVector>

#include <optional>

namespace mascot {

struct Clip {
    QString id;
    QString role;
    QString image;
    QString audio;
    QString subtitle;
    int durationMs;
};

class Assets {
public:
    explicit Assets(const QString& directory, quint32 seed = QRandomGenerator::global()->generate());
    void loadPersonal(const QString& directory);
    std::optional<Clip> pick(Reaction reaction, bool allowTeasing);

private:
    struct Entry {
        Clip clip;
        bool teasing;
    };

    using Entries = QHash<Reaction, QVector<Entry>>;
    static Entries read(const QString& directory, bool personal);
    std::optional<Clip> pickFrom(const Entries& entries, Reaction reaction, bool allowTeasing);

    Entries entries_;
    Entries personal_;
    QHash<Reaction, QString> lastUsed_;
    QRandomGenerator random_;
};

} // namespace mascot
