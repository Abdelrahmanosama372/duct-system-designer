#include "autocad/database/ManualSections.h"
#include "autocad/ui/platform/ObjectArx.h"

#include "acdocman.h"
#include "acgi.h"
#include "acgitransient.h"
#include "adscodes.h"
#include "autocad/ui/model/ManualSectionGeneration.h"
#include "autocad/ui/model/ManualSectionPreviewGeometry.h"
#include "autocad/ui/model/ManualSectionSelection.h"
#include "autocad/ui/style/Theme.h"
#include "dbsymtb.h"
#include "dbxutil.h"
#include "drawable.h"
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>

namespace Autocad::ManualSections {
namespace {
using ManualSectionSelection::Handle;
using ManualSectionSelection::Point;
using ManualSectionSelection::Region;
using ManualSectionSelection::Status;
constexpr COLORREF boundaryColor = RGB(66, 174, 181); // Brighter dashed perimeter #42AEB5.
constexpr COLORREF sectionColor = RGB(49, 140, 150);  // Muted teal arrows and label #318C96.
constexpr int transientOrder = 129;

// ObjectARX display/capture calls can dispatch window messages synchronously.
// Never re-enter section interaction while its owning state is being changed.
unsigned interactionDepth = 0, redrawSuppression = 0;

struct InteractionScope {
    InteractionScope() {
        ++interactionDepth;
    }

    ~InteractionScope() {
        --interactionDepth;
    }
};

struct SuppressRedraw {
    SuppressRedraw() {
        ++redrawSuppression;
    }

    ~SuppressRedraw() {
        --redrawSuppression;
    }
};

void refresh_display() {
    if (!redrawSuppression)
        acedUpdateDisplay();
}

AcGePoint3d ge(Point p) {
    return {p.x, p.y, p.z};
}

Point point(const AcGePoint3d &p) {
    return {p.x, p.y, p.z};
}

namespace Appearance = ManualSectionSelection::Appearance;
using Appearance::HandlePair;
using Appearance::Triangle;

struct ViewState {
    bool perspective = false;
    Point camera, viewDirection;
    std::array<HandlePair, 3> grips;
};

// A local pixel frame gives the markers a fixed screen size even in perspective.
// Only their anchor and projected orientation follow the region geometry.
struct PixelFrame {
    const AcGiViewport *projection;
    AcGeMatrix3d toEye, toWorld;
    AcGePoint3d anchor;
    AcGePoint2d density;

    PixelFrame(AcGiViewport &viewport, Point position) : projection(&viewport) {
        viewport.getWorldToEyeTransform(toEye);
        viewport.getEyeToWorldTransform(toWorld);
        anchor = ge(position).transformBy(toEye);
        viewport.getNumPixelsInUnitSquare(ge(position), density, true);
        // ObjectARX returns vertical density in X and horizontal density in Y.
        std::swap(density.x, density.y);
        density.x = std::isfinite(density.x) ? (std::max)(std::abs(density.x), 1e-9) : 1;
        density.y = std::isfinite(density.y) ? (std::max)(std::abs(density.y), 1e-9) : 1;
    }

    Point World(Point pixels) const {
        AcGePoint3d p(anchor.x + pixels.x / density.x, anchor.y + pixels.y / density.y, anchor.z);
        return point(p.transformBy(toWorld));
    }

    Point Pixels(Point world) const {
        const auto project = [&](Point p) {
            auto eye = ge(p).transformBy(toEye);
            if (projection->isPerspective())
                projection->doPerspective(eye);
            return eye;
        };
        const auto origin = project(World({0, 0, 0}));
        const auto horizontal = project(World({1, 0, 0}));
        const auto vertical = project(World({0, 1, 0}));
        const auto p = project(world);
        return {(p.x - origin.x) / (horizontal.x - origin.x), (p.y - origin.y) / (vertical.y - origin.y), 0};
    }

    Point Direction(Point worldDirection) const {
        AcGeVector3d vector(worldDirection.x, worldDirection.y, worldDirection.z);
        vector.transformBy(toEye);
        if (projection->isPerspective()) {
            auto first = anchor;
            auto second = anchor + vector * (10 / (std::max)(density.x, density.y));
            if (projection->doPerspective(first) && projection->doPerspective(second))
                vector = second - first;
        }
        const Point projected{vector.x * density.x, vector.y * density.y, 0};
        return projected.Dot(projected) > 1e-16 ? projected.Unit() : Point{1, 0, 0};
    }

    Triangle WorldTriangle(const Triangle &pixels) const {
        return {World(pixels[0]), World(pixels[1]), World(pixels[2])};
    }
};

// One nonpersistent drawable: fill pixels, border, labels and markers exist only
// in memory. Rounded presentation never changes the rectangular sizing geometry.
class Preview final : public AcGiDrawable {
    mutable std::mutex mutex;
    Region region;
    CString name;
    double unitsPerMm = 1;
    AcDbObjectId layer;
    AcGiTextStyle labelStyle;
    int hovered = -1, dragged = -1;
    bool editable = true;
    std::map<int, ViewState> views;
    static constexpr unsigned imageSize = 256;
    std::vector<AcGiPixelBGRA32> fillPixels;

    struct Label {
        CString caption;
        std::array<Point, 4> background;
        std::vector<AcGePoint3d> roundedBackground;
        Point baseline;
        AcGeVector3d normal, direction;
        Point minimum, maximum;
    };

    static void ink(AcGiSubEntityTraits &traits, COLORREF value) {
        AcCmEntityColor color;
        color.setRGB(GetRValue(value), GetGValue(value), GetBValue(value));
        traits.setTrueColor(color);
    }

    static void drawTriangle(AcGiViewportDraw &draw, const Triangle &vertices, bool filled) {
        AcGePoint3d points[] = {ge(vertices[0]), ge(vertices[1]), ge(vertices[2]), ge(vertices[0])};
        if (filled) {
            draw.subEntityTraits().setFillType(kAcGiFillAlways);
            draw.geometry().polygon(3, points);
        } else
            draw.geometry().polyline(4, points);
    }

    static Point projected(AcGiViewport &viewport, Point p) {
        AcGeMatrix3d matrix;
        viewport.getWorldToEyeTransform(matrix);
        auto result = ge(p).transformBy(matrix);
        if (viewport.isPerspective())
            viewport.doPerspective(result);
        return point(result);
    }

    void rebuildFill() {
        const double width = region.right - region.left, depth = region.depth,
                     radius = Appearance::CornerRadius(region, unitsPerMm);
        fillPixels.resize(imageSize * imageSize);
        for (unsigned y = 0; y < imageSize; ++y)
            for (unsigned x = 0; x < imageSize; ++x) {
                unsigned covered = 0;
                for (int sy = 0; sy < 2; ++sy)
                    for (int sx = 0; sx < 2; ++sx) {
                        const double u = (x + (sx + .5) * .5) * width / imageSize;
                        const double v = (y + (sy + .5) * .5) * depth / imageSize;
                        if (Appearance::InsideRoundedRectangle(u, v, width, depth, radius))
                            ++covered;
                    }
                fillPixels[y * imageSize + x].setRGBA(49, 140, 150,
                                                      static_cast<Adesk::UInt8>(Appearance::FillAlpha * covered / 4));
            }
    }

    void drawFill(AcGiViewportDraw &draw) const {
        const auto corners = region.Corners();
        AcGiImageBGRA32 image(imageSize, imageSize, const_cast<AcGiPixelBGRA32 *>(fillPixels.data()));
        // Per-pixel 8-bit alpha remains translucent in 2D wireframe; a polygon's
        // entity-trait transparency is not consistently supported there.
        auto &traits = draw.subEntityTraits();
        const auto previousFlags = traits.drawFlags();
        // The raster frame otherwise draws a continuous rectangle over the
        // straight portions of our explicitly dashed perimeter.
        traits.setDrawFlags(previousFlags | AcGiSubEntityTraits::kDrawNoImageFrame);
        draw.geometry().image(image, ge(corners[0]), ge(corners[1]) - ge(corners[0]), ge(corners[3]) - ge(corners[0]),
                              AcGiGeometry::kTransparency8Bit);
        traits.setDrawFlags(previousFlags);
    }

    Label makeLabel(AcGiViewport &viewport) {
        const auto corners = region.Corners();
        std::array<Point, 4> midpoints, screenMidpoints;
        for (int i = 0; i < 4; ++i) {
            midpoints[i] = (corners[i] + corners[(i + 1) % 4]) * .5;
            screenMidpoints[i] = projected(viewport, midpoints[i]);
        }
        // Billboard at the actual edge midpoint, not an inset corner or the
        // rectangle center. Its background straddles that boundary equally.
        PixelFrame frame(viewport, midpoints[Appearance::TopBoundaryEdge(screenMidpoints)]);
        labelStyle.setTextSize(12 / frame.density.y);
        Label label;
        label.caption = name.IsEmpty() ? CString(L"Section") : name;
        AcGePoint2d minimum, maximum;
        if (labelStyle.extentsBox(label.caption, true, label.caption.GetLength(), true, minimum, maximum) !=
            Acad::eOk) {
            minimum = {0, 0};
            maximum = {label.caption.GetLength() * 7 / frame.density.x, 12 / frame.density.y};
        }
        const double width = (maximum.x - minimum.x) * frame.density.x + 12;
        const double height = (std::max)(12.0, (maximum.y - minimum.y) * frame.density.y) + 8;
        const double x = -width * .5, y = -height * .5;
        label.background = {frame.World({x, y + height, 0}), frame.World({x + width, y + height, 0}),
                            frame.World({x + width, y, 0}), frame.World({x, y, 0})};
        // A 4.5-pixel presentation radius leaves the label anchor, bounding box,
        // text placement, and boundary interruption exactly as before.
        const double radius = (std::min)({4.5, width * .5, height * .5});
        const std::array<Point, 4> centers = {
            Point{x + radius, y + radius, 0}, Point{x + width - radius, y + radius, 0},
            Point{x + width - radius, y + height - radius, 0}, Point{x + radius, y + height - radius, 0}};
        label.roundedBackground.reserve(36);
        for (int corner = 0; corner < 4; ++corner)
            for (int step = 0; step <= 8; ++step) {
                const double angle = std::numbers::pi + (corner + step / 8.0) * std::numbers::pi * .5;
                const auto p = centers[corner] + Point{radius * std::cos(angle), radius * std::sin(angle), 0};
                label.roundedBackground.push_back(ge(frame.World(p)));
            }
        label.baseline = frame.World({x + 6 - minimum.x * frame.density.x, y + 4 - minimum.y * frame.density.y, 0});
        label.normal = AcGeVector3d::kZAxis;
        label.normal.transformBy(frame.toWorld);
        label.direction = AcGeVector3d::kXAxis;
        label.direction.transformBy(frame.toWorld);
        label.minimum = label.maximum = projected(viewport, label.background[0]);
        for (const auto &p : label.background) {
            const auto v = projected(viewport, p);
            label.minimum.x = (std::min)(label.minimum.x, v.x);
            label.minimum.y = (std::min)(label.minimum.y, v.y);
            label.maximum.x = (std::max)(label.maximum.x, v.x);
            label.maximum.y = (std::max)(label.maximum.y, v.y);
        }
        return label;
    }

    static bool behindLabel(AcGiViewport &viewport, Point a, Point b, const Label &label) {
        if (label.caption.IsEmpty())
            return false;
        a = projected(viewport, a);
        b = projected(viewport, b);
        return (std::max)(a.x, b.x) >= label.minimum.x && (std::min)(a.x, b.x) <= label.maximum.x &&
               (std::max)(a.y, b.y) >= label.minimum.y && (std::min)(a.y, b.y) <= label.maximum.y;
    }

    void drawBoundary(AcGiViewportDraw &draw, const Label &label) const {
        const auto contour = Appearance::RoundedBoundary(region, unitsPerMm);
        const auto corners = region.Corners();
        PixelFrame frame(draw.viewport(), (corners[0] + corners[2]) * .5);
        std::vector<Point> screen;
        screen.reserve(contour.size());
        for (const auto &p : contour)
            screen.push_back(frame.Pixels(p));
        for (const auto &[a, b] : Appearance::DashedBoundary(contour, screen)) {
            if (!behindLabel(draw.viewport(), a, b, label)) {
                AcGePoint3d ends[] = {ge(a), ge(b)};
                draw.geometry().polyline(2, ends);
            }
        }
    }

    void drawLabel(AcGiViewportDraw &draw, const Label &label) {
        if (label.caption.IsEmpty())
            return;
        ink(draw.subEntityTraits(), sectionColor);
        draw.subEntityTraits().setFillType(kAcGiFillAlways);
        draw.geometry().polygon(static_cast<Adesk::UInt32>(label.roundedBackground.size()),
                                label.roundedBackground.data());
        ink(draw.subEntityTraits(), RGB(255, 255, 255));
        draw.geometry().text(ge(label.baseline), label.normal, label.direction, label.caption,
                             label.caption.GetLength(), true, labelStyle);
    }

protected:
    Adesk::UInt32 subSetAttributes(AcGiDrawableTraits *) override {
        return kDrawableViewDependentViewportDraw | kDrawableNotPlottable;
    }

    Adesk::Boolean subWorldDraw(AcGiWorldDraw *) override {
        return Adesk::kFalse;
    }

    void subViewportDraw(AcGiViewportDraw *draw) override {
        std::lock_guard lock(mutex);
        auto &viewport = draw->viewport();
        if (layer.isNull() || layer.isErased() || !viewport.layerVisible(layer)) {
            views.erase(viewport.acadWindowId());
            return;
        }
        auto &traits = draw->subEntityTraits();
        traits.setLayer(layer);
        drawFill(*draw);
        const auto label = makeLabel(viewport);
        ink(traits, boundaryColor);
        drawBoundary(*draw, label);
        const auto corners = region.Corners();
        ink(traits, sectionColor);
        // Each endpoint is the tail of a short shaft and a separate arrowhead.
        for (int endpoint = 0; endpoint < 2; ++endpoint) {
            PixelFrame frame(viewport, corners[endpoint]);
            const auto arrow = Appearance::DirectionArrow(frame.Direction(region.Side()));
            AcGePoint3d shaft[] = {ge(frame.World(arrow.shaftStart)), ge(frame.World(arrow.shaftEnd))};
            draw->geometry().polyline(2, shaft);
            drawTriangle(*draw, frame.WorldTriangle(arrow.head), true);
        }
        ViewState view;
        AcGePoint3d camera;
        viewport.getCameraLocation(camera);
        view.camera = point(camera);
        const auto direction = viewport.viewDir();
        view.viewDirection = {direction.x, direction.y, direction.z};
        view.perspective = viewport.isPerspective() != 0;
        const auto centers = region.Handles();
        for (int i = 0; editable && i < 3; ++i) {
            PixelFrame frame(viewport, centers[i]);
            const auto pair = Appearance::PairedHandle(frame.Direction(region.HandleDirection(static_cast<Handle>(i))));
            ink(traits, i == dragged ? UiStyle::Green : (i == hovered ? UiStyle::Blue : UiStyle::Bright));
            for (int half = 0; half < 2; ++half) {
                view.grips[i][half] = frame.WorldTriangle(pair[half]);
                drawTriangle(*draw, view.grips[i][half], i == hovered || i == dragged);
            }
        }
        drawLabel(*draw, label);
        views[viewport.acadWindowId()] = view;
    }

public:
    Preview(Region value, AcDbObjectId layerId, CString sectionName, double units, bool editing = true)
        : region(value), name(std::move(sectionName)), unitsPerMm(units), layer(layerId), editable(editing) {
        using namespace Autodesk::AutoCAD::PAL::FontUtils;
        labelStyle.setFont(Fonts::Face(FW_MEDIUM), false, false, kDefaultCharset, FontPitch::kVariable,
                           FontFamily::kSwiss);
        labelStyle.loadStyleRec();
        rebuildFill();
    }

    Adesk::Boolean isPersistent() const override {
        return Adesk::kFalse;
    }

    AcDbObjectId id() const override {
        return AcDbObjectId::kNull;
    }

    void Update(Region value, int hover, int drag, CString sectionName, double units, bool editing = true) {
        {
            std::lock_guard lock(mutex);
            const bool resized = region.right - region.left != value.right - value.left ||
                                 region.depth != value.depth || unitsPerMm != units;
            region = value;
            editable = editing;
            unitsPerMm = units;
            name = std::move(sectionName);
            hovered = hover;
            dragged = drag;
            views.clear();
            if (resized)
                rebuildFill();
        }
        AcArray<int> viewportIds;
        if (auto *manager = acgiGetTransientManager())
            manager->updateTransient(this, viewportIds);
        refresh_display();
    }

    std::optional<ViewState> View(int number) {
        std::lock_guard lock(mutex);
        const auto found = views.find(number);
        return found == views.end() ? std::nullopt : std::optional<ViewState>(found->second);
    }
};

struct Workflow {
    HWND owner = nullptr;
    AcApDocument *document = nullptr;
    AcDbObjectId space, layer;
    std::uint64_t token = 0;
    int direction = 1, hover = -1;
    bool busy = false;
    std::optional<Region> region;
    CString message, name;
    double unitsPerMm = 1;
    std::wstring savedPath;
};

struct Drag {
    Region original;
    Handle handle;
    Point start, center;
    int viewport;
    HWND view;
};

std::optional<Workflow> workflow;
std::optional<Drag> drag;
std::unique_ptr<Preview> preview;

struct SavedOverlay {
    Workflow state;
    std::unique_ptr<Preview> drawable;
};

std::map<std::wstring, SavedOverlay> savedOverlays;
SavedChangedHandler savedChanged = nullptr;
bool editingEnabled = true;
void deactivate_saved();
void hide_saved(const std::wstring &path);

std::uint64_t nextToken = 0, executingToken = 0;
bool registered = false;
HCURSOR previousCursor = nullptr;
bool cursorOverridden = false;

void notify() {
    if (workflow && workflow->savedPath.empty() && ::IsWindow(workflow->owner))
        ::PostMessage(workflow->owner, ManualSectionSelection::Changed, 0, 0);
}

void restore_cursor() {
    if (cursorOverridden) {
        ::SetCursor(previousCursor);
        previousCursor = nullptr;
        cursorOverridden = false;
    }
}

void end_capture() {
    if (drag) {
        const HWND view = drag->view;
        drag.reset();
        if (::GetCapture() == view)
            ::ReleaseCapture();
    }
    restore_cursor();
}

void erase_drawable(std::unique_ptr<Preview> drawable) {
    if (!drawable)
        return;
    AcArray<int> views;
    if (auto *manager = acgiGetTransientManager())
        manager->eraseTransient(drawable.get(), views);
    // Ownership remains local until removal has returned; callbacks cannot find
    // the drawable in preview/savedOverlays and attempt to erase it a second time.
}

void erase_preview() {
    erase_drawable(std::move(preview));
}

void clear(HWND owner) {
    InteractionScope interaction;
    if (!workflow || (owner && workflow->owner != owner))
        return;
    if (!workflow->savedPath.empty()) {
        deactivate_saved();
        return;
    }
    auto previous = std::move(*workflow);
    workflow.reset();
    end_capture();
    if (previous.busy && executingToken == previous.token && acDocManager->mdiActiveDocument() == previous.document)
        acDocManager->sendStringToExecute(previous.document, L"\x03\x03", true, false, false);
    erase_preview();
    if (::IsWindow(previous.owner))
        ::PostMessage(previous.owner, ManualSectionSelection::Changed, 0, 0);
    refresh_display();
}

bool current() {
    return workflow && workflow->document && ::IsWindow(workflow->owner) &&
           acDocManager->mdiActiveDocument() == workflow->document &&
           workflow->document->database()->currentSpaceId() == workflow->space &&
           (!workflow->region || (!workflow->layer.isNull() && !workflow->layer.isErased()));
}

Status status(HWND owner) {
    if (!workflow || workflow->owner != owner || !workflow->savedPath.empty())
        return {};
    return {workflow->busy, workflow->region.has_value(), workflow->message};
}

void show_preview() {
    InteractionScope interaction;
    if (!workflow || !workflow->region)
        return;
    if (!preview) {
        auto candidate =
            std::make_unique<Preview>(*workflow->region, workflow->layer, workflow->name, workflow->unitsPerMm);
        AcArray<int> views;
        auto *manager = acgiGetTransientManager();
        if (!manager || !manager->addTransient(candidate.get(), kAcGiDirectShortTerm, transientOrder, views))
            throw std::runtime_error("Could not display the manual section region.");
        preview = std::move(candidate);
    }
    if (!workflow->savedPath.empty())
        savedOverlays.at(workflow->savedPath).state = *workflow;
    preview->Update(*workflow->region, workflow->hover, drag ? static_cast<int>(drag->handle) : -1, workflow->name,
                    workflow->unitsPerMm);
}

void change_direction(HWND owner, int direction) {
    InteractionScope interaction;
    if (!workflow || workflow->owner != owner || !workflow->savedPath.empty())
        return;
    if (!current()) {
        clear(owner);
        return;
    }
    if (workflow->direction == direction)
        return;
    end_capture();
    workflow->direction = direction;
    if (workflow->region) {
        workflow->region->direction = direction;
        workflow->hover = -1;
        show_preview();
    }
}

void change_name(HWND owner, const CString &value) {
    InteractionScope interaction;
    if (!workflow || workflow->owner != owner || !workflow->savedPath.empty())
        return;
    CString name = value;
    name.Trim();
    if (workflow->name == name)
        return;
    workflow->name = name;
    if (workflow->region) {
        if (current())
            show_preview();
        else
            clear(owner);
    }
}

bool request(HWND owner, int direction) {
    InteractionScope interaction;
    if (workflow && !workflow->savedPath.empty())
        deactivate_saved();
    if (workflow && workflow->busy)
        return false;
    auto *document = acDocManager->mdiActiveDocument();
    if (workflow && (workflow->owner != owner || workflow->document != document))
        clear(nullptr);
    if (!workflow)
        workflow = Workflow{};
    workflow->owner = owner;
    workflow->document = document;
    workflow->direction = direction;
    if (!registered || !document) {
        workflow->message =
            document ? L"Section interaction is unavailable." : L"Open a drawing before defining a section.";
        notify();
        return false;
    }
    end_capture();
    workflow->space = document->database()->currentSpaceId();
    workflow->busy = true;
    workflow->token = ++nextToken;
    workflow->message = L"Specify the first and second section points in the drawing.";
    notify();
    if (acDocManager->sendStringToExecute(document, L"_DSD_SELECT_SECTION_REGION ", true, false, false) != Acad::eOk) {
        workflow->busy = false;
        workflow->message = L"Could not start section region selection.";
        notify();
        return false;
    }
    return true;
}

// Only a layer definition is added. There is no boundary entity, XData,
// extension dictionary, NOD entry or persisted section-region record.
AcDbObjectId ensure_layer(AcDbDatabase &database) {
    AcDbLayerTable *table = nullptr;
    if (database.getLayerTable(table, AcDb::kForRead) != Acad::eOk)
        throw std::runtime_error("Could not read drawing layers.");
    const auto close = [](AcDbLayerTable *value) {
        if (value)
            value->close();
    };
    std::unique_ptr<AcDbLayerTable, decltype(close)> tableGuard(table, close);
    AcDbObjectId id;
    if (table->has(L"DSD_Manual_Sections")) {
        if (table->getAt(L"DSD_Manual_Sections", id) != Acad::eOk)
            throw std::runtime_error("Could not find manual section layer.");
        AcDbLayerTableRecord *existing = nullptr;
        if (acdbOpenObject(existing, id, AcDb::kForRead) != Acad::eOk)
            throw std::runtime_error("Could not read manual section layer.");
        const bool hidden = existing->isOff() || existing->isFrozen();
        existing->close();
        if (hidden)
            throw std::runtime_error("Turn on and thaw DSD_Manual_Sections before defining a section.");
        return id;
    }
    if (table->upgradeOpen() != Acad::eOk)
        throw std::runtime_error("Could not create manual section layer.");
    auto layer = std::make_unique<AcDbLayerTableRecord>();
    layer->setName(L"DSD_Manual_Sections");
    AcCmColor color;
    color.setRGB(49, 140, 150);
    layer->setColor(color);
    layer->setIsPlottable(false);
    if (table->add(id, layer.get()) != Acad::eOk)
        throw std::runtime_error("Could not create manual section layer.");
    layer.release()->close();
    return id;
}

Point to_world(const ads_point ucsPoint) {
    resbuf ucs{}, wcs{};
    ucs.restype = wcs.restype = RTSHORT;
    ucs.resval.rint = 1;
    wcs.resval.rint = 0;
    ads_point world{};
    if (acedTrans(ucsPoint, &ucs, &wcs, 0, world) != RTNORM)
        throw std::runtime_error("Could not transform section points.");
    return {world[0], world[1], world[2]};
}

std::optional<Point> on_plane(CPoint pixel, int viewport) {
    if (!preview || !workflow || !workflow->region)
        return std::nullopt;
    const auto view = preview->View(viewport);
    if (!view)
        return std::nullopt;
    acedDwgPoint raw{};
    if (!acedCoordFromPixelToWorld(viewport, pixel, raw))
        return std::nullopt;
    const Point origin{raw[0], raw[1], raw[2]};
    const Point ray = view->perspective ? origin - view->camera : view->viewDirection;
    const auto &region = *workflow->region;
    const double denominator = ray.Dot(region.normal);
    const double rayLength = std::sqrt(ray.Dot(ray));
    if (!std::isfinite(denominator) || std::abs(denominator) < (std::max)(1e-12, rayLength * 1e-8))
        return std::nullopt;
    const Point result = origin + ray * ((region.origin - origin).Dot(region.normal) / denominator);
    return result.Finite() ? std::optional<Point>(result) : std::nullopt;
}

std::optional<CPoint> pixel(Point world, int viewport) {
    acedDwgPoint source = {world.x, world.y, world.z};
    CPoint result;
    return acedCoordFromWorldToPixel(viewport, source, result) ? std::optional<CPoint>(result) : std::nullopt;
}

int hit(CPoint cursor, int viewport) {
    if (!preview)
        return -1;
    const auto view = preview->View(viewport);
    if (!view)
        return -1;
    for (int i = 0; i < 3; ++i) {
        for (const auto &half : view->grips[i]) {
            std::array<CPoint, 3> projected;
            bool valid = true;
            for (int j = 0; j < 3; ++j) {
                const auto p = pixel(half[j], viewport);
                if (!p) {
                    valid = false;
                    break;
                }
                projected[j] = *p;
            }
            if (!valid)
                continue;
            const auto cross = [](CPoint a, CPoint b, CPoint p) {
                return double(b.x - a.x) * (p.y - a.y) - double(b.y - a.y) * (p.x - a.x);
            };
            const double a = cross(projected[0], projected[1], cursor), b = cross(projected[1], projected[2], cursor),
                         c = cross(projected[2], projected[0], cursor);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) {
                if (std::abs(cross(projected[0], projected[1], projected[2])) > 2)
                    return i;
            }
            // A small pick tolerance around thin or oblique outline grips.
            for (int j = 0; j < 3; ++j) {
                const CPoint p = projected[j], q = projected[(j + 1) % 3];
                const double dx = q.x - p.x, dy = q.y - p.y;
                const double length = dx * dx + dy * dy;
                const double t =
                    length > 0 ? std::clamp(((cursor.x - p.x) * dx + (cursor.y - p.y) * dy) / length, 0.0, 1.0) : 0;
                if (std::hypot(cursor.x - p.x - t * dx, cursor.y - p.y - t * dy) <= 4)
                    return i;
            }
        }
    }
    return -1;
}

void hover(int handle) {
    if (workflow && workflow->hover != handle) {
        workflow->hover = handle;
        show_preview();
    }
    if (handle < 0)
        restore_cursor();
    else {
        const HCURSOR old = ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
        if (!cursorOverridden) {
            previousCursor = old;
            cursorOverridden = true;
        }
    }
}

void finish_drag(bool cancelled) {
    InteractionScope interaction;
    if (!drag || !workflow)
        return;
    if (cancelled)
        workflow->region = drag->original;
    end_capture();
    workflow->hover = -1;
    show_preview();
    workflow->message = cancelled ? L"Resize cancelled; previous section size restored."
                                  : L"Section region selected. Drag a handle to resize.";
    notify();
    if (!cancelled && !workflow->savedPath.empty() && savedChanged) {
        const auto path = workflow->savedPath;
        const auto owner = workflow->owner;
        const Selection snapshot{*workflow->region, workflow->unitsPerMm, workflow->document, workflow->space};
        savedChanged(owner, path, snapshot);
    }
}

void deactivate_saved() {
    InteractionScope interaction;
    if (!workflow || workflow->savedPath.empty())
        return;
    if (drag)
        workflow->region = drag->original;
    end_capture();
    auto previous = std::move(*workflow);
    workflow.reset();
    const auto found = savedOverlays.find(previous.savedPath);
    if (found == savedOverlays.end()) {
        erase_preview();
        return;
    }
    previous.hover = -1;
    found->second.state = std::move(previous);
    found->second.drawable = std::move(preview);
    const auto &saved = found->second;
    if (saved.drawable)
        saved.drawable->Update(*saved.state.region, -1, -1, saved.state.name, saved.state.unitsPerMm, false);
}

void hide_saved(const std::wstring &path) {
    InteractionScope interaction;
    // Extract before calling ObjectARX. Removal must never redraw/re-register an
    // active overlay or leave map iterators/references exposed to nested messages.
    const auto key = path;
    auto removed = savedOverlays.extract(key);
    std::unique_ptr<Preview> active;
    if (workflow && workflow->savedPath == key) {
        end_capture();
        active = std::move(preview);
        workflow.reset();
    }
    erase_drawable(std::move(active));
    if (!removed.empty())
        erase_drawable(std::move(removed.mapped().drawable));
    refresh_display();
}

void activate_saved(const std::wstring &path) {
    InteractionScope interaction;
    if (workflow && workflow->savedPath.empty())
        return; // Finish/cancel a new cut first.
    if (workflow && workflow->savedPath == path)
        return;
    deactivate_saved();
    auto &saved = savedOverlays.at(path);
    workflow = saved.state;
    preview = std::move(saved.drawable);
    show_preview();
}

std::wstring pick_saved(CPoint cursor, int viewport) {
    auto *doc = acDocManager->mdiActiveDocument();
    if (!doc)
        return {};
    std::wstring best;
    double bestScore = 1e100;
    for (const auto &[path, saved] : savedOverlays) {
        if (saved.state.document != doc || saved.state.space != doc->database()->currentSpaceId())
            continue;
        auto *drawable = (workflow && workflow->savedPath == path) ? preview.get() : saved.drawable.get();
        if (!drawable || !drawable->View(viewport))
            continue;
        const auto corners = saved.state.region->Corners();
        std::array<CPoint, 4> points;
        bool projected = true;
        for (int i = 0; i < 4; ++i) {
            const auto p = pixel(corners[i], viewport);
            if (!p) {
                projected = false;
                break;
            }
            points[i] = *p;
        }
        if (!projected)
            continue;
        bool positive = false, negative = false;
        double distance = 1e100, twiceArea = 0;
        for (int i = 0; i < 4; ++i) {
            const auto a = points[i], b = points[(i + 1) % 4];
            const double dx = b.x - a.x, dy = b.y - a.y;
            const double cross = dx * (cursor.y - a.y) - dy * (cursor.x - a.x);
            positive |= cross > 0;
            negative |= cross < 0;
            twiceArea += double(a.x) * b.y - double(b.x) * a.y;
            const double length = dx * dx + dy * dy;
            const double t =
                length > 0 ? std::clamp(((cursor.x - a.x) * dx + (cursor.y - a.y) * dy) / length, 0.0, 1.0) : 0;
            distance = (std::min)(distance, std::hypot(cursor.x - a.x - t * dx, cursor.y - a.y - t * dy));
        }
        if (std::abs(twiceArea) < 8 || ((positive && negative) && distance > 6))
            continue;
        // Prefer a nearby boundary; nested rectangles otherwise favor the smaller region.
        const double score = distance <= 6 ? distance : 1000 + std::abs(twiceArea) * 1e-6;
        if (score < bestScore) {
            bestScore = score;
            best = path;
        }
    }
    return best;
}

void prune_saved_context() {
    InteractionScope interaction;
    auto *doc = acDocManager->mdiActiveDocument();
    std::vector<std::wstring> paths;
    std::vector<HWND> owners;
    for (const auto &[path, saved] : savedOverlays)
        if (!doc || saved.state.document != doc || saved.state.space != doc->database()->currentSpaceId()) {
            paths.push_back(path);
            owners.push_back(saved.state.owner);
        }
    for (const auto &path : paths)
        hide_saved(path);
    for (auto owner : owners)
        if (::IsWindow(owner))
            ::PostMessage(owner, ManualSectionGeneration::Changed, 0, 0);
}

bool filter_message(MSG *message) {
    if (interactionDepth)
        return false;
    InteractionScope interaction;
    try {
        prune_saved_context();
        if (!editingEnabled || (workflow && workflow->busy) || (!workflow && savedOverlays.empty()))
            return false;
        if (workflow && !current()) {
            clear(nullptr);
            return false;
        }
        if (drag && ::GetCapture() != drag->view) {
            finish_drag(true);
            return false;
        }
        if (drag) {
            if (message->message == WM_CAPTURECHANGED || message->message == WM_CANCELMODE ||
                (message->message == WM_KEYDOWN && message->wParam == VK_ESCAPE) ||
                message->message == WM_RBUTTONDOWN) {
                finish_drag(true);
                return message->message != WM_CAPTURECHANGED && message->message != WM_CANCELMODE;
            }
            if (message->message == WM_MOUSEMOVE || message->message == WM_LBUTTONUP) {
                POINT location = message->pt;
                ::ScreenToClient(drag->view, &location);
                const auto position = on_plane(CPoint(location), drag->viewport);
                if (position) {
                    const auto operation = *drag;
                    workflow->region = operation.original;
                    workflow->region->Resize(operation.handle, operation.center + *position - operation.start);
                    show_preview();
                }
                if (message->message == WM_LBUTTONUP)
                    finish_drag(false);
                return true;
            }
            return false;
        }
        auto *drawing = acedGetAcadDwgView();
        const HWND window = drawing ? drawing->GetSafeHwnd() : nullptr;
        if (!window)
            return false;
        if (message->message != WM_MOUSEMOVE && message->message != WM_LBUTTONDOWN && message->message != WM_MOUSELEAVE)
            return false;
        if (message->hwnd != window && !::IsChild(window, message->hwnd)) {
            hover(-1);
            return false;
        }
        resbuf active{};
        if (acedGetVar(L"CMDACTIVE", &active) != RTNORM || active.resval.rint != 0) {
            hover(-1);
            return false;
        }
        if (message->message == WM_MOUSELEAVE) {
            hover(-1);
            return false;
        }
        POINT location = message->pt;
        ::ScreenToClient(window, &location);
        const CPoint cursor(location);
        const int viewport = acedGetWinNum(cursor.x, cursor.y);
        int handle = hit(cursor, viewport);
        if (message->message == WM_LBUTTONDOWN && handle < 0 && (!workflow || !workflow->savedPath.empty())) {
            const auto selected = pick_saved(cursor, viewport);
            if (!selected.empty()) {
                activate_saved(selected);
                return true;
            }
            if (workflow && !workflow->savedPath.empty())
                deactivate_saved();
            return false;
        }
        if (handle >= 0) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            ::TrackMouseEvent(&tracking);
        }
        hover(handle);
        if (handle < 0 || message->message != WM_LBUTTONDOWN)
            return false;
        const auto start = on_plane(cursor, viewport);
        if (!start) {
            workflow->message = L"View the section plane at a non-edge-on angle to resize it.";
            notify();
            return true;
        }
        drag = Drag{*workflow->region,
                    static_cast<Handle>(handle),
                    *start,
                    workflow->region->Handles()[handle],
                    viewport,
                    window};
        ::SetFocus(window);
        ::SetCapture(window);
        show_preview();
        return true;
    } catch (const std::exception &error) {
        if (workflow) {
            finish_drag(true);
            workflow->message = CString(error.what());
            notify();
        }
    } catch (CException *error) {
        error->Delete();
        if (workflow)
            finish_drag(true);
    }
    return false;
}

// Release transients while the departing document still owns the graphics
// context. Cleanup must not regenerate graphics during document destruction.
void release_document(AcApDocument *document) {
    InteractionScope interaction;
    SuppressRedraw redraw;
    std::vector<std::wstring> paths;
    for (const auto &[path, saved] : savedOverlays)
        if (saved.state.document == document)
            paths.push_back(path);
    for (const auto &path : paths)
        hide_saved(path);
    if (workflow && workflow->document == document)
        clear(nullptr);
}

class Documents final : public AcApDocManagerReactor {
    void documentToBeDeactivated(AcApDocument *document) override {
        release_document(document);
    }

    void documentToBeDestroyed(AcApDocument *document) override {
        release_document(document);
    }

    void documentBecameCurrent(AcApDocument *document) override {
        InteractionScope interaction;
        SuppressRedraw redraw;
        // Fallback for non-UI current-document changes. Normal MDI switching has
        // already detached the outgoing document's drawables before this point.
        prune_saved_context();
        if (workflow && workflow->document != document)
            clear(nullptr);
    }

} documents;
} // namespace

void Initialize() {
    registered = acedRegisterFilterWinMsg(filter_message);
    ManualSectionSelection::SetHandlers({request, change_direction, clear, status, change_name});
    acDocManager->addReactor(&documents);
}

void Shutdown() {
    ManualSectionSelection::SetHandlers({});
    if (registered)
        acedRemoveFilterWinMsg(filter_message);
    registered = false;
    acDocManager->removeReactor(&documents);
    HideOwned(nullptr);
    savedChanged = nullptr;
    clear(nullptr);
}

std::optional<Selection> Current(HWND owner) {
    if (!current() || workflow->owner != owner || !workflow->savedPath.empty() || workflow->busy || !workflow->region)
        return {};
    return Selection{*workflow->region, workflow->unitsPerMm, workflow->document, workflow->space};
}

void SetSavedChangedHandler(SavedChangedHandler handler) {
    savedChanged = handler;
}

void EnableEditing(bool enabled) {
    editingEnabled = enabled;
}

bool SavedVisible(const std::wstring &path) {
    return savedOverlays.contains(path);
}

void HideSaved(const std::wstring &path) {
    hide_saved(path);
}

void HideOwned(HWND owner) {
    InteractionScope interaction;
    std::vector<std::wstring> paths;
    for (const auto &[path, saved] : savedOverlays)
        if (!owner || saved.state.owner == owner)
            paths.push_back(path);
    for (const auto &path : paths)
        hide_saved(path);
}

void ShowSaved(HWND owner, const std::wstring &path, const CString &name, const Selection &selection, bool activate) {
    InteractionScope interaction;
    if (!selection.document || selection.document != acDocManager->mdiActiveDocument() ||
        selection.space != selection.document->database()->currentSpaceId())
        throw std::runtime_error("Activate the section's source drawing and layout to show its region.");
    const auto layerId = ensure_layer(*selection.document->database());
    const bool wasActive = workflow && workflow->savedPath == path;
    if (wasActive)
        deactivate_saved();
    auto &saved = savedOverlays[path];
    saved.state.owner = owner;
    saved.state.document = selection.document;
    saved.state.space = selection.space;
    saved.state.region = selection.region;
    saved.state.unitsPerMm = selection.units_per_mm;
    saved.state.layer = layerId;
    saved.state.name = name;
    saved.state.savedPath = path;
    saved.state.direction = selection.region.direction;
    if (!saved.drawable) {
        auto drawable =
            std::make_unique<Preview>(selection.region, saved.state.layer, name, selection.units_per_mm, false);
        AcArray<int> views;
        auto *manager = acgiGetTransientManager();
        if (!manager || !manager->addTransient(drawable.get(), kAcGiDirectShortTerm, transientOrder, views)) {
            savedOverlays.erase(path);
            throw std::runtime_error("Could not show saved section region.");
        }
        saved.drawable = std::move(drawable);
    } else
        saved.drawable->Update(selection.region, -1, -1, name, selection.units_per_mm, false);
    if (wasActive || activate)
        activate_saved(path);
    refresh_display();
}

void ExecutePendingPick() {
    InteractionScope interaction;
    if (!workflow || !workflow->busy)
        return;
    const auto token = workflow->token;
    executingToken = token;

    struct ResetToken {
        ~ResetToken() {
            executingToken = 0;
        }
    } resetToken;

    const auto matches = [&]() { return workflow && workflow->token == token && current(); };
    if (!matches()) {
        clear(nullptr);
        return;
    }
    erase_preview();
    try {
        auto *view = acedGetAcadDwgView();
        if (!view)
            throw std::runtime_error("The drawing view is unavailable.");
        view->SetFocus();
        ads_point first{}, second{};
        if (acedGetPoint(nullptr, L"\nSpecify first section-edge point: ", first) != RTNORM || !matches()) {
            if (matches())
                workflow->message = L"Section selection cancelled.";
        } else if (acedGetPoint(first, L"\nSpecify second section-edge point: ", second) != RTNORM || !matches()) {
            if (matches())
                workflow->message = L"Section selection cancelled.";
        } else {
            second[2] = first[2]; // Define the rectangle in the current UCS plane through the first point.
            ads_point above = {first[0], first[1], first[2] + 1};
            const Point origin = to_world(first), end = to_world(second), normal = to_world(above) - origin;
            double unitsPerMm = 1;
            auto &database = *workflow->document->database();
            if (database.insunits() != AcDb::kUnitsUndefined &&
                acdbGetUnitsConversion(AcDb::kUnitsMillimeters, database.insunits(), unitsPerMm) != Acad::eOk)
                throw std::runtime_error("Could not convert the 2000 mm section depth to drawing units.");
            auto candidate = Region::Create(origin, end, normal, 2000 * unitsPerMm, unitsPerMm, workflow->direction);
            const auto layer = ensure_layer(database);
            workflow->unitsPerMm = unitsPerMm;
            workflow->layer = layer;
            workflow->region = candidate;
            workflow->hover = -1;
            workflow->message = L"Section region selected. Drag a side or depth handle to resize.";
        }
    } catch (const std::exception &error) {
        if (matches())
            workflow->message = CString(error.what());
    } catch (CException *error) {
        error->Delete();
        if (matches())
            workflow->message = L"Section selection could not be completed.";
    }
    if (!matches())
        return;
    workflow->busy = false;
    try {
        show_preview();
    } catch (const std::exception &error) {
        workflow->region.reset();
        workflow->message = CString(error.what());
    }
    notify();
}
} // namespace Autocad::ManualSections
