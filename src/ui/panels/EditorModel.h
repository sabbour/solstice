#pragma once

#include "components/CurveGraph.h"
#include "panels/SourceParts.h"

#include <functional>
#include <variant>

namespace solstice::ui
{
/**
 * View model of a composite with schema controls. The owner makes a copy for
 * each update. Plain data. Any thread can make or copy it. Allocation can
 * throw an exception.
 */
struct PanelModel
{
    ControlValues values; // a missing ID shows the fixture value
    bool enabled { true };
};

/**
 * One user action from a modulation composite. A ControlEvent comes from a
 * value control and has its schema ID. A NodeEvent comes from a graph node
 * that has no schema field, for example a 5D curve point. An AdvancedEvent
 * opens or closes the advanced area. A SelectEvent gives the section of the
 * instance that the user selects. The composite sends the action on the JUCE
 * message thread. The action is a copy. The receiver can keep it.
 */
using EditorAction = std::variant<ControlEvent, NodeEvent, AdvancedEvent, SelectEvent>;

/** Receives each action from a composite. The callback must not delete the composite. */
using EditorActionCallback = std::function<void(const EditorAction&)>;
} // namespace solstice::ui
