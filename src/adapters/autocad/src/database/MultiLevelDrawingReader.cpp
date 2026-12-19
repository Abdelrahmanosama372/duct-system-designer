#include "autocad/database/MultiLevelDrawingReader.h"
#include "PersistenceDatabase.h"
#include "dbpl.h"
#include <cmath>

namespace Autocad {
std::vector<dsd::application::LevelBoundary>
MultiLevelDrawingReader::ReadLevels(AcDbDatabase &database, const std::vector<dsd::application::BuildingLevel> &levels,
                                    double scale, bool allow_empty) const {
    using namespace Persistence::detail;
    std::vector<dsd::application::LevelBoundary> result;
    for (const auto &level : levels) {
        if (level.boundary_handle.empty())
            continue;
        const auto id = resolve(database, level.boundary_handle);
        if (id.isNull())
            throw std::invalid_argument("A building level boundary is missing");
        AcDbPolyline *raw = nullptr;
        check(acdbOpenObject(raw, id, AcDb::kForRead), "Could not read building level boundary");

        struct Close {
            void operator()(AcDbPolyline *p) const {
                if (p)
                    p->close();
            }
        };

        std::unique_ptr<AcDbPolyline, Close> poly{raw};
        if (poly->ownerId() != database.currentSpaceId())
            continue;
        dsd::application::SourcePath path;
        path.closed = poly->isClosed();
        for (unsigned i = 0; i < poly->numVerts(); ++i) {
            AcGePoint3d point;
            double bulge = 0;
            check(poly->getPointAt(i, point), "Could not read level boundary vertex");
            check(poly->getBulgeAt(i, bulge), "Could not read level boundary edge");
            path.has_curves |= std::abs(bulge) > 1e-12;
            path.vertices.emplace_back(point.x * scale, point.y * scale);
        }
        result.push_back({level, dsd::application::connection_rectangle(path)});
    }
    if (result.empty() && !allow_empty)
        throw std::invalid_argument("Save building levels and their boundaries in this drawing first");
    return result;
}
} // namespace Autocad
