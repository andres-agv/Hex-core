#pragma once

#include <QDateTime>
#include <QString>
#include <QVariant>

// Cómo se guardan las fechas en `memory.db`. Solo lo usa `MemoryStore`.
namespace hexcore::memory {

inline QString stamp(const QDateTime& when) {
    return (when.isValid() ? when : QDateTime::currentDateTimeUtc()).toUTC().toString(Qt::ISODateWithMs);
}

inline QDateTime parse(const QVariant& value) {
    return value.isNull() ? QDateTime() : QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

}
