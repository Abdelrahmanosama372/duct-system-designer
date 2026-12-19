#include "autocad/database/SectionProjection.h"
#include "autocad/ui/platform/ObjectArx.h"
#include "dbents.h"
#include <stdexcept>
#ifndef DSD_SECTION_TEST_HLR
Autocad::SectionProjection Autocad::ProjectSection(const std::vector<dsd::application::Model3DSolid> &,
                                                   const dsd::geometry::SectionVolume &) {
    throw std::runtime_error(
        "Section projection requires a build with DSD_ENABLE_SECTION_TEST=ON and the matching HLR SDK.");
}
#else
#include "Hlr.h"
#include "autocad/database/SolidBuilder.h"
#include "dbsol3d.h"
#include "gemat3d.h"
#include <delayimp.h>
#include <map>

namespace Autocad {
namespace {
using namespace dsd::geometry;
#if DSD_HLR_API_VERSION == 25
constexpr char moduleName[] = "AsdkHlrApi25.dbx";
constexpr wchar_t moduleNameW[] = L"AsdkHlrApi25.dbx";
#elif DSD_HLR_API_VERSION == 26
constexpr char moduleName[] = "AsdkHlrApi26.dbx";
constexpr wchar_t moduleNameW[] = L"AsdkHlrApi26.dbx";
#else
#error Unsupported HLR API version
#endif

// Keep SEH in a leaf function without C++ objects requiring unwinding.
HRESULT bind_hlr_imports() {
    __try {
        return __HrLoadAllImportsForDll(moduleName);
    } __except (GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_MOD_NOT_FOUND) ||
                        GetExceptionCode() == VcppException(ERROR_SEVERITY_ERROR, ERROR_PROC_NOT_FOUND)
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        return E_FAIL;
    }
}

void require_hlr() {
    if ((!::GetModuleHandleW(moduleNameW) || !acrxServiceIsRegistered(AsdkHlrApiServiceName)) &&
        !acrxLoadModule(moduleNameW, false))
        throw std::runtime_error(std::string("Could not load ") + moduleName +
                                 ". Install the matching HLR runtime in an AutoCAD support location. "
                                 "The source drawing has not been changed.");
    if (!acrxServiceIsRegistered(AsdkHlrApiServiceName) || FAILED(bind_hlr_imports()))
        throw std::runtime_error(std::string("HLR service/imports unavailable. Check that ") + moduleName +
                                 " matches this AutoCAD release and its dependencies are present.");
    // Leave the module loaded: the delay import table retains its function addresses.
}

void check(Acad::ErrorStatus status, const char *message) {
    if (status != Acad::eOk)
        throw std::runtime_error(std::string(message) + " (AutoCAD status " + std::to_string(status) + ")");
}

AcGePoint3d point(Point3D p) {
    return {p.x, p.y, p.z};
}

AcGeVector3d vector(Vector3D p) {
    return {p.x, p.y, p.z};
}

Point3D point(const AcGePoint3d &p) {
    return {p.x, p.y, p.z};
}

std::unique_ptr<AcDb3dSolid> clip(std::unique_ptr<AcDb3dSolid> solid, const SectionVolume &volume) {
    AcGeMatrix3d transform;
    transform.setToAlignCoordSys(point(volume.to_world({0, 0, 0})), vector(volume.right()), AcGeVector3d::kZAxis,
                                 vector(volume.toward_viewer()), AcGePoint3d::kOrigin, AcGeVector3d::kXAxis,
                                 AcGeVector3d::kYAxis, AcGeVector3d::kZAxis);
    check(solid->transformBy(transform), "Could not transform solid to section frame");
    AcDbExtents bounds;
    check(solid->getGeomExtents(bounds), "Could not measure section source solid");
    const auto overlap = volume.intersect_bounds({point(bounds.minPoint()), point(bounds.maxPoint())});
    if (!overlap)
        return {};
    // Missing vertical bounds are outside this solid's extents, so they do not
    // introduce an artificial cut. Boolean intersection creates actual cut edges.
    const double bottom = volume.bottom().value_or(bounds.minPoint().y - 1);
    const double top = volume.top().value_or(bounds.maxPoint().y + 1);
    auto cutter = BuildSolid(ExtrudedSolid{
        {{0, bottom, 0}, {volume.width(), bottom, 0}, {volume.width(), top, 0}, {0, top, 0}}, {0, 0, -volume.depth()}});
    check(solid->booleanOper(AcDb::kBoolIntersect, cutter.get()), "Could not clip section source solid");
    if (solid->isNull())
        return {};
    check(solid->getGeomExtents(bounds), "Could not measure clipped solid");
    constexpr double tolerance = 1e-5;
    if (bounds.minPoint().x < -tolerance || bounds.maxPoint().x > volume.width() + tolerance ||
        bounds.minPoint().z < -volume.depth() - tolerance || bounds.maxPoint().z > tolerance ||
        bounds.minPoint().y < bottom - tolerance || bounds.maxPoint().y > top + tolerance)
        throw std::runtime_error("Section clipping left geometry outside the section volume");
    return solid;
}

// Own result records explicitly; input solids have their own RAII owners.
// Empty the output array before the SDK collector's destructor sees it.
struct MemoryCollector : AsdkHlrCollector {
    ~MemoryCollector() {
        for (int i = 0; i < mOutputData.logicalLength(); ++i)
            delete mOutputData[i];
        mOutputData.setLogicalLength(0);
    }
};

} // namespace

SectionProjection ProjectSection(const std::vector<dsd::application::Model3DSolid> &definitions,
                                 const dsd::geometry::SectionVolume &volume) {
    require_hlr();
    std::vector<std::unique_ptr<AcDb3dSolid>> solids;
    std::map<const AcDbEntity *, const dsd::application::Model3DSolid *> sources;
    MemoryCollector collector;
    collector.setDeleteState(false);
    for (const auto &definition : definitions) {
        auto solid = clip(BuildSolid(definition.definition), volume);
        if (!solid)
            continue;
        sources.emplace(solid.get(), &definition);
        collector.addEntity(solid.get());
        solids.push_back(std::move(solid));
    }
    SectionProjection output;
    output.retained_solids = solids.size();
    if (solids.empty())
        return output;
    AcGePoint3d target{0, 0, 0};
    AcGeVector3d direction{0, 0, 1};
    AsdkHlrEngine engine{target, direction,
                         kProject | kShowAll | kEntity | kHonorInternals | kHideTangents | kProcessAll | kCleanup};
    check(engine.run(collector), "HLR calculation failed");
    for (int i = 0; i < collector.mOutputData.logicalLength(); ++i) {
        auto *result = collector.mOutputData[i];
        const auto visibility = result->getVisibility();
        if (visibility != AsdkHlrData::kVisible && visibility != AsdkHlrData::kHidden) {
            ++output.suppressed;
            continue;
        }
        const auto source = sources.find(result->getEntity());
        if (source == sources.end() || !result->getResultEntity())
            throw std::runtime_error("HLR did not preserve a result curve's source identity");
        std::unique_ptr<AcDbEntity> curve{AcDbEntity::cast(result->getResultEntity()->clone())};
        if (!curve)
            throw std::runtime_error("Could not copy HLR result curve");
        AcDbExtents bounds;
        check(curve->getGeomExtents(bounds), "Could not measure projected curve");
        if (std::abs(bounds.minPoint().z) > 1e-5 || std::abs(bounds.maxPoint().z) > 1e-5)
            throw std::runtime_error("HLR projection did not produce curves on XY");
        const bool hidden = visibility == AsdkHlrData::kHidden;
        if (hidden)
            ++output.hidden;
        else
            ++output.visible;
        output.curves.push_back({std::move(curve), source->second->layer, source->second->color, hidden});
    }
    return output;
}
} // namespace Autocad
#endif
