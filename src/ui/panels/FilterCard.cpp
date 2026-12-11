#include "panels/FilterCard.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int responseSamples { 96 };
// The graph spans ten octaves. The Y axis spans -60 dB to +12 dB.
constexpr double responseOctaves { 10.0 };
constexpr double floorDecibels { -60.0 };
constexpr double rangeDecibels { 72.0 };

enum class Shape
{
    LowPass,
    HighPass,
    BandPass,
    Notch,
    Flat
};

// The raw Filter Type values: 0 LP12, 1 LP24, 2 BP, 3 NOTCH, 4 HP12, 5 HP24, 6 COMB, 7 SV LP12, 8 SV BP12,
// 9 SV HP12, 10 SV LP24, 11 SV BP24, 12 SV HP24, 13 SATURATION, 14 WAVEFOLDER.
Shape shapeOf(int type)
{
    switch (type)
    {
        case 0: case 1: case 7: case 10: return Shape::LowPass;
        case 4: case 5: case 9: case 12: return Shape::HighPass;
        case 2: case 8: case 11: return Shape::BandPass;
        case 3: return Shape::Notch;
        default: return Shape::Flat;
    }
}

int stagesOf(int type)
{
    return type == 1 || type == 5 || type == 10 || type == 11 || type == 12 ? 2 : 1;
}

bool isComb(int type)
{
    return type == 6;
}

bool isWaveshaper(int type)
{
    return type == 13 || type == 14;
}

int rawType(const FilterCardModel& model, const juce::String& id)
{
    const auto* spec = findControl(id.toStdString());
    return spec != nullptr ? juce::roundToInt(controlValue(model.values, *spec)) : 0;
}
} // namespace

std::vector<GraphPoint> filterResponse(double cutoff, double resonance, int type)
{
    const auto shape = shapeOf(type);
    const auto stages = stagesOf(type);
    const auto centre = juce::jlimit(0.0, 1.0, cutoff);
    const auto butterworth = 1.0 / std::sqrt(2.0);
    // Resonance 0 gives a flat Butterworth stage. Resonance 1 gives a +12 dB peak at the cutoff.
    const auto q = butterworth + juce::jlimit(0.0, 1.0, resonance) * (4.0 - butterworth);
    std::vector<GraphPoint> points;
    points.reserve(responseSamples);

    for (int index = 0; index < responseSamples; ++index)
    {
        const auto x = static_cast<double>(index) / (responseSamples - 1);
        const auto w = std::pow(2.0, (x - centre) * responseOctaves);
        const auto stage = [shape, w](double quality)
        {
            const auto denominator = std::pow(1.0 - w * w, 2.0) + std::pow(w / quality, 2.0);
            switch (shape)
            {
                case Shape::LowPass: return 1.0 / denominator;
                case Shape::HighPass: return std::pow(w, 4.0) / denominator;
                case Shape::BandPass: return std::pow(w / quality, 2.0) / denominator;
                case Shape::Notch: return std::pow(1.0 - w * w, 2.0) / denominator;
                case Shape::Flat: break;
            }
            return 1.0;
        };

        // Only the first stage gets the resonance. A 24 dB type adds one Butterworth stage.
        auto power = stage(q);
        if (stages > 1)
            power *= stage(butterworth);
        const auto decibels = 10.0 * std::log10(juce::jmax(power, 1.0e-9));
        points.push_back({ x, juce::jlimit(0.0, 1.0, (decibels - floorDecibels) / rangeDecibels) });
    }

    return points;
}

FilterCard::FilterCard(Style style, int number)
    : style_(style),
      number_(number),
      prefix_(style == Style::Shared ? "Filter " + juce::String(number) + " " : "Source " + juce::String(number) + " Filter "),
      title_(style == Style::Shared ? "FILTER " + juce::String(number) : "FILTER"),
      fields_([this](const ControlEvent& event) { send(event); })
{
    setComponentID(prefix_.trimEnd());
    setTitle(prefix_.trimEnd());
    tone_.setTitle("Tone");
    tone_.setInterceptsMouseClicks(false, true);

    fields_.toggle(*this, field("Enabled"), "Power");
    // The response is display only. Tab skips it.
    response_.setWantsKeyboardFocus(false);
    response_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(response_);
    addAndMakeVisible(responseHelp_);
    if (auto* type = fields_.selector(*this, field("Type"), "Filter type"); type != nullptr && style_ == Style::Shared)
        if (auto* box = dynamic_cast<ComboBox*>(&type->control()))
        {
            namespace canvas = tokens::canvas;
            box->setMenuGridOrigin(canvasRectangle(canvas::filterTypeTile).getPosition()
                                   - canvasRectangle(canvas::filterTypePanel).getPosition());
            box->setMenuArea([this, box]
            {
                // The tile panel opens at the measured type panel of the card, not under the selector.
                const auto panel = typePanelBounds();
                if (panel.isEmpty())
                    return juce::Rectangle<int> {};
                const auto origin = canvasRectangle(number_ == 1 ? tokens::canvas::filter1 : tokens::canvas::filter2);
                return box->getLocalArea(this, panel - origin.getPosition());
            });
        }
    fields_.knob(*this, field("Cutoff"), "Cut");
    fields_.knob(*this, field("Comb Delay"), "Delay");
    fields_.knob(*this, field("Resonance"), "Res");
    fields_.knob(*this, field("Comb Mix"), "Mix");
    fields_.knob(*this, field("Drive"), "Drive");
    fields_.knob(*this, field("Waveshaper Level"), "Level");
    fields_.knob(*this, field("Comb Feedback"), "Feedback");
    fields_.knob(*this, field("Waveshaper Bias"), "Bias");
    fields_.knob(*this, field("Keytracking"), "Key");

    addAndMakeVisible(tone_);
    fields_.toggle(tone_, field("Tone Enabled"), "TONE");
    if (style_ == Style::Shared)
    {
        fields_.segments(tone_, field("Tone Post Mode Enabled"), "Tone position", { "PRE", "POST" });
    }
    else
    {
        // The arrows set the stored tone position: the previous arrow sets pre, and the next arrow sets post.
        previousTone_.setEventCallback([this](const ControlEvent& event) { send(event); });
        nextTone_.setEventCallback([this](const ControlEvent& event) { send(event); });
        tone_.addAndMakeVisible(previousTone_);
        tone_.addAndMakeVisible(nextTone_);
    }
    fields_.knob(tone_, field("Tone HPF"), "HPF");
    fields_.knob(tone_, field("Tone LPF"), "LPF");
    setModel({});
}

FilterCard::~FilterCard() = default;

void FilterCard::setModel(FilterCardModel model)
{
    model_ = std::move(model);
    fields_.setValues(model_.values, model_.enabled);

    // The knobs follow the filter type, as in Equator2. EDITOR_UI.md gives the sets.
    const auto type = rawType(model_, field("Type"));
    for (const auto& suffix : { "Cutoff", "Resonance" })
        fields_.show(field(suffix), !isComb(type) && !isWaveshaper(type));
    for (const auto& suffix : { "Comb Delay", "Comb Mix", "Comb Feedback" })
        fields_.show(field(suffix), isComb(type));
    for (const auto& suffix : { "Waveshaper Level", "Waveshaper Bias" })
        fields_.show(field(suffix), isWaveshaper(type));
    fields_.show(field("Drive"), !isComb(type));
    fields_.show(field("Keytracking"), !isWaveshaper(type));

    // While the filter is off, its graph and its tone arrows tell how to turn it on.
    std::vector<HelpNotice> off;
    if (poweredOff())
        off.push_back({ HelpNoticeKind::DisabledDependency, "The filter is off, so it does not change the sound.",
                        "Turn on the filter with its Power switch." });

    if (const auto* position = findControl(field("Tone Post Mode Enabled").toStdString()))
    {
        const auto shown = fieldValue(model_.values, *position);
        const auto post = shown.raw >= (position->minimum + position->maximum) * 0.5;
        const auto arrow = [&](GlyphButton& button, const juce::String& label, bool available, double value)
        {
            auto arrowModel = makeControlModel(*position, shown);
            arrowModel.label = label;
            arrowModel.compact = true;
            arrowModel.enabled = arrowModel.enabled && model_.enabled && available;
            // The field help keeps the owner notices, such as a factory or play-only preset, before the filter state.
            auto help = fieldHelp(arrowModel, off);
            button.setPressValue(value);
            button.setModel(std::move(arrowModel));
            button.setHelp(std::move(help));
            button.setVisible(shown.present);
        };
        arrow(previousTone_, "Previous tone position", post, position->minimum);
        arrow(nextTone_, "Next tone position", !post, position->maximum);
    }

    const auto* cutoff = findControl(field("Cutoff").toStdString());
    const auto* resonance = findControl(field("Resonance").toStdString());
    CurveModel response;
    response.id = prefix_ + "Response";
    response.label = "Filter response";
    const auto present = [this](const ControlSpec* spec) { return spec == nullptr || fieldValue(model_.values, *spec).present; };
    // A missing Cutoff or Resonance field gives no response, so the graph shows no substitute value.
    if (present(cutoff) && present(resonance))
        response.trace = filterResponse(cutoff != nullptr ? controlValue(model_.values, *cutoff) : 1.0,
                                        resonance != nullptr ? controlValue(model_.values, *resonance) : 0.0, type);
    response.fillUnderTrace = true;
    response.enabled = model_.enabled;
    response_.setModel(std::move(response));
    std::optional<HelpModel> typeHelp;
    if (const auto* typeSpec = findControl(field("Type").toStdString()))
        typeHelp = fieldHelp(makeControlModel(*typeSpec, fieldValue(model_.values, *typeSpec)), off);
    responseHelp_.setHelp(std::move(typeHelp));

    resized();
    repaint();
}

void FilterCard::setActionCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

juce::Rectangle<int> FilterCard::typePanelBounds() const
{
    namespace canvas = tokens::canvas;
    if (style_ != Style::Shared || (number_ != 1 && number_ != 2))
        return {};

    const auto offset = canvasRectangle(canvas::filterTypePanel) - canvasRectangle(canvas::filter1).getPosition();
    return offset + canvasRectangle(number_ == 1 ? canvas::filter1 : canvas::filter2).getPosition();
}

juce::Component* FilterCard::control(const juce::String& schemaId) const
{
    return fields_.placed(schemaId);
}

bool FilterCard::poweredOff() const
{
    const auto* power = findControl(field("Enabled").toStdString());
    return power != nullptr && fieldValue(model_.values, *power).present
        && controlValue(model_.values, *power) < (power->minimum + power->maximum) * 0.5;
}

void FilterCard::send(const ControlEvent& event)
{
    if (callback_ && model_.enabled)
        callback_(event);
}

std::vector<juce::Component*> FilterCard::shownKnobs() const
{
    std::vector<juce::Component*> knobs;
    for (const auto& suffix : { "Cutoff", "Comb Delay", "Resonance", "Comb Mix", "Drive", "Waveshaper Level",
                                "Comb Feedback", "Waveshaper Bias", "Keytracking" })
        if (auto* knob = fields_.placed(field(suffix)); knob != nullptr && knob->isVisible())
            knobs.push_back(knob);
    return knobs;
}

void FilterCard::resized()
{
    namespace canvas = tokens::canvas;
    const auto gap = tokens::editor::panelGap;
    const auto pad = tokens::editor::panelPaddingX;
    const auto knobHeight = tokens::editor::compactKnobDiameter + tokens::space::xs + tokens::type::caption.lineHeight;
    const auto header = getLocalBounds().removeFromTop(canvas::filterHeaderHeight);

    if (auto* power = fields_.placed(field("Enabled")))
        power->setBounds(header.withTrimmedLeft(pad)
                             .withWidth(tokens::size::switchWidth)
                             .withSizeKeepingCentre(tokens::size::switchWidth, tokens::size::switchHeight));

    juce::Rectangle<int> well;
    std::vector<juce::Rectangle<int>> slots;

    if (style_ == Style::Shared)
    {
        // The shared strips use the measured Filter 2 parts at the same offsets from their own corner.
        const auto origin = canvasRectangle(canvas::filter2).getPosition();
        well = canvasRectangle(canvas::filterResponse) - origin;
        if (auto* type = fields_.placed(field("Type")))
            type->setBounds(canvasRectangle(canvas::filterTypeLabel) - origin);
        for (const auto x : canvas::filterKnobX)
            slots.push_back(canvasRectangle(canvas::filterKnob).withX(x) - origin);
        tone_.setBounds(canvasRectangle(canvas::filterTone) - origin);
    }
    else
    {
        // The source filter has the same parts in a smaller strip: the well, four compact knobs, and the tone stage.
        // The knob cells touch, so the tone stage has space for its TONE label.
        auto body = getLocalBounds().withTrimmedTop(canvas::filterHeaderHeight + gap / 2).reduced(pad, 0).withTrimmedBottom(pad);
        well = body.removeFromLeft(canvas::filterResponse.width);
        body.removeFromLeft(gap);
        const auto cell = tokens::editor::compactKnobDiameter + tokens::space::xs;
        for (int index = 0; index < 4; ++index)
            slots.push_back(body.removeFromLeft(cell).withSizeKeepingCentre(cell, knobHeight));
        body.removeFromLeft(gap);
        tone_.setBounds(body);
        if (auto* type = fields_.placed(field("Type")))
            type->setBounds(well.reduced(gap).removeFromBottom(tokens::size::compactControlHeight)
                                .withWidth(canvas::filterTypeLabel.width));
    }

    response_.setBounds(well);
    const auto knobs = shownKnobs();
    for (std::size_t index = 0; index < knobs.size() && index < slots.size(); ++index)
        knobs[index]->setBounds(slots[index]);

    // The tone stage reads left to right: the switch above the position control, then HPF and LPF.
    auto stage = tone_.getLocalBounds().reduced(gap);
    const auto cell = tokens::editor::compactKnobDiameter + tokens::space::xs;
    auto knobArea = stage.removeFromRight(cell * 2 + gap);
    if (auto* lpf = fields_.placed(field("Tone LPF")))
        lpf->setBounds(knobArea.removeFromRight(cell).withSizeKeepingCentre(cell, knobHeight));
    knobArea.removeFromRight(gap);
    if (auto* hpf = fields_.placed(field("Tone HPF")))
        hpf->setBounds(knobArea.removeFromRight(cell).withSizeKeepingCentre(cell, knobHeight));

    stage.removeFromRight(gap);
    if (auto* toggle = fields_.placed(field("Tone Enabled")))
        toggle->setBounds(stage.removeFromTop(tokens::size::switchHeight));
    const auto row = stage.removeFromBottom(tokens::size::compactControlHeight);
    if (auto* segments = fields_.placed(field("Tone Post Mode Enabled")); segments != nullptr && style_ == Style::Shared)
        segments->setBounds(row);
    previousTone_.setBounds(row.withWidth(tokens::editor::headerButton).withSizeKeepingCentre(tokens::editor::headerButton,
                                                                                              tokens::editor::headerButton));
    nextTone_.setBounds(previousTone_.getBounds().translated(tokens::editor::headerButton + gap, 0));
}

void FilterCard::paint(juce::Graphics& graphics)
{
    const auto area = getLocalBounds().toFloat();
    graphics.setColour(colour(tokens::colour::panel));
    graphics.fillRoundedRectangle(area, tokens::size::tileRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::tileRadius,
                                  tokens::size::hairline);

    // The title follows the power switch in the header.
    const auto titleX = tokens::editor::panelPaddingX + tokens::size::switchWidth + tokens::space::sm;
    drawText(graphics, title_,
             getLocalBounds().removeFromTop(tokens::canvas::filterHeaderHeight).withTrimmedLeft(titleX),
             tokens::type::sectionTitle, model_.enabled ? colour(tokens::colour::primaryInk) : colour(tokens::colour::disabledInk));

    // The tone stage sits in its own inset.
    drawInsetFrame(graphics, tone_.getBounds().toFloat());
}

void FilterCard::paintOverChildren(juce::Graphics& graphics)
{
    // A source filter that is off is dimmed as in Equator2. The shared strips keep their look.
    if (style_ != Style::Source || !poweredOff())
        return;
    if (const auto* power = fields_.placed(field("Enabled")))
        graphics.excludeClipRegion(getLocalArea(power->getParentComponent(), power->getBounds()));
    graphics.setColour(colour(tokens::colour::inactiveVeil));
    graphics.fillRoundedRectangle(getLocalBounds().toFloat(), tokens::size::tileRadius);
}
} // namespace solstice::ui
