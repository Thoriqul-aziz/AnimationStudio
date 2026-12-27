#include "core/Log.h"
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void redactsSecrets() {
        for (const char* in : {"Authorization: Bearer abc123", "api_key=abc123", R"({"token":"abc123"})"})
            QVERIFY2(!aas::log::redact(in).contains("abc123"), in);
        QCOMPARE(aas::log::redact("frame 12 rendered"), QString("frame 12 rendered"));
    }
    void writesLogFile() {
        QTemporaryDir dir;
        const auto path = aas::log::install(dir.path());
        QVERIFY(path);
        qWarning("secret=hunter2");
        qInstallMessageHandler(nullptr);
        QFile f(path.value());
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto text = f.readAll();
        QVERIFY(text.contains("secret=***") && !text.contains("hunter2"));
    }
};
QTEST_GUILESS_MAIN(TestCore)
#include "test_core.moc"
