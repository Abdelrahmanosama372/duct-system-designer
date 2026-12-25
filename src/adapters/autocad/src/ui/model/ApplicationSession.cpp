#include "autocad/ui/model/ApplicationSession.h"
#include <map>

namespace {
DuctUi::DrawingKeyProvider keyProvider = nullptr;
std::shared_ptr<const dsd::pressureloss::PressureLossTablesManager> damperTables;
std::uint64_t nextIdentity = 0;
std::map<void *, std::unique_ptr<DuctUi::DrawingSession>> sessions;
} // namespace
void DuctUi::SetDrawingKeyProvider(DrawingKeyProvider provider) { keyProvider = provider; }
DuctUi::DrawingSession &DuctUi::Session() {
    void *key = keyProvider ? keyProvider() : nullptr;
    auto &session = sessions[key];
    if (!session) {
        session = std::make_unique<DrawingSession>();
        session->identity = ++nextIdentity;
    }
    return *session;
}
DuctUi::DrawingSession* DuctUi::FindDrawingSession(void* key) {
    const auto found=sessions.find(key);return found==sessions.end()?nullptr:found->second.get();
}

void DuctUi::SetDamperPressureLossTables(std::shared_ptr<const dsd::pressureloss::PressureLossTablesManager> tables) {
    damperTables = std::move(tables);
}

dsd::application::DsdApplication &DuctUi::Application() {
    auto &application = Session().application;
    application.set_damper_pressure_loss_tables(damperTables);
    return application;
}
void DuctUi::ReleaseDrawingSession(void *key) { sessions.erase(key); }
void DuctUi::ClearDrawingSessions() { sessions.clear(); }
