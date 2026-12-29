#pragma once
#include "core/Scene.h"
#include <QLockFile>
#include <memory>

namespace aas {
// Autosave copies in their own folder. A lock file tells a running instance's
// copy apart from one left behind by a crash.
class RecoveryStore {
public:
    struct Entry { QString file, original; };  // original is empty if never saved
    explicit RecoveryStore(const QString& folder);
    Result<bool> write(const std::vector<Scene>& scenes, const QString& original);
    void discard();                       // this instance's copy
    std::vector<Entry> orphans() const;   // copies nobody owns
    static void remove(const Entry& entry);
private:
    QString m_folder, m_base;
    std::unique_ptr<QLockFile> m_lock;
};
// Keeps path.bak1 (newest) to path.bak3 beside the project, so asset links still work.
void rotateBackups(const QString& path);
}
