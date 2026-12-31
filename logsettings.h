#ifndef LOGSETTINGS_H
#define LOGSETTINGS_H

#include <QSettings>
#include "settings_defaults.h"

inline void migrateLogCommands(QSettings &settings)
{
    if (settings.value(CFG_VERSION, 0).toInt() >= TIKTOK_GIFT_SETTINGS_VERSION)
        return;

    auto hidden = settings.value(CFG_LOG_HIDE_CMDS, DEFAULT_LOG_HIDE_CMDS).toStringList();
    if (hidden.removeAll(QStringLiteral(LOG_TIKTOK_GIFT_COMMAND)))
        settings.setValue(CFG_LOG_HIDE_CMDS, hidden);
}

inline QStringList migrateLogColumns(QSettings &settings)
{
    QStringList columns = settings.value(CFG_LOG_COLUMNS, DEFAULT_LOG_COLUMNS).toStringList();
    if (!settings.value(CFG_LOG_SOURCE_MIGRATED, false).toBool()) {
        if (!columns.contains(QStringLiteral("Source")))
            columns.append(QStringLiteral("Source"));
        settings.setValue(CFG_LOG_SOURCE_MIGRATED, true);
        settings.setValue(CFG_LOG_COLUMNS, columns);
    }
    if (settings.value(CFG_LOG_COLUMNS_VERSION, 0).toInt() < CURRENT_LOG_COLUMNS_VERSION) {
        if (!columns.contains(QStringLiteral("Platform")))
            columns.prepend(QStringLiteral("Platform"));
        settings.setValue(CFG_LOG_COLUMNS, columns);
        settings.setValue(CFG_LOG_COLUMNS_VERSION, CURRENT_LOG_COLUMNS_VERSION);
    }
    return columns;
}

#endif
