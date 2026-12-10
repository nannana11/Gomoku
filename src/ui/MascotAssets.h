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
    std::optional<Clip> pick(Reaction reaction, bool allowTeasing);

private:
    struct Entry {
        Clip clip;
        bool teasing;
    };

    QHash<Reaction, QVector<Entry>> entries_;
    QHash<Reaction, QString> lastUsed_;
    QRandomGenerator random_;
};

} // namespace mascot
