#include "panels/SourceParts.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>

namespace solstice::ui
{
namespace
{
// The divider sits in the middle of the gap between two items on one line.
constexpr int itemGap { tokens::space::xl };

int captionHeight(const FlowItem& item)
{
    return item.caption.isEmpty() ? 0 : tokens::type::sectionTitle.lineHeight + tokens::space::xs;
}

// Returns the index of the first matching rule, or -1.
int ruleFor(const ControlSpec& spec, const std::vector<LabelGroupRule>& rules)
{
    const auto label = specText(spec.label);
    for (std::size_t index = 0; index < rules.size(); ++index)
        if (label.startsWith(rules[index].prefix))
            return static_cast<int>(index);

    return -1;
}
} // namespace

SplitSpecs splitSpecs(const std::vector<const ControlSpec*>& specs,
                      const std::vector<LabelGroupRule>& rules,
                      const juce::String& defaultCaption)
{
    SplitSpecs split;
    // Slot 0 is the default group. Slot N + 1 belongs to rule N.
    std::vector<SpecGroup> groups(rules.size() + 1);
    groups[0].caption = defaultCaption;
    for (std::size_t index = 0; index < rules.size(); ++index)
        groups[index + 1].caption = rules[index].caption;

    for (const auto* spec : specs)
    {
        const auto rule = ruleFor(*spec, rules);

        if (spec->placement == ControlPlacement::Advanced)
            split.advanced.push_back(spec);
        // Discrete default controls, such as the type and its switches, go into the header row.
        else if (rule < 0 && spec->kind != ControlKind::Knob)
            split.header.push_back(spec);
        else
            groups[static_cast<std::size_t>(rule + 1)].specs.push_back(spec);
    }

    for (auto& group : groups)
        if (!group.specs.empty())
            split.groups.push_back(std::move(group));

    return split;
}

ControlLabel ruleLabel(std::vector<LabelGroupRule> rules)
{
    return [rules = std::move(rules)](const ControlSpec& spec)
    {
        auto label = specText(spec.label);
        const auto rule = ruleFor(spec, rules);
        if (rule < 0 || !rules[static_cast<std::size_t>(rule)].strip)
            return label;

        // The group caption names the prefix, so the shown label drops it.
        const auto& match = rules[static_cast<std::size_t>(rule)];
        label = label.substring(match.prefix.length());
        if (match.suffix.isNotEmpty() && label.endsWith(match.suffix))
            label = label.dropLastCharacters(match.suffix.length());
        return label.trim();
    };
}

int layoutFlow(std::vector<FlowItem>& items, juce::Rectangle<int> area, bool apply)
{
    auto x = area.getX();
    auto y = area.getY();
    auto lineBottom = y;

    for (auto& item : items)
    {
        const auto width = juce::jmin(item.width(), area.getWidth());
        const auto height = item.height(width);
        if (height <= 0)
        {
            if (apply)
                item.bounds = {};
            continue;
        }

        // An item starts a new line when it does not fit after the items before it.
        if (x > area.getX() && x + width > area.getRight())
        {
            x = area.getX();
            y = lineBottom + tokens::space::md;
        }

        const auto top = y + captionHeight(item);

        if (apply)
        {
            item.divider = x > area.getX();
            item.captionBounds = { x, y, width, captionHeight(item) };
            item.bounds = { x, top, width, height };
            item.component->setBounds(item.bounds);
        }

        lineBottom = juce::jmax(lineBottom, top + height);
        x += width + itemGap;
    }

    return lineBottom - area.getY();
}

void paintFlow(juce::Graphics& graphics, const std::vector<FlowItem>& items, bool enabled)
{
    const auto ink = colour(enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);

    for (const auto& item : items)
    {
        if (item.bounds.isEmpty())
            continue;

        if (item.divider)
        {
            graphics.setColour(colour(tokens::colour::hairline));
            graphics.drawVerticalLine(item.bounds.getX() - itemGap / 2,
                                      static_cast<float>(item.captionBounds.getY()),
                                      static_cast<float>(item.bounds.getBottom()));
        }

        drawText(graphics, item.caption.toUpperCase(), item.captionBounds, tokens::type::sectionTitle, ink);
    }
}

int layoutComposite(SchemaControlGrid& header,
                    std::vector<FlowItem>& body,
                    AdvancedArea& advanced,
                    juce::Rectangle<int> content,
                    bool apply)
{
    auto y = content.getY();
    const auto headerHeight = header.heightForWidth(content.getWidth());

    if (headerHeight > 0)
    {
        if (apply)
            header.setBounds(content.getX(), y, content.getWidth(), headerHeight);
        y += headerHeight + tokens::space::md;
    }

    y += layoutFlow(body, content.withY(y), apply);

    // The advanced area grows when it opens. The owner lays out the composite again after an AdvancedEvent.
    const auto advancedHeight = advanced.heightForWidth(content.getWidth());
    if (advancedHeight > 0)
    {
        y += tokens::space::md;
        if (apply)
            advanced.setBounds(content.getX(), y, content.getWidth(), advancedHeight);
        y += advancedHeight;
    }

    return y - content.getY();
}

void drawPreviewWell(juce::Graphics& graphics,
                     juce::Rectangle<float> area,
                     const std::vector<GraphPoint>& points,
                     bool enabled)
{
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);

    // The trace keeps one small space from the frame, so a peak at 0 or 1 does not touch the outline.
    const auto plot = area.reduced(static_cast<float>(tokens::space::sm));
    const auto toLocal = [plot](GraphPoint point)
    {
        return juce::Point<float>(plot.getX() + static_cast<float>(point.x) * plot.getWidth(),
                                  plot.getBottom() - static_cast<float>(point.y) * plot.getHeight());
    };

    juce::Path path;
    if (points.size() < 2)
    {
        path.startNewSubPath(toLocal({ 0.0, 0.5 }));
        path.lineTo(toLocal({ 1.0, 0.5 }));
    }
    else
    {
        path.startNewSubPath(toLocal(points.front()));
        for (std::size_t index = 1; index < points.size(); ++index)
            path.lineTo(toLocal(points[index]));
    }

    // A preview is smaller than a graph, so its trace uses the thinner pointer width.
    graphics.setColour(colour(enabled ? tokens::colour::secondaryInk : tokens::colour::activeTrack));
    graphics.strokePath(path, juce::PathStrokeType(tokens::size::indicatorWidth * 0.75f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
}
} // namespace solstice::ui
