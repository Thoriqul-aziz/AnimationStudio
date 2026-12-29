#pragma once
#include "core/Result.h"

namespace aas::log {
// Masks bearer tokens and key/token/secret values.
QString redact(QString text);
// Routes Qt logging to a file; returns the path used.
Result<QString> install(const QString& directory);
}
