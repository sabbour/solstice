#include "panels/FilterCard.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
std::vector<ControlGroupRule> filterRules()
{
    return { { "Comb", "Comb " }, { "Waveshaper", "Waveshaper " }, { "Tone", "Tone " } };
}

constexpr int responseSamples { 96 };
// The graph spans ten octaves. The Y axis spans -60 dB to +12 dB.
constexpr double responseOctaves { 10.0 };
constexpr double floorDecibels { -60.0 };
constexpr double rangeDecibels { 72.0 };
} // namespace

std::vector<GraphPoint> filterResponse(double cutoff, double resonance)
{
    const auto centre = juce::jlimit(0.0, 1.0, cutoff);
    // Resonance 0 gives a flat Butterworth stage. Resonance 1 gives a +12 dB peak at the cutoff.
    const auto q = 1.0 / std::sqrt(2.0) + juce::jlimit(0.0, 1.0, resonance) * (4.0 - 1.0 / std::sqrt(2.0));
    std::vector<GraphPoint> points;
    points.reserve(responseSamples);

    for (int index = 0; index < responseSamples; ++index)
    {
        const auto x = static_cast<double>(index) / (responseSamples - 1);
        const auto w = std::pow(2.0, (x - centre) * responseOctaves);
        const auto stage = [w](double quality) { return 1.0 / (std::pow(1.0 - w * w, 2.0) + std::pow(w / quality, 2.0)); };
        // Two 12 dB stages make 24 dB for each octave. Only the first stage gets the resonance.
        const auto decibels = 10.0 * std::log10(stage(q)) + 10.0 * std::log10(stage(1.0 / std::sqrt(2.0)));
        points.push_back({ x, juce::jlimit(0.0, 1.0, (decibels - floorDecibels) / rangeDecibels) });
    }

    return points;
}

FilterCard::FilterCard(int filter)
    : SectionTile("Filter " + juce::String(filter)),
      section_("Filter " + juce::String(filter)),
      controls_(*this,
                { section_ },
                filterRules(),
                "Main",
                [this](const ControlEvent& event) { send(event); },
                [this](bool open) { send(AdvancedEvent { section_, open }); })
{
    setComponentID(section_);
    // The response is display only. Tab skips it and a click goes to the card.
    response_.setWantsKeyboardFocus(false);
    response_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(response_);

    header_ = { FlowGroup { {}, controls_.header() } };
    body_ = controls_.groups(ControlPlacement::Primary);
    advanced_ = controls_.groups(ControlPlacement::Advanced);
    setModel({});
}

const ControlSpec* FilterCard::specWithLabel(const juce::String& label) const
{
    for (const auto& entry : controls_.entries())
        if (juce::String::fromUTF8(entry.spec->label.data(), static_cast<int>(entry.spec->label.size())) == label)
            return entry.spec;

    return nullptr;
}

void FilterCard::setModel(FilterCardModel model)
{
    model_ = std::move(model);
    controls_.setState(model_.values, model_.enabled, model_.compact, model_.advancedOpen);

    // The response reads the generated Cutoff and Resonance specs by label, so it follows each committed value.
    const auto* cutoff = specWithLabel("Cutoff");
    const auto* resonance = specWithLabel("Resonance");
    CurveModel response;
    response.id = section_ + " Response";
    response.label = section_ + " response";
    response.trace = filterResponse(cutoff != nullptr ? GeneratedControls::valueOf(*cutoff, model_.values) : 1.0,
                                    resonance != nullptr ? GeneratedControls::valueOf(*resonance, model_.values) : 0.0);
    response.fillUnderTrace = true;
    response.enabled = model_.enabled;
    response_.setModel(std::move(response));

    resized();
    repaint();
}

void FilterCard::setActionCallback(FilterCardCallback callback)
{
    callback_ = std::move(callback);
}

int FilterCard::heightForWidth(int width)
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int FilterCard::layout(juce::Rectangle<int> content, bool apply)
{
    auto y = content.getY();
    const auto headerHeight = layoutFlow(header_, content.withY(y), apply);
    y += headerHeight > 0 ? headerHeight + tokens::space::md : 0;

    // The graph is two well heights wide. If the knobs do not fit on one line at its right, the graph goes above them.
    const auto graphWidth = tokens::size::graphHeight * 2;
    const auto beside = content.withY(y).withTrimmedLeft(graphWidth + tokens::space::gutter);
    const auto oneLine = layoutFlow(body_, beside.withWidth(content.getWidth() * 4), false);
    const auto fits = beside.getWidth() > 0 && layoutFlow(body_, beside, false) == oneLine;
    const auto graphHeight = response_.preferredHeight();

    if (fits)
    {
        if (apply)
            response_.setBounds(content.getX(), y, graphWidth, graphHeight);
        y += juce::jmax(graphHeight, layoutFlow(body_, beside, apply));
    }
    else
    {
        if (apply)
            response_.setBounds(content.getX(), y, content.getWidth(), graphHeight);
        y += graphHeight + tokens::space::md;
        y += layoutFlow(body_, content.withY(y), apply);
    }

    if (auto* button = controls_.advancedButton())
    {
        y += tokens::space::md;
        if (apply)
            button->setBounds(content.getX(), y, button->preferredWidth(tokens::space::md), button->preferredHeight());
        y += button->preferredHeight();
    }

    if (controls_.advancedOpen())
    {
        y += tokens::space::md;
        y += layoutFlow(advanced_, content.withY(y), apply);
    }

    return y - content.getY();
}

void FilterCard::send(FilterCardAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void FilterCard::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, header_, model_.enabled);
    paintFlow(graphics, body_, model_.enabled);

    if (controls_.advancedOpen())
        paintFlow(graphics, advanced_, model_.enabled);

    paintTileState(graphics, *this, model_.selected, controls_.modified(model_.values));
}

void FilterCard::resized()
{
    layout(contentBounds(), true);
}

void FilterCard::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the card background or the graph selects the card.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
