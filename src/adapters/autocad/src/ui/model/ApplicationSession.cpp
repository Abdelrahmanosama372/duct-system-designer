#include "autocad/ui/model/ApplicationSession.h"
#include <map>

namespace {
DuctUi::DrawingKeyProvider keyProvider = nullptr;
std::uint64_t nextIdentity = 0;
std::map<void *, std::unique_ptr<DuctUi::DrawingSession>> sessions;
} // namespace

void DuctUi::SetDrawingKeyProvider(DrawingKeyProvider provider) {
    keyProvider = provider;
}

DuctUi::DrawingSession &DuctUi::Session() {
    void *key = keyProvider ? keyProvider() : nullptr;
    auto &session = sessions[key];
    if (!session) {
        session = std::make_unique<DrawingSession>();
        session->identity = ++nextIdentity;
    }
    return *session;
}

DuctUi::DrawingSession *DuctUi::FindDrawingSession(void *key) {
    const auto found = sessions.find(key);
    return found == sessions.end() ? nullptr : found->second.get();
}

dsd::application::DsdApplication &DuctUi::Application() {
    return Session().application;
}

void DuctUi::ReleaseDrawingSession(void *key) {
    sessions.erase(key);
}

void DuctUi::ClearDrawingSessions() {
    sessions.clear();
}
