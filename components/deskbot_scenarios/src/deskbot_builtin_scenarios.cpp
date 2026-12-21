#include "deskbot_scenario_engine.h"
#include "deskbot_rig_registry.h"
namespace deskbot {
bool LoadBuiltinScenario(ScenarioId id, ScenarioDef& out) {
    const char* name=LibraryBuiltinName(id);
    if (!name || !LoadLibraryScenario(name,out)) return false;
    out.id=id;return true;
}
const ScenarioDef& GetBuiltinScenario(ScenarioId id) {
    static ScenarioDef cached{};
    if (!LoadBuiltinScenario(id,cached)) cached=ScenarioDef{};
    return cached;
}
} // namespace deskbot
