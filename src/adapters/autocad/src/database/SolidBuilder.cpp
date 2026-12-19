#include "autocad/database/SolidBuilder.h"
#include "autocad/ui/platform/ObjectArx.h"
#include "dbLoftOptions.h"
#include "dbRevolveOptions.h"
#include "dbSweepOptions.h"
#include "dbpl.h"
#include "dbsol3d.h"
#include "gemat3d.h"
#include <stdexcept>
#include <type_traits>

namespace Autocad {
namespace {
using namespace dsd::geometry;

void check(Acad::ErrorStatus status, const char *message) {
    if (status != Acad::eOk)
        throw std::runtime_error(message);
}

AcGePoint3d point(Point3D p) {
    return {p.x, p.y, p.z};
}

AcGeVector3d vector(Vector3D p) {
    return {p.x, p.y, p.z};
}

template <class Points> std::unique_ptr<AcDbPolyline> profile(const Points &points) {
    auto first = point(points[0]);
    const auto normal = (point(points[1]) - first).crossProduct(point(points[2]) - first).normal();
    const auto transform = AcGeMatrix3d::worldToPlane(normal);
    auto curve = std::make_unique<AcDbPolyline>(static_cast<unsigned>(points.size()));
    check(curve->setNormal(normal), "Invalid solid profile normal");
    curve->setElevation(first.transformBy(transform).z);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto p = point(points[i]).transformBy(transform);
        check(curve->addVertexAt(static_cast<unsigned>(i), {p.x, p.y}), "Could not construct solid profile");
    }
    curve->setClosed(true);
    return curve;
}

} // namespace

std::unique_ptr<AcDb3dSolid> BuildSolid(const SolidDefinition &definition) {
    auto result = std::make_unique<AcDb3dSolid>();
    std::visit(
        [&](const auto &shape) {
            using T = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<T, ExtrudedSolid>) {
                auto curve = profile(shape.profile);
                AcDbSweepOptions options;
                check(result->createExtrudedSolid(curve.get(), vector(shape.direction), options),
                      "Could not extrude 3D component");
            } else if constexpr (std::is_same_v<T, RevolvedSolid>) {
                auto curve = profile(shape.profile);
                AcDbRevolveOptions options;
                check(result->createRevolvedSolid(curve.get(), point(shape.axis_origin), vector(shape.axis_direction),
                                                  shape.angle, 0, options),
                      "Could not revolve 3D elbow");
            } else {
                auto inlet = profile(shape.inlet), outlet = profile(shape.outlet);
                AcArray<AcDbEntity *> sections, guides;
                sections.append(inlet.get());
                sections.append(outlet.get());
                AcDbLoftOptions options;
                options.setRuled(true);
                options.setNoTwist(false);
                check(result->createLoftedSolid(sections, guides, nullptr, options), "Could not loft 3D transition");
            }
        },
        definition);
    return result;
}

} // namespace Autocad
