#include "registrations/EditorRegistration.h"

#include <type_traits>
#include <variant>

namespace solstice::editor
{
// The EFFECTS page sends slot clicks to the shared editor state. A type change and a slot move go to PresetWiring.
// A plan with a missing-destination warning shows the routes that lost their destination. Main.cpp keeps the
// setting callback and the model of the page.
void registerEffects(EditorParts& parts)
{
    parts.effects.setPanelCallback([&parts](const ui::EditorPanelAction& action)
    {
        if (parts.panelAction)
            parts.panelAction(action);
    });
    parts.effects.setStructureCallback([&parts](const ui::EffectStructureAction& action)
    {
        const auto generation = parts.wiring.documentGeneration();
        const auto result = std::visit(
            [&parts, generation](const auto& value)
            {
                using Action = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Action, ui::EffectTypeChange>)
                    return parts.wiring.effectType(value.slot + 1, static_cast<preset::EffectType>(value.type), generation);
                else
                    return parts.wiring.effectMove(value.from + 1, value.to + 1, generation);
            },
            action);
        finishEdit(parts, result);
    });
    parts.effects.setChainFileCallback([&parts](ui::EffectChainFileAction action) {
        if (parts.effectChainFile)
            parts.effectChainFile(action);
    });
    parts.effects.setEffectPresetFileCallback([&parts](const ui::EffectPresetFileAction& action) {
        if (parts.effectPresetFile)
            parts.effectPresetFile(action);
    });
    parts.modelUpdates.push_back([&parts] { parts.effects.setPanelState(parts.panel); });
    parts.effects.setPanelState(parts.panel);
}
} // namespace solstice::editor
