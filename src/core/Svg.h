#pragma once
#include "core/Scene.h"
#include <QStringList>

namespace aas {
struct SvgImport {
    std::vector<Shape> shapes;  // editable Bezier paths
    QStringList warnings;       // what was lost or changed
};
Result<SvgImport> importSvg(const QString& path);
Result<bool> exportSvg(const Scene& scene, int frame, const QString& path);
}
