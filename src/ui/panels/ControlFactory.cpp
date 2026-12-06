#include "panels/ControlFactory.h"

#include "components/Knob.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "schema/ControlValue.h"

namespace solstice::ui
{
namespace
{
juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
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
} // namespace

ControlModel makeControlModel(const ControlSpec& spec, double value)
{
    ControlModel model;
    model.id = text(spec.schemaId);
    model.label = text(spec.label);
    model.value = value;
    model.minimum = spec.minimum;
    model.maximum = spec.maximum;
    model.defaultValue = spec.fixtureValue;

    if (spec.rangeKnown)
    {
        model.valueText = text(formatDisplayValue(spec, value));
        model.exactText = model.valueText;
    }
    // A Knob without a known range shows the raw fixture bytes. A Stepper shows the integer and a Toggle shows On or Off.
    // A changed value has no raw text, so the primitive formats it.
    if (!spec.rangeKnown && spec.kind == ControlKind::Knob && value == spec.fixtureValue)
    {
        const auto raw = text(spec.fixtureText);
        model.exactText = raw;
        // A float32 fixture can have 16 decimals. The full text makes a wide column, so the control shows a rounded value.
        const auto point = raw.indexOfChar('.');
        const auto decimals = point < 0 ? 0 : raw.length() - point - 1;
        model.valueText = decimals > rawValueDecimals ? formatValue(spec.fixtureValue, rawValueDecimals) : raw;
    }

    return model;
}

std::unique_ptr<juce::Component> makeControl(const ControlSpec& spec, ControlModel model, ControlEventCallback callback)
{
    model.id = text(spec.schemaId);

    switch (spec.kind)
    {
        case ControlKind::Toggle:
            return make<Toggle>(std::move(model), std::move(callback));
        case ControlKind::Stepper:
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
    return false;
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
