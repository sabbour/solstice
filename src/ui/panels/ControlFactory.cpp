#include "panels/ControlFactory.h"

#include "components/Knob.h"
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

    if (editable && field.dependenciesHold)
    {
        model.valueText = text(formatDisplayValue(spec, field.raw));
        model.exactText = model.valueText;
        // The catalog is static, so the pointer stays valid for the life of the model.
        model.format = [specPointer = &spec](double value) { return text(formatDisplayValue(*specPointer, value)); };
        return model;
    }

    // A read-only field and a field with an inactive dependency show the stored token. No display formula applies.
    auto raw = field.token;
    if (raw.isEmpty())
        raw = field.raw == spec.fixtureValue ? text(spec.fixtureText) : text(formatRawToken(spec, field.raw));
    if (raw.isEmpty())
        raw = formatValue(field.raw, rawValueDecimals);

    // A choice label needs no display formula, so a read-only choice field shows its label.
    // A stored token that is not a number, for example "abc", matches no choice.
    if (const auto* choice = isNumber(raw) ? findChoice(spec, field.raw) : nullptr)
    {
        model.valueText = text(choice->label);
        model.exactText = model.valueText;
        return model;
    }

    model.exactText = raw;
    // A float32 token can have 16 decimals. The full text makes a wide column, so the control shows a rounded value.
    const auto point = raw.indexOfChar('.');
    const auto decimals = point < 0 ? 0 : raw.length() - point - 1;
    model.valueText = decimals > rawValueDecimals ? formatValue(field.raw, rawValueDecimals) : raw;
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
