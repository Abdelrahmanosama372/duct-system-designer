#include "application/network_persistence.hpp"
#include "autocad/ui/model/AnalysisLocateView.h"
#include "autocad/ui/model/ApplicationSession.h"
#include "autocad/ui/model/ManualSectionGeneration.h"
#include "autocad/ui/model/ManualSectionPreviewGeometry.h"
#include "autocad/ui/model/ManualSectionSelection.h"
#include "autocad/ui/model/TerminalPropertySequence.h"
#include "autocad/ui/panels/AnalysisPanel.h"
#include "autocad/ui/panels/DrawingGenerationPanel.h"
#include "autocad/ui/panels/NetworkPanel.h"
#include "autocad/ui/panels/ProjectInformationPanel.h"
#include "autocad/ui/panels/PropertiesPanel.h"
#include "autocad/ui/panels/ReportsPanel.h"
#include <afxcmn.h>
#include <afxext.h>
#include <afxwin.h>
#include <atlimage.h>
#include <cstdio>
#include <stdexcept>

namespace {
void *simulatedDrawing = nullptr;

void *DrawingKeyFixture() {
    return simulatedDrawing;
}

void AddRegistrationInputs(dsd::application::DuctNetwork &network) {
    using namespace dsd::application;
    for (auto &segment : network.segmented_lines_infos) {
        segment.metadata.try_emplace("elevation", "3000");
        segment.metadata.try_emplace("elevation_reference", "COD");
    }
    const auto topology = TopologyAnalyzer{}.analyze(network);
    for (std::size_t i = 0; i < topology.ducts.size(); ++i) {
        const auto &duct = topology.ducts[i];
        if (!duct.children.empty())
            continue;
        const bool covered =
            std::any_of(topology.air_terminals.begin(), topology.air_terminals.end(),
                        [&](const auto &terminal) { return terminal.at_duct_end && terminal.upstream_duct == i; });
        if (!covered)
            network.air_terminal_blocks_infos.push_back(
                {network_item_id("AT", network.air_terminal_blocks_infos.size() + 1),
                 {"QA-terminal-" + duct.id,
                  L"Terminal",
                  duct.line.end,
                  {{duct.line.end.x - 20, duct.line.end.y - 10}, {duct.line.end.x + 20, duct.line.end.y + 10}}},
                 {{"flow", "0"}, {"elevation", "1000"}}});
    }
    for (auto &terminal : network.air_terminal_blocks_infos) {
        terminal.metadata.try_emplace("elevation", "1000");
        terminal.metadata.try_emplace("width", "200");
        terminal.metadata.try_emplace("height", "150");
    }
}

std::vector<NetworkActions::AnalysisLocateRequest> terminalLocateRequests;
bool rejectTerminalLocate = false;

bool CaptureTerminalLocate(const NetworkActions::AnalysisLocateRequest &request, HWND) {
    terminalLocateRequests.push_back(request);
    return !rejectTerminalLocate;
}

std::optional<NetworkActions::Geometry3DRequest> geometry3dRequest;

bool CaptureGeometry3D(const NetworkActions::Geometry3DRequest &request, HWND) {
    geometry3dRequest = request;
    return true;
}

std::vector<NetworkActions::Action> prototypeRequests;
std::optional<std::wstring> terminalTypeRemoval;

bool CaptureTerminalTypeRemoval(const std::wstring &name, HWND) {
    terminalTypeRemoval = name;
    return true;
}

bool CapturePrototypeRequest(NetworkActions::Action action, HWND) {
    prototypeRequests.push_back(action);
    return true;
}

int labelRefreshRequests = 0;
int propertyFinishRequests = 0;
std::optional<NetworkActions::GeometryRequest> geometryRequest;
std::optional<NetworkActions::AnnotationRequest> annotationRequest;

bool CaptureAnnotations(const NetworkActions::AnnotationRequest &request, HWND) {
    annotationRequest = request;
    return true;
}

std::vector<std::wstring> TextStyleFixture() {
    return {L"Standard", L"Office HVAC", L"Notes"};
}

std::optional<NetworkActions::VisibilityRequest> visibilityRequest;
std::optional<std::string> deletionRequest;

bool CaptureDeletion(const std::string &id, HWND) {
    deletionRequest = id;
    NetworkSession::Current().message = L"Deletion command queued.";
    return true;
}

void RejectDrawingChange(const std::function<void()> &) {
    throw std::runtime_error("Simulated drawing transaction failure");
}

bool CaptureVisibility(const NetworkActions::VisibilityRequest &request, HWND) {
    visibilityRequest = request;
    for (auto &record : NetworkSession::Drafts())
        if (dsd::application::network_item_id("NET", record.id) == request.network_id)
            record.visualizationVisible = request.visible;
    NetworkSession::Notify();
    return true;
}

std::vector<std::wstring> DrawingLayerFixture() {
    std::vector<std::wstring> layers{L"0", L"M-HVAC-DUCT", L"M-HVAC-CENTERLINE", L"Supply Main"};
    for (int i = 0; i < 200; ++i)
        layers.push_back(L"Test layer " + std::to_wstring(i));
    return layers;
}

bool CaptureGeometry(const NetworkActions::GeometryRequest &request, HWND) {
    geometryRequest = request;
    return true;
}

bool CaptureLabelRefresh(NetworkActions::Action action, HWND) {
    if (action == NetworkActions::Action::RefreshLabels)
        ++labelRefreshRequests;
    if (action == NetworkActions::Action::FinishPropertyApply)
        ++propertyFinishRequests;
    return true;
}
} // namespace

struct ResizeProbe {
    int attempts = 0, sizeMessages = 0;
};

static LRESULT CALLBACK ProbeScrollResize(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto *probe = reinterpret_cast<ResizeProbe *>(data);
    if (message == WM_WINDOWPOSCHANGING && !(reinterpret_cast<WINDOWPOS *>(lp)->flags & SWP_NOSIZE))
        ++probe->attempts;
    if (message == WM_SIZE)
        ++probe->sizeMessages;
    return DefSubclassProc(window, message, wp, lp);
}

class ProbePage : public NetworkRegistrationPage {
public:
    bool CreateAnalysisResults(NetworkAnalysisResults &results, CWnd &parent, UINT id) {
        return results.Create(&parent, id, m_font, m_sectionFont, m_cardTitle, m_buttonFont);
    }

    int ScrollPosition() const {
        return m_scroll;
    }
};

static void Pump() {
    MSG msg;
    while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

static void Capture(CWnd &window, LPCTSTR path, bool siblingOrder = false) {
    CRect r;
    window.GetClientRect(&r);
    CImage image;
    image.Create(r.Width(), r.Height(), 32);
    HDC dc = image.GetDC();
    if (!siblingOrder)
        window.SendMessage(WM_PRINT, reinterpret_cast<WPARAM>(dc),
                           PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND | PRF_NONCLIENT);
    else {
        // WM_PRINT's child traversal can paint a bottom frame over its siblings.
        // Reproduce live HWND stacking explicitly, from the back to the front.
        window.SendMessage(WM_PRINT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_ERASEBKGND | PRF_NONCLIENT);
        HWND child = ::GetWindow(window.m_hWnd, GW_CHILD);
        if (child)
            child = ::GetWindow(child, GW_HWNDLAST);
        for (; child; child = ::GetWindow(child, GW_HWNDPREV)) {
            if (!(::GetWindowLongPtr(child, GWL_STYLE) & WS_VISIBLE))
                continue;
            CRect rect;
            ::GetWindowRect(child, &rect);
            window.ScreenToClient(&rect);
            const int saved = ::SaveDC(dc);
            ::IntersectClipRect(dc, rect.left, rect.top, rect.right, rect.bottom);
            ::SetViewportOrgEx(dc, rect.left, rect.top, nullptr);
            ::SendMessage(child, WM_PRINT, reinterpret_cast<WPARAM>(dc),
                          PRF_CLIENT | PRF_CHILDREN | PRF_ERASEBKGND | PRF_NONCLIENT);
            ::RestoreDC(dc, saved);
        }
    }
    image.ReleaseDC();
    image.Save(path);
}

struct NetworkAnalysisProbe {
    ProbePage *page = nullptr;
    CRect action;
    int errors = 0, runningUpdates = 0;
    bool captured = false, guardChecked = false;
};

static CRect AnalysisActionPosition(ProbePage &page) {
    CRect rect;
    page.GetDlgItem(NC_ANALYZE)->GetWindowRect(&rect);
    page.ScreenToClient(&rect);
    rect.OffsetRect(0, page.ScrollPosition());
    return rect;
}

static LRESULT CALLBACK ProbeNetworkAnalysis(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR,
                                             DWORD_PTR data) {
    const auto result = DefSubclassProc(window, message, wp, lp);
    auto &probe = *reinterpret_cast<NetworkAnalysisProbe *>(data);
    if (message != WM_DSD_NETWORK_UPDATED || !NetworkSession::Current().analysisUi.Running())
        return result;
    ++probe.runningUpdates;
    auto &page = *probe.page;
    CString caption;
    page.GetDlgItemText(NC_ANALYZE, caption);
    if (caption != L"Analyzing Network..." || page.GetDlgItem(NC_ANALYZE)->IsWindowEnabled() ||
        !static_cast<UiButton *>(page.GetDlgItem(NC_ANALYZE))->Loading() || NetworkSession::CanRegister() ||
        !(page.GetDlgItem(NC_ANALYSIS_RESULTS)->GetStyle() & WS_VISIBLE) ||
        AnalysisActionPosition(page) != probe.action)
        ++probe.errors;
    if (!probe.guardChecked) {
        probe.guardChecked = true;
        bool blocked = false;
        try {
            NetworkSession::RegisterCurrent();
        } catch (const std::exception &) {
            blocked = true;
        }
        if (!blocked)
            ++probe.errors;
        blocked = false;
        try {
            NetworkSession::AnalyzeCurrent();
        } catch (const std::exception &) {
            blocked = true;
        }
        if (!blocked)
            ++probe.errors;
    }
    if (!probe.captured &&
        NetworkSession::Current()
                .analysisUi.checks[static_cast<std::size_t>(dsd::application::NetworkAnalysisCheck::SegmentInputs)] ==
            NetworkAnalysisPresentation::Check::Checking) {
        Capture(page, L"network-analysis-running.png", true);
        probe.captured = true;
    }
    return result;
}

static void FailNetworkCommit(const std::function<void()> &) {
    throw std::runtime_error("Drawing persistence unavailable (test)");
}

static int previewAnswer = IDNO;
static bool previewSeen = false, previewNamed = false;

static BOOL CALLBACK AnswerPreviewDialog(HWND window, LPARAM) {
    wchar_t name[64]{};
    GetClassName(window, name, 64);
    if (std::wcscmp(name, L"#32770") == 0 && GetDlgItem(window, IDYES) && GetDlgItem(window, IDNO)) {
        previewSeen = true;
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            wchar_t text[1024]{};
            GetWindowText(child, text, 1024);
            const CString label(text);
            if (label.Find(NetworkSession::Drafts().front().name) >= 0 && label.Find(L"Original source") >= 0)
                previewNamed = true;
        }
        PostMessage(window, WM_COMMAND, previewAnswer, 0);
    }
    return TRUE;
}

static void CALLBACK AnswerPreview(HWND, UINT, UINT_PTR, DWORD) {
    EnumThreadWindows(GetCurrentThreadId(), AnswerPreviewDialog, 0);
}

static bool ScrollingHeader(CWnd &content, UINT headerId) {
    content.SendMessage(WM_VSCROLL, SB_TOP);
    Pump();
    CRect before, after, restored;
    content.GetDlgItem(headerId)->GetWindowRect(&before);
    content.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA * 3)), 0);
    Pump();
    content.GetDlgItem(headerId)->GetWindowRect(&after);
    content.SendMessage(WM_VSCROLL, SB_TOP);
    Pump();
    content.GetDlgItem(headerId)->GetWindowRect(&restored);
    return after.top < before.top && before == restored;
}

namespace {
struct MockSectionSelection {
    HWND owner = nullptr;
    bool selected = false, busy = false, completeImmediately = true;
    int direction = 1, requests = 0;
    CString name;
    std::optional<ManualSectionSelection::Region> region;
    static MockSectionSelection *active;

    static bool Request(HWND owner, int direction) {
        active->owner = owner;
        active->direction = direction;
        ++active->requests;
        if (active->completeImmediately)
            active->region =
                ManualSectionSelection::Region::Create({0, 0, 0}, {4000, 0, 0}, {0, 0, 1}, 2000, 1, direction);
        active->selected = active->completeImmediately;
        active->busy = !active->completeImmediately;
        ::PostMessage(owner, ManualSectionSelection::Changed, 0, 0);
        return true;
    }

    static void Direction(HWND owner, int direction) {
        if (active->owner != owner)
            return;
        active->direction = direction;
        if (active->region)
            active->region->direction = direction;
    }

    static void Name(HWND owner, const CString &name) {
        if (active->owner == owner)
            active->name = name;
    }

    static void Clear(HWND owner) {
        if (active->owner == owner) {
            active->selected = false;
            active->busy = false;
            active->region.reset();
        }
    }

    static ManualSectionSelection::Status Read(HWND owner) {
        return {active->owner == owner && active->busy, active->owner == owner && active->selected,
                L"Section region selected (test editor)."};
    }

    ManualSectionSelection::Handlers previous = ManualSectionSelection::handlers;

    MockSectionSelection() {
        active = this;
        ManualSectionSelection::SetHandlers({Request, Direction, Clear, Read, Name});
    }

    ~MockSectionSelection() {
        ManualSectionSelection::SetHandlers(previous);
        active = nullptr;
    }
};

MockSectionSelection *MockSectionSelection::active = nullptr;

struct MockSectionGeneration {
    static MockSectionGeneration *active;
    ManualSectionGeneration::Handlers previous = ManualSectionGeneration::handlers;
    std::vector<ManualSectionGeneration::Record> records{{L"Section A-A", L"Sections/Section A-A.dwg"},
                                                         {L"Section B-B", L"Sections/Section B-B.dwg"},
                                                         {L"Plant Room Section", L"Sections/Plant Room Section.dwg"}};
    ManualSectionGeneration::Status result;
    bool failNext = false;

    static bool Generate(HWND owner, const CString &name) {
        if (active->failNext) {
            active->failNext = false;
            active->result = {false, true, false, L"Test save failure"};
        } else {
            active->records.push_back({name, L"Sections/" + name + L".dwg", true, false});
            ManualSectionSelection::Clear(owner);
            active->result = {false, true, true, name + L" generated."};
        }
        ::PostMessage(owner, ManualSectionGeneration::Changed, 0, 0);
        return true;
    }

    static bool Action(HWND owner, const CString &path, ManualSectionGeneration::Action action) {
        auto &records = active->records;
        const auto found =
            std::find_if(records.begin(), records.end(), [&](const auto &record) { return record.path == path; });
        if (found == records.end())
            return false;
        auto name = found->name;
        if (action == ManualSectionGeneration::Action::Regenerate && active->failNext) {
            active->failNext = false;
            active->result = {false, true, false, L"Test regeneration failure", action};
        } else {
            if (action == ManualSectionGeneration::Action::ToggleRegion)
                found->visible = !found->visible;
            if (action == ManualSectionGeneration::Action::ReverseRegion)
                found->needs_regeneration = true;
            if (action == ManualSectionGeneration::Action::Regenerate)
                found->needs_regeneration = false;
            if (action == ManualSectionGeneration::Action::Remove)
                records.erase(found);
            active->result = {false, true, true,
                              name + (action == ManualSectionGeneration::Action::Open         ? L" opened."
                                      : action == ManualSectionGeneration::Action::Remove     ? L" deleted."
                                      : action == ManualSectionGeneration::Action::Regenerate ? L" regenerated."
                                                                                              : L" region updated."),
                              action};
        }
        ::PostMessage(owner, ManualSectionGeneration::Changed, 0, 0);
        return true;
    }

    static ManualSectionGeneration::Status Read(HWND) {
        auto value = active->result;
        active->result.completed = false;
        return value;
    }

    static std::vector<ManualSectionGeneration::Record> List() {
        return active->records;
    }

    static CString Validate(const CString &name) {
        for (const auto &record : active->records)
            if (record.name.CompareNoCase(name) == 0)
                return L"Section name already exists.";
        return {};
    }

    MockSectionGeneration() {
        active = this;
        ManualSectionGeneration::SetHandlers({Generate, Action, Read, List, Validate});
    }

    ~MockSectionGeneration() {
        ManualSectionGeneration::SetHandlers(previous);
        active = nullptr;
    }
};

MockSectionGeneration *MockSectionGeneration::active = nullptr;

int CheckSectionRegionGeometry(FILE *log) {
    using namespace ManualSectionSelection;
    int errors = 0;
    const auto check = [&](bool value) {
        if (!value)
            ++errors;
    };
    const auto samePoint = [](Point a, Point b) {
        const auto d = a - b;
        return d.Dot(d) < 1e-16;
    };
    auto region = Region::Create({10, 20, 30}, {110, 20, 30}, {0, 0, 1}, 2000, 1, 0);
    check(samePoint(region.Corners()[3], {10, 2020, 30}));
    check(samePoint(region.Handles()[0], {10, 1020, 30}) && samePoint(region.Handles()[1], {110, 1020, 30}) &&
          samePoint(region.Handles()[2], {60, 2020, 30}));
    const auto original = region.Corners();
    region.Resize(Handle::Left, {-40, 1000, 30});
    check(samePoint(region.Corners()[0], {-40, 20, 30}) && samePoint(region.Corners()[1], original[1]) &&
          samePoint(region.Corners()[2], original[2]));
    const auto left = region.Corners()[0];
    region.Resize(Handle::Right, {160, -1000, 30});
    check(samePoint(region.Corners()[0], left) && samePoint(region.Corners()[1], {160, 20, 30}));
    const auto edge = region.Corners();
    region.Resize(Handle::Depth, {500, 820, 900});
    check(region.depth == 800 && samePoint(region.Corners()[0], edge[0]) && samePoint(region.Corners()[1], edge[1]));
    region.direction = 1;
    check(samePoint(region.Corners()[3], {-40, -780, 30}) && samePoint(region.Corners()[0], edge[0]));
    region.Resize(Handle::Depth, {0, 500, 30});
    check(region.depth == 1);
    region.Resize(Handle::Left, {10000, 0, 30});
    check(region.right - region.left == 1);
    region.Resize(Handle::Right, {-10000, 0, 30});
    check(region.right - region.left == 1);
    auto rotated = Region::Create({1, 2, 3}, {1, 2, 103}, {0, 1, 0}, 2, .001, 0);
    check(samePoint(rotated.Corners()[3], {3, 2, 3}));
    bool rejected = false;
    try {
        Region::Create({0, 0, 0}, {0, 0, 0}, {0, 0, 1}, 2000, 1, 0);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected);
    using namespace Appearance;
    const auto drawing = Region::Create({0, 0, 0}, {4000, 0, 0}, {0, 0, 1}, 2000, 1, 1);
    const auto physical = drawing.Corners();
    const auto contour = RoundedBoundary(drawing);
    check(contour.size() == 36 && CornerRadius(drawing) == 100 && FillAlpha == 38);
    for (const auto &p : contour)
        check(p.x >= -1e-8 && p.x <= 4000 + 1e-8 && p.y <= 1e-8 && p.y >= -2000 - 1e-8);
    check(samePoint(drawing.Corners()[0], physical[0]) && samePoint(drawing.Corners()[2], physical[2]));
    check(!InsideRoundedRectangle(0, 0, 4000, 2000, 100) && InsideRoundedRectangle(2000, 1000, 4000, 2000, 100));
    const auto metres = Region::Create({0, 0, 0}, {4, 0, 0}, {0, 0, 1}, 2, .001, 0);
    check(std::abs(CornerRadius(metres, .001) - .1) < 1e-12);
    const auto pair = PairedHandle({1, 0, 0});
    for (int vertex = 0; vertex < 3; ++vertex)
        check(samePoint(pair[0][vertex] + pair[1][vertex], {}));
    check(std::abs(pair[0][0].x - (HandleTrianglePixels * 1.5 + HandleGapPixels)) < 1e-12);
    const auto reversePair = PairedHandle({-1, 0, 0});
    for (int vertex = 0; vertex < 3; ++vertex)
        check(samePoint(pair[0][vertex], reversePair[1][vertex]));
    const auto arrow = DirectionArrow({0, -1, 0});
    check(samePoint(arrow.shaftStart, {0, 18.75, 0}) && samePoint(arrow.shaftEnd, {0, -21.25, 0}) &&
          samePoint(arrow.head[0], {0, -36.25, 0}));
    check(std::abs(arrow.head[1].x - arrow.head[2].x) == 15);
    check(samePoint(arrow.shaftEnd, (arrow.head[1] + arrow.head[2]) * .5));
    // The anchor is a real edge midpoint, including after direction reversal.
    for (int direction : {0, 1})
        for (int angle = 0; angle < 360; angle += 15) {
            auto visual = drawing;
            visual.direction = direction;
            const double radians = angle * std::numbers::pi / 180;
            const auto rotate = [&](Point p) {
                return Point{p.x * std::cos(radians) - p.y * std::sin(radians),
                             p.x * std::sin(radians) + p.y * std::cos(radians), 0};
            };
            const auto outline = visual.Corners();
            std::array<Point, 4> midpoints;
            for (int i = 0; i < 4; ++i)
                midpoints[i] = rotate((outline[i] + outline[(i + 1) % 4]) * .5);
            const auto anchor = midpoints[TopBoundaryEdge(midpoints)];
            for (const auto &midpoint : midpoints)
                check(anchor.y >= midpoint.y);
        }
    std::vector<Point> screen;
    for (const auto &p : contour)
        screen.push_back(p * .15);
    const auto dashes = DashedBoundary(contour, screen);
    std::array<bool, 4> straightDashed{}, cornerDashed{};
    double drawnLength = 0, perimeterLength = 0;
    for (std::size_t i = 0; i < contour.size(); ++i) {
        const auto d = contour[(i + 1) % contour.size()] - contour[i];
        perimeterLength += std::sqrt(d.Dot(d));
    }
    for (const auto &[a, b] : dashes) {
        const auto delta = b - a;
        const double length = std::sqrt(delta.Dot(delta));
        drawnLength += length;
        check(length * .15 <= 8.2);
        for (int edge = 0; edge < 4; ++edge) {
            const auto start = contour[edge * 9 + 8], end = contour[(edge * 9 + 9) % contour.size()];
            const auto axis = (end - start).Unit();
            const auto normal = Point{0, 0, 1}.Cross(axis);
            if (std::abs((a - start).Dot(normal)) < 1e-7 && std::abs((b - start).Dot(normal)) < 1e-7)
                straightDashed[edge] = true;
            for (int piece = 0; piece < 8; ++piece) {
                const auto c = contour[edge * 9 + piece], d = contour[edge * 9 + piece + 1];
                const auto arcNormal = Point{0, 0, 1}.Cross((d - c).Unit());
                if (std::abs((a - c).Dot(arcNormal)) < 1e-7 && std::abs((b - c).Dot(arcNormal)) < 1e-7)
                    cornerDashed[edge] = true;
            }
        }
    }
    check(std::abs(drawnLength / perimeterLength - .625) < 1e-8);
    for (int edge = 0; edge < 4; ++edge)
        check(straightDashed[edge] && cornerDashed[edge]);
    fwprintf(log,
             L"Temporary section geometry: independent sides, depth, direction reversal, rotated plane, minimum "
             L"dimensions: %d errors\n",
             errors);
    return errors;
}
} // namespace

static int CheckSectionsUi(CWnd &frame, FILE *log) {
    MockSectionSelection mockSelection;
    MockSectionGeneration mockGeneration;
    int errors = CheckSectionRegionGeometry(log);
    const auto check = [&](bool value, const wchar_t *name) {
        if (!value) {
            ++errors;
            fwprintf(log, L"FAIL: %s\n", name);
        }
    };
    AnalysisContent content;
    if (!content.CreateView(&frame, 20900))
        return 1;
    content.MoveWindow(0, 0, 540, 900);
    content.ShowWindow(SW_SHOW);
    Pump();
    auto *outer = static_cast<CTabCtrl *>(content.GetDlgItem(20501));
    outer->SetCurSel(1);
    NMHDR outerNote{outer->m_hWnd, 20501, TCN_SELCHANGE};
    content.SendMessage(WM_NOTIFY, 20501, reinterpret_cast<LPARAM>(&outerNote));
    Pump();
    auto *page = static_cast<AnalysisSectionsPage *>(content.GetDlgItem(20602));
    const auto text = [&](UINT id) {
        CString value;
        page->GetDlgItemText(id, value);
        return value;
    };
    const auto press = [&](UINT id) {
        auto *button = page->GetDlgItem(id);
        check(button != nullptr, L"Button exists");
        if (button) {
            page->SendDlgItemMessage(id, BM_CLICK);
            Pump();
        }
    };
    const auto tab = [&](int index) { press(index == 0 ? SC_WORKFLOW_MANUAL : SC_WORKFLOW_CLASH); };
    const auto top = [&]() {
        page->SendMessage(WM_VSCROLL, SB_TOP);
        Pump();
    };
    const auto checkSavedStack = [&]() {
        for (UINT base = SC_CARD_FIRST; page->GetDlgItem(base); base += 8) {
            check(page->GetDlgItem(base + 6) && page->GetDlgItem(base + 7),
                  L"Saved cards have separate eye and reverse controls");
            for (UINT offset : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u}) {
                auto *control = page->GetDlgItem(base + offset);
                check(control && (control->GetStyle() & WS_VISIBLE),
                      L"Saved section labels and actions remain visible");
            }
        }
    };
    checkSavedStack();
    check(text(SC_COUNT) == L"03", L"Three initial manual sections");
    // Region actions retain controls and must not lay out unrelated widgets.
    {
        content.MoveWindow(0, 0, 540, 500);
        Pump();
        page->SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 160));
        Pump();
        const int scroll = page->ScrollPosition();
        check(scroll > 0, L"Region-refresh check starts at a nonzero scroll position");
        std::vector<std::pair<UINT, HWND>> windows;
        for (UINT id = SC_CARD_FIRST; id < SC_CARD_FIRST + 24; ++id)
            windows.emplace_back(id, page->GetDlgItem(id)->m_hWnd);
        int layouts = 0;
        const auto watchLayout = [](HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR,
                                    DWORD_PTR data) -> LRESULT {
            if (message == WM_WINDOWPOSCHANGING)
                ++*reinterpret_cast<int *>(data);
            return DefSubclassProc(window, message, wp, lp);
        };
        const HWND workflow = page->GetDlgItem(SC_WORKFLOW_MANUAL)->m_hWnd;
        SetWindowSubclass(workflow, watchLayout, 421, reinterpret_cast<DWORD_PTR>(&layouts));
        const auto stable = [&](HWND focus) {
            for (const auto &[id, window] : windows)
                check(page->GetDlgItem(id)->m_hWnd == window, L"Region action preserves all existing card HWNDs");
            check(page->ScrollPosition() == scroll, L"Region action preserves scroll position");
            check(layouts == 0, L"Region action does not relayout unrelated workflow controls");
            if (focus)
                check(::GetFocus() == focus, L"Region action preserves keyboard focus");
        };
        for (UINT action : {SC_CARD_FIRST + 6, SC_CARD_FIRST + 6, SC_CARD_FIRST + 7}) {
            page->GetDlgItem(action)->SetFocus();
            const auto focus = ::GetFocus();
            press(action);
            stable(focus);
        }
        check(text(SC_CARD_FIRST + 1) == L"Needs regeneration", L"Direction status updates within the existing card");
        check(!(page->GetDlgItem(SC_NOTICE)->GetStyle() & WS_VISIBLE),
              L"Routine region updates do not introduce a notification layout shift");
        mockGeneration.result = {true, false, false, L"Updating region...",
                                 ManualSectionGeneration::Action::ToggleRegion};
        page->SendMessage(ManualSectionGeneration::Changed);
        Pump();
        stable(::GetFocus());
        check(page->GetDlgItem(SC_CREATE)->IsWindowEnabled() && page->GetDlgItem(SC_WORKFLOW_CLASH)->IsWindowEnabled(),
              L"Pending region updates do not gray out the whole form");
        mockGeneration.records[1].needs_regeneration = true;
        mockGeneration.result = {false, true, true, L"Region saved.", ManualSectionGeneration::Action::SaveRegion};
        page->SendMessage(ManualSectionGeneration::Changed);
        Pump();
        stable(::GetFocus());
        check(text(SC_CARD_FIRST + 9) == L"Needs regeneration",
              L"Saved grip edits update the affected status in place");
        RemoveWindowSubclass(workflow, watchLayout, 421);
        content.MoveWindow(0, 0, 540, 900);
        Pump();
        top();
    }
    press(SC_CARD_FIRST + 6);
    press(SC_CARD_FIRST + 8 + 6);
    check(mockGeneration.records[0].visible && mockGeneration.records[1].visible,
          L"Showing a second region does not hide the first");
    press(SC_CARD_FIRST + 6);
    check(!mockGeneration.records[0].visible && mockGeneration.records[1].visible,
          L"Each eye hides only its own region");
    press(SC_CARD_FIRST + 7);
    check(text(SC_CARD_FIRST + 1) == L"Needs regeneration", L"Direction edits mark the section dirty");
    press(SC_CARD_FIRST + 6);
    press(SC_CARD_FIRST + 6);
    check(text(SC_CARD_FIRST + 1) == L"Needs regeneration", L"Hiding and showing preserve pending edits");
    mockGeneration.failNext = true;
    press(SC_CARD_FIRST + 4);
    check(text(SC_CARD_FIRST + 1) == L"Needs regeneration", L"Failed regeneration preserves the dirty state");
    press(SC_CARD_FIRST + 4);
    check(text(SC_CARD_FIRST + 1) == L"Generated", L"Successful regeneration clears the dirty state");

    check(static_cast<UiButton *>(page->GetDlgItem(SC_WORKFLOW_MANUAL))->Selected() &&
              static_cast<UiButton *>(page->GetDlgItem(SC_WORKFLOW_MANUAL))->GetIcon() == UiButton::Icon::Scissors &&
              static_cast<UiButton *>(page->GetDlgItem(SC_WORKFLOW_CLASH))->GetIcon() == UiButton::Icon::AlertTriangle,
          L"Workflow choice cards have supplied icons and selected state");
    check(::GetProp(page->GetDlgItem(SC_SAVED)->m_hWnd, L"FormSectionSurface") != nullptr,
          L"Saved sections heading sits in a section container");
    check(text(SC_CARD_FIRST) == L"Section A-A", L"Initial section name");
    top();
    Capture(content, L"sections-manual.png", true);
    press(SC_CARD_FIRST + 3);
    check(text(SC_NOTICE).Find(L"opened") >= 0, L"Mock open notification");
    press(SC_CARD_FIRST + 4);
    check(text(SC_NOTICE).Find(L"regenerated") >= 0, L"Mock regeneration notification");
    checkSavedStack();
    press(SC_CARD_FIRST + 5);
    check(text(SC_CARD_FIRST + 2).Find(L"Delete this section") >= 0, L"Inline removal confirmation");
    press(SC_CARD_FIRST + 3);
    check(text(SC_COUNT) == L"03", L"Keep cancels removal");
    press(SC_CREATE);
    check(!page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(), L"Empty form cannot generate");
    check(static_cast<UiButton *>(page->GetDlgItem(SC_DIRECTION_TWO))->Selected() &&
              !static_cast<UiButton *>(page->GetDlgItem(SC_DIRECTION_ONE))->Selected(),
          L"Direction 2 selected initially");
    page->SetDlgItemText(SC_NAME, L"   ");
    press(SC_CUT);
    press(SC_DIRECTION_ONE);
    check(!page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(), L"Whitespace name rejected");
    page->SetDlgItemText(SC_NAME, L"section a-a");
    Pump();
    check(text(SC_NAME_ERROR) == L"Section name already exists." &&
              !page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(),
          L"Duplicate names show an inline warning");
    page->SetDlgItemText(SC_NAME, L"Section C-C");
    Pump();
    check(page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled() != FALSE, L"Complete form enables generation");
    check(page->GetDlgItem(SC_DIRECTION_ONE)->IsWindowEnabled() &&
              page->GetDlgItem(SC_DIRECTION_TWO)->IsWindowEnabled(),
          L"Both view directions remain enabled after region selection");
    const int selectionRequests = mockSelection.requests;
    mockSelection.region->Resize(ManualSectionSelection::Handle::Left, {-500, 0, 0});
    mockSelection.region->Resize(ManualSectionSelection::Handle::Depth,
                                 mockSelection.region->origin + mockSelection.region->Side() * 2500);
    const auto selectedEdge = mockSelection.region->Corners();
    const double selectedDepth = mockSelection.region->depth,
                 selectedWidth = mockSelection.region->right - mockSelection.region->left;
    const int oppositeDirection = 1 - mockSelection.direction;
    int directionLayouts = 0;
    const auto watchDirectionLayout = [](HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR,
                                         DWORD_PTR data) -> LRESULT {
        if (message == WM_WINDOWPOSCHANGING)
            ++*reinterpret_cast<int *>(data);
        return DefSubclassProc(window, message, wp, lp);
    };
    const HWND information = page->GetDlgItem(SC_INFORMATION)->m_hWnd;
    SetWindowSubclass(information, watchDirectionLayout, 422, reinterpret_cast<DWORD_PTR>(&directionLayouts));
    press(oppositeDirection == 0 ? SC_DIRECTION_ONE : SC_DIRECTION_TWO);
    RemoveWindowSubclass(information, watchDirectionLayout, 422);
    check(directionLayouts == 0, L"Draft direction changes do not relayout the whole form");
    const auto flippedEdge = mockSelection.region->Corners();
    const auto farReflection = flippedEdge[3] + selectedEdge[3] - selectedEdge[0] * 2;
    check(farReflection.Dot(farReflection) < 1e-16,
          L"Direction flip reflects the far edge across the fixed section edge");
    check(mockSelection.requests == selectionRequests && mockSelection.direction == oppositeDirection &&
              mockSelection.region->depth == selectedDepth &&
              mockSelection.region->right - mockSelection.region->left == selectedWidth &&
              mockSelection.region->Corners()[0].x == selectedEdge[0].x &&
              mockSelection.region->Corners()[1].x == selectedEdge[1].x,
          L"Direction flip preserves the section edge and dimensions without another point selection");
    page->SetDlgItemText(SC_NAME, L"Renamed section");
    Pump();
    check(mockSelection.name == L"Renamed section", L"Section name changes reach the current drawing preview");
    page->SetDlgItemText(SC_NAME, L"Section C-C");
    Pump();
    press(SC_DIRECTION_TWO);
    check(!static_cast<UiButton *>(page->GetDlgItem(SC_DIRECTION_ONE))->Selected() &&
              static_cast<UiButton *>(page->GetDlgItem(SC_DIRECTION_TWO))->Selected(),
          L"Directions mutually exclusive");
    tab(1);
    tab(0);
    check(text(SC_NAME) == L"Section C-C" && page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(),
          L"Draft preserved across workflow tabs");
    top();
    Capture(content, L"sections-new-manual.png", true);
    page->SendMessage(WM_VSCROLL, SB_BOTTOM);
    Pump();
    Capture(content, L"sections-new-manual-bottom.png", true);
    mockGeneration.failNext = true;
    press(SC_GENERATE_SECTION);
    check(text(SC_COUNT) == L"03" && mockSelection.selected && text(SC_NOTICE) == L"Test save failure",
          L"Failed save preserves the draft and creates no saved card");
    press(SC_GENERATE_SECTION);
    check(text(SC_COUNT) == L"04", L"New section added");
    check(text(SC_CARD_FIRST + 24) == L"Section C-C", L"New section card name");
    check(text(SC_CARD_FIRST + 26) == L"Sections/Section C-C.dwg", L"Saved path preserves the section name");
    press(SC_CREATE);
    press(SC_CANCEL);
    check(text(SC_COUNT) == L"04", L"Cancel creates no section");
    press(SC_CREATE);
    press(SC_BACK);
    check(text(SC_COUNT) == L"04", L"Back returns to saved list");
    tab(1);
    check(text(SC_VIEWS_COUNT) == L"02", L"Two initial investigation views");
    check(text(SC_CLASH_ID) == L"CL-024", L"Simulated selected clash");
    {
        CRect heading, card;
        page->GetDlgItem(SC_VIEWS_HEADING)->GetWindowRect(&heading);
        page->GetDlgItem(SC_CARD_FIRST)->GetWindowRect(&card);
        check(heading.bottom <= card.top, L"Generated views heading does not overlap first card");
    }
    press(SC_FOCUS);
    check(text(SC_NOTICE).Find(L"focused") >= 0, L"Focus notification");
    top();
    Capture(content, L"sections-clash.png", true);
    page->SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 650));
    Pump();
    Capture(content, L"sections-view-options.png", true);
    press(SC_VIEW_PLAN);
    press(SC_GENERATE_VIEW);
    press(SC_GENERATE_VIEW);
    check(text(SC_VIEWS_COUNT) == L"04", L"Repeated view types are allowed");
    check(text(SC_CARD_FIRST + 18).Find(L"Plan") >= 0 && text(SC_CARD_FIRST + 26).Find(L"Plan") >= 0,
          L"Independent repeated Plan entries");
    check(text(SC_CARD_FIRST + 25) == L"Active", L"Latest generated view active");
    press(SC_CARD_FIRST + 3);
    check(text(SC_CARD_FIRST + 1) == L"Active" && text(SC_CARD_FIRST + 25) == L"Inactive",
          L"Show switches active view");
    press(SC_VIEW_ELEVATION);
    press(SC_GENERATE_VIEW);
    press(SC_VIEW_3D);
    press(SC_GENERATE_VIEW);
    check(text(SC_VIEWS_COUNT) == L"06", L"All view types remain reusable");
    check(text(SC_CARD_FIRST + 34).Find(L"Elevation") >= 0, L"Elevation selection used before generation");
    page->SendMessage(WM_VSCROLL, SB_BOTTOM);
    Pump();
    Capture(content, L"sections-generated-views.png", true);
    tab(0);
    check(text(SC_COUNT) == L"04", L"Temporary views excluded from manual sections");
    checkSavedStack();
    tab(1);
    for (int i = 0; i < 6; ++i)
        press(SC_CARD_FIRST + 5);
    check(text(SC_VIEWS_COUNT) == L"00" && (page->GetDlgItem(SC_EMPTY)->GetStyle() & WS_VISIBLE),
          L"Deleting all views shows empty state");
    page->SendMessage(WM_VSCROLL, SB_BOTTOM);
    Pump();
    Capture(content, L"sections-empty-views.png", true);
    press(SC_GENERATE_VIEW);
    check(text(SC_CARD_FIRST) == L"View 07", L"Sequential view IDs not reused after deletion");
    check(text(SC_CARD_FIRST + 1) == L"Active", L"New view active after empty state");
    tab(0);
    for (int i = 0; i < 4; ++i) {
        press(SC_CARD_FIRST + 5);
        press(SC_CARD_FIRST + 4);
    }
    check(text(SC_COUNT) == L"00" && (page->GetDlgItem(SC_EMPTY)->GetStyle() & WS_VISIBLE),
          L"Deleting all manual sections shows empty state");
    press(SC_CREATE);
    page->SetDlgItemText(SC_NAME, L"Section D-D");
    press(SC_CUT);
    press(SC_DIRECTION_ONE);
    press(SC_GENERATE_SECTION);
    check(text(SC_COUNT) == L"01", L"Create works after removing all sections");
    for (int i = 0; i < 18; ++i) {
        tab(1);
        press(SC_GENERATE_VIEW);
        tab(0);
    }
    for (int i = 0; i < 10; ++i) {
        press(SC_CREATE);
        CString name;
        name.Format(L"Section Test %02d", i + 1);
        page->SetDlgItemText(SC_NAME, name);
        press(SC_CUT);
        press(SC_DIRECTION_ONE);
        press(SC_GENERATE_SECTION);
    }
    for (int width : {420, 540}) {
        content.MoveWindow(0, 0, width, 700);
        Pump();
        for (int mode : {0, 1}) {
            tab(mode);
            page->SendMessage(WM_VSCROLL, SB_BOTTOM);
            Pump();
            check(page->ScrollPosition() > 0, L"Long section and investigation lists scroll");
            CRect client;
            page->GetClientRect(&client);
            for (HWND child = ::GetWindow(page->m_hWnd, GW_CHILD); child; child = ::GetWindow(child, GW_HWNDNEXT)) {
                if (!(::GetWindowLongPtr(child, GWL_STYLE) & WS_VISIBLE))
                    continue;
                CRect rect;
                ::GetWindowRect(child, &rect);
                page->ScreenToClient(&rect);
                check(rect.left >= 0 && rect.right <= client.right, L"Controls fit palette width");
            }
        }
    }
    content.MoveWindow(0, 0, 420, 900);
    tab(1);
    top();
    Capture(content, L"sections-clash-narrow.png", true);
    tab(0);
    press(SC_CREATE);
    top();
    Capture(content, L"sections-manual-narrow.png", true);
    mockSelection.completeImmediately = false;
    page->SetDlgItemText(SC_NAME, L"Asynchronous region");
    press(SC_CUT);
    check(!page->GetDlgItem(SC_CUT)->IsWindowEnabled() && page->GetDlgItem(SC_DIRECTION_ONE)->IsWindowEnabled() &&
              page->GetDlgItem(SC_DIRECTION_TWO)->IsWindowEnabled() &&
              !page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(),
          L"Pending point acquisition retains direction controls while disabling selection and generation");
    press(SC_DIRECTION_ONE);
    check(mockSelection.direction == 0, L"Direction can change while the editor acquires points");
    press(SC_CANCEL);
    check(!mockSelection.busy && !mockSelection.selected, L"Cancel clears pending section interaction");
    mockSelection.completeImmediately = true;
    press(SC_CREATE);
    page->SetDlgItemText(SC_NAME, L"Temporary region");
    press(SC_CUT);
    check(page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled() != FALSE, L"Editor completion enables generation");
    mockSelection.selected = false;
    ::PostMessage(page->m_hWnd, ManualSectionSelection::Changed, 0, 0);
    Pump();
    check(!page->GetDlgItem(SC_GENERATE_SECTION)->IsWindowEnabled(),
          L"Cleared drawing interaction invalidates palette selection");
    press(SC_CUT);
    press(SC_GENERATE_SECTION);
    check(!mockSelection.selected, L"Generate releases the temporary region without persisting its geometry");
    fwprintf(log, L"Sections UI checks: %d errors\n", errors);
    fflush(log);
    content.DestroyWindow();
    check(!mockSelection.selected && !mockSelection.busy, L"Destroying the palette clears its editor interaction");
    Pump();
    return errors;
}

static int CheckNetworkAnalysisPreflight(FILE *log) {
    using namespace dsd::application;
    using Presentation = NetworkAnalysisPresentation;
    int errors = 0;
    const auto check = [&](bool passed, const wchar_t *description) {
        fwprintf(log, L"%ls: %ls\n", description, passed ? L"PASS" : L"FAIL");
        errors += passed ? 0 : 1;
    };
    NetworkSession::Reset();
    DuctNetwork input;
    input.id = "NET-001";
    input.name = L"Analysis preflight QA";
    input.flow_source = NetworkFlowSource::ManualDuctFlows;
    input.lines = {{"A", L"Ducts", {{0, 0}, {1000, 0}}}, {"B", L"Ducts", {{1000, 0}, {1000, 1000}}}};
    input.root = input.lines.front();
    auto &session = NetworkSession::Current();
    session.network = std::make_unique<DuctNetwork>(ProjectInfo::Application().prepare_network(input, {}));
    for (auto &segment : session.network->segmented_lines_infos)
        segment.metadata = {{"flow", "1000"}, {"elevation", "3000"}, {"width", "AC"}, {"height", "AC"}};
    session.form.sizingMethod = L"Velocity";
    session.form.velocity = L"1000";
    session.form.minimum = session.form.maximum = L"100";
    NetworkSession::AnalyzeCurrent();
    check(!NetworkSession::CanRegister() && session.analysis && !session.analysis->ok(),
          L"Analyze rejects current form sizing limits");
    check(!session.analysisUi.issues.empty() &&
              session.analysisUi.issues.front().code == NetworkDiagnosticCodes::DuctSizing,
          L"Structured sizing diagnostic reaches the results presentation");
    check(session.network->sizing.maximum_mm == 2000 &&
              session.network->sizing.method == NetworkSizingMethod::EqualFriction,
          L"Analysis settings are applied to a temporary copy only");
    session.form.maximum = L"2000";
    NetworkSession::AnalyzeCurrent();
    check(NetworkSession::CanRegister(), L"Valid full model enables registration");
    check(!session.analysisUi.HasSkipped(), L"Successful full analysis has no skipped checks");
    check(session.analysisUi.checks[static_cast<std::size_t>(NetworkAnalysisCheck::RegistrationReadiness)] ==
              Presentation::Check::Passed,
          L"Model readiness checklist reports success");
    for (auto &segment : session.network->segmented_lines_infos) {
        segment.metadata["width"] = "1000";
        segment.metadata["height"] = "250";
    }
    NetworkSession::AnalyzeCurrent();
    check(!NetworkSession::CanRegister() && session.analysisUi.phase == Presentation::Phase::Failed,
          L"Fitting placement failure blocks registration during analysis");
    check(session.analysisUi.checks[static_cast<std::size_t>(NetworkAnalysisCheck::RegistrationReadiness)] ==
                  Presentation::Check::Failed &&
              session.analysisUi.explanation.Find(L"no positive straight duct length") >= 0,
          L"Model readiness checklist exposes the actual fitting failure");
    check(session.analysisUi.issues.size() == 2 && session.analysisUi.issues[0].elementId == L"DUCT-001" &&
              session.analysisUi.issues[0].details.count("remaining_length_mm") == 1 && session.analysisUi.HasSkipped(),
          L"Independent fitting diagnostics preserve element IDs, measurements and skip reasons in the UI");
    check(ProjectInfo::Application().registered_networks().empty() && NetworkSession::Drafts().empty(),
          L"Analysis does not register or publish form data");
    session.form.aspect = L"invalid";
    session.form.roughness = L"-1";
    session.network->segmented_lines_infos[0].metadata["elevation"] = "0";
    NetworkSession::AnalyzeCurrent();
    const auto has_code = [&](const char *code) {
        return std::any_of(session.analysisUi.issues.begin(), session.analysisUi.issues.end(),
                           [&](const auto &issue) { return issue.code == code; });
    };
    check(has_code(NetworkDiagnosticCodes::SizingAspect) && has_code(NetworkDiagnosticCodes::SizingRoughness) &&
              has_code(NetworkDiagnosticCodes::DuctElevation),
          L"Independent form errors and element metadata errors are collected in one analysis");
    check(!NetworkSession::CanRegister() &&
              session.analysisUi.checks[Presentation::SizingConfigurationIndex] == Presentation::Check::Failed,
          L"Invalid form sizing blocks dependent model construction and registration");
    NetworkSession::Reset();
    fflush(log);
    return errors;
}

static std::optional<NetworkActions::AnalysisLocateRequest> analysisLocateRequest;

static bool CaptureAnalysisLocate(const NetworkActions::AnalysisLocateRequest &request, HWND) {
    analysisLocateRequest = request;
    return true;
}

static int CheckAnalysisResultsUi(CWnd &frame, FILE *log) {
    using Presentation = NetworkAnalysisPresentation;
    int errors = 0;
    const auto check = [&](bool passed, const wchar_t *description) {
        fwprintf(log, L"%ls: %ls\n", description, passed ? L"PASS" : L"FAIL");
        errors += passed ? 0 : 1;
    };
    const auto wide = AnalysisLocateView::Fit(900, 1800, 1900, 2000, 2.0, 500);
    const auto tall = AnalysisLocateView::Fit(-100, 50, 100, 1050, 0.5, 500);
    check(wide.x == 1400 && wide.y == 1900 && wide.height == 1000 && tall.x == 0 && tall.y == 550 &&
              tall.height == 2000,
          L"Locate centers nonzero view-coordinate bounds and fits both wide and tall viewport aspects");
    const AnalysisLocateView::Area viewport{0, 0, 1200, 800};
    const auto visible = AnalysisLocateView::Unobscured(viewport, {0, 0, 400, 700});
    const auto uncovered = AnalysisLocateView::FitVisible(900, 1800, 1900, 2000, 1.5, 500, viewport, visible);
    const double screen_x = 600 + (1400 - uncovered.x) / (uncovered.height * 1.5) * 1200;
    const double screen_y = 400 - (1900 - uncovered.y) / uncovered.height * 800;
    check(visible.left == 400 && visible.right == 1200 && std::abs(screen_x - 800) < 1e-6 &&
              std::abs(screen_y - 400) < 1e-6,
          L"Locate centers the element in the unobscured drawing area beside a floating palette");
    const AnalysisLocateView::Frame initial{10000, -20000, 12000};
    const auto first = AnalysisLocateView::Interpolate(initial, wide, 0);
    const auto halfway = AnalysisLocateView::Interpolate(initial, wide, 0.5);
    const auto last = AnalysisLocateView::Interpolate(initial, wide, 1.5);
    check(first.x == initial.x && first.y == initial.y && std::abs(first.height - initial.height) < 1e-6 &&
              last.x == wide.x && last.y == wide.y && std::abs(last.height - wide.height) < 1e-6 &&
              std::abs(halfway.height - std::sqrt(12000.0 * 1000.0)) < 1e-6 && halfway.x == 5700 && halfway.y == -9050,
          L"Locate motion preserves endpoints and interpolates pan and uniform scale smoothly");
    bool invalid_viewport = false;
    try {
        (void)AnalysisLocateView::Fit(0, 0, 10, 10, 0, 500);
    } catch (const std::invalid_argument &) {
        invalid_viewport = true;
    }
    check(invalid_viewport, L"Invalid viewport dimensions cannot produce a distorted Locate camera");
    NetworkSession::Reset();
    auto &view = NetworkSession::Current().analysisUi;
    check(!view.Visible(), L"Results initially hidden");
    // Use the actual Registration page fonts rather than approximating them in this fixture.
    ProbePage reference;
    check(reference.CreatePage(&frame, 2471) != FALSE, L"Registration typography reference creates");
    reference.ShowWindow(SW_HIDE);
    NetworkAnalysisResults results;
    check(reference.CreateAnalysisResults(results, frame, 2470), L"Results control reuses registration fonts");
    const auto display = [&](const wchar_t *image, int width = 460) {
        results.SetWindowPos(nullptr, 0, 0, width, results.Height(width), SWP_NOZORDER | SWP_SHOWWINDOW);
        results.Refresh();
        Pump();
        Capture(results, image, true);
    };
    view.phase = Presentation::Phase::Running;
    view.checks[0] = Presentation::Check::Passed;
    view.checks[1] = Presentation::Check::Checking;
    display(L"analysis-results-running.png");
    check(view.issues.empty(), L"Running analysis has no fabricated issues");
    view.phase = Presentation::Phase::Failed;
    view.checks.fill(Presentation::Check::Passed);
    view.checks[2] = Presentation::Check::Failed;
    view.issues = {{L"TERM-003", L"Neck dimension needs review.", Presentation::Severity::Warning},
                   {L"SEG-014", L"Missing duct width.", Presentation::Severity::Error},
                   {L"SEG-014", L"Missing duct height.", Presentation::Severity::Error},
                   {L"SEG-015", L"Elevation has not been specified.", Presentation::Severity::Error}};
    auto grouped = view.Elements();
    check(grouped.size() == 3 && grouped[0].elementId == L"SEG-014" && grouped[0].messages.size() == 2 &&
              grouped[2].elementId == L"TERM-003",
          L"One card per element with stable errors-first ordering");
    check(view.IssueCount(Presentation::Severity::Error) == 3 &&
              view.IssueCount(Presentation::Severity::Warning) == 1 && view.PassedCount() == view.checks.size() - 1,
          L"Summary counts all issues and passed checks");
    auto &draft = NetworkSession::Current();
    draft.network = std::make_unique<dsd::application::DuctNetwork>();
    draft.network->id = "NET-QA";
    draft.network->document_key = "qa:model";
    draft.network->segmented_lines_infos = {{"SEG-014", {{0, 0}, {1000, 0}}, {}, {}},
                                            {"SEG-015", {{1000, 0}, {2000, 0}}, {}, {}}};
    draft.network->air_terminal_blocks_infos = {{"TERM-003", {}, {}}};
    NetworkActions::SetAnalysisLocateHandler(CaptureAnalysisLocate);
    analysisLocateRequest.reset();
    display(L"analysis-results-issues.png");
    auto *list = results.GetDlgItem(1);
    check(list && list->GetDlgItem(1), L"Locate uses a native button");
    list->SendDlgItemMessage(1, BM_CLICK);
    check(analysisLocateRequest && analysisLocateRequest->network_id == "NET-QA" &&
              analysisLocateRequest->item_id == "SEG-014" && analysisLocateRequest->document_key == "qa:model",
          L"Locate routes the grouped error card's exact duct and drawing identity");
    list->SendDlgItemMessage(3, BM_CLICK);
    check(analysisLocateRequest && analysisLocateRequest->item_id == "TERM-003",
          L"Locate routes an air terminal warning after errors-first grouping");
    analysisLocateRequest.reset();
    draft.busy = true;
    results.Refresh();
    check(!list->GetDlgItem(1)->IsWindowEnabled() && !NetworkActions::RequestAnalysisLocate("SEG-014", nullptr) &&
              !analysisLocateRequest,
          L"Locate is disabled and requests are blocked during another network operation");
    draft.busy = false;
    view.issues.push_back({L"NET-QA", L"Network-level failure.", Presentation::Severity::Error});
    results.Refresh();
    check(!list->GetDlgItem(3)->IsWindowEnabled() && !NetworkActions::CanLocateAnalysisElement("NET-QA"),
          L"Network-wide diagnostics have no enabled element Locate action");
    view.issues.pop_back();
    results.Refresh();
    check(!NetworkActions::RequestAnalysisLocate("DUCT-DELETED", nullptr) && !analysisLocateRequest,
          L"An unavailable element cannot dispatch a Locate request");
    check(view.issues.size() == 4 && ProjectInfo::Application().registered_networks().empty(),
          L"Locate preserves diagnostics and does not register or mutate the network");
    view.checks[5] = Presentation::Check::NotRun;
    view.checkReasons[5] = L"Duct dimensions are required for BOD conversion.";
    view.skippedChecks.push_back(
        {dsd::application::NetworkAnalysisCheck::Elevations, "SEG-014", "Duct height is unavailable"});
    display(L"analysis-results-skipped.png");
    check(view.HasSkipped() && view.SkippedCount() == 1 &&
              view.SkippedExplanation().Find(L"Duct height is unavailable") >= 0 && view.issues.size() == 4,
          L"Skipped check reasons remain separate from error counts and issue cards");
    view.checks[5] = Presentation::Check::Passed;
    view.checkReasons[5].Empty();
    view.skippedChecks.clear();
    for (int i = 0; i < 100; ++i) {
        CString id;
        id.Format(L"SEG-%03d", 100 + i);
        view.issues.push_back({id, L"Duct input requires correction.", Presentation::Severity::Error});
    }
    display(L"analysis-results-limit.png");
    check(view.Elements().size() == 103 && view.issues.size() == 104 &&
              view.IssueCount(Presentation::Severity::Error) == 103,
          L"Display limit preserves complete results and counts");
    check(list->GetDlgItem(50) && !list->GetDlgItem(51), L"At most 50 native issue actions are created");
    list->SendMessage(WM_VSCROLL, SB_BOTTOM);
    Pump();
    check(static_cast<NetworkAnalysisIssueList *>(list)->ScrollPosition() > 0, L"Issue viewport scrolls independently");
    Capture(results, L"analysis-results-scrolled.png", true);
    NetworkSession::InvalidateAnalysis();
    check(view.phase == Presentation::Phase::Outdated && view.issues.size() == 104 &&
              view.PassedCount() == view.checks.size() - 1,
          L"Edits preserve previous issues and check counts");
    display(L"analysis-results-outdated.png");
    display(L"analysis-results-narrow.png", 320);
    view = {};
    view.phase = Presentation::Phase::Passed;
    view.checks.fill(Presentation::Check::Passed);
    display(L"analysis-results-success.png");
    check(view.issues.empty() && view.IssueCount(Presentation::Severity::Error) == 0 && !list->IsWindowVisible(),
          L"Successful analysis has no empty issue cards");
    NetworkSession::ResetDraft();
    check(!NetworkSession::Current().analysisUi.Visible(), L"Reset clears results");
    NetworkActions::SetAnalysisLocateHandler(nullptr);
    analysisLocateRequest.reset();
    results.DestroyWindow();
    reference.DestroyWindow();
    NetworkSession::Reset();
    fflush(log);
    return errors;
}

class QaFrame : public CFrameWnd {
    void PostNcDestroy() override {
    }
};

static int CheckTerminalPropertySequence(FILE *log) {
    using namespace dsd::application;
    int errors = 0, checks = 0;
    const auto check = [&](bool passed, const wchar_t *description) {
        ++checks;
        if (!passed) {
            ++errors;
            fwprintf(log, L"FAIL: %ls\n", description);
        }
    };
    DuctNetwork network;
    network.id = "NET-QA";
    network.document_key = "drawing-A";
    TerminalPropertySequence sequence;
    check(!sequence.Start(network), L"Empty networks cannot start a sequence");
    network.air_terminal_blocks_infos = {
        {"AT-003", {"source-C", L"Terminal", {0, 0}, {{0, 0}, {100, 100}}}, {}},
        {"AT-001", {"source-A", L"Terminal", {1000, 0}, {{1000, 0}, {1100, 100}}}, {}},
        {"AT-002", {"source-B", L"Terminal", {2000, 0}, {{2000, 0}, {2100, 100}}}, {}}};
    check(sequence.Start(network) && sequence.CurrentId() == "AT-003" && sequence.Total() == 3,
          L"Use the current network's stable terminal order");
    check(sequence.Advance(network) == TerminalPropertySequence::Step::NotReady && sequence.Position() == 1,
          L"Validation failure or selection alone must not advance");
    sequence.Applied(network.id, NetworkItemType::AirTerminal, {"AT-003"});
    network.air_terminal_blocks_infos.front().metadata["flow"] = "250";
    check(sequence.ValidFor(network), L"Changing terminal properties preserves the sequence");
    check(sequence.Advance(network) == TerminalPropertySequence::Step::Next && sequence.CurrentId() == "AT-001",
          L"Successful Apply advances exactly once");
    check(sequence.Advance(network) == TerminalPropertySequence::Step::NotReady,
          L"Duplicate completion cannot skip another terminal");
    sequence.Applied(network.id, NetworkItemType::AirTerminal, {"AT-001"});
    check(sequence.Advance(network) == TerminalPropertySequence::Step::Next && sequence.CurrentId() == "AT-002",
          L"Visit all terminals independently");
    sequence.Applied(network.id, NetworkItemType::AirTerminal, {"AT-002"});
    check(sequence.Advance(network) == TerminalPropertySequence::Step::Completed && !sequence.Active(),
          L"Stop after the last successful Apply");
    for (int mutation = 0; mutation < 4; ++mutation) {
        sequence.Start(network);
        auto changed = network;
        if (mutation == 0)
            changed.id = "NET-OTHER";
        if (mutation == 1)
            changed.document_key = "drawing-B";
        if (mutation == 2)
            changed.air_terminal_blocks_infos.pop_back();
        if (mutation == 3)
            changed.air_terminal_blocks_infos.front().raw_block.source_id = "replacement";
        check(!sequence.ValidFor(changed), L"Reject replaced networks, drawings, terminals and source handles");
        sequence.Applied(network.id, NetworkItemType::AirTerminal, {"AT-003"});
        check(sequence.Advance(changed) == TerminalPropertySequence::Step::Cancelled && !sequence.Active(),
              L"Cancel a stale queued completion");
    }
    sequence.Start(network);
    sequence.Applied(network.id, NetworkItemType::Segment, {"AT-003"});
    check(!sequence.Active(), L"Applying unrelated properties cannot advance a terminal sequence");
    network.air_terminal_blocks_infos.resize(1);
    sequence.Start(network);
    sequence.Applied(network.id, NetworkItemType::AirTerminal, {"AT-003"});
    check(sequence.Advance(network) == TerminalPropertySequence::Step::Completed,
          L"Single-terminal networks finish without wrapping");
    sequence.Start(network);
    sequence.Stop();
    check(!sequence.Active(), L"Explicit stop clears all transient navigation state");
    fwprintf(log, L"Terminal property sequence: %d checks, %d errors.\n", checks, errors);
    return errors;
}

static int CheckTerminalPropertyWorkflow(FILE *log) {
    using namespace dsd::application;
    int checks = 0, errors = 0;
    const auto check = [&](bool passed, const wchar_t *description) {
        ++checks;
        if (!passed) {
            ++errors;
            fwprintf(log, L"FAIL: %ls\n", description);
        }
    };
    NetworkSession::ResetDraft();
    auto &session = NetworkSession::Current();
    session.network = std::make_unique<DuctNetwork>();
    auto &network = *session.network;
    network.id = "NET-SEQUENCE";
    network.document_key = "drawing-A";
    network.root = SourcePath{"root", L"Ducts", {{0, 0}, {3000, 0}}};
    network.air_terminal_blocks_infos = {
        {"AT-001", {"source-A", L"Terminal", {0, 0}, {{0, 0}, {100, 100}}}, {}},
        {"AT-002", {"source-B", L"Terminal", {2000, 0}, {{2000, 0}, {2100, 100}}}, {}}};
    const Metadata changes{
        {"flow", "250"}, {"width", "200"}, {"height", "200"}, {"face_size", "350 x 350"}, {"elevation", "2500"}};
    NetworkActions::SetAnalysisLocateHandler(CaptureTerminalLocate);
    NetworkActions::SetHandler(CaptureLabelRefresh);
    terminalLocateRequests.clear();
    rejectTerminalLocate = false;
    check(NetworkActions::CanStartTerminalProperties() && NetworkActions::StartTerminalProperties(nullptr),
          L"Start queues the existing smooth Locate handler");
    check(terminalLocateRequests.size() == 1 && terminalLocateRequests.back().item_id == "AT-001" &&
              terminalLocateRequests.back().terminal_sequence,
          L"First request identifies the current terminal workflow");
    const PropertiesSession::Selection first{network.id, {"AT-001"}, NetworkItemType::AirTerminal};
    PropertiesSession::Select(first);
    auto invalid = changes;
    invalid["flow"] = "-1";
    bool rejected = false;
    try {
        PropertiesSession::Apply(first, invalid);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected && PropertiesSession::Read() && session.terminalProperties.Position() == 1 &&
              !NetworkActions::AdvanceTerminalProperties() && terminalLocateRequests.size() == 1,
          L"Failed Apply retains selection and never advances");
    const int finishes = propertyFinishRequests;
    PropertiesSession::Apply(first, changes);
    check(!PropertiesSession::Read() && session.terminalProperties.Position() == 1 &&
              propertyFinishRequests == finishes + 1 && terminalLocateRequests.size() == 1,
          L"Successful Apply waits for queued drawing completion");
    check(NetworkActions::AdvanceTerminalProperties() && terminalLocateRequests.size() == 2 &&
              terminalLocateRequests.back().item_id == "AT-002" && session.terminalProperties.Position() == 2,
          L"Idle completion locates the next terminal");
    check(!NetworkActions::AdvanceTerminalProperties() && terminalLocateRequests.size() == 2,
          L"Repeated idle completion does not skip entries");
    PropertiesSession::Select({network.id, {"AT-002"}, NetworkItemType::AirTerminal});
    PropertiesSession::Apply(PropertiesSession::Read()->selection, changes);
    check(!NetworkActions::AdvanceTerminalProperties() && !session.terminalProperties.Active() &&
              terminalLocateRequests.size() == 2 && session.message.Find(L"complete") >= 0,
          L"Final Apply stops and reports completion");
    check(network.air_terminal_blocks_infos[0].metadata.at("flow") == "250" &&
              network.air_terminal_blocks_infos[1].metadata.at("flow") == "250",
          L"Both terminals retain their applied data");
    NetworkActions::StartTerminalProperties(nullptr);
    PropertiesSession::Select(first);
    PropertiesSession::Select({network.id, {"AT-002"}, NetworkItemType::AirTerminal});
    check(!session.terminalProperties.Active(), L"Manual selection of another element stops sequential editing");
    NetworkActions::StartTerminalProperties(nullptr);
    NetworkActions::RequestAnalysisLocate("AT-002", nullptr);
    check(!session.terminalProperties.Active() && !terminalLocateRequests.back().terminal_sequence,
          L"An explicit analysis Locate supersedes sequential editing");
    NetworkActions::StartTerminalProperties(nullptr);
    PropertiesSession::Select(first);
    PropertiesSession::Apply(first, changes);
    network.air_terminal_blocks_infos.pop_back();
    NetworkSession::Notify();
    check(!session.terminalProperties.Active() && !NetworkActions::AdvanceTerminalProperties(),
          L"Removing terminals cancels pending advancement");
    rejectTerminalLocate = true;
    check(!NetworkActions::StartTerminalProperties(nullptr) && !session.terminalProperties.Active(),
          L"A rejected host request leaves no active workflow");
    rejectTerminalLocate = false;
    session.busy = true;
    check(!NetworkActions::CanStartTerminalProperties(), L"Drawing mutations disable the start action");
    session.busy = false;
    NetworkActions::StartTerminalProperties(nullptr);
    NetworkSession::ResetDraft();
    check(!NetworkSession::Current().terminalProperties.Active(), L"Reset clears the entire sequence");
    NetworkActions::SetAnalysisLocateHandler(nullptr);
    NetworkActions::SetHandler(nullptr);
    fwprintf(log, L"Terminal property workflow: %d checks, %d errors.\n", checks, errors);
    return errors;
}

static int CheckTerminalSequenceUi(CWnd &frame, FILE *log) {
    using namespace dsd::application;
    int checks = 0, errors = 0;
    const auto check = [&](bool passed, const wchar_t *description) {
        ++checks;
        if (!passed) {
            ++errors;
            fwprintf(log, L"FAIL: %ls\n", description);
        }
    };
    NetworkSession::ResetDraft();
    ProbePage registration;
    PropertiesContent properties;
    if (!registration.CreatePage(&frame, 190) || !properties.CreateView(&frame, 191))
        return 1;
    registration.MoveWindow(0, 0, 540, 900);
    registration.ShowWindow(SW_SHOW);
    properties.MoveWindow(0, 0, 540, 1000);
    properties.ShowWindow(SW_HIDE);
    Pump();
    auto *button = static_cast<UiButton *>(registration.GetDlgItem(NC_TERMINAL_SEQUENCE));
    check(button && button->GetIcon() == UiButton::Icon::Edit && !button->IsWindowEnabled(),
          L"The existing-style icon is disabled without a current terminal network");
    DuctNetwork draft;
    draft.id = "NET-SEQUENCE-UI";
    draft.name = L"Terminal sequence QA";
    draft.document_key = "drawing-A";
    draft.root = SourcePath{"root", L"Ducts", {{0, 0}, {4000, 0}}};
    draft.lines = {*draft.root};
    draft.air_terminal_block_names = {L"Terminal"};
    const std::vector<dsd::geometry::Block> blocks{{"source-A", L"Terminal", {1000, 0}, {{950, -50}, {1050, 50}}},
                                                   {"source-B", L"Terminal", {4000, 0}, {{3950, -50}, {4050, 50}}}};
    auto &session = NetworkSession::Current();
    session.network = std::make_unique<DuctNetwork>(DuctUi::Application().prepare_network(draft, blocks));
    session.form.name = draft.name.c_str();
    registration.LoadForm(session.form);
    NetworkSession::Notify();
    Pump();
    check(button->IsWindowEnabled(), L"Picking terminals enables sequential editing");
    for (int width : {420, 540}) {
        registration.MoveWindow(0, 0, width, 900);
        Pump();
        CRect icon, count, label;
        button->GetWindowRect(icon);
        registration.GetDlgItem(NC_TERMINAL_COUNT)->GetWindowRect(count);
        registration.GetDlgItem(NC_TERMINAL_LABEL)->GetWindowRect(label);
        check(icon.Width() == icon.Height() && label.right <= count.left && count.right < icon.left,
              L"The icon, count and label remain separate at narrow and normal widths");
    }
    Capture(registration, L"terminal-sequence-registration.png");
    NetworkActions::SetAnalysisLocateHandler(CaptureTerminalLocate);
    NetworkActions::SetHandler(CaptureLabelRefresh);
    terminalLocateRequests.clear();
    rejectTerminalLocate = false;
    registration.SendDlgItemMessage(NC_TERMINAL_SEQUENCE, BM_CLICK);
    Pump();
    check(terminalLocateRequests.size() == 1 && session.terminalProperties.Position() == 1,
          L"The registration icon starts the workflow through Locate");
    const auto selectCurrent = [&] {
        PropertiesSession::Select(
            {session.network->id, {session.terminalProperties.CurrentId()}, NetworkItemType::AirTerminal});
        Pump();
    };
    selectCurrent();
    auto *terminalPage = properties.GetDlgItem(3802);
    CString subtitle;
    terminalPage->GetDlgItemText(EP_SUBTITLE, subtitle);
    check(PropertiesSession::Read() && subtitle.Find(L"1 of 2") >= 0 &&
              terminalPage->GetDlgItem(EP_APPLY)->IsWindowEnabled(),
          L"The selected terminal opens editable Properties with sequence progress");
    properties.ShowWindow(SW_SHOW);
    Pump();
    Capture(properties, L"terminal-sequence-properties.png");
    properties.ShowWindow(SW_HIDE);
    terminalPage->SetDlgItemText(EP_ELEVATION, L"2500");
    terminalPage->SetDlgItemText(EP_FIRST, L"250");
    terminalPage->SetDlgItemText(EP_THIRD, L"invalid");
    terminalPage->SendDlgItemMessage(EP_APPLY, BM_CLICK);
    Pump();
    check(PropertiesSession::Read() && session.terminalProperties.Position() == 1 && terminalLocateRequests.size() == 1,
          L"Invalid form input stays on the first terminal");
    terminalPage->SetDlgItemText(EP_THIRD, L"200");
    terminalPage->SendDlgItemMessage(EP_APPLY, BM_CLICK);
    Pump();
    check(session.terminalProperties.Position() == 1 && !PropertiesSession::Read(),
          L"Apply waits for host completion instead of racing the next selection");
    check(NetworkActions::AdvanceTerminalProperties(), L"Host completion advances to the second terminal");
    selectCurrent();
    terminalPage->GetDlgItemText(EP_SUBTITLE, subtitle);
    check(subtitle.Find(L"2 of 2") >= 0 && terminalPage->GetDlgItem(EP_APPLY)->IsWindowEnabled(),
          L"The next terminal replaces the form values and updates progress");
    terminalPage->SetDlgItemText(EP_ELEVATION, L"2600");
    terminalPage->SetDlgItemText(EP_FIRST, L"300");
    terminalPage->SetDlgItemText(EP_THIRD, L"250");
    terminalPage->SendDlgItemMessage(EP_APPLY, BM_CLICK);
    Pump();
    check(!NetworkActions::AdvanceTerminalProperties() && !session.terminalProperties.Active() &&
              terminalLocateRequests.size() == 2 && !terminalPage->GetDlgItem(EP_APPLY)->IsWindowEnabled(),
          L"The final terminal stops without wrapping or leaving an editable stale selection");
    check(session.network->air_terminal_blocks_infos[0].metadata.at("width") == "200" &&
              session.network->air_terminal_blocks_infos[1].metadata.at("width") == "250",
          L"Each terminal keeps its independent applied properties");
    const auto previousProject = DuctUi::Application().project_information();
    ProjectInformation project;
    project.building_levels = {{"LVL-0", L"Ground", 0, "A0"}};
    DuctUi::Application().register_project_information(project);
    session.network->multi_level = MultiLevelDefinition{};
    auto &definition = *session.network->multi_level;
    definition.levels = {{"LVL-0", {"AT-001", "AT-002"}, {L"Terminal"}, {}}};
    for (const auto &segment : session.network->segmented_lines_infos)
        definition.levels.front().item_ids.push_back(segment.id);
    definition.risers = {
        {"R-001", {{"C-001", "LVL-0", "indicator", {{{-200, -100}, {0, -100}, {0, 100}, {-200, 100}}}}}, {}}};
    NetworkSession::Notify();
    registration.SendMessage(WM_COMMAND, MAKEWPARAM(ML_LEVELS_SELECT, BN_CLICKED), 0);
    Pump();
    CWnd *multiButton = nullptr;
    for (auto *child = registration.GetWindow(GW_CHILD); child; child = child->GetWindow(GW_HWNDNEXT)) {
        CString caption;
        child->GetWindowText(caption);
        if (child->GetDlgCtrlID() >= ML_DYNAMIC_FIRST && caption == L"Apply air terminal properties in sequence")
            multiButton = child;
    }
    check(multiButton && multiButton->IsWindowEnabled(), L"Multi-level terminal cards expose the same sequence icon");
    if (multiButton) {
        multiButton->SendMessage(BM_CLICK);
        Pump();
        check(session.terminalProperties.Total() == 2 && terminalLocateRequests.size() == 3,
              L"The multi-level action visits all terminals in the current network");
    }
    if (previousProject)
        DuctUi::Application().register_project_information(*previousProject);
    else
        DuctUi::Application().clear_project_information();
    session.busy = true;
    NetworkSession::Notify();
    check(!button->IsWindowEnabled(), L"The sequence icon is disabled while a drawing action is busy");
    session.busy = false;
    NetworkSession::ResetDraft();
    Pump();
    check(!button->IsWindowEnabled(), L"Reset disables the icon and clears navigation state");
    properties.DestroyWindow();
    registration.DestroyWindow();
    NetworkActions::SetAnalysisLocateHandler(nullptr);
    NetworkActions::SetHandler(nullptr);
    fwprintf(log, L"Terminal sequence UI: %d checks, %d errors.\n", checks, errors);
    return errors;
}

class QaApp : public CWinApp {
    int exitCode_ = 1;

public:
    int ExitInstance() override {
        CWinApp::ExitInstance();
        return exitCode_;
    }

    BOOL InitInstance() override {
        CWinApp::InitInstance();
        UiStyle::StartGraphics();
        const bool fontsReady = Fonts::LoadForModule(AfxGetInstanceHandle());
        INITCOMMONCONTROLSEX common = {sizeof(common), ICC_WIN95_CLASSES};
        InitCommonControlsEx(&common);
        FILE *log = nullptr;
        _wfopen_s(&log, L"qa.log", L"w");
        if (!log)
            return FALSE;
        setvbuf(log, nullptr, _IONBF, 0);
        int errors = fontsReady ? 0 : 1;
        {
            QaFrame frame;
            if (!frame.Create(nullptr, L"Network controls QA", WS_OVERLAPPEDWINDOW, CRect(0, 0, 700, 900)))
                return FALSE;
            frame.SetWindowPos(nullptr, -30000, -30000, 700, 900, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
            if (CString(m_lpCmdLine).Find(L"--terminal-sequence-only") >= 0) {
                errors += CheckTerminalPropertySequence(log);
                errors += CheckTerminalPropertyWorkflow(log);
                errors += CheckTerminalSequenceUi(frame, log);
                fclose(log);
                frame.DestroyWindow();
                Fonts::Unload();
                UiStyle::StopGraphics();
                exitCode_ = errors ? 1 : 0;
                return FALSE;
            }
            if (CString(m_lpCmdLine).Find(L"--analysis-results-only") >= 0) {
                errors += CheckAnalysisResultsUi(frame, log);
                fclose(log);
                frame.DestroyWindow();
                Fonts::Unload();
                UiStyle::StopGraphics();
                exitCode_ = errors ? 1 : 0;
                return FALSE;
            }
            if (CString(m_lpCmdLine).Find(L"--analysis-only") >= 0) {
                errors += CheckNetworkAnalysisPreflight(log);
                fclose(log);
                frame.DestroyWindow();
                Fonts::Unload();
                UiStyle::StopGraphics();
                exitCode_ = errors ? 1 : 0;
                return FALSE;
            }
            if (CString(m_lpCmdLine).Find(L"--sections-only") >= 0) {
                errors += CheckSectionsUi(frame, log);
                fclose(log);
                frame.DestroyWindow();
                Fonts::Unload();
                UiStyle::StopGraphics();
                exitCode_ = errors ? 1 : 0;
                return FALSE;
            }
            errors += CheckTerminalPropertySequence(log);
            errors += CheckTerminalPropertyWorkflow(log);
            errors += CheckTerminalSequenceUi(frame, log);
            ProbePage registration;
            RegisteredNetworksPage registered;
            ReportsContent reports;
            ProjectInformationPage projectInfo;
            NetworkSession::Reset();
            if (!registration.CreatePage(&frame, 100) || !registered.CreatePage(&frame, 101))
                return FALSE;
            registration.MoveWindow(0, 0, 540, 700);
            registration.ShowWindow(SW_SHOW);
            registered.MoveWindow(0, 0, 540, 700);
            registered.ShowWindow(SW_HIDE);
            Pump();

            {
                // Flow edits on any level must clear an earlier sizing warning.
                using namespace dsd::application;
                auto previous = std::move(NetworkSession::Current());
                NetworkSession::Current() = NetworkDraftSession{};
                auto &session = NetworkSession::Current();
                session.network = std::make_unique<DuctNetwork>();
                auto &network = *session.network;
                network.multi_level = MultiLevelDefinition{};
                network.multi_level->levels = {{"LVL-0", {"AT-001"}}, {"LVL-1", {"AT-002"}}};
                for (const auto &id : {"AT-001", "AT-002"}) {
                    BlockInfo terminal{};
                    terminal.id = id;
                    terminal.metadata["flow"] = "0";
                    network.air_terminal_blocks_infos.push_back(std::move(terminal));
                }
                registration.LoadForm(session.form);
                CString warning, velocity;
                registration.GetDlgItemText(NC_SIZING_WARNING, warning);
                if (warning.IsEmpty())
                    ++errors;
                network.air_terminal_blocks_infos[0].metadata["flow"] = "500";
                network.air_terminal_blocks_infos[1].metadata["flow"] = "700";
                NetworkSession::Notify();
                registration.GetDlgItemText(NC_SIZING_WARNING, warning);
                registration.GetDlgItemText(NC_VELOCITY, velocity);
                const auto expected =
                    FrictionVelocityService{}.convert(network, {}, FrictionVelocityInput::HeadLoss, 0.1);
                if (!warning.IsEmpty() || !expected.velocity_fpm ||
                    std::abs(std::wcstod(velocity.GetString(), nullptr) - *expected.velocity_fpm) > 1e-5)
                    ++errors;
                // Enter commits the linked velocity field in multi-level mode too.
                registration.SetDlgItemText(NC_VELOCITY, L"1250");
                registration.GetDlgItem(NC_VELOCITY)->SetFocus();
                MSG enter{};
                enter.message = WM_KEYDOWN;
                enter.wParam = VK_RETURN;
                if (!registration.PreTranslateMessage(&enter))
                    ++errors;
                registration.GetDlgItemText(NC_HEAD, warning);
                const auto reverse =
                    FrictionVelocityService{}.convert(network, {}, FrictionVelocityInput::Velocity, 1250);
                if (!reverse.head_loss_in_wg_per_100ft ||
                    std::abs(std::wcstod(warning.GetString(), nullptr) - *reverse.head_loss_in_wg_per_100ft) > 1e-8)
                    ++errors;
                NetworkSession::Current() = std::move(previous);
                registration.LoadForm(NetworkSession::Current().form);
                fwprintf(log,
                         L"Multi-level sizing: terminal flow refresh, stale warning "
                         L"removal and Enter synchronization. Errors: %d\n",
                         errors);
            }

            {
                using namespace dsd::application;
                auto previous = std::move(NetworkSession::Current());
                const auto previousProject = DuctUi::Application().project_information();
                ProjectInformation project;
                project.building_levels = {
                    {"LVL-0", L"Ground", 0, "A0"}, {"LVL-1", L"First", 4000, "A1"}, {"LVL-2", L"Second", 8000, "A2"}};
                DuctUi::Application().register_project_information(project);
                NetworkSession::Current() = NetworkDraftSession{};
                auto &session = NetworkSession::Current();
                session.network = std::make_unique<DuctNetwork>();
                session.network->root = SourcePath{"A", L"Ducts", {{0, 0}, {1000, 0}}};
                session.network->multi_level = MultiLevelDefinition{};
                auto &definition = *session.network->multi_level;
                definition.levels = {
                    {"LVL-0", {}, {L"Terminal"}, L"Damper"}, {"LVL-1", {}, {}, {}}, {"LVL-2", {}, {}, {}}};
                definition.risers = {{"R-01", {}, {}}, {"R-02", {}, {}}};
                registration.LoadForm(session.form);
                const auto findCaption = [&](const CString &caption) -> CWnd * {
                    for (HWND child = ::GetWindow(registration.m_hWnd, GW_CHILD); child;
                         child = ::GetWindow(child, GW_HWNDNEXT)) {
                        CString text;
                        CWnd::FromHandle(child)->GetWindowText(text);
                        if (text == caption)
                            return CWnd::FromHandle(child);
                    }
                    return nullptr;
                };
                // Empty level configuration must not disable the first connection.
                auto *add = findCaption(L"+ Add Connection");
                if (!add || !add->IsWindowEnabled())
                    ++errors;
                registration.SendMessage(WM_COMMAND, MAKEWPARAM(ML_LEVELS_SELECT, BN_CLICKED), 0);
                auto *summary = static_cast<UiButton *>(registration.GetDlgItem(ML_LEVELS_SELECT));
                if (summary->ChoiceSummary().Find(L"0 levels") < 0 || findCaption(L"\x25BC  Ground"))
                    ++errors;
                definition.risers[0].connections = {{"C-001", "LVL-0", "B0", {}}};
                definition.risers[1].connections = {{"C-002", "LVL-1", "B1", {}}};
                NetworkSession::Notify();
                if (summary->ChoiceSummary().Find(L"2 levels") < 0 || !findCaption(L"\x25BC  Ground") ||
                    !findCaption(L"\x25BC  First") || findCaption(L"\x25BC  Second"))
                    ++errors;
                // A shared level stays visible until its last connection is removed.
                definition.risers[1].connections.push_back({"C-003", "LVL-0", "B2", {}});
                definition.risers[0].connections.clear();
                NetworkSession::Notify();
                if (!findCaption(L"\x25BC  Ground"))
                    ++errors;
                definition.risers[1].connections.pop_back();
                NetworkSession::Notify();
                if (findCaption(L"\x25BC  Ground") || summary->ChoiceSummary().Find(L"1 levels") < 0)
                    ++errors;
                definition.risers[0].connections = {{"C-004", "LVL-0", "B3", {}}};
                NetworkSession::Notify();
                if (!findCaption(L"\x25BC  Ground") ||
                    definition.levels[0].air_terminal_block_names != std::vector<std::wstring>{L"Terminal"} ||
                    definition.levels[0].damper_block_name != L"Damper")
                    ++errors;
                definition.risers.clear();
                NetworkSession::Notify();
                if (summary->ChoiceSummary().Find(L"0 levels") < 0 || findCaption(L"\x25BC  Ground"))
                    ++errors;
                NetworkSession::Current() = std::move(previous);
                if (previousProject)
                    DuctUi::Application().register_project_information(*previousProject);
                else
                    DuctUi::Application().clear_project_information();
                registration.LoadForm(NetworkSession::Current().form);
                fwprintf(log,
                         L"Connected levels: empty initial list, union of risers, "
                         L"last-connection removal, retained block types and available "
                         L"connection capacity. Errors: %d\n",
                         errors);
            }

            ResizeProbe sizingProbe;
            HWND measuredCombo = registration.GetDlgItem(NC_MIN)->m_hWnd;
            SetWindowSubclass(measuredCombo, ProbeScrollResize, 1, reinterpret_cast<DWORD_PTR>(&sizingProbe));
            for (int i = 0; i < 12; ++i) {
                registration.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
                registration.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(WHEEL_DELTA)), 0);
            }
            RemoveWindowSubclass(measuredCombo, ProbeScrollResize, 1);
            if (sizingProbe.attempts != 0 || sizingProbe.sizeMessages != 0)
                ++errors;
            fwprintf(log,
                     L"Scroll resize probe: %d resize attempts, %d WM_SIZE messages "
                     L"across 24 wheel events\n",
                     sizingProbe.attempts, sizingProbe.sizeMessages);

            CString value;
            registration.GetDlgItemText(NC_NAME, value);
            if (!value.IsEmpty())
                ++errors;
            if (registration.GetDlgItem(NC_TERMINAL)->IsWindowEnabled() ||
                registration.GetDlgItem(NC_DAMPER)->IsWindowEnabled() || NetworkSession::CanRegister())
                ++errors;
            if (!NetworkSession::Drafts().empty())
                ++errors;
            if (registration.GetDlgItem(NC_REGISTER) ||
                (registration.GetDlgItem(NC_ANALYSIS_RESULTS)->GetStyle() & WS_VISIBLE))
                ++errors;
            registration.GetDlgItemText(NC_ANALYZE, value);
            if (value != L"Analyze Network")
                ++errors;
            {
                CClientDC dc(&registration);
                auto old = dc.SelectObject(registration.GetDlgItem(NC_TITLE)->GetFont());
                wchar_t face[128] = {};
                GetTextFaceW(dc.m_hDC, 128, face);
                fwprintf(log, L"Title font: %s\n", face);
                dc.SelectObject(old);
            }
            for (auto probe : {std::pair<UINT, const wchar_t *>{NC_NAME_LABEL, L"Inter"},
                               {NC_ROOT, L"Inter SemiBold"},
                               {NC_TITLE, L"Inter SemiBold"}}) {
                CClientDC dc(&registration);
                auto old = dc.SelectObject(registration.GetDlgItem(probe.first)->GetFont());
                wchar_t face[128] = {};
                GetTextFaceW(dc.m_hDC, 128, face);
                TEXTMETRIC metric = {};
                GetTextMetricsW(dc.m_hDC, &metric);
                fwprintf(log, L"Font probe %u: %s, weight %ld\n", probe.first, face, metric.tmWeight);
                if (_wcsicmp(face, probe.second) != 0)
                    ++errors;
                dc.SelectObject(old);
            }
            Capture(registration, L"registration-top.png");
            CRect before;
            registration.GetDlgItem(NC_NAME_LABEL)->GetWindowRect(&before);
            for (int cycle = 0; cycle < 20; ++cycle) {
                registration.SendMessage(WM_VSCROLL, SB_PAGEDOWN);
                registration.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
                registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                registration.MoveWindow(0, 0, cycle % 2 ? 540 : 460, cycle % 2 ? 700 : 450);
                Pump();
                registration.SendMessage(WM_VSCROLL, SB_TOP);
                if (registration.ScrollPosition() != 0)
                    ++errors;
            }
            registration.MoveWindow(0, 0, 540, 700);
            Pump();
            CRect after;
            registration.GetDlgItem(NC_NAME_LABEL)->GetWindowRect(&after);
            if (before != after)
                ++errors;
            if (registration.GetStyle() & WS_VSCROLL)
                ++errors;
            CWnd *rail = registration.GetDlgItem(2900);
            CRect railRect;
            rail->GetClientRect(&railRect);
            registration.SendMessage(WM_VSCROLL, SB_TOP);
            rail->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(7, railRect.bottom - 10));
            if (registration.ScrollPosition() <= 0)
                ++errors;
            registration.SendMessage(WM_VSCROLL, SB_TOP);
            rail->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(7, 12));
            rail->SendMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(7, railRect.bottom - 12));
            rail->SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(7, railRect.bottom - 12));
            if (registration.ScrollPosition() <= 0)
                ++errors;
            registration.SendMessage(WM_VSCROLL, SB_TOP);
            rail->SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
            if (registration.ScrollPosition() <= 0)
                ++errors;
            registration.SendMessage(WM_VSCROLL, SB_TOP);
            Pump();
            Capture(registration, L"registration-after-scroll.png");
            registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
            Pump();
            if (registration.ScrollPosition() <= 0)
                ++errors;
            Capture(registration, L"registration-bottom.png");
            {
                registration.SendMessage(WM_VSCROLL, SB_TOP);
                Pump();
                const auto formBefore = NetworkSession::Current().form;
                NetworkActions::SetHandler(CapturePrototypeRequest);
                prototypeRequests.clear();
                const auto visible = [&](UINT id) {
                    return (registration.GetDlgItem(id)->GetStyle() & WS_VISIBLE) != 0;
                };
                const auto byText = [&](LPCTSTR text) -> CWnd * {
                    for (HWND child = ::GetWindow(registration.m_hWnd, GW_CHILD); child;
                         child = ::GetWindow(child, GW_HWNDNEXT)) {
                        CString value;
                        ::GetWindowText(child, value.GetBuffer(256), 256);
                        value.ReleaseBuffer();
                        if (value == text)
                            return CWnd::FromHandle(child);
                    }
                    return nullptr;
                };
                // WM_PRINT previews do not prove that live sibling HWNDs are
                // unobscured. Check front-to-back hit order even for controls outside
                // the viewport.
                const auto uncovered = [&](CWnd *control) {
                    if (!control)
                        return false;
                    CRect target;
                    control->GetWindowRect(&target);
                    const CPoint point = target.CenterPoint();
                    for (HWND child = ::GetWindow(registration.m_hWnd, GW_CHILD); child;
                         child = ::GetWindow(child, GW_HWNDNEXT)) {
                        if (!(::GetWindowLongPtr(child, GWL_STYLE) & WS_VISIBLE))
                            continue;
                        CRect rect;
                        ::GetWindowRect(child, &rect);
                        if (rect.PtInRect(point))
                            return child == control->m_hWnd;
                    }
                    return false;
                };
                const auto click = [&](CWnd *control) {
                    if (!control) {
                        ++errors;
                        return;
                    }
                    registration.SendMessage(WM_COMMAND, MAKEWPARAM(control->GetDlgCtrlID(), BN_CLICKED),
                                             reinterpret_cast<LPARAM>(control->m_hWnd));
                    Pump();
                };
                const auto below = [&](CWnd *header, LPCTSTR caption) -> CWnd * {
                    if (!header)
                        return nullptr;
                    CRect anchor;
                    header->GetWindowRect(&anchor);
                    CWnd *result = nullptr;
                    int distance = 100000;
                    for (HWND child = ::GetWindow(registration.m_hWnd, GW_CHILD); child;
                         child = ::GetWindow(child, GW_HWNDNEXT)) {
                        CString text;
                        ::GetWindowText(child, text.GetBuffer(256), 256);
                        text.ReleaseBuffer();
                        CRect rect;
                        ::GetWindowRect(child, &rect);
                        if (text == caption && rect.top >= anchor.top && rect.top - anchor.top < distance) {
                            result = CWnd::FromHandle(child);
                            distance = rect.top - anchor.top;
                        }
                    }
                    return result;
                };
                if (!static_cast<UiButton *>(registration.GetDlgItem(ML_SINGLE))->Selected() || !visible(NC_TERMINAL) ||
                    visible(ML_RISERS_SELECT))
                    ++errors;
                Capture(registration, L"network-scope.png");
                if (byText(L"Configure") || byText(L"Close configuration"))
                    ++errors;
                click(registration.GetDlgItem(ML_MULTI));
                if (!static_cast<UiButton *>(registration.GetDlgItem(ML_MULTI))->Selected() || visible(NC_TERMINAL) ||
                    visible(NC_DAMPER) || !visible(NC_ROOT) || !visible(ML_RISERS_SELECT) || !visible(NC_METHOD))
                    ++errors;
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->ChoiceSummary();
                if (value.Find(L"2 risers") < 0 || value.Find(L"5 connections") < 0)
                    ++errors;
                if (!static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->Selected() ||
                    !byText(L"\x25BC  Riser R-01") || byText(L"Configure") || byText(L"Close configuration"))
                    ++errors;
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_LEVELS_SELECT))->ChoiceSummary();
                if (value.Find(L"3 levels") < 0 || value.Find(L"3 configured") < 0)
                    ++errors;
                for (UINT id : {NC_ANALYZE, NC_REFRESH}) {
                    if (registration.GetDlgItem(id)->IsWindowEnabled())
                        ++errors;
                    registration.SendMessage(WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
                }
                // Root keeps its existing selection request; all new selectors stay
                // local.
                click(registration.GetDlgItem(NC_ROOT));
                if (prototypeRequests.size() != 1 || prototypeRequests[0] != NetworkActions::Action::PickRoot)
                    ++errors;
                prototypeRequests.clear();
                auto *method = static_cast<CComboBox *>(registration.GetDlgItem(NC_METHOD));
                method->SetCurSel(1);
                registration.SendMessage(WM_COMMAND, MAKEWPARAM(NC_METHOD, CBN_SELCHANGE),
                                         reinterpret_cast<LPARAM>(method->m_hWnd));
                if (!visible(NC_VELOCITY) || visible(NC_HEAD) ||
                    NetworkSession::Current().form.sizingMethod != formBefore.sizingMethod)
                    ++errors;
                method->SetCurSel(0);
                registration.SendMessage(WM_COMMAND, MAKEWPARAM(NC_METHOD, CBN_SELCHANGE),
                                         reinterpret_cast<LPARAM>(method->m_hWnd));
                registration.SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 420));
                Pump();
                const int mainScroll = registration.ScrollPosition();
                const auto methodPosition = [&] {
                    CRect rect;
                    registration.GetDlgItem(NC_METHOD)->GetWindowRect(&rect);
                    return rect.top + registration.ScrollPosition();
                };
                const int riserMethodTop = methodPosition();
                if (!uncovered(registration.GetDlgItem(ML_RISERS_SELECT)) ||
                    !uncovered(registration.GetDlgItem(ML_LEVELS_SELECT)))
                    ++errors;
                Capture(registration, L"multilevel-main.png", true);
                registration.MoveWindow(0, 0, 420, 700);
                Pump();
                Capture(registration, L"multilevel-main-narrow.png", true);
                {
                    CRect a, b;
                    registration.GetDlgItem(ML_RISERS_SELECT)->GetWindowRect(&a);
                    registration.GetDlgItem(ML_LEVELS_SELECT)->GetWindowRect(&b);
                    if (a.top != b.top || b.left <= a.right || a.Height() != b.Height() ||
                        !uncovered(registration.GetDlgItem(ML_RISERS_SELECT)) ||
                        !uncovered(registration.GetDlgItem(ML_LEVELS_SELECT)))
                        ++errors;
                }
                registration.MoveWindow(0, 0, 540, 700);
                Pump();
                click(registration.GetDlgItem(ML_RISERS_SELECT));
                if (!visible(ML_DETAIL_TITLE) || !visible(NC_NAME) || !visible(NC_METHOD) || !visible(ML_MULTI) ||
                    methodPosition() != riserMethodTop)
                    ++errors;
                if (!byText(L"\x25BC  Riser R-01") || !byText(L"\x25BC  Riser R-02"))
                    ++errors;
                {
                    CRect rect;
                    registration.GetDlgItem(ML_DETAIL_TITLE)->GetWindowRect(&rect);
                    registration.ScreenToClient(&rect);
                    registration.SendMessage(
                        WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, registration.ScrollPosition() + rect.top - 24));
                    Pump();
                    Capture(registration, L"multilevel-risers.png", true);
                    registration.MoveWindow(0, 0, 420, 700);
                    Pump();
                    Capture(registration, L"multilevel-risers-narrow.png", true);
                    registration.MoveWindow(0, 0, 540, 700);
                    Pump();
                    registration.SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, mainScroll));
                    Pump();
                }
                // Switching summary cards replaces only the inline editor.
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                if (byText(L"\x25BC  Riser R-01") || !byText(L"\x25BC  Ground Floor") || !visible(NC_METHOD))
                    ++errors;
                click(registration.GetDlgItem(ML_RISERS_SELECT));
                if (!byText(L"\x25BC  Riser R-01") || byText(L"\x25BC  Ground Floor"))
                    ++errors;
                if (!uncovered(registration.GetDlgItem(ML_ADD_RISER)) || !uncovered(byText(L"C-001")))
                    ++errors;
                click(byText(L"Edit connection"));
                registration.GetDlgItemText(ML_DETAIL_NOTICE, value);
                if (value.Find(L"C-001") < 0 || !prototypeRequests.empty())
                    ++errors;
                click(registration.GetDlgItem(ML_ADD_RISER));
                auto *third = byText(L"\x25BC  Riser R-03");
                if (!third)
                    ++errors;
                click(below(third, L"+ Add Connection"));
                if (!byText(L"C-006") || !byText(L"Ground Floor") || byText(L"Select level...") ||
                    byText(L"Select opening (demo)") || byText(L"Opening selected (demo)"))
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->ChoiceStatus();
                if (value != L"Configured")
                    ++errors;
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->ChoiceSummary();
                if (value.Find(L"3 risers") < 0 || value.Find(L"6 connections") < 0)
                    ++errors;
                if (registration.ScrollPosition() != mainScroll || !visible(NC_METHOD))
                    ++errors;
                click(registration.GetDlgItem(ML_RISERS_SELECT));
                third = byText(L"\x25BC  Riser R-03");
                if (!byText(L"C-006"))
                    ++errors; // IDs survive switching editors.
                // The nearest Remove below this heading is its own riser action.
                // Collapse first, expand again, then remove its connection row.
                click(third);
                third = byText(L"\x25B6  Riser R-03");
                if (!third)
                    ++errors;
                click(third);
                third = byText(L"\x25BC  Riser R-03");
                auto *removeRiser = below(third, L"Remove");
                CWnd *removeConnection = nullptr;
                if (removeRiser) {
                    CRect anchor;
                    removeRiser->GetWindowRect(&anchor);
                    int distance = 100000;
                    for (HWND child = ::GetWindow(registration.m_hWnd, GW_CHILD); child;
                         child = ::GetWindow(child, GW_HWNDNEXT)) {
                        CString text;
                        ::GetWindowText(child, text.GetBuffer(64), 64);
                        text.ReleaseBuffer();
                        CRect rect;
                        ::GetWindowRect(child, &rect);
                        if (text == L"Remove" && rect.top > anchor.top && rect.top - anchor.top < distance) {
                            removeConnection = CWnd::FromHandle(child);
                            distance = rect.top - anchor.top;
                        }
                    }
                }
                click(removeConnection);
                if (byText(L"C-006") || !byText(L"C-001"))
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->ChoiceStatus();
                if (value != L"Incomplete")
                    ++errors;
                click(registration.GetDlgItem(ML_RISERS_SELECT));
                click(below(byText(L"\x25BC  Riser R-03"), L"Remove"));
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                value = static_cast<UiButton *>(registration.GetDlgItem(ML_RISERS_SELECT))->ChoiceSummary();
                if (value.Find(L"2 risers") < 0 || value.Find(L"5 connections") < 0)
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                if (!byText(L"\x25BC  Ground Floor") ||
                    !static_cast<UiButton *>(registration.GetDlgItem(ML_LEVELS_SELECT))->Selected())
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                if (!byText(L"\x25BC  Ground Floor") || !byText(L"12 selected") || !byText(L"18 selected") ||
                    !byText(L"15 selected"))
                    ++errors;
                click(byText(L"Select air terminals (demo)"));
                click(byText(L"Select dampers (demo)"));
                registration.GetDlgItemText(ML_DETAIL_NOTICE, value);
                if (value.Find(L"no drawing selection") < 0)
                    ++errors;
                {
                    CRect rect;
                    registration.GetDlgItem(ML_DETAIL_TITLE)->GetWindowRect(&rect);
                    registration.ScreenToClient(&rect);
                    registration.SendMessage(
                        WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, registration.ScrollPosition() + rect.top - 24));
                    Pump();
                    Capture(registration, L"multilevel-levels.png", true);
                }
                click(byText(L"\x25BC  Ground Floor"));
                if (!byText(L"\x25B6  Ground Floor"))
                    ++errors;
                click(byText(L"\x25B6  Ground Floor"));
                for (int i = 0; i < 12; ++i) {
                    registration.MoveWindow(0, 0, i % 2 ? 540 : 420, i % 2 ? 700 : 380);
                    registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    registration.SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                }
                registration.MoveWindow(0, 0, 540, 700);
                if (!prototypeRequests.empty() || !NetworkSession::Drafts().empty() ||
                    NetworkSession::Current().form.sizingMethod != formBefore.sizingMethod ||
                    NetworkSession::Current().form.name != formBefore.name)
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                click(registration.GetDlgItem(ML_SINGLE));
                if (!visible(NC_TERMINAL) || !visible(NC_DAMPER) || visible(ML_RISERS_SELECT))
                    ++errors;
                registration.GetDlgItemText(NC_INCREMENT, value);
                if (value != formBefore.increment)
                    ++errors;
                registration.GetDlgItemText(NC_MATERIAL, value);
                if (value != formBefore.material)
                    ++errors;
                click(registration.GetDlgItem(ML_MULTI));
                click(registration.GetDlgItem(ML_RISERS_SELECT));
                if (!byText(L"\x25BC  Riser R-01") || byText(L"\x25BC  Riser R-03"))
                    ++errors;
                click(registration.GetDlgItem(ML_LEVELS_SELECT));
                click(registration.GetDlgItem(ML_SINGLE));
                registration.SendMessage(WM_VSCROLL, SB_TOP);
                Pump();
                NetworkActions::SetHandler(nullptr);
                fwprintf(log,
                         L"Multi-level UI: default scope, native cards, mock "
                         L"riser/connection add/remove with retained IDs and read-only "
                         L"levels, expandable levels, side-by-side selectors, "
                         L"default/shared editor, same-card stability and scroll retention, "
                         L"shared field retention, 12 resize/scroll cycles, root request "
                         L"and prototype domain/action isolation. Errors: %d\n",
                         errors);
            }
            // Explicit fixtures for card/search/report checks; product startup
            // remains empty.
            for (int i = 0; i < 3; ++i) {
                NetworkDraft fixture;
                fixture.id = i + 1;
                fixture.flowSource = dsd::application::NetworkFlowSource::ManualDuctFlows;
                fixture.name = i == 0 ? L"Supply Network 01" : i == 1 ? L"Return Network 01" : L"Exhaust Network 01";
                fixture.system = i == 0 ? L"Supply Air" : i == 1 ? L"Return Air" : L"Exhaust Air";
                fixture.segmentCount = L"3";
                fixture.totalFlow = L"0 CFM";
                fixture.status = L"Fixture";
                using namespace dsd::application;
                DuctNetwork data;
                data.id = network_item_id("NET", i + 1);
                data.flow_source = NetworkFlowSource::ManualDuctFlows;
                data.name = std::wstring(fixture.name.GetString());
                data.root = SourcePath{"Fixture", L"Ducts", {{0, 0}, {1000, 0}, {1000, 1000}, {2000, 1000}}};
                data.lines = {*data.root};
                data = ProjectInfo::Application().prepare_network(data, {});
                for (auto &segment : data.segmented_lines_infos)
                    segment.metadata = {{"width", "300"}, {"height", "200"}, {"flow", "0"}};
                AddRegistrationInputs(data);
                ProjectInfo::Application().register_network(data);
                NetworkSession::Drafts().push_back(fixture);
            }
            registered.Rebuild();
            registration.ShowWindow(SW_HIDE);
            registered.ShowWindow(SW_SHOW);
            Pump();
            registered.GetDlgItem(6000)->SetFocus();
            Pump();
            Capture(registered, L"registered-networks.png");
            registered.SendMessage(WM_COMMAND, MAKEWPARAM(6000, BN_CLICKED), 0);
            Pump();
            {
                CString title;
                registered.GetDlgItem(6000)->GetWindowText(title);
                CRect r;
                registered.GetDlgItem(6000)->GetClientRect(&r);
                fwprintf(log, L"Collapsed title: %s (client %d x %d)\n", title.GetString(), r.Width(), r.Height());
            }
            NetworkActions::SetVisibilityHandler(CaptureVisibility);
            registered.SendDlgItemMessage(9000, BM_CLICK);
            Pump();
            if (!visibilityRequest || visibilityRequest->network_id != "NET-001" || visibilityRequest->visible ||
                NetworkSession::Drafts()[0].visualizationVisible)
                ++errors;
            if (static_cast<UiButton *>(registered.GetDlgItem(9000))->GetIcon() != UiButton::Icon::EyeOff ||
                (registered.GetDlgItem(8000)->GetStyle() & WS_VISIBLE))
                ++errors;
            auto *deleteButton = static_cast<UiButton *>(registered.GetDlgItem(10000));
            if (deleteButton->GetIcon() != UiButton::Icon::Delete ||
                deleteButton->Role() != UiStyle::ButtonRole::Removal)
                ++errors;
            const auto formCount = NetworkSession::Drafts().size(),
                       applicationCount = DuctUi::Application().registered_networks().size();
            const auto retained = NetworkSession::Drafts().front();
            NetworkActions::SetDeletionHandler(CaptureDeletion);
            for (int answer : {IDNO, IDYES}) {
                deletionRequest.reset();
                previewAnswer = answer;
                previewSeen = previewNamed = false;
                const auto timer = SetTimer(nullptr, 0, 100, AnswerPreview);
                registered.SendDlgItemMessage(10000, BM_CLICK);
                KillTimer(nullptr, timer);
                if (!previewSeen || !previewNamed || NetworkSession::Drafts().size() != formCount ||
                    DuctUi::Application().registered_networks().size() != applicationCount ||
                    NetworkSession::Drafts().front().id != retained.id ||
                    NetworkSession::Drafts().front().name != retained.name ||
                    NetworkSession::Drafts().front().visualizationVisible != retained.visualizationVisible)
                    ++errors;
                if (answer == IDNO && deletionRequest)
                    ++errors;
                if (answer == IDYES && deletionRequest != std::optional<std::string>{"NET-001"})
                    ++errors;
            }
            NetworkActions::SetDeletionHandler(nullptr);
            registered.GetDlgItemText(NC_LIST_NOTICE, value);
            if (value.Find(L"queued") < 0)
                ++errors;
            fwprintf(log,
                     L"Network delete: named confirmation queues the exact network "
                     L"ID only after Yes; model changes wait for command execution. "
                     L"Errors: %d\n",
                     errors);
            if (registered.GetDlgItem(8000)->GetStyle() & WS_VISIBLE)
                ++errors;
            NetworkSession::EditRegistered(0);
            if (NetworkSession::Current().form.visualizationVisible)
                ++errors;
            NetworkSession::ResetDraft();
            if (NetworkSession::Drafts()[0].visualizationVisible)
                ++errors;
            registered.SendDlgItemMessage(9000, BM_CLICK);
            Pump();
            if (!NetworkSession::Drafts()[0].visualizationVisible ||
                static_cast<UiButton *>(registered.GetDlgItem(9000))->GetIcon() != UiButton::Icon::Eye)
                ++errors;
            NetworkSession::Current().busy = true;
            NetworkSession::Notify();
            if (registered.GetDlgItem(9000)->IsWindowEnabled() || registered.GetDlgItem(10000)->IsWindowEnabled())
                ++errors;
            NetworkSession::Current().busy = false;
            NetworkSession::Notify();
            NetworkActions::SetVisibilityHandler(nullptr);
            fwprintf(log,
                     L"Network toolbar: hide/show, icon state, collapsed card retention, "
                     L"Modify visibility retention, busy state. Errors: %d\n",
                     errors);
            Capture(registered, L"registered-collapsed.png");
            registered.SendMessage(WM_COMMAND, MAKEWPARAM(6000, BN_CLICKED), 0);
            Pump();
            CRect buttonRect;
            registered.GetDlgItem(8000)->GetWindowRect(&buttonRect);
            if (!registered.GetDlgItem(8000)->IsWindowVisible() && ::IsWindowVisible(frame.m_hWnd))
                ++errors;
            registration.SendDlgItemMessage(NC_FLOW, BM_CLICK);
            Pump();
            if (registration.IsDlgButtonChecked(NC_FLOW) != BST_CHECKED)
                ++errors;
            registration.SendDlgItemMessage(NC_FLOW, BM_CLICK);
            Pump();
            if (registration.IsDlgButtonChecked(NC_FLOW) != BST_UNCHECKED)
                ++errors;
            registered.SetDlgItemText(NC_SEARCH, L"return");
            Pump();
            registered.GetDlgItemText(NC_COUNT, value);
            if (value != L"1 of 3 networks")
                ++errors;
            registered.SetDlgItemText(NC_SEARCH, L"unmatched");
            Pump();
            registered.GetDlgItemText(NC_COUNT, value);
            if (value != L"0 of 3 networks")
                ++errors;
            if (registered.GetDlgItem(2900)->GetStyle() & WS_VISIBLE)
                ++errors;
            registered.SetDlgItemText(NC_SEARCH, L"");
            Pump();
            registered.GetDlgItemText(NC_COUNT, value);
            if (value != L"3 of 3 networks")
                ++errors;
            if (!(registered.GetDlgItem(2900)->GetStyle() & WS_VISIBLE))
                ++errors;

            {
                registered.ShowWindow(SW_HIDE);
                registration.ShowWindow(SW_SHOW);
                Pump();
                for (auto item : {std::pair<UINT, const wchar_t *>{NC_METHOD, L"Equal Friction"},
                                  {NC_INCREMENT, L"25"},
                                  {NC_MIN, L"100"},
                                  {NC_MAX, L"2000"},
                                  {NC_ASPECT, L"2.0"},
                                  {NC_HEAD, L"0.1"},
                                  {NC_VELOCITY, L"1000"},
                                  {NC_MATERIAL, L"Galvanized Steel"},
                                  {NC_ROUGHNESS, L"0.21336"}}) {
                    registration.GetDlgItemText(item.first, value);
                    if (value != item.second)
                        ++errors;
                }
                auto visible = [&](UINT id) { return (registration.GetDlgItem(id)->GetStyle() & WS_VISIBLE) != 0; };
                if (!visible(NC_HEAD) || visible(NC_VELOCITY) || !visible(NC_HEAD_LABEL) || visible(NC_VELOCITY_LABEL))
                    ++errors;
                auto *method = static_cast<CComboBox *>(registration.GetDlgItem(NC_METHOD));
                auto setMethod = [&](int row) {
                    method->SetCurSel(row);
                    registration.SendMessage(WM_COMMAND, MAKEWPARAM(NC_METHOD, CBN_SELCHANGE),
                                             reinterpret_cast<LPARAM>(method->m_hWnd));
                    Pump();
                };
                CRect methodBox, target;
                method->GetWindowRect(&methodBox);
                registration.GetDlgItem(NC_HEAD)->GetWindowRect(&target);
                if (target.top < methodBox.bottom || target.top - methodBox.bottom > 32)
                    ++errors;
                using namespace dsd::application;
                const SourcePath root{"QA", L"Ducts", {{0, 0}, {2000, 0}}};
                auto *flowSource = static_cast<CComboBox *>(registration.GetDlgItem(NC_FLOW_SOURCE));
                if (flowSource->GetCount() != 2 || flowSource->GetCurSel() != 0)
                    ++errors;
                flowSource->SetCurSel(1);
                registration.SendMessage(WM_COMMAND, MAKEWPARAM(NC_FLOW_SOURCE, CBN_SELCHANGE),
                                         reinterpret_cast<LPARAM>(flowSource->m_hWnd));
                Pump();
                if (NetworkSession::Current().form.flowSource != NetworkFlowSource::ManualDuctFlows)
                    ++errors;
                DuctNetwork draft;
                draft.id = "NET-004";
                draft.root = root;
                draft.lines = {root};
                draft.flow_source = NetworkFlowSource::ManualDuctFlows;
                NetworkSession::Current().form.id = 4;
                NetworkSession::NextId() = 5;
                NetworkSession::Current().network =
                    std::make_unique<DuctNetwork>(ProjectInfo::Application().prepare_network(draft, {}));
                AddRegistrationInputs(*NetworkSession::Current().network);
                registration.SendMessage(WM_DSD_NETWORK_UPDATED);
                Pump();
                if (!static_cast<UiButton *>(registration.GetDlgItem(NC_ROOT))->SelectionComplete())
                    ++errors;
                if (!registration.GetDlgItem(NC_TERMINAL)->IsWindowEnabled() ||
                    !registration.GetDlgItem(NC_DAMPER)->IsWindowEnabled())
                    ++errors;
                NetworkSession::Current().network->air_terminal_block_names = {L"Terminal"};
                NetworkSession::Current().network->damper_block_name = L"Damper";
                registration.SendMessage(WM_DSD_NETWORK_UPDATED);
                Pump();
                // The picker summary describes selected instances, not a template name.
                if (static_cast<UiButton *>(registration.GetDlgItem(NC_TERMINAL))->SelectionComplete() ||
                    !static_cast<UiButton *>(registration.GetDlgItem(NC_DAMPER))->SelectionComplete())
                    ++errors;
                registration.GetDlgItemText(NC_TERMINAL_COUNT, value);
                if (value != L"0 types")
                    ++errors;
                if (registration.GetDlgItem(NC_TERMINAL_CLEAR)->IsWindowEnabled())
                    ++errors;
                auto &terminalInfos = NetworkSession::Current().network->air_terminal_blocks_infos;
                for (int i = 0; i < 3; ++i) {
                    BlockInfo terminal;
                    terminal.id = "AT-00" + std::to_string(i + 1);
                    terminal.raw_block.source_id = "T" + std::to_string(i + 1);
                    terminal.raw_block.name = i < 2 ? L"Supply Diffuser" : L"Linear Slot";
                    terminalInfos.push_back(terminal);
                }
                registration.SendMessage(WM_DSD_NETWORK_UPDATED);
                Pump();
                registration.GetDlgItemText(NC_TERMINAL_COUNT, value);
                if (value != L"2 types")
                    ++errors;
                if (!static_cast<UiButton *>(registration.GetDlgItem(NC_TERMINAL))->SelectionComplete() ||
                    !registration.GetDlgItem(NC_TERMINAL_CLEAR)->IsWindowEnabled() || visible(NC_TERMINAL_EMPTY))
                    ++errors;
                registration.GetDlgItemText(2600, value);
                if (value != L"Linear Slot")
                    ++errors;
                if (static_cast<UiButton *>(registration.GetDlgItem(2601))->GetIcon() != UiButton::Icon::Close)
                    ++errors;
                registration.GetDlgItemText(2602, value);
                if (value != L"Supply Diffuser")
                    ++errors;
                if (static_cast<UiButton *>(registration.GetDlgItem(2603))->GetIcon() != UiButton::Icon::Close)
                    ++errors;
                terminalTypeRemoval.reset();
                NetworkActions::SetTerminalTypeRemovalHandler(CaptureTerminalTypeRemoval);
                registration.SendDlgItemMessage(2601, BM_CLICK);
                Pump();
                if (terminalTypeRemoval != L"Linear Slot")
                    ++errors;
                NetworkActions::SetTerminalTypeRemovalHandler(nullptr);
                terminalTypeRemoval.reset();
                prototypeRequests.clear();
                NetworkActions::SetHandler(CapturePrototypeRequest);
                registration.SendDlgItemMessage(NC_TERMINAL, BM_CLICK);
                registration.SendDlgItemMessage(NC_TERMINAL_CLEAR, BM_CLICK);
                Pump();
                if (prototypeRequests != std::vector<NetworkActions::Action>{NetworkActions::Action::PickAirTerminal,
                                                                             NetworkActions::Action::ClearAirTerminals})
                    ++errors;
                NetworkActions::SetHandler(nullptr);
                prototypeRequests.clear();
                terminalInfos.clear();
                registration.SendMessage(WM_DSD_NETWORK_UPDATED);
                Pump();
                if (visible(2600) || visible(2602) || !visible(NC_TERMINAL_EMPTY))
                    ++errors;
                NetworkActions::SetHandler(CaptureLabelRefresh);
                labelRefreshRequests = 0;
                for (UINT field : {NC_FLOW, NC_DIMENSIONS, NC_BOD}) {
                    registration.SendDlgItemMessage(field, BM_CLICK);
                    Pump();
                    registration.SendDlgItemMessage(field, BM_CLICK);
                    Pump();
                }
                if (labelRefreshRequests != 6)
                    ++errors;
                NetworkActions::SetHandler(nullptr);
                registration.SetDlgItemText(NC_NAME, L"Test network");
                registration.SetDlgItemText(NC_HEAD, L"invalid");
                setMethod(1);
                if (visible(NC_HEAD) || !visible(NC_VELOCITY))
                    ++errors;
                registration.SetDlgItemText(NC_VELOCITY, L"1250");
                registration.SetDlgItemText(NC_ASPECT, L"0.5");
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                registration.GetDlgItemText(NC_STATUS, value);
                if (value.Find(L"at least 1.0") < 0)
                    ++errors;
                registration.SetDlgItemText(NC_ASPECT, L"2.0");
                registration.SetDlgItemText(NC_ROUGHNESS, L"-1");
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                registration.GetDlgItemText(NC_STATUS, value);
                if (value.Find(L"non-negative") < 0)
                    ++errors;
                registration.SetDlgItemText(NC_ROUGHNESS, L"0.15");
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                registration.GetDlgItemText(NC_STATUS, value);
                if (value.Find(L"DUCT-001") < 0)
                    ++errors;
                if (NetworkSession::CanRegister())
                    ++errors;
                registration.SendMessage(WM_COMMAND, MAKEWPARAM(NC_REGISTER, BN_CLICKED), 0);
                Pump();
                if (NetworkSession::Drafts().size() != 3)
                    ++errors;
                if (NetworkSession::Current().form.velocity != L"1250")
                    ++errors;
                using Presentation = NetworkAnalysisPresentation;
                auto &presentation = NetworkSession::Current().analysisUi;
                if (presentation.phase != Presentation::Phase::Failed ||
                    presentation.checks[0] != Presentation::Check::Passed ||
                    presentation.checks[1] != Presentation::Check::Passed ||
                    presentation.checks[static_cast<std::size_t>(NetworkAnalysisCheck::SegmentInputs)] !=
                        Presentation::Check::Failed ||
                    presentation.checks[Presentation::SizingConfigurationIndex] != Presentation::Check::Passed ||
                    presentation.checks[static_cast<std::size_t>(NetworkAnalysisCheck::RegistrationReadiness)] !=
                        Presentation::Check::NotRun ||
                    presentation.explanation.Find(L"DUCT-001") < 0)
                    ++errors;
                registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                Pump();
                Capture(registration, L"network-analysis-failed.png", true);
                NetworkAnalysisProbe analysisProbe{&registration, AnalysisActionPosition(registration)};
                SetWindowSubclass(registration.m_hWnd, ProbeNetworkAnalysis, 2,
                                  reinterpret_cast<DWORD_PTR>(&analysisProbe));
                PropertiesSession::Select({"NET-004", {"DUCT-001"}, NetworkItemType::Segment});
                PropertiesSession::Apply({"NET-004", {"DUCT-001"}, NetworkItemType::Segment}, {{"flow", "300"}});
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                if (!NetworkSession::CanRegister())
                    ++errors;
                RemoveWindowSubclass(registration.m_hWnd, ProbeNetworkAnalysis, 2);
                errors += analysisProbe.errors;
                if (analysisProbe.runningUpdates < 7 || !analysisProbe.guardChecked || !analysisProbe.captured)
                    ++errors;
                if (presentation.phase != Presentation::Phase::Passed ||
                    !std::all_of(presentation.checks.begin(), presentation.checks.end(),
                                 [](auto state) { return state == Presentation::Check::Passed; }))
                    ++errors;
                registration.GetDlgItemText(NC_ANALYZE, value);
                if (value != L"Register Network")
                    ++errors;
                if (AnalysisActionPosition(registration) != analysisProbe.action ||
                    static_cast<UiButton *>(registration.GetDlgItem(NC_ANALYZE))->Role() !=
                        UiStyle::ButtonRole::Generation)
                    ++errors;
                CRect action, results, reset;
                registration.GetDlgItem(NC_ANALYZE)->GetWindowRect(&action);
                registration.GetDlgItem(NC_ANALYSIS_RESULTS)->GetWindowRect(&results);
                registration.GetDlgItem(NC_NEW)->GetWindowRect(&reset);
                if (action.left != results.left || action.right != results.right ||
                    results.top - action.bottom != UiStyle::Px(registration.m_hWnd, 12) ||
                    reset.top - results.bottom != UiStyle::Px(registration.m_hWnd, 12))
                    ++errors;
                Capture(registration, L"network-analysis-passed.png", true);
                for (int cycle = 0; cycle < 8; ++cycle) {
                    registration.MoveWindow(0, 0, cycle % 2 ? 540 : 420, cycle % 2 ? 700 : 480);
                    registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    registration.GetDlgItem(NC_ANALYZE)->GetWindowRect(&action);
                    registration.GetDlgItem(NC_ANALYSIS_RESULTS)->GetWindowRect(&results);
                    registration.GetDlgItem(NC_NEW)->GetWindowRect(&reset);
                    if (action.left != results.left || action.right != results.right || results.top < action.bottom ||
                        reset.top < results.bottom || !NetworkSession::CanRegister())
                        ++errors;
                    if (cycle == 0)
                        Capture(registration, L"network-analysis-passed-narrow.png", true);
                }
                registration.MoveWindow(0, 0, 540, 700);
                registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                Pump();
                // The AutoCAD host queues registration instead of writing from a
                // palette callback.
                prototypeRequests.clear();
                NetworkActions::SetHandler(CapturePrototypeRequest);
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                if (prototypeRequests != std::vector<NetworkActions::Action>{NetworkActions::Action::RegisterNetwork} ||
                    !NetworkSession::CanRegister() || NetworkSession::Drafts().size() != 3)
                    ++errors;
                NetworkActions::SetHandler(nullptr);
                prototypeRequests.clear();
                // Failed persistence keeps the exact analyzed draft available for
                // retry.
                NetworkActions::SetDrawingChangeHandler(FailNetworkCommit);
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                NetworkActions::SetDrawingChangeHandler(nullptr);
                if (!NetworkSession::CanRegister() || presentation.phase != Presentation::Phase::Passed ||
                    NetworkSession::Drafts().size() != 3)
                    ++errors;
                registration.GetDlgItemText(NC_STATUS, value);
                if (value.Find(L"persistence unavailable") < 0)
                    ++errors;
                NetworkSession::UpdateForm(NetworkSession::Current().form);
                if (!NetworkSession::CanRegister())
                    ++errors;
                // A changed form value invalidates analysis immediately.
                registration.SetDlgItemText(NC_VELOCITY, L"1300");
                Pump();
                if (presentation.phase != Presentation::Phase::Outdated ||
                    !(registration.GetDlgItem(NC_ANALYSIS_RESULTS)->GetStyle() & WS_VISIBLE) ||
                    presentation.PassedCount() == 0)
                    ++errors;
                registration.GetDlgItemText(NC_ANALYZE, value);
                if (value != L"Analyze Network")
                    ++errors;
                if (AnalysisActionPosition(registration) != analysisProbe.action)
                    ++errors;
                registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                Pump();
                Capture(registration, L"network-analysis-outdated.png", true);
                if (NetworkSession::CanRegister())
                    ++errors;
                registration.SetDlgItemText(NC_VELOCITY, L"1250");
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                PropertiesSession::Select({"NET-004", {"DUCT-001"}, NetworkItemType::Segment});
                PropertiesSession::Apply({"NET-004", {"DUCT-001"}, NetworkItemType::Segment}, {{"flow", "400"}});
                if (NetworkSession::CanRegister())
                    ++errors;
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                // Selection temporarily blocks Register without changing the analysis.
                NetworkSession::Current().busy = true;
                if (NetworkSession::CanRegister())
                    ++errors;
                NetworkSession::Current().busy = false;
                if (!NetworkSession::CanRegister())
                    ++errors;
                NetworkSession::InvalidateAnalysis();
                if (NetworkSession::CanRegister())
                    ++errors;
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                if (NetworkSession::Current().network || NetworkSession::CanRegister() ||
                    (registration.GetDlgItem(NC_ANALYSIS_RESULTS)->GetStyle() & WS_VISIBLE) || presentation.Visible())
                    ++errors;
                if (NetworkSession::Drafts().size() != 4 || NetworkSession::Drafts().back().totalFlow != L"400 CFM")
                    ++errors;
                const auto &savedSizing = ProjectInfo::Application().registered_network("NET-004").sizing;
                if (savedSizing.method != NetworkSizingMethod::EqualVelocity || savedSizing.velocity_fpm != 1250 ||
                    savedSizing.roughness_mm != 0.15)
                    ++errors;
                registration.GetDlgItemText(NC_NAME, value);
                if (!value.IsEmpty())
                    ++errors;
                registered.Rebuild();
                registered.GetDlgItemText(NC_COUNT, value);
                if (value != L"4 of 4 networks")
                    ++errors;
                // Loading for modification copies geometry and metadata and locks the
                // name.
                registration.LoadDraft(3);
                Pump();
                if (!(registration.GetDlgItem(NC_NAME)->GetStyle() & ES_READONLY) || NetworkSession::CanRegister())
                    ++errors;
                registration.GetDlgItemText(NC_VELOCITY, value);
                if (value != L"1250")
                    ++errors;
                PropertiesSession::Select({"NET-004", {"DUCT-001"}, NetworkItemType::Segment});
                PropertiesSession::Apply({"NET-004", {"DUCT-001"}, NetworkItemType::Segment}, {{"flow", "700"}});
                if (network_total_flow(ProjectInfo::Application().registered_network("NET-004")) != 400)
                    ++errors;
                registration.NewDraft();
                if (network_total_flow(ProjectInfo::Application().registered_network("NET-004")) != 400)
                    ++errors;
                registration.LoadDraft(3);
                Pump();
                PropertiesSession::Select({"NET-004", {"DUCT-001"}, NetworkItemType::Segment});
                PropertiesSession::Apply({"NET-004", {"DUCT-001"}, NetworkItemType::Segment}, {{"flow", "800"}});
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                registration.SendDlgItemMessage(NC_ANALYZE, BM_CLICK);
                Pump();
                if (NetworkSession::Drafts().size() != 4 || NetworkSession::Drafts().back().totalFlow != L"800 CFM")
                    ++errors;
                if (network_total_flow(ProjectInfo::Application().registered_network("NET-004")) != 800)
                    ++errors;
                if (registration.GetDlgItem(NC_NAME)->GetStyle() & ES_READONLY)
                    ++errors;
                registration.NewDraft();
                if (NetworkSession::Current().network || registration.GetDlgItem(NC_TERMINAL)->IsWindowEnabled() ||
                    registration.GetDlgItem(NC_DAMPER)->IsWindowEnabled() || NetworkSession::CanRegister())
                    ++errors;
                if (static_cast<UiButton *>(registration.GetDlgItem(NC_ROOT))->SelectionComplete())
                    ++errors;
                registration.SetDlgItemText(NC_NAME, L"New network");
                registration.SendMessage(WM_VSCROLL, SB_TOP);
                Pump();
                for (UINT id : {NC_NAME, NC_HEAD, NC_ASPECT, NC_ROUGHNESS}) {
                    CRect c, w, f;
                    auto *edit = registration.GetDlgItem(id);
                    edit->GetClientRect(&c);
                    edit->GetWindowRect(&w);
                    edit->SendMessage(EM_GETRECT, 0, reinterpret_cast<LPARAM>(&f));
                    edit->GetWindowText(value);
                    fwprintf(log, L"Edit %u [%s] client %d,%d format %d,%d,%d,%d window %d,%d\n", id, value.GetString(),
                             c.Width(), c.Height(), f.left, f.top, f.right, f.bottom, w.Width(), w.Height());
                }
                Capture(registration, L"network-sizing-top.png");
                registration.SendMessage(WM_UI_SCROLL_TO, 450);
                Pump();
                Capture(registration, L"network-sizing-friction.png");
                setMethod(1);
                Pump();
                Capture(registration, L"network-sizing-velocity.png");
                setMethod(0);
                registration.SendMessage(WM_VSCROLL, SB_BOTTOM);
                Pump();
                Capture(registration, L"network-sizing-bottom.png");
                registration.SendMessage(WM_VSCROLL, SB_TOP);
                Pump();
                fwprintf(log,
                         L"Network checklist: real operation transitions, single fixed "
                         L"action, hidden initial/reset card, blocked concurrent "
                         L"analysis/registration, failed prerequisites, success, outdated "
                         L"data and failed persistence retention checked. Errors: %d\n",
                         errors);
                fwprintf(log,
                         L"Network sizing: defaults, conditional fields, method value "
                         L"retention, numeric validation, root/equipment states, "
                         L"analysis invalidation, registration, root flow, "
                         L"modification copies and reset. Errors: %d\n",
                         errors);
            }
            {
                // Observation must preserve the analyzer's result and early-return
                // behavior.
                using namespace dsd::application;
                DuctNetwork empty;
                const SourcePath root{"OBS", L"Ducts", {{0, 0}, {1000, 0}}};
                DuctNetwork raw;
                raw.id = "OBS";
                raw.root = root;
                raw.lines = {root};
                auto missingRoot = ProjectInfo::Application().prepare_network(raw, {});
                AddRegistrationInputs(missingRoot);
                auto missingInputs = missingRoot;
                missingRoot.root.reset();
                auto valid = missingInputs;
                valid.segmented_lines_infos.front().metadata["flow"] = "100";
                const std::array<DuctNetwork, 4> cases{empty, missingRoot, missingInputs, valid};
                for (std::size_t i = 0; i < cases.size(); ++i) {
                    std::vector<std::pair<NetworkAnalysisCheck, NetworkAnalysisCheckState>> observed;
                    const auto expected = NetworkAnalyzer{}.analyze(cases[i]);
                    const auto actual = NetworkAnalyzer{}.analyze(
                        cases[i], [&](auto check, auto state) { observed.emplace_back(check, state); });
                    if (actual.issues.size() != expected.issues.size())
                        ++errors;
                    else
                        for (std::size_t j = 0; j < actual.issues.size(); ++j)
                            if (actual.issues[j].item_id != expected.issues[j].item_id ||
                                actual.issues[j].message != expected.issues[j].message)
                                ++errors;
                    const auto terminal = i == 0 ? NetworkAnalysisCheck::DuctSegments
                                                 : (i == 1 ? NetworkAnalysisCheck::RootSegment
                                                           : NetworkAnalysisCheck::TerminalElevationClearance);
                    const auto lastState =
                        i == 3 ? NetworkAnalysisCheckState::Passed
                               : (i == 2 ? NetworkAnalysisCheckState::NotRun : NetworkAnalysisCheckState::Failed);
                    if (observed.empty() || observed.back().first != terminal || observed.back().second != lastState ||
                        observed.size() != (i == 0 ? 2u
                                                   : (i == 1 ? 4u
                                                             : 2u * static_cast<std::size_t>(
                                                                        NetworkAnalysisCheck::RegistrationReadiness))))
                        ++errors;
                }
                fwprintf(log,
                         L"Analyzer observation: unchanged issues and skipped "
                         L"dependent checks on missing segments/root; actual "
                         L"failed/valid segment metadata. Errors: %d\n",
                         errors);
            }
            fwprintf(log,
                     L"Native controls: 20 scroll/resize cycles, original label positions "
                     L"restored; dark scrollbar drag, track click, wheel and auto-hide; "
                     L"explicit card fixtures and search checked. Errors: %d\n",
                     errors);
            registration.ShowWindow(SW_HIDE);
            registered.ShowWindow(SW_HIDE);
            {
                using namespace dsd::application;
                auto draft = DuctNetwork{};
                draft.id = "NET-QA";
                draft.name = L"Properties QA";
                draft.flow_source = NetworkFlowSource::ManualDuctFlows;
                draft.root = SourcePath{"QA", L"Ducts", {{0, 0}, {10000, 0}}};
                draft.lines = {*draft.root};
                draft.air_terminal_block_names = {L"Terminal"};
                draft.damper_block_name = L"Damper";
                const std::vector<dsd::geometry::Block> blocks{
                    {"T", L"Terminal", {2000, 0}, {{1980, -10}, {2020, 10}}},
                    {"T2", L"Terminal", {4000, 0}, {{3980, -10}, {4020, 10}}},
                    {"D", L"Damper", {6000, 0}, {{5980, -10}, {6020, 10}}},
                    {"D2", L"Damper", {8000, 0}, {{7980, -10}, {8020, 10}}}};
                NetworkSession::Current().network =
                    std::make_unique<DuctNetwork>(ProjectInfo::Application().prepare_network(draft, blocks));
                NetworkActions::SetHandler(CaptureLabelRefresh);
                labelRefreshRequests = 0;
                propertyFinishRequests = 0;
                PropertiesContent content;
                if (!content.CreateView(&frame, 106))
                    ++errors;
                else {
                    content.MoveWindow(0, 0, 540, 940);
                    content.ShowWindow(SW_SHOW);
                    Pump();
                    auto *tabs = static_cast<CTabCtrl *>(content.GetDlgItem(3701));
                    CWnd *segment = content.GetDlgItem(3801);
                    CWnd *terminal = content.GetDlgItem(3802);
                    CWnd *damper = content.GetDlgItem(3803);
                    if (segment->GetDlgItem(PC_APPLY)->IsWindowEnabled())
                        ++errors;
                    PropertiesSession::Select({"NET-QA", {"DUCT-001"}, NetworkItemType::Segment});
                    Pump();
                    if (tabs->GetCurSel() != 0)
                        ++errors;
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (value != L"0")
                        ++errors;
                    segment->GetDlgItemText(PC_WIDTH, value);
                    if (value != L"AC")
                        ++errors;
                    segment->SetDlgItemText(PC_ELEVATION, L"3000");
                    segment->SetDlgItemText(PC_FLOW, L"350.5");
                    segment->SendDlgItemMessage(PC_APPLY, BM_CLICK);
                    Pump();
                    if (NetworkSession::Current().network->segmented_lines_infos.front().metadata.at("flow") != "350.5")
                        ++errors;
                    if (NetworkSession::Current().network->segmented_lines_infos.front().metadata.at("elevation") !=
                            "3000" ||
                        NetworkSession::Current().network->segmented_lines_infos.front().metadata.at(
                            "elevation_reference") != "BOD")
                        ++errors;
                    if (PropertiesSession::Read() || segment->GetDlgItem(PC_APPLY)->IsWindowEnabled() ||
                        tabs->GetCurSel() != 0)
                        ++errors;
                    segment->GetDlgItemText(PC_SEGMENT, value);
                    if (!value.IsEmpty())
                        ++errors;
                    if (propertyFinishRequests != 1 || labelRefreshRequests != 0)
                        ++errors;
                    PropertiesSession::Select({"NET-QA", {"DUCT-001"}, NetworkItemType::Segment});
                    Pump();
                    segment->GetDlgItemText(PC_ELEVATION, value);
                    if (value != L"3000")
                        ++errors;
                    segment->SetDlgItemText(PC_FLOW, L"-1");
                    segment->SendDlgItemMessage(PC_APPLY, BM_CLICK);
                    Pump();
                    if (!PropertiesSession::Read() || !segment->GetDlgItem(PC_APPLY)->IsWindowEnabled())
                        ++errors;
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (value != L"-1")
                        ++errors;
                    if (propertyFinishRequests != 1)
                        ++errors;
                    if (NetworkSession::Current().network->segmented_lines_infos.front().metadata.at("flow") != "350.5")
                        ++errors;
                    segment->SetDlgItemText(PC_FLOW, L"999");
                    PropertiesSession::Select({"NET-QA", {"AT-001"}, NetworkItemType::AirTerminal});
                    Pump();
                    if (tabs->GetCurSel() != 1)
                        ++errors;
                    terminal->GetDlgItemText(EP_SECOND, value);
                    if (value != L"none")
                        ++errors;
                    terminal->SetDlgItemText(EP_FIRST, L"250");
                    terminal->SetDlgItemText(EP_SECOND, L"200 x 150");
                    terminal->SetDlgItemText(EP_ELEVATION, L"1000");
                    terminal->SetDlgItemText(EP_THIRD, L"300 x 300");
                    terminal->SendDlgItemMessage(EP_APPLY, BM_CLICK);
                    Pump();
                    const auto &terminalValues =
                        NetworkSession::Current().network->air_terminal_blocks_infos.front().metadata;
                    if (terminalValues.at("width") != "200" || terminalValues.at("height") != "150" ||
                        terminalValues.at("face_size") != "300 x 300")
                        ++errors;
                    if (PropertiesSession::Read() || terminal->GetDlgItem(EP_APPLY)->IsWindowEnabled() ||
                        tabs->GetCurSel() != 1)
                        ++errors;
                    Capture(content, L"properties-air-terminals.png");
                    PropertiesSession::Select({"NET-QA", {"VCD-001"}, NetworkItemType::Damper});
                    Pump();
                    if (tabs->GetCurSel() != 2)
                        ++errors;
                    damper->GetDlgItemText(EP_THIRD, value);
                    if (value != L"AC")
                        ++errors;
                    auto *types = static_cast<CComboBox *>(damper->GetDlgItem(EP_FIRST));
                    types->SetCurSel(types->FindStringExact(-1, L"Fire Damper"));
                    damper->SetDlgItemText(EP_THIRD, L"500");
                    damper->SendDlgItemMessage(EP_APPLY, BM_CLICK);
                    Pump();
                    const auto &damperValues = NetworkSession::Current().network->damper_blocks_infos.front().metadata;
                    if (damperValues.at("width") != "500" || damperValues.at("damper_type") != "Fire Damper")
                        ++errors;
                    if (PropertiesSession::Read() || damper->GetDlgItem(EP_APPLY)->IsWindowEnabled() ||
                        tabs->GetCurSel() != 2)
                        ++errors;
                    if (propertyFinishRequests != 3 || labelRefreshRequests != 0)
                        ++errors;
                    Capture(content, L"properties-dampers.png");
                    PropertiesSession::Select({"NET-QA", {"DUCT-001"}, NetworkItemType::Segment});
                    Pump();
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (value != L"350.5")
                        ++errors;
                    Capture(content, L"properties-preview.png");
                    for (int i = 0; i < 12; ++i) {
                        content.MoveWindow(0, 0, i % 2 ? 540 : 460, i % 2 ? 740 : 340);
                        segment->SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        segment->SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                    }
                    // Batch selections retain the first item's values and deduplicate
                    // IDs.
                    auto &batch = *NetworkSession::Current().network;
                    update_network_item_metadata(batch, NetworkItemType::Segment, "DUCT-002",
                                                 {{"flow", "120"}, {"width", "300"}, {"height", "200"}});
                    PropertiesSession::Select(
                        {"NET-QA", {"DUCT-002", "DUCT-001", "DUCT-002"}, NetworkItemType::Segment});
                    Pump();
                    segment->GetDlgItemText(PC_SEGMENT, value);
                    if (value != L"DUCT-002 - DUCT-001")
                        ++errors;
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (value != L"120")
                        ++errors;
                    segment->GetDlgItemText(PC_STATUS, value);
                    if (value.Find(L"DUCT-002") < 0 || value.Find(L"2 selected") < 0)
                        ++errors;
                    segment->SetDlgItemText(PC_ELEVATION, L"3200");
                    segment->SetDlgItemText(PC_FLOW, L"600");
                    // Duplicate pickfirst notifications must not discard pending edits.
                    PropertiesSession::Select(
                        {"NET-QA", {"DUCT-002", "DUCT-001", "DUCT-002"}, NetworkItemType::Segment});
                    Pump();
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (value != L"600")
                        ++errors;
                    segment->SendDlgItemMessage(PC_APPLY, BM_CLICK);
                    Pump();
                    // Completion and the pickfirst reactor can both report an empty
                    // selection.
                    PropertiesSession::Clear();
                    PropertiesSession::Clear();
                    Pump();
                    segment->GetDlgItemText(PC_STATUS, value);
                    if (value.Find(L"Changes saved") < 0)
                        ++errors;
                    for (const auto id : {"DUCT-001", "DUCT-002"}) {
                        const auto values = read_network_item_metadata(batch, NetworkItemType::Segment, id);
                        if (values.at("flow") != "600" || values.at("width") != "300" || values.at("height") != "200" ||
                            values.at("elevation") != "3200" || values.at("elevation_reference") != "BOD")
                            ++errors;
                    }
                    if (PropertiesSession::Read() || propertyFinishRequests != 4 || tabs->GetCurSel() != 0)
                        ++errors;
                    update_network_item_metadata(
                        batch, NetworkItemType::AirTerminal, "AT-002",
                        {{"flow", "150"}, {"width", "225"}, {"height", "175"}, {"face_size", "400 x 400"}});
                    PropertiesSession::Select({"NET-QA", {"AT-002", "AT-001", "AT-001"}, NetworkItemType::AirTerminal});
                    Pump();
                    terminal->GetDlgItemText(EP_SELECTED, value);
                    if (value != L"AT-002 - AT-001")
                        ++errors;
                    terminal->GetDlgItemText(EP_SECOND, value);
                    if (value != L"225 x 175")
                        ++errors;
                    terminal->SetDlgItemText(EP_ELEVATION, L"1200");
                    terminal->SetDlgItemText(EP_FIRST, L"300");
                    terminal->SendDlgItemMessage(EP_APPLY, BM_CLICK);
                    Pump();
                    for (const auto id : {"AT-001", "AT-002"}) {
                        const auto values = read_network_item_metadata(batch, NetworkItemType::AirTerminal, id);
                        if (values.at("flow") != "300" || values.at("width") != "225" || values.at("height") != "175" ||
                            values.at("face_size") != "400 x 400")
                            ++errors;
                    }
                    if (PropertiesSession::Read() || propertyFinishRequests != 5 || tabs->GetCurSel() != 1)
                        ++errors;
                    update_network_item_metadata(batch, NetworkItemType::Damper, "VCD-002",
                                                 {{"damper_type", "Smoke Damper"},
                                                  {"blade_arrangement", "Opposed Blade"},
                                                  {"width", "600"},
                                                  {"height", "350"}});
                    PropertiesSession::Select({"NET-QA", {"VCD-002", "VCD-001"}, NetworkItemType::Damper});
                    Pump();
                    damper->GetDlgItemText(EP_SELECTED, value);
                    if (value != L"VCD-002 - VCD-001")
                        ++errors;
                    damper->SetDlgItemText(EP_THIRD, L"750");
                    damper->SendDlgItemMessage(EP_APPLY, BM_CLICK);
                    Pump();
                    for (const auto id : {"VCD-001", "VCD-002"}) {
                        const auto values = read_network_item_metadata(batch, NetworkItemType::Damper, id);
                        if (values.at("damper_type") != "Smoke Damper" ||
                            values.at("blade_arrangement") != "Opposed Blade" || values.at("width") != "750" ||
                            values.at("height") != "350")
                            ++errors;
                    }
                    if (PropertiesSession::Read() || propertyFinishRequests != 6 || labelRefreshRequests != 0 ||
                        tabs->GetCurSel() != 2)
                        ++errors;
                    PropertiesSession::Select({"NET-QA", {"AT-001", "AT-002"}, NetworkItemType::AirTerminal});
                    Pump();
                    terminal->SetDlgItemText(EP_FIRST, L"-1");
                    terminal->SendDlgItemMessage(EP_APPLY, BM_CLICK);
                    Pump();
                    if (!PropertiesSession::Read() || PropertiesSession::Read()->selection.item_ids.size() != 2 ||
                        propertyFinishRequests != 6)
                        ++errors;
                    if (batch.air_terminal_blocks_infos[0].metadata.at("flow") != "300" ||
                        batch.air_terminal_blocks_infos[1].metadata.at("flow") != "300")
                        ++errors;
                    PropertiesSession::Select({"NET-QA", {"DUCT-001", "DUCT-002"}, NetworkItemType::Segment});
                    const auto previous = *PropertiesSession::Read();
                    PropertiesSession::Select({"NET-QA", {"DUCT-001", "DUCT-003"}, NetworkItemType::Segment});
                    try {
                        PropertiesSession::Apply(previous.selection, {{"flow", "999"}});
                        ++errors;
                    } catch (const std::invalid_argument &) {
                    }
                    if (batch.segmented_lines_infos[0].metadata.at("flow") != "600" ||
                        batch.segmented_lines_infos[2].metadata.at("flow") != "0")
                        ++errors;
                    PropertiesSession::Select({"NET-QA", {}, NetworkItemType::Segment});
                    if (PropertiesSession::Read() || segment->GetDlgItem(PC_APPLY)->IsWindowEnabled())
                        ++errors;
                    set_network_flow_source(*NetworkSession::Current().network, NetworkFlowSource::AirTerminals);
                    PropertiesSession::Select({"NET-QA", {"DUCT-001"}, NetworkItemType::Segment});
                    PropertiesSession::Refresh();
                    Pump();
                    segment->GetDlgItemText(PC_FLOW, value);
                    if (!(segment->GetDlgItem(PC_FLOW)->GetStyle() & ES_READONLY) || value != L"Unresolved")
                        ++errors;
                    set_network_flow_source(*NetworkSession::Current().network, NetworkFlowSource::ManualDuctFlows);
                    PropertiesSession::Refresh();
                    Pump();
                    if (segment->GetDlgItem(PC_FLOW)->GetStyle() & ES_READONLY)
                        ++errors;
                    PropertiesSession::Clear();
                    const PropertiesSession::Selection stale{"NET-QA", {"DUCT-001"}, NetworkItemType::Segment};
                    NetworkSession::ResetDraft();
                    Pump();
                    if (segment->GetDlgItem(PC_APPLY)->IsWindowEnabled())
                        ++errors;
                    try {
                        PropertiesSession::Apply(stale, {{"flow", "123"}});
                        ++errors;
                    } catch (const std::invalid_argument &) {
                    }
                    content.DestroyWindow();
                }
                NetworkActions::SetHandler(nullptr);
                fwprintf(log,
                         L"Properties: actual metadata, automatic subtabs, Apply "
                         L"clears selection while retaining the tab, failed edits "
                         L"retain selection, discarded edits, reset, stale selection "
                         L"and resize/scroll checks. Errors: %d\n",
                         errors);
            }

            {
                DrawingGenerationContent content;
                NetworkActions::SetGeometryHandler(CaptureGeometry);
                NetworkActions::SetLayerProvider(DrawingLayerFixture);
                NetworkActions::SetTextStyleProvider(TextStyleFixture);
                NetworkActions::SetAnnotationHandler(CaptureAnnotations);
                if (!content.CreateView(&frame, 107))
                    ++errors;
                else {
                    content.MoveWindow(0, 0, 540, 1000);
                    content.ShowWindow(SW_SHOW);
                    Pump();
                    auto *tabs = static_cast<CTabCtrl *>(content.GetDlgItem(6501));
                    CWnd *geometry = content.GetDlgItem(6601);
                    CWnd *annotations = content.GetDlgItem(6602);
                    auto change = [&](int index) {
                        tabs->SetCurSel(index);
                        NMHDR note = {tabs->m_hWnd, 6501, TCN_SELCHANGE};
                        content.SendMessage(WM_NOTIFY, 6501, reinterpret_cast<LPARAM>(&note));
                        Pump();
                    };
                    if (tabs->GetItemCount() != 3)
                        ++errors;
                    const auto tabText = [&](int index) {
                        wchar_t name[64]{};
                        TCITEM item{};
                        item.mask = TCIF_TEXT;
                        item.pszText = name;
                        item.cchTextMax = 64;
                        tabs->GetItem(index, &item);
                        return CString(name);
                    };
                    if (tabText(0) != L"2D Geometry" || tabText(1) != L"3D Geometry" || tabText(2) != L"Annotations")
                        ++errors;
                    {
                        auto *model = content.GetDlgItem(6603);
                        const auto shown = [&](UINT id) {
                            return (model->GetDlgItem(id)->GetStyle() & WS_VISIBLE) != 0;
                        };
                        const auto press = [&](UINT id) {
                            model->SendDlgItemMessage(id, BM_CLICK);
                            Pump();
                        };
                        geometryRequest.reset();
                        annotationRequest.reset();
                        prototypeRequests.clear();
                        NetworkActions::SetHandler(CapturePrototypeRequest);
                        const auto draftCount = NetworkSession::Drafts().size();
                        change(1);
                        if (model->IsDlgButtonChecked(D3_ALL_SYSTEMS) != BST_CHECKED || shown(D3_NETWORK) ||
                            shown(D3_NETWORK_LABEL))
                            ++errors;
                        const UINT parts[] = {D3_DUCTS, D3_FITTINGS, D3_TERMINALS};
                        for (UINT id : parts)
                            if (model->IsDlgButtonChecked(id) != BST_CHECKED)
                                ++errors;
                        if (model->GetDlgItem(D3_DAMPERS)->IsWindowEnabled() ||
                            model->IsDlgButtonChecked(D3_DAMPERS) == BST_CHECKED)
                            ++errors;
                        auto *actualNetworks = static_cast<CComboBox *>(model->GetDlgItem(D3_NETWORK));
                        std::vector<std::string> eligible;
                        for (const auto &[id, record] : DuctUi::Application().registered_networks())
                            if (record.consistent())
                                eligible.push_back(id);
                        if (actualNetworks->GetCount() != static_cast<int>(eligible.size()) ||
                            static_cast<UiButton *>(model->GetDlgItem(D3_GENERATE))->Role() !=
                                UiStyle::ButtonRole::Generation)
                            ++errors;
                        NetworkActions::SetGeometry3DHandler(CaptureGeometry3D);
                        Capture(content, L"drawing-3d-all.png");
                        CRect contentBefore;
                        model->GetDlgItem(D3_CONTENT_SECTION)->GetWindowRect(&contentBefore);
                        press(D3_INDIVIDUAL);
                        CRect contentAfter;
                        model->GetDlgItem(D3_CONTENT_SECTION)->GetWindowRect(&contentAfter);
                        if (!shown(D3_NETWORK) || !shown(D3_NETWORK_LABEL) || contentAfter.top <= contentBefore.top)
                            ++errors;
                        const int chosen = eligible.size() > 1 ? 1 : 0;
                        actualNetworks->SetCurSel(eligible.empty() ? -1 : chosen);
                        model->SendMessage(WM_COMMAND, MAKEWPARAM(D3_NETWORK, CBN_SELCHANGE),
                                           reinterpret_cast<LPARAM>(actualNetworks->m_hWnd));
                        Capture(content, L"drawing-3d-individual.png");
                        const auto completed = [&] {
                            NetworkActions::Geometry3DCompletion result{true, L"3D test export complete"};
                            model->SendMessage(NetworkActions::Export3DCompletedMessage, 0,
                                               reinterpret_cast<LPARAM>(&result));
                            Pump();
                        };
                        press(D3_ALL_SYSTEMS);
                        geometry3dRequest.reset();
                        press(D3_GENERATE);
                        if (!eligible.empty()) {
                            if (!geometry3dRequest || geometry3dRequest->network_ids != eligible)
                                ++errors;
                            completed();
                            press(D3_INDIVIDUAL);
                            geometry3dRequest.reset();
                            press(D3_GENERATE);
                            if (!geometry3dRequest ||
                                geometry3dRequest->network_ids != std::vector<std::string>{eligible[chosen]})
                                ++errors;
                            completed();
                        } else if (geometry3dRequest || model->GetDlgItem(D3_GENERATE)->IsWindowEnabled())
                            ++errors;
                        for (UINT id : parts)
                            press(id);
                        if (model->GetDlgItem(D3_GENERATE)->IsWindowEnabled())
                            ++errors;
                        press(D3_GENERATE);
                        model->GetDlgItemText(D3_STATUS_DETAIL, value);
                        if (!eligible.empty() && value.Find(L"at least one") < 0)
                            ++errors;
                        press(D3_DUCTS);
                        geometry3dRequest.reset();
                        press(D3_GENERATE);
                        if (!eligible.empty()) {
                            if (!geometry3dRequest || !geometry3dRequest->content.ducts ||
                                geometry3dRequest->content.fittings || geometry3dRequest->content.air_terminals)
                                ++errors;
                            completed();
                        }
                        change(0);
                        change(2);
                        change(1);
                        if (model->IsDlgButtonChecked(D3_DUCTS) != BST_CHECKED ||
                            model->IsDlgButtonChecked(D3_FITTINGS) != BST_UNCHECKED || !shown(D3_NETWORK))
                            ++errors;
                        for (int i = 0; i < 12; ++i) {
                            content.MoveWindow(0, 0, i % 2 ? 540 : 420, i % 2 ? 940 : 380);
                            model->SendMessage(WM_VSCROLL, SB_BOTTOM);
                            Pump();
                            model->SendMessage(WM_VSCROLL, SB_TOP);
                            Pump();
                        }
                        content.MoveWindow(0, 0, 420, 740);
                        model->SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                        Capture(content, L"drawing-3d-narrow.png");
                        model->SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        Capture(content, L"drawing-3d-status.png");
                        if ((!eligible.empty() && actualNetworks->GetCurSel() != chosen) || geometryRequest ||
                            annotationRequest || !prototypeRequests.empty() ||
                            NetworkSession::Drafts().size() != draftCount)
                            ++errors;
                        NetworkActions::SetHandler(nullptr);
                        NetworkActions::SetGeometry3DHandler(nullptr);
                        content.MoveWindow(0, 0, 540, 1000);
                        change(0);
                        fwprintf(log,
                                 L"3D Geometry UI: scope radios, conditional/retained mock "
                                 L"network, content validation, preview status, tab retention, "
                                 L"12 resize/scroll cycles and no drawing actions. Errors: %d\n",
                                 errors);
                    }

                    auto *generate = static_cast<UiButton *>(geometry->GetDlgItem(DG_GENERATE));
                    auto *remove = static_cast<UiButton *>(geometry->GetDlgItem(DG_REMOVE));
                    if (generate->Role() != UiStyle::ButtonRole::Generation ||
                        remove->Role() != UiStyle::ButtonRole::Removal)
                        ++errors;
                    if (UiStyle::MainBackground != RGB(25, 29, 36) || UiStyle::SectionBackground != RGB(34, 40, 49) ||
                        UiStyle::Blue != RGB(57, 143, 229) || UiStyle::Green != RGB(46, 170, 120) ||
                        UiStyle::Danger != RGB(224, 91, 91))
                        ++errors;
                    geometry->SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(content, L"modern-actions-default.png");
                    generate->SendMessage(WM_MOUSEMOVE, 0, MAKELPARAM(20, 15));
                    Pump();
                    Capture(content, L"modern-actions-hover.png");
                    generate->SendMessage(BM_SETSTATE, TRUE);
                    Pump();
                    Capture(content, L"modern-actions-pressed.png");
                    generate->SendMessage(BM_SETSTATE, FALSE);
                    generate->SendMessage(WM_MOUSELEAVE);
                    generate->EnableWindow(FALSE);
                    Pump();
                    Capture(content, L"modern-actions-disabled.png");
                    generate->EnableWindow(TRUE);
                    generate->SetFocus();
                    Pump();
                    Capture(content, L"modern-actions-focused.png");
                    geometry->SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    geometry->GetDlgItemText(DG_REP, value);
                    if (value != L"Duct lines")
                        ++errors;
                    auto *representation = static_cast<CComboBox *>(geometry->GetDlgItem(DG_REP));
                    if (representation->GetCount() != 2)
                        ++errors;
                    if (geometry->GetDlgItem(DG_CENTERLINE_LAYER)->GetStyle() & WS_VISIBLE)
                        ++errors;
                    if (geometry->GetDlgItem(DG_CENTERLINE_LAYER_LABEL)->GetStyle() & WS_VISIBLE)
                        ++errors;
                    geometry->GetDlgItemText(DG_REDUCER, value);
                    if (value != L"300")
                        ++errors;
                    auto *layerSearch = static_cast<SearchableComboBox *>(geometry->GetDlgItem(DG_DUCT_LAYER));
                    // The legacy common-controls host does not implement CB_GETMINVISIBLE
                    // (returns zero).
                    const auto minVisible = layerSearch->SendMessage(CB_GETMINVISIBLE);
                    if (layerSearch->GetCount() != 204 || (minVisible != 0 && minVisible != 6))
                        ++errors;
                    layerSearch->SetWindowText(L"sUpPlY");
                    geometry->SendMessage(WM_COMMAND, MAKEWPARAM(DG_DUCT_LAYER, CBN_EDITCHANGE),
                                          reinterpret_cast<LPARAM>(layerSearch->m_hWnd));
                    if (layerSearch->GetCount() != 1)
                        ++errors;
                    CString match;
                    layerSearch->GetLBText(0, match);
                    if (match != L"Supply Main")
                        ++errors;
                    std::wstring selectedLayer;
                    if (layerSearch->SelectedValue(selectedLayer))
                        ++errors;
                    layerSearch->ShowDropDown(FALSE);
                    layerSearch->SetWindowText(L"M-HVAC-DUCT");
                    auto *networks = static_cast<CComboBox *>(geometry->GetDlgItem(DG_NETWORK));
                    if (networks->GetCount() != 4)
                        ++errors;
                    if (networks->GetItemHeight(-1) < 28 || networks->GetItemHeight(0) < 30)
                        ++errors;
                    CRect comboRect;
                    networks->GetWindowRect(&comboRect);
                    if (comboRect.Height() < 32)
                        ++errors;
                    networks->SetCurSel(1);
                    geometry->SendMessage(WM_COMMAND, MAKEWPARAM(DG_NETWORK, CBN_SELCHANGE),
                                          reinterpret_cast<LPARAM>(networks->m_hWnd));
                    geometry->SetDlgItemText(DG_REDUCER, L"-1");
                    geometry->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    geometry->GetDlgItemText(DG_STATUS, value);
                    if (value.Find(L"positive value") < 0)
                        ++errors;
                    geometry->SetDlgItemText(DG_REDUCER, L"350");
                    geometry->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    if (!geometryRequest || geometryRequest->remove || geometryRequest->reducer_length_mm != 350 ||
                        geometryRequest->elbow_inside_radius_ratio != 1.0 || geometryRequest->network_id != "NET-002" ||
                        geometryRequest->representation != NetworkActions::GeometryRepresentation::Outline)
                        ++errors;
                    const auto chooseRepresentation = [&](int index) {
                        representation->SetCurSel(index);
                        geometry->SendMessage(WM_COMMAND, MAKEWPARAM(DG_REP, CBN_SELCHANGE),
                                              reinterpret_cast<LPARAM>(representation->m_hWnd));
                        Pump();
                    };
                    chooseRepresentation(1);
                    if (!(geometry->GetDlgItem(DG_CENTERLINE_LAYER)->GetStyle() & WS_VISIBLE) ||
                        !(geometry->GetDlgItem(DG_CENTERLINE_LAYER_LABEL)->GetStyle() & WS_VISIBLE))
                        ++errors;
                    geometry->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    if (!geometryRequest ||
                        geometryRequest->representation !=
                            NetworkActions::GeometryRepresentation::OutlineWithCenterlines ||
                        geometryRequest->centerline_layer != L"M-HVAC-CENTERLINE" ||
                        geometryRequest->duct_layer != L"M-HVAC-DUCT")
                        ++errors;
                    chooseRepresentation(0);
                    if (geometry->GetDlgItem(DG_CENTERLINE_LAYER)->GetStyle() & WS_VISIBLE)
                        ++errors;
                    geometry->GetDlgItemText(DG_ELBOW, value);
                    if (value != L"1.5")
                        ++errors;
                    geometry->SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    Capture(content, L"drawing-geometry-top.png");
                    geometry->SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(content, L"drawing-geometry-bottom.png");
                    change(2);
                    annotations->GetDlgItemText(DG_NETWORK, value);
                    if (value != L"Return Network 01")
                        ++errors;
                    for (UINT id : {DG_DIM, DG_FLOW, DG_BOD})
                        if (annotations->IsDlgButtonChecked(id) != BST_CHECKED)
                            ++errors;
                    for (UINT id : {DG_DIM, DG_FLOW, DG_BOD})
                        annotations->SendDlgItemMessage(id, BM_CLICK);
                    annotations->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    annotations->GetDlgItemText(DG_STATUS, value);
                    if (value.Find(L"at least one") < 0)
                        ++errors;
                    for (UINT id : {DG_DIM, DG_FLOW, DG_BOD})
                        annotations->SendDlgItemMessage(id, BM_CLICK);
                    annotations->SetDlgItemText(DG_TEXT_HEIGHT, L"0");
                    annotations->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    annotations->GetDlgItemText(DG_STATUS, value);
                    if (value.Find(L"positive value") < 0)
                        ++errors;
                    annotations->SetDlgItemText(DG_TEXT_HEIGHT, L"150");
                    annotations->SetDlgItemText(DG_OFFSET, L"0");
                    annotations->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    if (!annotationRequest || annotationRequest->remove || annotationRequest->network_id != "NET-002" ||
                        annotationRequest->settings.text_height_mm != 150 ||
                        annotationRequest->settings.offset_mm != 0 ||
                        annotationRequest->settings.text_style != L"Standard" ||
                        annotationRequest->settings.layer != L"0")
                        ++errors;
                    auto *styleSearch = static_cast<SearchableComboBox *>(annotations->GetDlgItem(DG_TEXT_STYLE));
                    styleSearch->SetWindowText(L"HVAC");
                    annotations->SendMessage(WM_COMMAND, MAKEWPARAM(DG_TEXT_STYLE, CBN_EDITCHANGE),
                                             reinterpret_cast<LPARAM>(styleSearch->m_hWnd));
                    if (styleSearch->GetCount() != 1)
                        ++errors;
                    styleSearch->ShowDropDown(FALSE);
                    styleSearch->SetWindowText(L"Office HVAC");
                    annotations->SendDlgItemMessage(DG_GENERATE, BM_CLICK);
                    Pump();
                    if (!annotationRequest || annotationRequest->settings.text_style != L"Office HVAC")
                        ++errors;
                    annotations->SendDlgItemMessage(DG_REMOVE, BM_CLICK);
                    Pump();
                    if (!annotationRequest || !annotationRequest->remove || annotationRequest->network_id != "NET-002")
                        ++errors;
                    annotations->SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    Capture(content, L"drawing-annotations-top.png");
                    annotations->SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(content, L"drawing-annotations-bottom.png");
                    for (int i = 0; i < 12; ++i) {
                        content.MoveWindow(0, 0, i % 2 ? 540 : 460, i % 2 ? 740 : 340);
                        change(i % 2 ? 2 : 0);
                        content.GetDlgItem(6601 + i % 2)->SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        content.GetDlgItem(6601 + i % 2)->SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                    }
                    change(0);
                    geometry->GetDlgItemText(DG_REDUCER, value);
                    if (value != L"350")
                        ++errors;
                    geometry->SendDlgItemMessage(DG_REMOVE, BM_CLICK);
                    Pump();
                    if (!geometryRequest || !geometryRequest->remove || geometryRequest->network_id != "NET-002")
                        ++errors;
                    content.DestroyWindow();
                }
                NetworkActions::SetGeometryHandler(nullptr);
                NetworkActions::SetLayerProvider(nullptr);
                NetworkActions::SetTextStyleProvider(nullptr);
                NetworkActions::SetAnnotationHandler(nullptr);
                fwprintf(log,
                         L"Drawing Generation: tabs, network synchronization, "
                         L"defaults, validation, geometry requests, retained edits and "
                         L"resize/scroll cycles. Errors: %d\n",
                         errors);
            }

            {
                AnalysisContent content;
                NetworkActions::SetHandler(CapturePrototypeRequest);
                prototypeRequests.clear();
                NetworkActions::SetGeometryHandler(CaptureGeometry);
                geometryRequest.reset();
                NetworkActions::SetAnnotationHandler(CaptureAnnotations);
                annotationRequest.reset();
                NetworkActions::SetVisibilityHandler(CaptureVisibility);
                visibilityRequest.reset();
                const auto draftCount = NetworkSession::Drafts().size();
                if (!content.CreateView(&frame, 180))
                    ++errors;
                else {
                    content.MoveWindow(0, 0, 540, 1000);
                    content.ShowWindow(SW_SHOW);
                    Pump();
                    auto *tabs = static_cast<CTabCtrl *>(content.GetDlgItem(20501));
                    auto *collision = static_cast<CollisionDetectionPage *>(content.GetDlgItem(20601));
                    auto *sections = content.GetDlgItem(20602);
                    const auto change = [&](int index) {
                        tabs->SetCurSel(index);
                        NMHDR note = {tabs->m_hWnd, 20501, TCN_SELCHANGE};
                        content.SendMessage(WM_NOTIFY, 20501, reinterpret_cast<LPARAM>(&note));
                        Pump();
                    };
                    const auto shown = [&](UINT id) {
                        return (collision->GetDlgItem(id)->GetStyle() & WS_VISIBLE) != 0;
                    };
                    const auto press = [&](UINT id) {
                        collision->SendDlgItemMessage(id, BM_CLICK);
                        Pump();
                    };
                    if (tabs->GetItemCount() != 2 || tabs->GetCurSel() != 0 || !shown(CC_CLEARANCE) || shown(CC_BACK))
                        ++errors;
                    collision->GetDlgItemText(CC_CLEARANCE, value);
                    if (value != L"0")
                        ++errors;
                    using State = DuctUi::Demo::DetectionState;
                    const auto finish = [&]() {
                        for (int step = 0; step < 24 && collision->SimulationStateForCheck() == State::Running; ++step)
                            collision->AdvanceSimulationForCheck();
                        Pump();
                    };
                    collision->GetDlgItemText(CC_COUNT, value);
                    if (value != L"0 Clashes" || !shown(CC_EMPTY_TITLE) || shown(CC_PROGRESS_HEADING))
                        ++errors;
                    if (shown(CC_ROW_FIRST) || collision->GetDlgItem(CC_MARKERS)->IsWindowEnabled())
                        ++errors;
                    Capture(*collision, L"analysis-ready.png", true);
                    for (auto invalid : {L"-1", L"", L"abc", L"nan"}) {
                        collision->SetDlgItemText(CC_CLEARANCE, invalid);
                        press(CC_DETECT);
                        collision->GetDlgItemText(CC_INPUT_MESSAGE, value);
                        if (value.Find(L"non-negative") < 0 || collision->SimulationStateForCheck() != State::Ready)
                            ++errors;
                    }
                    collision->SetDlgItemText(CC_CLEARANCE, L"25");
                    press(CC_DETECT);
                    if (collision->SimulationStateForCheck() != State::Running ||
                        collision->GetDlgItem(CC_CLEARANCE)->IsWindowEnabled() || shown(CC_DETECT) || !shown(CC_CANCEL))
                        ++errors;
                    if (shown(CC_PERCENT) || shown(CC_PROGRESS_BAR))
                        ++errors;
                    collision->AdvanceSimulationForCheck();
                    if (shown(CC_PERCENT) || shown(CC_PROGRESS_BAR))
                        ++errors;
                    press(CC_DETECT); // A second request must not restart the active run.
                    collision->AdvanceSimulationForCheck();
                    collision->AdvanceSimulationForCheck();
                    if (!shown(CC_PERCENT) || !shown(CC_PROGRESS_BAR))
                        ++errors;
                    collision->GetDlgItemText(CC_PERCENT, value);
                    if (value != L"8% of component pairs")
                        ++errors;
                    collision->GetDlgItemText(CC_FOUND, value);
                    if (value != L"1")
                        ++errors;
                    collision->GetDlgItemText(CC_PROCESSED, value);
                    if (value != L"2 / 24")
                        ++errors;
                    collision->GetDlgItemText(CC_COUNT, value);
                    if (value != L"0 Clashes")
                        ++errors;
                    Capture(*collision, L"analysis-running.png", true);
                    press(CC_CANCEL);
                    if (collision->SimulationStateForCheck() != State::Cancelled || !shown(CC_DETECT) ||
                        !collision->GetDlgItem(CC_CLEARANCE)->IsWindowEnabled())
                        ++errors;
                    Capture(*collision, L"analysis-cancelled.png", true);
                    press(CC_DETECT);
                    for (int step = 0; step < 14; ++step)
                        collision->AdvanceSimulationForCheck();
                    collision->GetDlgItemText(CC_PERCENT, value);
                    if (value != L"100% of component pairs" || !shown(CC_PROGRESS_BAR))
                        ++errors;
                    Capture(*collision, L"analysis-collecting.png", true);
                    finish();
                    if (collision->SimulationStateForCheck() != State::Completed || !shown(CC_ROW_FIRST + 11) ||
                        shown(CC_EMPTY_TITLE))
                        ++errors;
                    collision->GetDlgItemText(CC_COUNT, value);
                    if (value != L"12 Clashes")
                        ++errors;
                    collision->GetDlgItemText(CC_SUMMARY_BODY, value);
                    if (value.Find(L"24 Components") < 0)
                        ++errors;
                    Capture(*collision, L"analysis-completed.png", true);
                    auto *markerButton = static_cast<UiButton *>(collision->GetDlgItem(CC_MARKERS));
                    if (markerButton->GetIcon() != UiButton::Icon::EyeOff || !markerButton->Selected())
                        ++errors;
                    CRect hiddenBounds, visibleBounds;
                    markerButton->GetWindowRect(&visibleBounds);
                    press(CC_MARKERS);
                    markerButton->GetWindowRect(&hiddenBounds);
                    if (markerButton->GetIcon() != UiButton::Icon::Eye || markerButton->Selected() ||
                        hiddenBounds != visibleBounds)
                        ++errors;
                    Capture(*markerButton, L"analysis-markers-hidden.png");
                    press(CC_DETECT);
                    collision->AdvanceSimulationForCheck();
                    press(CC_CANCEL);
                    collision->GetDlgItemText(CC_COUNT, value);
                    if (value != L"12 Clashes" || markerButton->Selected())
                        ++errors;
                    collision->FailNextSimulationForCheck(3);
                    press(CC_DETECT);
                    finish();
                    if (collision->SimulationStateForCheck() != State::Failed || markerButton->Selected())
                        ++errors;
                    collision->GetDlgItemText(CC_SUMMARY_BODY, value);
                    if (value.Find(L"CL-004") < 0 || value.Find(L"Previous results") < 0)
                        ++errors;
                    collision->GetDlgItemText(CC_DETECT, value);
                    if (value != L"Retry Detection")
                        ++errors;
                    collision->GetDlgItemText(CC_COUNT, value);
                    if (value != L"12 Clashes")
                        ++errors;
                    Capture(*collision, L"analysis-failed.png", true);
                    press(CC_DETECT);
                    finish();
                    if (collision->SimulationStateForCheck() != State::Completed || !markerButton->Selected())
                        ++errors;
                    collision->SendMessage(WM_VSCROLL, MAKEWPARAM(SB_THUMBPOSITION, 300));
                    Pump();
                    const int resultsScroll = collision->ScrollPosition();
                    press(CC_ROW_FIRST);
                    if (!shown(CC_BACK) || shown(CC_CLEARANCE) || shown(CC_ROW_FIRST))
                        ++errors;
                    collision->GetDlgItemText(CC_CLASH_ID, value);
                    if (value != collision->ResultForCheck(0).id)
                        ++errors;
                    collision->GetDlgItemText(CC_FIRST_ID, value);
                    if (value != collision->ResultForCheck(0).first.id)
                        ++errors;
                    Capture(*collision, L"analysis-details-visible-controls.png", true);
                    change(1);
                    change(0);
                    if (!shown(CC_BACK))
                        ++errors;
                    press(CC_BACK);
                    if (collision->ScrollPosition() != resultsScroll)
                        ++errors;
                    collision->GetDlgItemText(CC_CLEARANCE, value);
                    if (value != L"25")
                        ++errors;
                    content.PreviewRegionSelection(collision->ResultForCheck(0));
                    Pump();
                    sections->GetDlgItemText(20403, value);
                    if (tabs->GetCurSel() != 1 || value.Find(L"CL-001") < 0)
                        ++errors;
                    change(0);
                    press(CC_MARKERS);
                    change(1);
                    sections->GetDlgItemText(20403, value);
                    if (value.Find(L"CL-001") < 0)
                        ++errors;
                    change(0);
                    for (int i = 0; i < 12; ++i) {
                        content.MoveWindow(0, 0, i % 2 ? 540 : 420, i % 2 ? 940 : 380);
                        collision->SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        collision->SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                        change(1);
                        change(0);
                    }
                    content.MoveWindow(0, 0, 420, 900);
                    press(CC_DETECT);
                    collision->AdvanceSimulationForCheck();
                    collision->AdvanceSimulationForCheck();
                    collision->AdvanceSimulationForCheck();
                    Capture(*collision, L"analysis-running-narrow.png", true);
                    press(CC_CANCEL);
                    collision->SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(*collision, L"analysis-results-narrow.png", true);
                    if (geometryRequest || annotationRequest || visibilityRequest || !prototypeRequests.empty() ||
                        NetworkSession::Drafts().size() != draftCount)
                        ++errors;
                    press(CC_DETECT);
                    Sleep(400);
                    Pump(); // Exercise the real timer before destroying a running page.
                    if (collision->SimulationStateForCheck() != State::Running)
                        ++errors;
                    content.DestroyWindow();
                    Pump();
                }
                NetworkActions::SetHandler(nullptr);
                NetworkActions::SetGeometryHandler(nullptr);
                NetworkActions::SetAnnotationHandler(nullptr);
                NetworkActions::SetVisibilityHandler(nullptr);
                fwprintf(log,
                         L"Analysis UI: ready/running/completed/cancelled/failed "
                         L"simulation, retry, atomic result retention, markers, "
                         L"details, Sections isolation and resize checks. Errors: %d\n",
                         errors);
            }

            {
                NetworkContent network;
                if (!network.CreateView(&frame, 108))
                    ++errors;
                else {
                    network.MoveWindow(0, 0, 540, 940);
                    network.ShowWindow(SW_SHOW);
                    Pump();
                    auto *tabs = static_cast<CTabCtrl *>(network.GetDlgItem(2400));
                    if (tabs->GetItemCount() != 2 || !network.GetDlgItem(2399))
                        ++errors;
                    CRect heading, strip, body;
                    network.GetDlgItem(2399)->GetWindowRect(&heading);
                    tabs->GetWindowRect(&strip);
                    network.GetDlgItem(2401)->GetDlgItem(NC_TITLE)->GetWindowRect(&body);
                    if (heading.bottom > strip.top || strip.bottom > body.top)
                        ++errors;

                    CWnd *form = network.GetDlgItem(2401);
                    form->SetDlgItemText(NC_NAME, L"Retained UI draft");
                    CRect originalHeader, originalTabs;
                    network.GetDlgItem(2399)->GetWindowRect(&originalHeader);
                    tabs->GetWindowRect(&originalTabs);
                    network.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA * 3)), 0);
                    Pump();
                    CRect scrolledHeader, scrolledTabs;
                    network.GetDlgItem(2399)->GetWindowRect(&scrolledHeader);
                    tabs->GetWindowRect(&scrolledTabs);
                    if (scrolledHeader.top >= originalHeader.top ||
                        originalHeader.top - scrolledHeader.top != originalTabs.top - scrolledTabs.top)
                        ++errors;
                    CRect visibleTabs = scrolledTabs;
                    network.ScreenToClient(&visibleTabs);
                    if (visibleTabs.bottom > 0)
                        ++errors;
                    Capture(network, L"network-registration-scrolled.png");
                    network.SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    CRect restoredHeader, restoredTabs;
                    network.GetDlgItem(2399)->GetWindowRect(&restoredHeader);
                    tabs->GetWindowRect(&restoredTabs);
                    if (originalHeader != restoredHeader || originalTabs != restoredTabs)
                        ++errors;
                    for (int cycle = 0; cycle < 30; ++cycle) {
                        network.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
                        network.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(WHEEL_DELTA)), 0);
                        Pump();
                    }
                    network.SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();

                    Capture(network, L"network-header-registration.png");
                    tabs->SetCurSel(1);
                    NMHDR note = {tabs->m_hWnd, 2400, TCN_SELCHANGE};
                    network.SendMessage(WM_NOTIFY, 2400, reinterpret_cast<LPARAM>(&note));
                    Pump();
                    CWnd *search = network.GetDlgItem(2402)->GetDlgItem(NC_SEARCH);
                    wchar_t cue[128] = {};
                    search->SendMessage(EM_GETCUEBANNER, reinterpret_cast<WPARAM>(cue), 128);
                    if (cue[0] != 0)
                        ++errors;
                    search->SetFocus();
                    Pump();
                    tabs->SetFocus();
                    Pump();
                    Capture(network, L"network-header-registered.png");
                    network.SendMessage(WM_VSCROLL, SB_PAGEDOWN);
                    Pump();
                    Capture(network, L"network-registered-scrolled.png");
                    network.SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    tabs->SetCurSel(0);
                    network.SendMessage(WM_NOTIFY, 2400, reinterpret_cast<LPARAM>(&note));
                    Pump();
                    form->GetDlgItemText(NC_NAME, value);
                    if (value != L"Retained UI draft")
                        ++errors;
                    if (!::GetProp(form->GetDlgItem(NC_CONFIG)->m_hWnd, L"FormSectionSurface") ||
                        !::GetProp(form->GetDlgItem(NC_NAME)->m_hWnd, L"FormSectionSurface"))
                        ++errors;
                    for (int i = 0; i < 12; ++i) {
                        network.MoveWindow(0, 0, i % 2 ? 540 : 460, i % 2 ? 740 : 340);
                        form->SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        form->SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                    }
                    network.EditDraft(1);
                    Pump();
                    form->GetDlgItemText(NC_NAME, value);
                    if (value != L"Return Network 01" || tabs->GetCurSel() != 0)
                        ++errors;
                    network.DestroyWindow();
                }
                fwprintf(log,
                         L"Network container: header above rounded tabs, tab "
                         L"notifications, retained values, section surfaces and 12 "
                         L"resize/scroll cycles. Errors: %d\n",
                         errors);
            }

            if (!reports.CreateView(&frame, 103))
                ++errors;
            else {
                reports.MoveWindow(0, 0, 540, 740);
                reports.ShowWindow(SW_SHOW);
                Pump();
                const auto check = [&](bool valid, int line) {
                    if (!valid) {
                        fwprintf(log, L"Reports wizard check failed at line %d\n", line);
                        ++errors;
                    }
                };
                check(ScrollingHeader(reports, 4700), __LINE__);
                check(reports.GetDlgItem(4701) == nullptr, __LINE__);
                auto *selection = reports.GetDlgItem(4801);
                auto *system = reports.GetDlgItem(4802);
                auto *exportPage = reports.GetDlgItem(4803);
                const auto press = [&](CWnd *page, UINT id) {
                    page->SendDlgItemMessage(id, BM_CLICK);
                    Pump();
                };
                const auto step = [&](int expected) {
                    check(reports.Step() == expected, __LINE__);
                    for (int i = 0; i < 3; ++i)
                        check(((reports.GetDlgItem(4801 + i)->GetStyle() & WS_VISIBLE) != 0) == (i == expected),
                              __LINE__);
                    CString header;
                    reports.GetDlgItemText(4702, header);
                    CString number;
                    number.Format(L"Step %d of 3", expected + 1);
                    check(header.Find(number) >= 0, __LINE__);
                };
                step(0);
                for (int i = 0; i < 5; ++i)
                    check((selection->IsDlgButtonChecked(RC_SYSTEM_FIRST + i) == BST_CHECKED) == (i < 3), __LINE__);
                check(selection->IsDlgButtonChecked(RC_SYSTEM_ALL) == BST_INDETERMINATE &&
                          selection->IsDlgButtonChecked(RC_SUMMARY_ALL) == BST_UNCHECKED,
                      __LINE__);
                selection->GetDlgItemText(RC_SYSTEM_COUNT, value);
                check(value == L"3 of 4 available reports selected", __LINE__);
                selection->GetDlgItemText(RC_SUMMARY_COUNT, value);
                check(value == L"Project summaries are not available yet", __LINE__);
                reports.MoveWindow(0, 0, 540, 1080);
                Pump();
                Capture(reports, L"reports-selection-default.png");
                press(selection, RC_SYSTEM_ALL);
                check(ReportSession::SystemCount() == 4 && ReportSession::SummaryCount() == 0, __LINE__);
                press(selection, RC_SYSTEM_ALL);
                check(ReportSession::SystemCount() == 0 &&
                          selection->IsDlgButtonChecked(RC_SYSTEM_ALL) == BST_UNCHECKED,
                      __LINE__);
                press(selection, RC_SUMMARY_ALL);
                check(ReportSession::SummaryCount() == 0, __LINE__);
                press(selection, RC_SELECTION_NEXT);
                step(0);
                selection->GetDlgItemText(RC_SELECTION_STATUS, value);
                check(value.Find(L"at least one") >= 0, __LINE__);
                reports.SendMessage(WM_DSD_REPORT_STEP, 2);
                step(0); // A nonadjacent request cannot skip the wizard.
                auto *row = selection->GetDlgItem(RC_SYSTEM_FIRST);
                CRect rect;
                row->GetClientRect(&rect);
                check(rect.Height() >= 36, __LINE__);
                const LPARAM hit = MAKELPARAM(rect.right - 8, rect.Height() / 2);
                row->SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, hit);
                row->SendMessage(WM_LBUTTONUP, 0, hit);
                Pump();
                check(ReportSession::SystemCount() == 1 &&
                          selection->IsDlgButtonChecked(RC_SYSTEM_ALL) == BST_INDETERMINATE,
                      __LINE__);
                row->SetFocus();
                row->SendMessage(WM_KEYDOWN, VK_SPACE);
                row->SendMessage(WM_KEYUP, VK_SPACE);
                Pump();
                check(ReportSession::SystemCount() == 0, __LINE__);
                press(selection, RC_SYSTEM_ALL);
                const auto systemsSelected = ReportSession::systemSheets;
                press(selection, RC_SUMMARY_FIRST);
                check(ReportSession::SummaryCount() == 0 && ReportSession::systemSheets == systemsSelected &&
                          !selection->GetDlgItem(RC_SUMMARY_FIRST)->IsWindowEnabled(),
                      __LINE__);
                press(selection, RC_SUMMARY_ALL);
                check(ReportSession::SummaryCount() == 0, __LINE__);
                press(selection, RC_SELECTION_NEXT);
                step(1);
                const auto available = NetworkSession::Drafts().size();
                check(available >= 3 && ReportSession::SelectedSystemCount() == available, __LINE__);
                check(system->IsDlgButtonChecked(RC_ALL_SYSTEMS) == BST_CHECKED &&
                          !system->GetDlgItem(RC_NETWORK_FIRST)->IsWindowEnabled(),
                      __LINE__);
                Capture(reports, L"reports-all-systems.png");
                press(system, RC_SELECTED_SYSTEMS);
                check(!ReportSession::allSystems && system->GetDlgItem(RC_NETWORK_FIRST)->IsWindowEnabled(), __LINE__);
                for (size_t i = 0; i < available; ++i)
                    press(system, RC_NETWORK_FIRST + static_cast<UINT>(i));
                check(ReportSession::SelectedSystemCount() == 0, __LINE__);
                press(system, RC_SYSTEM_NEXT);
                step(1);
                system->GetDlgItemText(RC_SYSTEM_STATUS, value);
                check(value.Find(L"at least one system") >= 0, __LINE__);
                press(system, RC_NETWORK_FIRST);
                press(system, RC_NETWORK_FIRST + 1);
                check(ReportSession::SelectedSystemCount() == 2, __LINE__);
                const auto selectedIds = ReportSession::selectedSystems;
                press(system, RC_ALL_SYSTEMS);
                check(ReportSession::SelectedSystemCount() == available, __LINE__);
                press(system, RC_SELECTED_SYSTEMS);
                check(ReportSession::selectedSystems == selectedIds && ReportSession::SelectedSystemCount() == 2,
                      __LINE__);
                Capture(reports, L"reports-selected-systems.png");
                press(system, RC_SYSTEM_NEXT);
                step(2);
                exportPage->GetDlgItemText(RC_EXPORT_SYSTEM_SUMMARY, value);
                check(value.Find(L"2 Systems Selected") >= 0, __LINE__);
                exportPage->GetDlgItemText(RC_EXPORT_PROJECT_SUMMARY, value);
                check(value == L"0 Reports Selected", __LINE__);
                auto *folderField = exportPage->GetDlgItem(RC_FOLDER);
                check((folderField->GetStyle() & ES_READONLY) != 0, __LINE__);
                folderField->SendMessage(WM_CHAR, L'X');
                Pump();
                exportPage->GetDlgItemText(RC_FOLDER, value);
                check(value.IsEmpty() && ReportSession::outputFolder.IsEmpty(), __LINE__);
                press(exportPage, RC_EXPORT_PREVIEW);
                exportPage->GetDlgItemText(RC_EXPORT_STATUS, value);
                check(value.Find(L"output folder") >= 0, __LINE__);
                exportPage->SetDlgItemText(RC_FOLDER, L"Z:\\__dsd_missing_folder__");
                press(exportPage, RC_EXPORT_PREVIEW);
                exportPage->GetDlgItemText(RC_EXPORT_STATUS, value);
                check(value.Find(L"existing output folder") >= 0, __LINE__);
                wchar_t folder[32768]{};
                GetCurrentDirectory(32768, folder);
                exportPage->SetDlgItemText(RC_FOLDER, folder);
                static std::optional<dsd::reports::ReportRequest> exported;
                exported.reset();
                NetworkActions::SetReportExportHandler([](const dsd::reports::ReportRequest &request, HWND window) {
                    exported = request;
                    NetworkActions::ReportExportCompletion completion{true, L"Exported 2 Excel workbooks."};
                    ::SendMessage(window, NetworkActions::ReportExportCompletedMessage, 0,
                                  reinterpret_cast<LPARAM>(&completion));
                    return true;
                });
                press(exportPage, RC_SEPARATE_WORKBOOKS);
                check(ReportSession::separateWorkbooks, __LINE__);
                press(exportPage, RC_EXPORT_PREVIEW);
                exportPage->GetDlgItemText(RC_EXPORT_STATUS, value);
                check(exported && value.Find(L"Exported 2") >= 0, __LINE__);
                check(exported && exported->network_ids.size() == 2 && exported->reports.size() == 4 &&
                          exported->separate_workbooks,
                      __LINE__);
                check(exportPage->GetDlgItem(RC_EXPORT_PREVIEW)->IsWindowEnabled(), __LINE__);
                NetworkActions::SetReportExportHandler(nullptr);
                Capture(reports, L"reports-export-configuration.png");
                press(exportPage, RC_EXPORT_BACK);
                step(1);
                press(system, RC_SYSTEM_BACK);
                step(0);
                check(ReportSession::SystemCount() == 4 && ReportSession::SummaryCount() == 0 &&
                          ReportSession::selectedSystems == selectedIds,
                      __LINE__);
                const auto savedSystems = ReportSession::systemSheets;
                const auto savedSummary = ReportSession::summarySheets;
                for (int i = 0; i < 12; ++i) {
                    reports.MoveWindow(0, 0, i % 2 ? 540 : 420, i % 2 ? 740 : 380);
                    selection->SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    selection->SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                    press(selection, RC_SELECTION_NEXT);
                    press(system, RC_SYSTEM_NEXT);
                    press(exportPage, RC_EXPORT_BACK);
                    press(system, RC_SYSTEM_BACK);
                }
                check(ReportSession::systemSheets == savedSystems && ReportSession::summarySheets == savedSummary &&
                          ReportSession::selectedSystems == selectedIds && ReportSession::separateWorkbooks &&
                          ReportSession::outputFolder == folder,
                      __LINE__);
                reports.MoveWindow(0, 0, 420, 940);
                press(selection, RC_SELECTION_NEXT);
                Pump();
                Capture(reports, L"reports-systems-narrow.png");
                press(system, RC_SYSTEM_NEXT);
                Pump();
                Capture(reports, L"reports-export-narrow.png");
                press(exportPage, RC_EXPORT_BACK);
                press(system, RC_SYSTEM_BACK);
                // Removed systems stop contributing immediately; scope and explicit
                // selections stay intact.
                auto drafts = NetworkSession::Drafts();
                NetworkSession::Drafts().clear();
                press(selection, RC_SELECTION_NEXT);
                step(1);
                press(system, RC_SYSTEM_NEXT);
                step(1);
                system->GetDlgItemText(RC_SYSTEM_STATUS, value);
                check(value.Find(L"Register a network") >= 0, __LINE__);
                press(system, RC_SYSTEM_BACK);
                NetworkSession::Drafts() = std::move(drafts);
                reports.DestroyWindow();
                ReportsContent reopened;
                if (!reopened.CreateView(&frame, 183))
                    ++errors;
                else {
                    reopened.MoveWindow(0, 0, 540, 900);
                    reopened.ShowWindow(SW_SHOW);
                    Pump();
                    check(ReportSession::systemSheets == savedSystems && ReportSession::summarySheets == savedSummary &&
                              ReportSession::selectedSystems == selectedIds,
                          __LINE__);
                    check(ReportSession::separateWorkbooks && ReportSession::outputFolder == folder, __LINE__);
                    reopened.DestroyWindow();
                }
            }
            fwprintf(log,
                     L"Reports wizard: independent tri-state groups, full-row "
                     L"mouse/keyboard selection, sequential Next/Back with no tabs, "
                     L"all/selected systems, zero/stale system validation, folder "
                     L"and workbook options, live export summary, recreation and "
                     L"resize retention. Errors: %d\n",
                     errors);
            if (!projectInfo.CreatePage(&frame, 104))
                ++errors;
            else {
                projectInfo.MoveWindow(0, 0, 540, 740);
                projectInfo.ShowWindow(SW_SHOW);
                Pump();
                const auto checkEditMode = [&](ProjectInformationPage &page, bool editing) {
                    CString caption;
                    page.GetDlgItemText(PI_SAVE, caption);
                    if (caption != (editing ? L"Save" : L"Modify") || ProjectInfo::Editing() != editing)
                        ++errors;
                    for (size_t i = 0; i < ProjectInfo::Count; ++i) {
                        const bool readOnly =
                            (page.GetDlgItem(PI_FIELD_FIRST + static_cast<UINT>(i))->GetStyle() & ES_READONLY) != 0;
                        if (readOnly == editing)
                            ++errors;
                        CWnd *field = page.GetDlgItem(PI_FIELD_FIRST + static_cast<UINT>(i));
                        CClientDC dc(field);
                        page.SendMessage(readOnly ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT,
                                         reinterpret_cast<WPARAM>(dc.m_hDC), reinterpret_cast<LPARAM>(field->m_hWnd));
                        if (dc.GetTextColor() !=
                            (editing ? UiStyle::Colors(page.m_hWnd).bright : UiStyle::Colors(page.m_hWnd).muted))
                            ++errors;
                        if (i != ProjectInfo::AdditionalInformation && i != ProjectInfo::LevelName) {
                            auto oldFont = dc.SelectObject(field->GetFont());
                            TEXTMETRIC metrics{};
                            dc.GetTextMetrics(&metrics);
                            dc.SelectObject(oldFont);
                            CRect client, window;
                            field->GetClientRect(&client);
                            field->GetWindowRect(&window);
                            CPoint origin(0, 0);
                            field->ClientToScreen(&origin);
                            CRect format;
                            field->SendMessage(EM_GETRECT, 0, reinterpret_cast<LPARAM>(&format));
                            if (client.Height() != metrics.tmHeight ||
                                abs((origin.y - window.top) * 2 + client.Height() - window.Height()) > 1)
                                ++errors;
                            if (field->GetWindowTextLength() > 0) {
                                const LRESULT position = field->SendMessage(EM_POSFROMCHAR, 0);
                                if (static_cast<short>(HIWORD(position)) != format.top)
                                    ++errors;
                            }
                        }
                    }
                };
                const auto registrationMatchesDraft = [&]() {
                    const auto &information = ProjectInfo::Application().project_information();
                    if (!information)
                        return false;
                    const std::array<std::wstring, ProjectInfo::Count> values = {information->project_name,
                                                                                 information->project_number,
                                                                                 information->building_name,
                                                                                 information->project_address,
                                                                                 information->client_name,
                                                                                 information->organization_name,
                                                                                 information->author,
                                                                                 information->level_name,
                                                                                 information->drawing_number,
                                                                                 information->revision,
                                                                                 information->additional_information};
                    for (size_t i = 0; i < values.size(); ++i)
                        if (values[i] != ProjectInfo::Draft()[i].GetString())
                            return false;
                    return true;
                };
                checkEditMode(projectInfo, true);
                if (ProjectInfo::Application().project_information())
                    ++errors;
                for (size_t i = 0; i < ProjectInfo::Count; ++i) {
                    projectInfo.GetDlgItemText(PI_FIELD_FIRST + static_cast<UINT>(i), value);
                    if (!value.IsEmpty())
                        ++errors;
                    CString text;
                    text.Format(L"Example field %zu", i + 1);
                    projectInfo.SendDlgItemMessage(PI_FIELD_FIRST + static_cast<UINT>(i), EM_SETSEL, 0, -1);
                    projectInfo.SendDlgItemMessage(PI_FIELD_FIRST + static_cast<UINT>(i), EM_REPLACESEL, TRUE,
                                                   reinterpret_cast<LPARAM>(text.GetString()));
                    Pump();
                    if (ProjectInfo::Draft()[i] != text)
                        ++errors;
                }
                const UINT notesId = PI_FIELD_FIRST + static_cast<UINT>(ProjectInfo::AdditionalInformation);
                projectInfo.SendDlgItemMessage(notesId, EM_SETSEL, 0, -1);
                projectInfo.SendDlgItemMessage(notesId, EM_REPLACESEL, TRUE,
                                               reinterpret_cast<LPARAM>(L"Design notes\r\nReview pending."));
                Pump();
                if (ProjectInfo::Draft()[ProjectInfo::AdditionalInformation] != L"Design notes\r\nReview pending.")
                    ++errors;
                if (static_cast<CEdit *>(projectInfo.GetDlgItem(notesId))->GetLineCount() != 2)
                    ++errors;
                if (!(projectInfo.GetDlgItem(notesId)->GetStyle() & ES_WANTRETURN))
                    ++errors;
                projectInfo.GetDlgItem(PI_FIELD_FIRST + static_cast<UINT>(ProjectInfo::Revision))->SetFocus();
                MSG tab = {};
                tab.message = WM_KEYDOWN;
                tab.wParam = VK_TAB;
                if (!projectInfo.PreTranslateMessage(&tab) || ::GetFocus() != projectInfo.GetDlgItem(notesId)->m_hWnd)
                    ++errors;
                CRect notes, view;
                projectInfo.GetDlgItem(notesId)->GetWindowRect(&notes);
                projectInfo.ScreenToClient(&notes);
                projectInfo.GetClientRect(&view);
                if (notes.top < 0 || notes.bottom > view.bottom)
                    ++errors;
                for (int i = 0; i < 12; ++i) {
                    projectInfo.MoveWindow(0, 0, i % 2 ? 540 : 460, i % 2 ? 740 : 340);
                    projectInfo.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    projectInfo.SendMessage(WM_VSCROLL, SB_TOP);
                    Pump();
                }
                projectInfo.GetDlgItemText(PI_NOTICE, value);
                if (value.Find(L"Unsaved changes") < 0)
                    ++errors;
                projectInfo.SendDlgItemMessage(PI_SAVE, BM_CLICK);
                Pump();
                if (ProjectInfo::Saved() != ProjectInfo::Draft())
                    ++errors;
                checkEditMode(projectInfo, false);
                Capture(projectInfo, L"project-information-saved-text.png");
                if (!registrationMatchesDraft())
                    ++errors;
                projectInfo.SendDlgItemMessage(PI_FIELD_FIRST, WM_CHAR, L'X');
                Pump();
                projectInfo.GetDlgItemText(PI_FIELD_FIRST, value);
                if (value != L"Example field 1")
                    ++errors;
                projectInfo.GetDlgItemText(PI_NOTICE, value);
                if (value.Find(L"saved in this drawing") < 0)
                    ++errors;
                const auto registeredBeforeModify = ProjectInfo::Application().project_information();
                projectInfo.SendDlgItemMessage(PI_SAVE, BM_CLICK);
                Pump();
                checkEditMode(projectInfo, true);
                projectInfo.SetDlgItemText(PI_FIELD_FIRST, L"Modified project");
                Pump();
                Capture(projectInfo, L"project-information-editing-text.png");
                if (ProjectInfo::Application().project_information() != registeredBeforeModify)
                    ++errors;
                projectInfo.SendDlgItemMessage(PI_SAVE, BM_CLICK);
                Pump();
                checkEditMode(projectInfo, false);
                if (!registrationMatchesDraft())
                    ++errors;
                projectInfo.SendMessage(WM_VSCROLL, SB_BOTTOM);
                Pump();
                CRect save, client;
                projectInfo.GetDlgItem(PI_SAVE)->GetWindowRect(&save);
                projectInfo.ScreenToClient(&save);
                projectInfo.GetClientRect(&client);
                CRect railBox;
                projectInfo.GetDlgItem(2900)->GetWindowRect(&railBox);
                if (abs((save.left + save.right) - (client.Width() - railBox.Width())) > 2 || save.top < 0 ||
                    save.bottom > client.bottom)
                    ++errors;
                projectInfo.ShowWindow(SW_HIDE);
                projectInfo.ShowWindow(SW_SHOW);
                Pump();
                if (ProjectInfo::Draft()[ProjectInfo::ProjectName] != L"Modified project")
                    ++errors;
                checkEditMode(projectInfo, false);
                projectInfo.DestroyWindow();
                {
                    ProjectInformationPage restored;
                    if (!restored.CreatePage(&frame, 105))
                        ++errors;
                    else {
                        restored.MoveWindow(0, 0, 540, 740);
                        restored.ShowWindow(SW_SHOW);
                        Pump();
                        restored.GetDlgItemText(PI_FIELD_FIRST, value);
                        if (value != L"Modified project")
                            ++errors;
                        restored.GetDlgItemText(notesId, value);
                        if (value != L"Design notes\r\nReview pending.")
                            ++errors;
                        checkEditMode(restored, false);
                        restored.SendDlgItemMessage(PI_SAVE, BM_CLICK);
                        Pump();
                        checkEditMode(restored, true);
                        for (size_t i = 0; i < ProjectInfo::Count; ++i) {
                            restored.SendDlgItemMessage(PI_FIELD_FIRST + static_cast<UINT>(i), EM_SETSEL, 0, -1);
                            restored.SendDlgItemMessage(PI_FIELD_FIRST + static_cast<UINT>(i), EM_REPLACESEL, TRUE,
                                                        reinterpret_cast<LPARAM>(L""));
                        }
                        restored.SendDlgItemMessage(PI_SAVE, BM_CLICK);
                        Pump();
                        if (ProjectInfo::Saved() != ProjectInfo::Draft())
                            ++errors;
                        checkEditMode(restored, false);
                        if (!registrationMatchesDraft())
                            ++errors;
                        if (ProjectInfo::Application().project_information() !=
                            std::optional<dsd::application::ProjectInformation>{dsd::application::ProjectInformation{}})
                            ++errors;
                        restored.SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                        Capture(restored, L"project-information-top.png");
                        restored.SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        Capture(restored, L"project-information-bottom.png");
                        restored.DestroyWindow();
                    }
                }
            }
            {
                ProjectInfo::Reset();
                ProjectInformationPage levels;
                if (!levels.CreatePage(&frame, 182))
                    ++errors;
                else {
                    levels.MoveWindow(0, 0, 540, 820);
                    levels.ShowWindow(SW_SHOW);
                    Pump();
                    const auto press = [&](UINT id) {
                        levels.SendDlgItemMessage(id, BM_CLICK);
                        Pump();
                    };
                    const auto shown = [&](UINT id) { return (levels.GetDlgItem(id)->GetStyle() & WS_VISIBLE) != 0; };
                    if (shown(PI_FIELD_FIRST + ProjectInfo::LevelName) || !shown(PI_LEVELS_SECTION) ||
                        shown(PI_LEVEL_NAME))
                        ++errors;
                    levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(levels, L"project-levels-empty-editing.png", true);
                    CRect emptyBox, addBox;
                    levels.GetDlgItem(PI_LEVEL_EMPTY)->GetWindowRect(&emptyBox);
                    levels.GetDlgItem(PI_ADD_LEVEL)->GetWindowRect(&addBox);
                    if (emptyBox.bottom + 8 > addBox.top)
                        ++errors;
                    press(PI_SAVE);
                    levels.GetDlgItemText(PI_LEVEL_EMPTY, value);
                    if (shown(PI_ADD_LEVEL) || value.Find(L"Click Modify") < 0)
                        ++errors;
                    levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(levels, L"project-levels-empty-saved.png", true);
                    press(PI_SAVE);
                    ProjectInfo::Application().clear_project_information();

                    press(PI_ADD_LEVEL);
                    press(PI_SAVE_LEVEL);
                    if (!ProjectInfo::Levels().empty())
                        ++errors;
                    levels.GetDlgItemText(PI_LEVEL_MESSAGE, value);
                    if (value.Find(L"name") < 0)
                        ++errors;
                    levels.SetDlgItemText(PI_LEVEL_NAME, L"Ground Floor");
                    levels.SetDlgItemText(PI_LEVEL_ELEVATION, L"-400");
                    // Native checks inject a boundary reference through the same UI draft
                    // the adapter fills.
                    ProjectInfo::Editor().level->record.boundary_handle = "AB1";
                    levels.SendMessage(WM_DSD_LEVEL_AREA_CHANGED);
                    press(PI_SAVE_LEVEL);
                    if (ProjectInfo::Levels().size() != 1 || ProjectInfo::Levels()[0].record.elevation_mm != -400)
                        ++errors;
                    const auto firstId = ProjectInfo::Levels()[0].record.id;
                    press(PI_ADD_LEVEL);
                    levels.SetDlgItemText(PI_LEVEL_NAME, L" ground floor ");
                    levels.SetDlgItemText(PI_LEVEL_ELEVATION, L"4000");
                    press(PI_SAVE_LEVEL);
                    if (ProjectInfo::Levels().size() != 1 || !ProjectInfo::Editor().level)
                        ++errors;
                    levels.SetDlgItemText(PI_LEVEL_NAME, L"First Floor");
                    levels.SetDlgItemText(PI_LEVEL_ELEVATION, L"nan");
                    press(PI_SAVE_LEVEL);
                    if (ProjectInfo::Levels().size() != 1)
                        ++errors;
                    levels.SetDlgItemText(PI_LEVEL_ELEVATION, L"4000");
                    press(PI_SAVE_LEVEL);
                    if (ProjectInfo::Levels().size() != 2 || ProjectInfo::Levels()[1].record.id == firstId)
                        ++errors;
                    press(PI_LEVEL_FIRST);
                    if (!shown(PI_LEVEL_FIRST + 5))
                        ++errors;
                    press(PI_LEVEL_FIRST + 5);
                    levels.SetDlgItemText(PI_LEVEL_NAME, L"Ground Updated");
                    press(PI_CANCEL_LEVEL);
                    if (ProjectInfo::Levels()[0].record.name != L"Ground Floor")
                        ++errors;
                    levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(levels, L"project-building-levels-edit.png", true);
                    ProjectInfo::SetPrepareLevelsHandler(
                        [](auto &) { throw std::runtime_error("Boundary save rejected for regression check"); });
                    press(PI_SAVE);
                    if (!ProjectInfo::Editing() || ProjectInfo::Application().project_information())
                        ++errors;
                    ProjectInfo::SetPrepareLevelsHandler(nullptr);
                    press(PI_SAVE);
                    if (ProjectInfo::Editing() || ProjectInfo::SavedLevels().size() != 2 || shown(PI_ADD_LEVEL) ||
                        shown(PI_LEVEL_FIRST + 5))
                        ++errors;
                    auto record = ProjectInfo::Application().project_information();
                    if (!record || record->building_levels.size() != 2 ||
                        record->building_levels[0].boundary_handle != "AB1")
                        ++errors;
                    levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(levels, L"project-building-levels-saved.png", true);
                    press(PI_SAVE);
                    press(PI_LEVEL_FIRST + 5);
                    levels.SetDlgItemText(PI_LEVEL_ELEVATION, L"-2500");
                    levels.SendMessage(WM_DSD_NETWORK_UPDATED, TRUE);
                    levels.GetDlgItemText(PI_LEVEL_ELEVATION, value);
                    if (value != L"-2500")
                        ++errors;
                    press(PI_SAVE_LEVEL);
                    if (ProjectInfo::Levels()[0].record.elevation_mm != -2500)
                        ++errors;
                    ProjectInfo::SetLevelDependencyCheck(
                        [](const auto &) { return std::wstring(L"Referenced by a network"); });
                    bool blocked = false;
                    try {
                        ProjectInfo::DeleteLevel(firstId);
                    } catch (const std::exception &) {
                        blocked = true;
                    }
                    if (!blocked || ProjectInfo::Levels().size() != 2)
                        ++errors;
                    ProjectInfo::SetLevelDependencyCheck({});
                    ProjectInfo::DeleteLevel(firstId);
                    if (ProjectInfo::Levels().size() != 1)
                        ++errors;
                    press(PI_CANCEL);
                    if (ProjectInfo::Editing() || ProjectInfo::Levels() != ProjectInfo::SavedLevels() ||
                        ProjectInfo::Levels().size() != 2 || ProjectInfo::Levels()[0].record.elevation_mm != -400)
                        ++errors;
                    ProjectInfo::ReloadFromApplication();
                    levels.SendMessage(WM_DSD_NETWORK_UPDATED, TRUE);
                    if (ProjectInfo::Levels().size() != 2 || ProjectInfo::Levels()[0].record.id != firstId)
                        ++errors;
                    press(PI_SAVE);
                    press(PI_ADD_LEVEL);
                    levels.SetDlgItemText(PI_LEVEL_NAME, L"Second Floor");
                    for (int i = 0; i < 12; ++i) {
                        levels.MoveWindow(0, 0, i % 2 ? 540 : 420, i % 2 ? 820 : 380);
                        levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                        Pump();
                        levels.SendMessage(WM_VSCROLL, SB_TOP);
                        Pump();
                    }
                    levels.GetDlgItemText(PI_LEVEL_NAME, value);
                    if (value != L"Second Floor")
                        ++errors;
                    levels.MoveWindow(0, 0, 420, 820);
                    levels.SendMessage(WM_VSCROLL, SB_BOTTOM);
                    Pump();
                    Capture(levels, L"project-level-form-narrow.png", true);
                    press(PI_CANCEL_LEVEL);
                    press(PI_CANCEL);
                    levels.DestroyWindow();
                }
                fwprintf(log,
                         L"Building levels: hidden legacy field, inline validation, signed "
                         L"elevations, unique names, stable IDs, edit cancellation, project "
                         L"Save/Cancel, dependency guard, reload and resize. Errors: %d\n",
                         errors);
            }

            {
                using namespace dsd::application::persistence;
                DrawingHeader header;
                dsd::application::ProjectInformation project;
                project.level_name = L"Level metadata";
                project.project_name = L"Project preserved";
                project.building_levels = {{"LVL-1", L"Basement", -4000, "AB1"}, {"LVL-2", L"Ground Floor", 0, ""}};
                header.project = project;
                header.next_network_id = 17;
                const auto bytes = NetworkRecordCodec::encode_header(header);
                const auto restored = NetworkRecordCodec::decode_header(bytes);
                if (restored.project != header.project || restored.next_network_id != 17)
                    ++errors;
                header.project->building_levels = {{"LVL-1", L"Ground", 0, "AB"}, {"LVL-2", L"ground", 4000, "CD"}};
                bool rejected = false;
                try {
                    (void)NetworkRecordCodec::encode_header(header);
                } catch (const std::invalid_argument &) {
                    rejected = true;
                }
                if (!rejected)
                    ++errors;
                fwprintf(log,
                         L"Project persistence codec: levels and boundary handles "
                         L"round trip; duplicate levels rejected. Errors: %d\n",
                         errors);
            }

            ProjectInfo::Reset();
            if (!ProjectInfo::Editing() || ProjectInfo::Application().project_information())
                ++errors;
            fwprintf(log,
                     L"Project information: optional fields, application registration, "
                     L"Save/Modify read-only and text-color toggle, centered native text, "
                     L"multiline notes, keyboard focus scrolling, hide/show and "
                     L"recreation retention, session reset. Errors: %d\n",
                     errors);
            fflush(log);
            registration.DestroyWindow();
            registered.DestroyWindow();
            frame.DestroyWindow();
        }
        Fonts::Unload();
        bool missing = Fonts::LoadDirectory(L".duct-ui-test-missing-fonts");
        if (missing || wcscmp(Fonts::Face(FW_NORMAL), L"Segoe UI") != 0 ||
            wcscmp(Fonts::Face(FW_MEDIUM), L"Segoe UI") != 0 || wcscmp(Fonts::Face(FW_SEMIBOLD), L"Segoe UI") != 0)
            ++errors;
        fwprintf(log,
                 L"Private font load/unload and missing-font fallback: final "
                 L"errors %d\n",
                 errors);
        {
            int deletionDrawing = 0;
            DuctUi::SetDrawingKeyProvider(DrawingKeyFixture);
            simulatedDrawing = &deletionDrawing;
            using namespace dsd::application;
            DuctNetwork input;
            input.id = "NET-001";
            input.name = L"Deletion test";
            input.flow_source = NetworkFlowSource::ManualDuctFlows;
            input.root = SourcePath{"SOURCE", L"Ducts", {{0, 0}, {4000, 0}}};
            input.lines = {*input.root};
            auto data = DuctUi::Application().prepare_network(input, {});
            for (auto &segment : data.segmented_lines_infos)
                segment.metadata = {{"width", "300"}, {"height", "200"}, {"flow", "100"}};
            AddRegistrationInputs(data);
            DuctUi::Application().register_network(data);
            NetworkDraft form;
            form.id = 1;
            form.name = L"Deletion test";
            NetworkSession::Drafts().push_back(form);
            auto other = data;
            other.id = "NET-002";
            other.name = L"Other";
            DuctUi::Application().register_network(other);
            auto otherForm = form;
            otherForm.id = 2;
            otherForm.name = L"Other";
            NetworkSession::Drafts().push_back(otherForm);
            NetworkSession::NextId() = 9;
            NetworkSession::EditRegistered(0);
            PropertiesSession::Select({"NET-001", {"DUCT-001"}, NetworkItemType::Segment});
            if (!PropertiesSession::Read())
                ++errors;
            // A rejected transaction must not discard the user's editing copy.
            NetworkActions::SetDrawingChangeHandler(RejectDrawingChange);
            bool rejected = false;
            try {
                NetworkSession::DeleteRegistered("NET-001");
            } catch (const std::runtime_error &) {
                rejected = true;
            }
            NetworkActions::SetDrawingChangeHandler(nullptr);
            if (!rejected || DuctUi::Application().registered_networks().size() != 2 ||
                NetworkSession::Drafts().size() != 2 || !NetworkSession::Current().network ||
                !PropertiesSession::Read() || NetworkSession::NextId() != 9)
                ++errors;
            // Deleting another network preserves the current editing copy and its
            // selection.
            NetworkSession::DeleteRegistered("NET-002");
            if (!NetworkSession::Current().network || NetworkSession::Current().network->id != "NET-001" ||
                !PropertiesSession::Read() || NetworkSession::NextId() != 9)
                ++errors;
            DuctUi::Application().update_source_consistency("NET-001", {"SOURCE"});
            NetworkSession::DeleteRegistered("NET-001");
            if (!DuctUi::Application().registered_networks().empty() || !NetworkSession::Drafts().empty() ||
                NetworkSession::Current().network || NetworkSession::Current().editing_network_id ||
                PropertiesSession::Read() || NetworkSession::NextId() != 9)
                ++errors;
            DuctUi::ReleaseDrawingSession(&deletionDrawing);
            DuctUi::SetDrawingKeyProvider(nullptr);
            simulatedDrawing = nullptr;
            fwprintf(log,
                     L"Network deletion: transaction rejection retains edits, other "
                     L"drafts remain intact, inconsistent networks delete, selected "
                     L"properties clear, IDs are not reused. Errors: %d\n",
                     errors);
        }
        {
            int firstDrawing = 0, secondDrawing = 0;
            DuctUi::SetDrawingKeyProvider(DrawingKeyFixture);
            simulatedDrawing = &firstDrawing;
            ProjectInfo::Draft()[ProjectInfo::ProjectName] = L"Drawing A";
            ProjectInfo::BeginLevel();
            ProjectInfo::SaveLevel(L"Drawing A ground", L"0");
            ProjectInfo::RegisterProjectInformation();
            NetworkSession::NextId() = 17;
            NetworkDraft item;
            item.id = 16;
            item.name = L"A network";
            NetworkSession::Drafts().push_back(item);
            simulatedDrawing = &secondDrawing;
            if (ProjectInfo::Application().project_information() || !ProjectInfo::Levels().empty() ||
                !NetworkSession::Drafts().empty() || NetworkSession::NextId() != 1)
                ++errors;
            ProjectInfo::Draft()[ProjectInfo::ProjectName] = L"Drawing B";
            ProjectInfo::RegisterProjectInformation();
            NetworkSession::NextId() = 33;
            simulatedDrawing = &firstDrawing;
            if (ProjectInfo::Saved()[ProjectInfo::ProjectName] != L"Drawing A" || ProjectInfo::Levels().size() != 1 ||
                NetworkSession::NextId() != 17 || NetworkSession::Drafts().size() != 1)
                ++errors;
            simulatedDrawing = &secondDrawing;
            DuctUi::ReleaseDrawingSession(&firstDrawing);
            if (ProjectInfo::Saved()[ProjectInfo::ProjectName] != L"Drawing B" || NetworkSession::NextId() != 33)
                ++errors;
            DuctUi::ReleaseDrawingSession(&secondDrawing);
            DuctUi::SetDrawingKeyProvider(nullptr);
            simulatedDrawing = nullptr;
            fwprintf(log,
                     L"Drawing sessions: isolated project data, registered UI "
                     L"records and network counters. Errors: %d\n",
                     errors);
        }
        {
            int drawingA = 0, drawingB = 0;
            DuctUi::SetDrawingKeyProvider(DrawingKeyFixture);
            simulatedDrawing = &drawingA;
            NetworkDraft first;
            first.id = 1;
            first.name = L"Drawing A network";
            first.status = L"Registered";
            NetworkSession::Drafts().push_back(first);
            const auto firstIdentity = DuctUi::Session().identity;
            QaFrame frame;
            if (!frame.Create(nullptr, L"Drawing close regression", WS_OVERLAPPEDWINDOW, CRect(0, 0, 700, 900)))
                return FALSE;
            RegisteredNetworksPage page;
            if (!page.CreatePage(&frame, 106))
                return FALSE;
            page.MoveWindow(0, 0, 540, 700);
            page.ShowWindow(SW_SHOW);
            Pump();

            // Reproduce the crash: leave controls alive, clear their backing records,
            // then resize and scroll before the deferred drawing-change event runs.
            NetworkSession::Drafts().clear();
            for (int i = 0; i < 12; ++i) {
                page.ShowWindow(i % 2 ? SW_SHOW : SW_HIDE);
                page.MoveWindow(0, 0, i % 2 ? 540 : 460, i % 2 ? 700 : 400);
                page.SendMessage(WM_VSCROLL, SB_BOTTOM);
                page.SendMessage(WM_VSCROLL, SB_TOP);
            }
            NetworkSession::Notify();
            Pump();
            CString count;
            page.GetDlgItemText(NC_COUNT, count);
            if (count != L"0 of 0 networks" || page.GetDlgItem(6000))
                ++errors;

            NetworkActions::SetVisibilityHandler(CaptureVisibility);
            // A and B deliberately share NET-001. Old buttons must never target B.
            NetworkActions::SetDeletionHandler(CaptureDeletion);
            for (UINT button : {6000, 8000, 9000, 10000}) {
                simulatedDrawing = &drawingA;
                NetworkSession::Drafts() = {first};
                page.Rebuild();
                simulatedDrawing = &drawingB;
                NetworkDraft second = first;
                second.name = L"Drawing B network";
                NetworkSession::Drafts() = {second};
                visibilityRequest.reset();
                deletionRequest.reset();
                page.SendMessage(WM_COMMAND, MAKEWPARAM(button, BN_CLICKED), 0);
                Pump();
                if (visibilityRequest || deletionRequest || !NetworkSession::Drafts()[0].visualizationVisible)
                    ++errors;
                CString title;
                page.GetDlgItemText(6000, title);
                if (title.Find(L"Drawing B network") < 0)
                    ++errors;
            }
            // Removal in the same drawing must also reject a queued card action.
            for (UINT button : {6000, 8000, 9000, 10000}) {
                simulatedDrawing = &drawingA;
                NetworkSession::Drafts() = {first};
                page.Rebuild();
                NetworkSession::Drafts().clear();
                visibilityRequest.reset();
                deletionRequest.reset();
                page.SendMessage(WM_COMMAND, MAKEWPARAM(button, BN_CLICKED), 0);
                Pump();
                if (visibilityRequest || deletionRequest || page.GetDlgItem(6000))
                    ++errors;
            }
            // A reused drawing key still gets a distinct session identity.
            NetworkSession::Drafts() = {first};
            page.Rebuild();
            DuctUi::ReleaseDrawingSession(&drawingA);
            if (DuctUi::Session().identity == firstIdentity)
                ++errors;
            NetworkSession::Drafts() = {first};
            visibilityRequest.reset();
            page.SendMessage(WM_COMMAND, MAKEWPARAM(9000, BN_CLICKED), 0);
            Pump();
            if (visibilityRequest)
                ++errors;

            // Closing the last drawing: the close callback queues a refresh before
            // releasing data; layout may run before AutoCAD processes that refresh.
            page.Rebuild();
            NetworkSession::PostDrawingChanged();
            DuctUi::ReleaseDrawingSession(&drawingA);
            page.MoveWindow(0, 0, 520, 680);
            DuctUi::ReleaseDrawingSession(nullptr);
            simulatedDrawing = nullptr;
            Pump();
            page.GetDlgItemText(NC_COUNT, count);
            if (count != L"0 of 0 networks" || page.GetDlgItem(6000))
                ++errors;

            // Shutdown cancels queued refreshes while the controls still exist.
            NetworkSession::Drafts() = {first};
            NetworkSession::PostDrawingChanged();
            NetworkSession::StopNotifications();
            PropertiesSession::StopNotifications();
            Pump();
            page.GetDlgItemText(NC_COUNT, count);
            if (count != L"0 of 0 networks" || page.GetDlgItem(6000))
                ++errors;
            page.DestroyWindow();
            frame.DestroyWindow();
            NetworkActions::SetVisibilityHandler(nullptr);
            NetworkActions::SetDeletionHandler(nullptr);
            DuctUi::ReleaseDrawingSession(&drawingB);
            DuctUi::ReleaseDrawingSession(nullptr);
            DuctUi::SetDrawingKeyProvider(nullptr);
            simulatedDrawing = nullptr;
            fwprintf(log,
                     L"Drawing close: cached card layout, 12 visible/hidden resize "
                     L"cycles, cross-drawing ID collisions, stale expand/modify/eye "
                     L"actions, reused drawing keys, deferred last-drawing refresh "
                     L"and shutdown cancellation. Errors: %d\n",
                     errors);
        }
        Fonts::Unload();
        fclose(log);
        UiStyle::StopGraphics();
        exitCode_ = errors ? 1 : 0;
        return FALSE;
    }
} app;

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR command, int show) {
    if (!AfxWinInit(instance, previous, command, show))
        return 2;
    app.InitInstance();
    return app.ExitInstance();
}
