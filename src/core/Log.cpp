#include "core/Log.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QRegularExpression>
#include <cstdio>

namespace aas::log {
namespace {
QFile file;
QMutex mutex;
void handler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    const QString line = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) + ' '
        + qFormatLogMessage(type, ctx, redact(msg)) + '\n';
    QMutexLocker lock(&mutex);
    file.write(line.toUtf8());
    file.flush();
    std::fputs(line.toUtf8().constData(), stderr);
}
}

QString redact(QString text) {
    static const QRegularExpression re(
        R"re((bearer\s+|(?:api[_-]?key|token|secret)["']?\s*[:=]\s*["']?)[^\s"'&,}]+)re",
        QRegularExpression::CaseInsensitiveOption);
    return text.replace(re, "\\1***");
}

Result<QString> install(const QString& directory) {
    if (!QDir().mkpath(directory))
        return Result<QString>::fail("Cannot create log folder: " + directory);
    QMutexLocker lock(&mutex);
    file.close();
    file.setFileName(QDir(directory).filePath("studio.log"));
    if (file.size() > 5 * 1024 * 1024) {  // keep one previous log
        QFile::remove(file.fileName() + ".1");
        QFile::copy(file.fileName(), file.fileName() + ".1");
        file.resize(0);
    }
    if (!file.open(QIODevice::Append))
        return Result<QString>::fail(file.errorString());
    qSetMessagePattern("[%{type}] %{category}: %{message}");
    qInstallMessageHandler(handler);
    return Result<QString>::ok(file.fileName());
}
}
