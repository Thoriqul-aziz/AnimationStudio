#include "core/Recovery.h"
#include <QDir>
#include <QFile>
#include <QUuid>

namespace aas {
RecoveryStore::RecoveryStore(const QString& folder)
    : m_folder(folder), m_base(folder + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

Result<bool> RecoveryStore::write(const std::vector<Scene>& scenes, const QString& original) {
    if (!QDir().mkpath(m_folder)) return Result<bool>::fail("Cannot create " + m_folder);
    if (!m_lock) {
        auto lock = std::make_unique<QLockFile>(m_base + ".lock");
        lock->setStaleLockTime(0);  // only a dead process makes a lock stale
        if (!lock->tryLock()) return Result<bool>::fail("Cannot lock the recovery file");
        m_lock = std::move(lock);
    }
    QFile note(m_base + ".path");
    if (!note.open(QIODevice::WriteOnly)) return Result<bool>::fail(note.errorString());
    note.write(original.toUtf8());
    return saveProject(scenes, m_base + ".animproj");
}

void RecoveryStore::discard() {
    remove({m_base + ".animproj", {}});
    m_lock.reset();
}

std::vector<RecoveryStore::Entry> RecoveryStore::orphans() const {
    std::vector<Entry> out;
    const QDir dir(m_folder);
    for (const auto& name : dir.entryList({"*.animproj"}, QDir::Files, QDir::Time)) {
        const QString file = dir.filePath(name), base = file.chopped(9);
        QLockFile lock(base + ".lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) continue;  // another instance is using it
        QFile note(base + ".path");
        const bool readable = note.open(QIODevice::ReadOnly);
        out.push_back({file, readable ? QString::fromUtf8(note.readAll()) : QString()});
    }
    return out;
}

void RecoveryStore::remove(const Entry& entry) {
    QFile::remove(entry.file);
    QFile::remove(entry.file.chopped(9) + ".path");
}

void rotateBackups(const QString& path) {
    if (!QFile::exists(path)) return;
    const auto name = [&](int n) { return path + ".bak" + QString::number(n); };
    QFile::remove(name(3));
    for (int n = 2; n >= 1; --n) QFile::rename(name(n), name(n + 1));
    QFile::copy(path, name(1));
}
}
