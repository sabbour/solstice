#include "panels/ControlFactory.h"

#include "components/ComboBox.h"
#include "components/Knob.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "schema/ControlValue.h"

#include <cstdlib>

namespace solstice::ui
{
namespace
{
juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

bool isNumber(const juce::String& token)
{
    const auto bytes = token.toStdString();
    char* end = nullptr;
    std::strtod(bytes.c_str(), &end);
    return !bytes.empty() && end == bytes.c_str() + bytes.size();
}

// Calls the function with the primitive type of the component. Returns the fallback for another component.
template <typename Result, typename Function>
Result withPrimitive(const juce::Component& control, Result fallback, Function&& function)
{
    if (auto* knob = dynamic_cast<const Knob*>(&control))
        return function(*knob);
    if (auto* toggle = dynamic_cast<const Toggle*>(&control))
        return function(*toggle);
    if (auto* stepper = dynamic_cast<const Stepper*>(&control))
        return function(*stepper);
    if (auto* selector = dynamic_cast<const ComboBox*>(&control))
        return function(*selector);
    if (auto* segments = dynamic_cast<const SegmentedSelector*>(&control))
        return function(*segments);
    return fallback;
}

template <typename Primitive>
std::unique_ptr<juce::Component> make(ControlModel model, ControlEventCallback callback)
{
    auto primitive = std::make_unique<Primitive>();
    primitive->setModel(std::move(model));
    primitive->setEventCallback(std::move(callback));
    return primitive;
}

// The stored token of a field: the document token, the fixture text, or the formatted raw value.
juce::String storedText(const ControlSpec& spec, const FieldValue& field)
{
    auto raw = field.token;
    if (raw.isEmpty())
        raw = field.raw == spec.fixtureValue ? text(spec.fixtureText) : text(formatRawToken(spec, field.raw));
    if (raw.isEmpty())
        raw = formatValue(field.raw, rawValueDecimals);
    return raw;
}

// Returns true for an ID of the form "<prefix><number><suffix>", for example "Source 3 Type".
bool numberedId(const juce::String& id, const juce::String& prefix, const juce::String& suffix)
{
    if (!id.startsWith(prefix) || !id.endsWith(suffix) || id.length() <= prefix.length() + suffix.length())
        return false;
    return id.substring(prefix.length(), id.length() - suffix.length()).containsOnly("0123456789");
}

std::unique_ptr<juce::Component> makeSelector(const ControlSpec& spec, ControlModel model, ControlEventCallback callback)
{
    std::vector<SelectorChoice> choices;
    for (const auto& choice : spec.choices)
    {
        const auto raw = text(choice.raw);
        if (isNumber(raw))
            choices.push_back({ text(choice.label), raw.getDoubleValue() });
    }

    auto selector = std::make_unique<ComboBox>();
    selector->setChoices(std::move(choices));
    selector->setMenuStyle(selectorMenuStyle(spec));
    // EDITOR_UI.md: the closed source type uses upper case. The menu keeps the field labels.
    selector->setUppercaseText(numberedId(text(spec.schemaId), "Source ", " Type"));
    selector->setModel(std::move(model));
    selector->setEventCallback(std::move(callback));
    return selector;
}
} // namespace

bool fieldEditable(const ControlSpec& spec, const FieldValue& field) noexcept
{
    return spec.editability == Editability::Editable && field.present && field.dependenciesHold;
}

ControlModel makeControlModel(const ControlSpec& spec, const FieldValue& field)
{
    ControlModel model;
    model.id = text(spec.schemaId);
    model.label = text(spec.label);
    model.value = field.raw;
    model.minimum = spec.minimum;
    model.maximum = spec.maximum;
    model.defaultValue = spec.fixtureValue;
    model.step = spec.step > 0.0 ? spec.step : 0.0;

    const auto editable = spec.editability == Editability::Editable;
    model.readOnly = !editable;
    model.enabled = field.present && field.dependenciesHold && spec.editability != Editability::OutOfScope;
    model.invalid = field.error.isNotEmpty();
    model.errorText = field.error;
    model.note = text(spec.studioPlayerNote);

    // A known stored choice shows its label in each state. The label does not make the field editable.
    // A stored token that is not a number, for example "abc", or a value with no choice shows the stored token.
    if (!spec.choices.empty())
    {
        const auto raw = storedText(spec, field);
        const auto* choice = isNumber(raw) ? findChoice(spec, field.raw) : nullptr;
        model.valueText = choice != nullptr ? text(choice->label) : raw;
        model.exactText = model.valueText;
        return model;
    }

    if (editable && field.dependenciesHold)
    {
        model.valueText = text(formatDisplayValue(spec, field.raw));
        model.exactText = model.valueText;
        // The catalog is static, so the pointer stays valid for the life of the model.
        model.format = [specPointer = &spec](double value) { return text(formatDisplayValue(*specPointer, value)); };
        return model;
    }

    // A read-only field and a field with an inactive dependency show the stored token. No display formula applies.
    const auto raw = storedText(spec, field);
    model.exactText = raw;
    // A float32 token can have 16 decimals. The full text makes a wide column, so the control shows a rounded value.
    const auto point = raw.indexOfChar('.');
    const auto decimals = point < 0 ? 0 : raw.length() - point - 1;
    model.valueText = decimals > rawValueDecimals ? formatValue(field.raw, rawValueDecimals) : raw;
    return model;
}

SelectorMenuStyle selectorMenuStyle(const ControlSpec& spec)
{
    const auto id = text(spec.schemaId);
    if (id.endsWith(" Filter Type") || numberedId(id, "Filter ", " Type"))
        return SelectorMenuStyle::FilterGrid;
    if (numberedId(id, "LFO ", " Wave Shape"))
        return SelectorMenuStyle::Waveforms;
    return SelectorMenuStyle::List;
}

std::unique_ptr<juce::Component> makeControl(const ControlSpec& spec, ControlModel model, ControlEventCallback callback)
{
    model.id = text(spec.schemaId);

    switch (spec.kind)
    {
        case ControlKind::Toggle:
            return make<Toggle>(std::move(model), std::move(callback));
        case ControlKind::Stepper:
            // A field with choices gets a selector. An integer without choices, such as the octave, keeps its stepper.
            if (!spec.choices.empty())
                return makeSelector(spec, std::move(model), std::move(callback));
            return make<Stepper>(std::move(model), std::move(callback));
        case ControlKind::Knob:
            break;
    }

    return make<Knob>(std::move(model), std::move(callback));
}

bool setControlModel(juce::Component& control, ControlModel model)
{
    const auto update = [&model](auto& primitive)
    {
        model.id = primitive.model().id;
        primitive.setModel(std::move(model));
        return true;
    };

    if (auto* knob = dynamic_cast<Knob*>(&control))
        return update(*knob);
    if (auto* toggle = dynamic_cast<Toggle*>(&control))
        return update(*toggle);
    if (auto* stepper = dynamic_cast<Stepper*>(&control))
        return update(*stepper);
    if (auto* selector = dynamic_cast<ComboBox*>(&control))
        return update(*selector);
    if (auto* segments = dynamic_cast<SegmentedSelector*>(&control))
        return update(*segments);
    return false;
}

bool setControlContextCallback(juce::Component& control, ControlContextCallback callback)
{
    auto* knob = dynamic_cast<Knob*>(&control);
    if (knob == nullptr)
        return false;

    knob->setContextCallback(std::move(callback));
    return true;
}

const ControlModel* controlModel(const juce::Component& control)
{
    return withPrimitive(control, static_cast<const ControlModel*>(nullptr),
                         [](const auto& primitive) { return &primitive.model(); });
}

int controlPreferredHeight(const juce::Component& control)
{
    return withPrimitive(control, 0, [](const auto& primitive) { return primitive.preferredHeight(); });
}
} // namespace solstice::ui
