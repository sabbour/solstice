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
} // namespace

std::vector<GraphPoint> filterResponse(double cutoff, double resonance)
{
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
        const auto stage = [w](double quality) { return 1.0 / (std::pow(1.0 - w * w, 2.0) + std::pow(w / quality, 2.0)); };
        // Two 12 dB stages make 24 dB for each octave. Only the first stage gets the resonance.
        const auto decibels = 10.0 * std::log10(stage(q)) + 10.0 * std::log10(stage(butterworth));
        points.push_back({ x, juce::jlimit(0.0, 1.0, (decibels - floorDecibels) / rangeDecibels) });
    }

    return points;
}

FilterCard::FilterCard(int filter)
    : SectionTile("Filter " + juce::String(filter)),
      section_("Filter " + juce::String(filter)),
      specs_(visibleControls(section_.toStdString()))
{
    setComponentID(section_);
    // The Primary filter specs have no label prefix to group, so one Main grid holds the knobs.
    const auto split = splitSpecs(specs_, {}, "Main");
    const auto forward = [this](const ControlEvent& event) { send(event); };

    header_ = std::make_unique<SchemaControlGrid>(split.header, forward);
    addAndMakeVisible(*header_);

    // The response is display only. Tab skips it and a click goes to the card.
    response_.setWantsKeyboardFocus(false);
    response_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(response_);
    // The flow puts the knobs at the right of the response. A narrow card puts them under it.
    body_.push_back({ "Response", &response_, [] { return tokens::size::graphHeight * 2; },
                      [this](int) { return response_.preferredHeight(); } });

    for (const auto& group : split.groups)
    {
        grids_.push_back(std::make_unique<SchemaControlGrid>(group.specs, forward));
        auto* grid = grids_.back().get();
        addAndMakeVisible(*grid);
        body_.push_back({ group.caption, grid, [grid] { return grid->preferredWidth(); },
                          [grid](int width) { return grid->heightForWidth(width); } });
    }

    advanced_ = std::make_unique<AdvancedArea>(split.advanced, forward,
                                               [this](bool open)
                                               {
                                                   resized();
                                                   send(AdvancedEvent { section_, open });
                                               });
    addAndMakeVisible(*advanced_);
    setModel({});
}

FilterCard::~FilterCard() = default;

const ControlSpec* FilterCard::specWithLabel(const juce::String& label) const
{
    for (const auto* spec : specs_)
        if (specText(spec->label) == label)
            return spec;

    return nullptr;
}

void FilterCard::setModel(FilterCardModel model)
{
    model_ = std::move(model);
    auto modified = false;

    for (auto* grid : { header_.get(), &advanced_->grid() })
    {
        grid->setValues(model_.values, model_.enabled);
        modified = modified || grid->isModified();
    }

    for (const auto& grid : grids_)
    {
        grid->setValues(model_.values, model_.enabled);
        modified = modified || grid->isModified();
    }

    // The response reads the generated Cutoff and Resonance specs by label, so it follows each committed value.
    const auto* cutoff = specWithLabel("Cutoff");
    const auto* resonance = specWithLabel("Resonance");
    CurveModel response;
    response.id = section_ + " Response";
    response.label = section_ + " response";
    const auto present = [this](const ControlSpec* spec)
    { return spec == nullptr || fieldValue(model_.values, *spec).present; };
    // A missing Cutoff or Resonance field gives no response, so the graph shows no substitute value.
    if (present(cutoff) && present(resonance))
        response.trace = filterResponse(cutoff != nullptr ? controlValue(model_.values, *cutoff) : 1.0,
                                        resonance != nullptr ? controlValue(model_.values, *resonance) : 0.0);
    response.fillUnderTrace = true;
    response.enabled = model_.enabled;
    response_.setModel(std::move(response));

    advanced_->disclosure().setEnabled(model_.enabled);
    advanced_->setOpen(model_.advancedOpen);
    setSelected(model_.selected);
    setModified(modified);
    resized();
    repaint();
}

void FilterCard::setActionCallback(FilterCardCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* FilterCard::control(const juce::String& schemaId) const
{
    if (auto* found = header_->control(schemaId))
        return found;

    for (const auto& grid : grids_)
        if (auto* found = grid->control(schemaId))
            return found;

    return advanced_->grid().control(schemaId);
}

int FilterCard::heightForWidth(int width) const
{
    const auto content = juce::Rectangle<int>(0, 0, width, 0).reduced(tokens::space::tilePaddingX, 0);
    return heightForContent(layout(content, false));
}

int FilterCard::layout(juce::Rectangle<int> content, bool apply) const
{
    return layoutComposite(*header_, body_, *advanced_, content, apply);
}

void FilterCard::send(FilterCardAction action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

void FilterCard::resized()
{
    layout(contentBounds(), true);
}

void FilterCard::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    paintFlow(graphics, body_, model_.enabled);
}

void FilterCard::mouseDown(const juce::MouseEvent& event)
{
    // A control takes its own clicks. Only a click on the card background or the graph selects the card.
    if (event.eventComponent == this)
        send(SelectEvent { section_ });
}
} // namespace solstice::ui
