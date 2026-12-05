#include "panels/GeneratedControls.h"

#include "components/Knob.h"
#include "components/Stepper.h"
#include "components/Toggle.h"
#include "panels/ControlFactory.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace solstice::ui
{
namespace
{
// Space between cells in a group, and between two groups on one line. The divider sits in the middle of the group gap.
constexpr int cellGap { tokens::space::md };
constexpr int groupGap { tokens::space::xl };

juce::String text(std::string_view value)
{
    return juce::String::fromUTF8(value.data(), static_cast<int>(value.size()));
}

int captionLineHeight(const FlowGroup& group)
{
    return group.caption.isEmpty() ? 0 : tokens::type::sectionTitle.lineHeight + tokens::space::xs;
}

int labelWidth(const juce::Component& control, const tokens::TypeRole& role)
{
    const auto* model = controlModel(control);
    return model == nullptr ? 0 : static_cast<int>(std::ceil(textWidth(model->label, role)));
}

// A cell is as wide as its label, so a long generated label does not lose its end.
int cellWidth(const juce::Component& control)
{
    const auto* model = controlModel(control);
    const auto compact = model != nullptr && model->compact;

    if (dynamic_cast<const Knob*>(&control) != nullptr)
    {
        const auto dial = compact ? tokens::size::compactKnobDiameter : tokens::size::knobDiameter;
        const auto& role = compact ? tokens::type::caption : tokens::type::controlLabel;
        return juce::jmax(dial + tokens::space::lg, labelWidth(control, role));
    }

    if (dynamic_cast<const Toggle*>(&control) != nullptr)
        return tokens::size::switchWidth + tokens::space::sm + labelWidth(control, tokens::type::controlLabel);

    if (dynamic_cast<const Stepper*>(&control) != nullptr)
    {
        // Three row heights hold the two buttons and a well for a value with two digits.
        const auto row = compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
        return juce::jmax(row * 3 + tokens::space::lg, labelWidth(control, tokens::type::controlLabel));
    }

    return control.getWidth();
}

int cellHeight(const juce::Component& control)
{
    const auto height = controlPreferredHeight(control);
    return height > 0 ? height : control.getHeight();
}

// A Toggle has no label line above its switch. With a Stepper in the group, the offset puts the switch on the line of
// the Stepper buttons. With only knobs, the offset centres the switch on the knob dials.
int cellOffset(const juce::Component& control, const FlowGroup& group)
{
    if (dynamic_cast<const Toggle*>(&control) == nullptr)
        return 0;

    auto stepper = false;
    auto knob = false;
    for (const auto* item : group.controls)
    {
        stepper = stepper || dynamic_cast<const Stepper*>(item) != nullptr;
        knob = knob || dynamic_cast<const Knob*>(item) != nullptr;
    }

    if (stepper)
        return tokens::type::controlLabel.lineHeight + tokens::space::xs;

    if (knob)
    {
        const auto* model = controlModel(control);
        const auto compact = model != nullptr && model->compact;
        const auto dial = compact ? tokens::size::compactKnobDiameter : tokens::size::knobDiameter;
        const auto row = compact ? tokens::size::compactControlHeight : tokens::size::controlHeight;
        return juce::jmax(0, (dial - row) / 2);
    }

    return 0;
}

bool hasNote(const FlowGroup& group, std::size_t index)
{
    return index < group.notes.size() && group.notes[index].isNotEmpty();
}

int noteWidth(const FlowGroup& group, std::size_t index)
{
    return hasNote(group, index) ? static_cast<int>(std::ceil(textWidth(group.notes[index], tokens::type::caption))) : 0;
}
} // namespace

int layoutFlow(std::vector<FlowGroup>& groups, juce::Rectangle<int> area, bool apply)
{
    auto x = area.getX();
    auto y = area.getY();
    auto lineBottom = y;

    for (auto& group : groups)
    {
        const auto count = group.controls.size();
        if (count == 0)
            continue;

        std::vector<int> widths;
        auto groupWidth = 0;
        for (std::size_t index = 0; index < count; ++index)
        {
            widths.push_back(juce::jmax(cellWidth(*group.controls[index]), noteWidth(group, index)));
            groupWidth += widths.back() + (index > 0 ? cellGap : 0);
        }

        // A group starts a new line when it does not fit after the groups before it.
        if (x > area.getX() && x + groupWidth > area.getRight())
        {
            x = area.getX();
            y = lineBottom + tokens::space::md;
        }

        const auto noteHeight = tokens::type::caption.lineHeight;
        auto top = y + captionLineHeight(group);
        auto cx = x;
        auto rowHeight = 0;
        auto right = x;
        auto wrapped = false;

        if (apply)
        {
            group.divider = x > area.getX();
            group.captionBounds = { x, y, juce::jmin(groupWidth, area.getRight() - x), captionLineHeight(group) };
            group.noteBounds.assign(count, {});
        }

        for (std::size_t index = 0; index < count; ++index)
        {
            auto& control = *group.controls[index];
            const auto width = widths[index];
            const auto offset = cellOffset(control, group);
            const auto height = cellHeight(control);

            // Only a group that starts a line can be wider than the area. It wraps its own cells.
            if (cx > x && cx + width > area.getRight())
            {
                top += rowHeight + tokens::space::md;
                cx = x;
                rowHeight = 0;
                wrapped = true;
            }

            if (apply)
            {
                control.setBounds(cx, top + offset, width, height);
                if (hasNote(group, index))
                    group.noteBounds[index] = { cx, top + offset + height, width, noteHeight };
            }

            rowHeight = juce::jmax(rowHeight, offset + height + (hasNote(group, index) ? noteHeight : 0));
            right = juce::jmax(right, cx + width);
            cx += width + cellGap;
        }

        if (apply)
            group.bounds = { x, y, right - x, top + rowHeight - y };

        lineBottom = juce::jmax(lineBottom, top + rowHeight);
        // A wrapped group fills its lines, so the next group starts a new line.
        x = wrapped ? area.getRight() : right + groupGap;
    }

    return lineBottom - area.getY();
}

void paintFlow(juce::Graphics& graphics, const std::vector<FlowGroup>& groups, bool enabled)
{
    const auto ink = colour(enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);

    for (const auto& group : groups)
    {
        if (group.controls.empty())
            continue;

        if (group.divider)
        {
            graphics.setColour(colour(tokens::colour::hairline));
            graphics.drawVerticalLine(group.bounds.getX() - groupGap / 2,
                                      static_cast<float>(group.bounds.getY()),
                                      static_cast<float>(group.bounds.getBottom()));
        }

        drawText(graphics, group.caption.toUpperCase(), group.captionBounds, tokens::type::sectionTitle, ink);

        for (std::size_t index = 0; index < group.noteBounds.size(); ++index)
            if (hasNote(group, index))
                drawText(graphics, group.notes[index], group.noteBounds[index], tokens::type::caption,
                         juce::Justification::centred);
    }
}

void paintTileState(juce::Graphics& graphics, const SectionTile& tile, bool selected, bool modified)
{
    if (selected)
    {
        graphics.setColour(colour(tokens::colour::secondaryInk));
        graphics.drawRoundedRectangle(tile.getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f),
                                      tokens::size::tileRadius, tokens::size::hairline);
    }

    if (!modified)
        return;

    // The marker uses the title row of SectionTile, so it does not take a content line.
    const juce::String label { "Modified" };
    auto row = tile.getLocalBounds()
                   .reduced(tokens::space::tilePaddingX, 0)
                   .withTrimmedTop(tokens::space::tilePaddingY)
                   .withHeight(tokens::type::sectionTitle.lineHeight);
    const auto width = static_cast<int>(std::ceil(textWidth(label, tokens::type::caption)));
    drawText(graphics, label, row.removeFromRight(width), tokens::type::caption);
    row.removeFromRight(tokens::space::xs);
    const auto dot = static_cast<int>(tokens::size::statusDot);
    drawStatusDot(graphics, row.removeFromRight(dot).toFloat().getCentre(), StatusTone::Warning);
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

GeneratedControls::GeneratedControls(juce::Component& parent,
                                     const std::vector<juce::String>& sections,
                                     std::vector<ControlGroupRule> rules,
                                     juce::String defaultCaption,
                                     ControlEventCallback callback,
                                     std::function<void(bool open)> advanced)
    : rules_(std::move(rules)), defaultCaption_(std::move(defaultCaption)), advanced_(std::move(advanced))
{
    for (const auto& section : sections)
    {
        for (const auto* spec : controlsInSection(section.toStdString()))
        {
            if (spec->placement == ControlPlacement::Hidden)
                continue;

            auto label = text(spec->label);
            auto group = 0;

            // The first rule that matches the label sets the group. Group 0 is the default group.
            for (std::size_t index = 0; index < rules_.size(); ++index)
            {
                const auto& rule = rules_[index];
                if (!label.startsWith(rule.prefix))
                    continue;

                group = static_cast<int>(index) + 1;
                if (rule.strip)
                {
                    label = label.substring(rule.prefix.length());
                    if (rule.suffix.isNotEmpty() && label.endsWith(rule.suffix))
                        label = label.dropLastCharacters(rule.suffix.length());
                    label = label.trim();
                }
                break;
            }

            // Discrete default controls, such as a type and its switches, go into the header row.
            const auto header = group == 0 && spec->kind != ControlKind::Knob
                             && spec->placement == ControlPlacement::Primary;
            auto control = makeControl(*spec, makeControlModel(*spec, spec->fixtureValue), callback);
            parent.addAndMakeVisible(*control);
            advancedCount_ += spec->placement == ControlPlacement::Advanced ? 1 : 0;
            entries_.push_back({ spec, std::move(control), label, group, header });
        }
    }

    if (advancedCount_ > 0)
    {
        advancedButton_ = std::make_unique<ActionButton>("Show advanced", ActionButton::Variant::Secondary);
        advancedButton_->setCompact(true);
        advancedButton_->setComponentID("advanced");
        advancedButton_->onClick = [this]
        {
            if (advanced_)
                advanced_(!advancedOpen_);
        };
        parent.addAndMakeVisible(*advancedButton_);
    }

    setState({}, true, false, false);
}

void GeneratedControls::setState(const ControlValues& values, bool enabled, bool compact, bool advancedOpen)
{
    advancedOpen_ = advancedOpen && advancedCount_ > 0;

    for (auto& entry : entries_)
    {
        auto model = makeControlModel(*entry.spec, valueOf(*entry.spec, values));
        model.label = entry.label;
        model.enabled = enabled;
        model.compact = compact;
        setControlModel(*entry.control, std::move(model));
        // Advanced controls stay children when the area is closed, so a later open keeps their focus order.
        entry.control->setVisible(entry.spec->placement == ControlPlacement::Primary || advancedOpen_);
    }

    if (advancedButton_ != nullptr)
    {
        const auto label = advancedOpen_ ? juce::String("Hide advanced")
                                         : "Show advanced (" + juce::String(advancedCount_) + ")";
        advancedButton_->setButtonText(label);
        advancedButton_->setTitle(label);
        advancedButton_->setEnabled(enabled);
    }
}

juce::Component* GeneratedControls::find(const juce::String& schemaId) const
{
    for (const auto& entry : entries_)
        if (entry.control->getComponentID() == schemaId)
            return entry.control.get();

    return nullptr;
}

double GeneratedControls::valueOf(const ControlSpec& spec, const ControlValues& values)
{
    const auto found = values.find(text(spec.schemaId));
    return found != values.end() ? found->second : spec.fixtureValue;
}

bool GeneratedControls::modified(const ControlValues& values) const
{
    for (const auto& entry : entries_)
        if (valueOf(*entry.spec, values) != entry.spec->fixtureValue)
            return true;

    return false;
}

std::vector<juce::Component*> GeneratedControls::header() const
{
    std::vector<juce::Component*> result;
    for (const auto& entry : entries_)
        if (entry.header)
            result.push_back(entry.control.get());
    return result;
}

std::vector<FlowGroup> GeneratedControls::groups(ControlPlacement placement) const
{
    std::vector<FlowGroup> result(rules_.size() + 1);
    result[0].caption = defaultCaption_;
    for (std::size_t index = 0; index < rules_.size(); ++index)
        result[index + 1].caption = rules_[index].caption;

    for (const auto& entry : entries_)
        if (entry.spec->placement == placement && !entry.header)
            result[static_cast<std::size_t>(entry.group)].controls.push_back(entry.control.get());

    result.erase(std::remove_if(result.begin(), result.end(), [](const FlowGroup& group) { return group.controls.empty(); }),
                 result.end());
    return result;
}
} // namespace solstice::ui
