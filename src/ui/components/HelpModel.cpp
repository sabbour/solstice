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
} // namespace

juce::String tooltipText(const HelpModel& model)
{
    juce::String text = model.value.has_value() ? model.title + ": " + *model.value : model.title;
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
    {
        auto line = noticeName(notice.kind) + ". " + notice.reason;
        if (notice.nextAction.isNotEmpty())
            line << " " << notice.nextAction;
        addLine(text, line);
    }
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
} // namespace solstice::ui
