#include "components/HelpModel.h"

namespace solstice::ui
{
namespace
{
juce::String fromView(std::string_view text)
{
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

void addLine(juce::String& text, const juce::String& line)
{
    if (line.isEmpty())
        return;
    if (text.isNotEmpty())
        text << "\n";
    text << line;
}

juce::String rangeText(const HelpEndpoints& endpoints)
{
    if (endpoints.minimum.isEmpty() || endpoints.maximum.isEmpty())
        return {};
    return "Range: " + endpoints.minimum + " to " + endpoints.maximum;
}

juce::String effectLine(const juce::String& end, const juce::String& effect)
{
    return effect.isEmpty() ? juce::String() : end + ": " + effect;
}

juce::String noticeLine(const HelpNotice& notice)
{
    auto line = noticeName(notice.kind) + ". " + notice.reason;
    if (notice.nextAction.isNotEmpty())
        line << " " << notice.nextAction;
    return line.trim();
}
} // namespace

juce::String tooltipText(const HelpModel& model)
{
    juce::String text = model.value.has_value() ? model.title + ": " + *model.value : model.title;
    for (const auto& notice : model.notices)
        addLine(text, noticeLine(notice));
    addLine(text, model.summary);

    if (const auto* endpoints = std::get_if<HelpEndpoints>(&model.domain))
    {
        addLine(text, rangeText(*endpoints));
        addLine(text, effectLine("Low", endpoints->lowEffect));
        addLine(text, effectLine("High", endpoints->highEffect));
    }
    else if (const auto* choices = std::get_if<HelpChoices>(&model.domain))
    {
        // A long list does not fit the bubble. HelpView shows the full list.
        if (choices->labels.size() > tooltipChoiceLimit)
            addLine(text, juce::String(choices->labels.size()) + " choices");
        else if (!choices->labels.isEmpty())
            addLine(text, "Choices: " + choices->labels.joinIntoString(", "));
    }

    return text;
}

juce::String helpText(const HelpModel& model)
{
    juce::String text = model.value.has_value() ? model.title + ": " + *model.value : model.title;
    for (const auto& notice : model.notices)
        addLine(text, noticeLine(notice));
    addLine(text, model.summary);
    addLine(text, model.detail);
    addLine(text, domainText(model));
    return text;
}

juce::String descriptionText(const HelpModel& model)
{
    juce::String text;
    for (const auto& notice : model.notices)
        addLine(text, noticeLine(notice));
    addLine(text, model.summary);
    addLine(text, model.detail);
    addLine(text, domainText(model));
    return text;
}

juce::String domainText(const HelpModel& model)
{
    juce::String text;
    if (const auto* endpoints = std::get_if<HelpEndpoints>(&model.domain))
    {
        addLine(text, rangeText(*endpoints));
        addLine(text, effectLine("Low", endpoints->lowEffect));
        addLine(text, effectLine("High", endpoints->highEffect));
    }
    else if (const auto* choices = std::get_if<HelpChoices>(&model.domain); choices != nullptr && !choices->labels.isEmpty())
    {
        addLine(text, "Choices: " + choices->labels.joinIntoString(", "));
    }
    return text;
}

juce::String noticeName(HelpNoticeKind kind)
{
    switch (kind)
    {
        case HelpNoticeKind::FactoryReadOnly: return "Factory preset";
        case HelpNoticeKind::PlayOnly: return "Play-only";
        case HelpNoticeKind::Unsupported: return "Not editable";
        case HelpNoticeKind::DisabledDependency: return "Unavailable";
        case HelpNoticeKind::LivePerformance: return "Live control";
        case HelpNoticeKind::InvalidInput: return "Invalid entry";
    }
    return {};
}

HelpModel helpModel(const HelpSpec& topic)
{
    HelpModel model;
    model.id = fromView(topic.id);
    model.title = fromView(topic.title);
    model.summary = fromView(topic.summary);
    model.detail = fromView(topic.detail);
    if (!topic.lowEffect.empty() || !topic.highEffect.empty())
        model.domain = HelpEndpoints { {}, {}, fromView(topic.lowEffect), fromView(topic.highEffect) };
    return model;
}

std::optional<HelpModel> catalogHelp(std::string_view id, std::optional<juce::String> value, std::vector<HelpNotice> notices)
{
    const auto* topic = findSourceHelp(id);
    if (topic == nullptr)
        return std::nullopt;
    auto model = helpModel(*topic);
    model.value = std::move(value);
    model.notices = std::move(notices);
    return model;
}

void attachHelp(juce::Component& control, const std::optional<HelpModel>& model)
{
    if (auto* target = dynamic_cast<SettableHelpTarget*>(&control))
        target->setHelpModel(model);

    juce::String text;
    if (model.has_value())
    {
        // A button or a row has no value property, so the description starts with the value.
        addLine(text, model->value.value_or(juce::String()));
        addLine(text, descriptionText(*model));
    }
    control.setDescription(text);
}
} // namespace solstice::ui
