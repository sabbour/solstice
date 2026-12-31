#include "panels/SourcePanel.h"

#include "panels/ControlFactory.h"
#include "panels/SourceCard.h"
#include "theme/SolsticeTheme.h"

#include "GrainWindow.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace solstice::ui
{
namespace
{
namespace canvas = tokens::canvas;

juce::Rectangle<int> local(canvas::Bounds bounds)
{
    return canvasRectangle(bounds) - canvasRectangle(canvas::synthCenter).getPosition();
}

juce::String kindName(SourceKind kind)
{
    switch (kind)
    {
        case SourceKind::Wavetable: return "Wavetable";
        case SourceKind::Sampler: return "Sampler";
        case SourceKind::Noise: return "Noise";
        case SourceKind::Granular: return "Granular";
        case SourceKind::Unknown: break;
    }
    return "source";
}

constexpr auto boostCaption { "+12DB BOOST" };

// The Granular Rate beat divisions with SYNC on, from Rate 1 to Rate 0. The engine uses the same order.
constexpr const char* granularDivisions[] { "1/32", "1/24", "3/64", "1/16", "1/12", "3/32", "1/8", "1/6",
                                            "3/16", "1/4",  "1/3",  "3/8",  "1/2",  "2/3",  "3/4", "1",
                                            "4/3",  "3/2",  "2",    "8/3",  "3",    "4" };

juce::String granularDivision(double raw)
{
    const auto unit = std::isfinite(raw) ? juce::jlimit(0.0, 1.0, raw) : 0.0;
    const auto last = static_cast<double>(std::size(granularDivisions) - 1);
    // Equator2 rounds a half step to the even division.
    const auto index = static_cast<std::size_t>(std::nearbyint((1.0 - unit) * last));
    return juce::String(granularDivisions[index]) + " beats";
}

// The grain volume envelope for the preview, with the window math of the synth engine before its gain.
// Tilt puts the peak from the start to the end of the grain. Shape 0 is close to a rectangle, 0.5 is a triangle,
// and 1 is a narrow spike.
std::vector<GraphPoint> grainShapeTrace(double shape, double tilt)
{
    constexpr int points { 48 };
    const auto peak = juce::jlimit(0.0, 1.0, tilt);
    const auto scale = preset::grainWindowScale(static_cast<float>(juce::jlimit(0.0, 1.0, shape)));
    std::vector<GraphPoint> trace { { 0.0, 0.0 } };
    for (int i = 0; i <= points; ++i)
    {
        const auto x = static_cast<double>(i) / points;
        trace.push_back({ x, preset::grainWindowValue(preset::grainWindowRamp(x, peak), scale) });
    }
    trace.push_back({ 1.0, 0.0 });
    return trace;
}

double storedRaw(const ControlValues& values, const juce::String& id, double fallback)
{
    const auto* spec = findSourceControl(id.toStdString());
    if (spec == nullptr)
        return fallback;
    const auto field = fieldValue(values, *spec);
    return field.present ? field.raw : fallback;
}

// The stored source types that have their own fields in the catalog.
constexpr const char* storedTypes[] { "Noise", "Sampler", "Granular" };

int knobHeight(const juce::Component* knob)
{
    return knob != nullptr ? controlPreferredHeight(*knob) : 0;
}

// Places the components from left to right with one gap. A width of zero shares the space that the others leave.
void placeRow(const std::vector<std::pair<juce::Component*, int>>& items, juce::Rectangle<int> area, int height)
{
    const auto gap = tokens::editor::panelGap;
    auto fixed = gap * juce::jmax(0, static_cast<int>(items.size()) - 1);
    auto flexible = 0;
    for (const auto& [component, width] : items)
    {
        fixed += width;
        flexible += width == 0 ? 1 : 0;
    }

    const auto share = flexible > 0 ? juce::jmax(0, area.getWidth() - fixed) / flexible : 0;
    auto x = area.getX();
    for (const auto& [component, width] : items)
    {
        const auto shown = width == 0 ? share : width;
        if (component != nullptr)
            component->setBounds(x, area.getY(), shown, height);
        x += shown + gap;
    }
}
} // namespace

// The MORE area covers the groups with the panel surface. Its grid shows the fields that have no other place.
class SourcePanel::MoreArea final : public juce::Component
{
public:
    explicit MoreArea(SchemaControlGrid& grid) : grid_(grid)
    {
        addAndMakeVisible(grid_);
    }

    int heightForWidth(int width) const
    {
        return grid_.heightForWidth(width - tokens::editor::panelPaddingX * 2) + tokens::editor::panelPaddingY * 2;
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(colour(tokens::colour::panel));
    }

    void resized() override
    {
        const auto area = getLocalBounds().reduced(tokens::editor::panelPaddingX, tokens::editor::panelPaddingY);
        grid_.setBounds(area.withHeight(grid_.heightForWidth(area.getWidth())));
    }

private:
    SchemaControlGrid& grid_;
};

SourcePanel::SourcePanel(int source)
    : section_("Source " + juce::String(source)),
      fields_([this](const ControlEvent& event) { send(event); }),
      filter_(FilterCard::Style::Source, source)
{
    setComponentID(section_ + " Expanded");
    setTitle(section_);
    const auto id = [this](const juce::String& suffix) { return section_ + " " + suffix; };

    wavetable_.setTitle("Wavetable");
    fm_.setTitle("FM");
    ringMod_.setTitle("Ring mod");
    noise_.setTitle("Noise");
    sample_.setTitle("Sample");
    readOnly_.setTitle("Read-only");
    for (auto* group : { &wavetable_, &fm_, &ringMod_, &noise_, &sample_, &readOnly_ })
    {
        group->setInterceptsMouseClicks(false, true);
        addChildComponent(*group);
    }

    // The displays show fixture shapes. They take no input.
    for (auto* display : { &wavetableDisplay_, &noiseDisplay_, &sampleDisplay_, &readOnlyDisplay_ })
    {
        display->setWantsKeyboardFocus(false);
        display->setInterceptsMouseClicks(false, false);
    }

    const auto valid = source >= 1 && source <= 6;
    wavetable_.addAndMakeVisible(wavetableDisplay_);
    wavetable_.addAndMakeVisible(wavetableHelp_);
    if (valid)
    {
        fields_.knob(wavetable_, id("Wavetable Position"), "WT Pos");
        fields_.toggle(wavetable_, id("Wavetable Morph"), "MORPH");
        fields_.knob(wavetable_, id("Wavetable Detune"), "Detune");
        fields_.knob(wavetable_, id("Wavetable Unison"), "Unison");
        fields_.knob(wavetable_, id("Wavetable Symmetry"), "Symmetry");
        fields_.knob(wavetable_, id("Wavetable Stereo Spread"), "Spread");
        fields_.selector(fm_, id("FM Modulator 1"), "First modulator");
        fields_.knob(fm_, id("FM Source Amount 1"), "Amount 1");
        fields_.selector(fm_, id("FM Modulator 2"), "Second modulator");
        fields_.knob(fm_, id("FM Source Amount 2"), "Amount 2");
        fields_.selector(ringMod_, id("Ring Mod Source"), "Ring mod source");
        fields_.knob(ringMod_, id("Ring Mod Amount"), "Amount");
    }

    noise_.addAndMakeVisible(noiseDisplay_);
    noise_.addAndMakeVisible(noiseHelp_);
    if (valid)
    {
        fields_.selector(noise_, id("Noise Type"), "Noise type");
        fields_.knob(noise_, id("Noise Width"), "Width");
        fields_.knob(noise_, id("Noise Density"), "Density");
        fields_.selector(readOnly_, id("Type"), "Source type");
        // Equator2 shows Sampler Normalisation Gain as the +12DB BOOST switch: 0dB is off and +12dB is on.
        fields_.knob(sampler_, id("Sampler Start Offset"), "Start Offset");
        fields_.toggle(sampler_, id("Sampler Normalisation Gain"), "+12dB boost");

        // The Granular columns in the Equator2 order. The panel draws the MODE, SYNC, and UPDATE PITCH captions.
        fields_.knob(granular_, id("Granular Sampler Index"), "Sample Index");
        fields_.segments(granular_, id("Granular Note or Index"), "Mode", { "NOTE", "INDEX" });
        fields_.knob(granular_, id("Granular Grain Direction"), "Direction");
        fields_.knob(granular_, id("Granular Scan Rate"), "Scan Rate");
        fields_.knob(granular_, id("Granular Position"), "Position");
        fields_.knob(granular_, id("Granular Start Position Random Depth"), "Rnd. Pos.");
        fields_.knob(granular_, id("Granular Rate"), "Rate");
        fields_.toggle(granular_, id("Granular BPM Sync Enabled"), "SYNC");
        fields_.knob(granular_, id("Granular Grain Size"), "Size");
        fields_.knob(granular_, id("Granular Grain Shape"), "Shape");
        granular_.addAndMakeVisible(grainShape_);
        granular_.addAndMakeVisible(grainShapeHelp_);
        fields_.knob(granular_, id("Granular Grain Tilt"), "Tilt");
        fields_.knob(granular_, id("Granular Stereo Width"), "Stereo Width");
        fields_.toggle(granular_, id("Granular Update Grain Pitch"), "UPDATE PITCH");
        fields_.knob(granular_, id("Granular Pitch Random Depth"), "Rnd. Pitch");
        fields_.setModelAdjuster(id("Granular Rate"),
                                 [sync = id("Granular BPM Sync Enabled")](ControlModel& model, const ControlValues& values)
                                 {
                                     const auto* spec = findSourceControl(sync.toStdString());
                                     const auto on = spec != nullptr && fieldValue(values, *spec).present
                                         && fieldValue(values, *spec).raw >= 0.5;
                                     if (!on || !model.format)
                                         return;
                                     model.valueText = granularDivision(model.value);
                                     model.exactText = model.valueText;
                                     model.unit.clear();
                                     model.format = granularDivision;
                                     model.step = 1.0 / static_cast<double>(std::size(granularDivisions) - 1);
                                 });
    }

    auto content = std::make_unique<ComboBox>();
    content_ = content.get();
    contentClip_ = std::make_unique<LabelClip>(std::move(content));
    readOnly_.addAndMakeVisible(*contentClip_);
    readOnlyBadge_.setStatus("READ-ONLY", StatusTone::Caption);
    readOnly_.addAndMakeVisible(readOnlyBadge_);
    reason_.setName("Read-only reason");
    readOnly_.addAndMakeVisible(reason_);
    readOnly_.addAndMakeVisible(badgeHelp_);
    readOnly_.addAndMakeVisible(reasonHelp_);
    addChildComponent(readOnlyDisplay_);
    addChildComponent(readOnlyHelp_);

    // The sample group shows the display and the fields of the Sampler or Granular type. sourceTypeControls gives a
    // spec for each field of Source N. The other leftover fields go to MORE. The mixer sends are on ROUTING.
    const auto forward = [this](const ControlEvent& event) { send(event); };
    const auto typeControls = [valid, source](const char* type)
    {
        return valid ? sourceTypeControls(source, type) : std::vector<const ControlSpec*> {};
    };
    // The content name sits over the lower right of the display, as in Equator2. It takes no input.
    contentLine_.setName("Content name");
    contentLine_.setInterceptsMouseClicks(false, false);
    sample_.addAndMakeVisible(sampleDisplay_);
    sample_.addAndMakeVisible(sampleHelp_);
    sample_.addAndMakeVisible(contentLine_);
    sampler_.setInterceptsMouseClicks(false, true);
    sample_.addChildComponent(sampler_);
    granular_.setInterceptsMouseClicks(false, true);
    grainShape_.setWantsKeyboardFocus(false);
    grainShape_.setInterceptsMouseClicks(false, false);
    sample_.addChildComponent(granular_);

    std::vector<const ControlSpec*> more;
    const auto placed = fields_.ids();
    const auto row = sourceRowFields(source);
    const auto sends = sourceSendFields(source);
    if (valid)
    {
        juce::StringArray typed;
        for (const auto* type : storedTypes)
            for (const auto* spec : typeControls(type))
                typed.add(specText(spec->schemaId));
        for (const auto* spec : visibleControls(section_.toStdString()))
        {
            const auto field = specText(spec->schemaId);
            if (!typed.contains(field) && !placed.contains(field) && !row.contains(field) && !sends.contains(field)
                && !field.startsWith(filter_.prefix()))
                more.push_back(spec);
        }
    }

    filter_.setActionCallback(forward);
    addAndMakeVisible(filter_);

    moreGrid_ = std::make_unique<SchemaControlGrid>(more, forward);
    moreArea_ = std::make_unique<MoreArea>(*moreGrid_);
    moreView_ = std::make_unique<ScrollPanel>(*moreArea_, [this](int width) { return moreArea_->heightForWidth(width); });
    addChildComponent(*moreView_);
    moreButton_.setCompact(true);
    moreButton_.setTitle("More source controls");
    moreButton_.onClick = [this] { setMoreOpen(!moreOpen_); };
    addAndMakeVisible(moreHelp_);
    moreButton_.setVisible(!more.empty());

    setModel({});
}

SourcePanel::~SourcePanel() = default;

void SourcePanel::setLiveTrace(const std::vector<GraphPoint>& trace)
{
    if (trace == live_)
        return;
    live_ = trace;
    const auto& shown = live_.empty() || isPoweredOff() ? model_.display : live_;
    for (auto* display : { &wavetableDisplay_, &noiseDisplay_, &sampleDisplay_, &readOnlyDisplay_ })
        display->setTrace(shown);
}

void SourcePanel::setModel(SourcePanelModel model)
{
    model_ = std::move(model);
    // A powered-off source keeps its controls enabled, so the user can edit it before turning it on.
    fields_.setValues(model_.values, model_.enabled);

    moreGrid_->setValues(model_.values, model_.enabled);
    moreButton_.setEnabled(model_.enabled);
    updateKind();

    FilterCardModel filter;
    filter.values = model_.values;
    filter.enabled = model_.enabled;
    filter_.setModel(std::move(filter));

    const auto off = isPoweredOff();
    const auto display = [this, off](CurveGraph& graph, const juce::String& suffix, const juce::String& label)
    {
        CurveModel shown;
        shown.id = section_ + " " + suffix;
        shown.label = label;
        shown.trace = live_.empty() || off ? model_.display : live_;
        shown.traceColour = tokens::colour::signalTrace;
        shown.readOnly = true;
        shown.enabled = model_.enabled && !off;
        graph.setModel(std::move(shown));
    };
    display(wavetableDisplay_, "Wavetable Display", "Waveform");
    display(noiseDisplay_, "Noise Display", "Noise waveform");
    display(sampleDisplay_, "Sample Display", "Sample waveform");
    display(readOnlyDisplay_, "Stored Display", "Source waveform");
    contentLine_.setText(model_.contentName);

    CurveModel grain;
    grain.id = section_ + " Grain Shape Preview";
    grain.label = "Grain shape";
    grain.trace = grainShapeTrace(storedRaw(model_.values, section_ + " Granular Grain Shape", 0.5),
                                  storedRaw(model_.values, section_ + " Granular Grain Tilt", 0.5));
    grain.readOnly = true;
    grain.enabled = model_.enabled && !off;
    grainShape_.setModel(std::move(grain));

    reason_.setText("Solstice does not know this source type. It keeps the stored settings.");

    // The displays and the read-only parts have no field of their own, so they give the topic of the field that they
    // show.
    const auto type = section_ + " Type";
    const std::vector<HelpNotice> stored { { HelpNoticeKind::Unsupported, reason_.getText(),
                                             "Select Wavetable, Sampler, Noise, or Granular in Source type." } };
    std::vector<HelpNotice> power;
    if (off)
        power.push_back({ HelpNoticeKind::DisabledDependency, section_ + " is off, so it makes no sound.",
                          "Turn on the source with its power switch." });

    ControlModel content;
    content.id = section_ + " Stored Content";
    content.label = "Content name";
    content.compact = true;
    content.enabled = model_.enabled;
    content.readOnly = true;
    content.help = catalogHelp(juce::String("synth.source-content"), model_.contentName, stored);
    content_->setOptions({ model_.contentName });
    content_->setModel(std::move(content));

    const auto noiseType = section_ + " Noise Type";
    wavetableHelp_.setHelp(catalogHelp(section_ + " Wavetable Position", {}, power));
    noiseHelp_.setHelp(catalogHelp(findSourceHelp(noiseType.toStdString()) != nullptr ? noiseType : type, {}, power));
    sampleHelp_.setHelp(catalogHelp(juce::String("synth.source-content"), model_.contentName, power));
    grainShapeHelp_.setHelp(catalogHelp(section_ + " Granular Grain Shape", {}, power));
    readOnlyHelp_.setHelp(catalogHelp(type, kindName(kind_), stored));
    badgeHelp_.setHelp(catalogHelp(type, kindName(kind_), stored));
    reasonHelp_.setHelp(catalogHelp(type, kindName(kind_), stored));
    moreHelp_.setHelp(catalogHelp(juce::String("synth.source-more")));

    resized();
    repaint();
}

void SourcePanel::updateKind()
{
    kind_ = sourceKind(model_.values, section_.getTrailingIntValue());
    const auto wavetable = kind_ == SourceKind::Wavetable;
    const auto noise = kind_ == SourceKind::Noise;
    const auto sample = playsInstrument(kind_);
    const auto unknown = kind_ == SourceKind::Unknown;

    wavetable_.setVisible(wavetable);
    fm_.setVisible(wavetable);
    ringMod_.setVisible(wavetable);
    noise_.setVisible(noise);
    sample_.setVisible(sample);
    sampler_.setVisible(kind_ == SourceKind::Sampler);
    granular_.setVisible(kind_ == SourceKind::Granular);
    readOnly_.setVisible(unknown);
    readOnlyDisplay_.setVisible(unknown);
}

bool SourcePanel::isPoweredOff() const
{
    const auto* power = findControl((section_ + " Enabled").toStdString());
    return power != nullptr && fieldValue(model_.values, *power).present
        && controlValue(model_.values, *power) < (power->minimum + power->maximum) * 0.5;
}

void SourcePanel::setActionCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* SourcePanel::control(const juce::String& schemaId) const
{
    if (auto* found = fields_.placed(schemaId))
        return found;
    if (auto* found = filter_.control(schemaId))
        return found;

    return moreGrid_->control(schemaId);
}

void SourcePanel::send(const ControlEvent& event)
{
    if (callback_ && model_.enabled)
        callback_(event);
}

void SourcePanel::setMoreOpen(bool open)
{
    moreOpen_ = open;
    moreButton_.setButtonText(moreOpen_ ? "CLOSE" : "MORE");
    moreView_->setVisible(moreOpen_);
    resized();
}

void SourcePanel::resized()
{
    const auto pad = tokens::editor::panelPaddingX;
    const auto gap = tokens::editor::panelGap;
    const auto line = tokens::editor::compactControlHeight;
    const auto title = tokens::type::sectionTitle.lineHeight;
    const auto id = [this](const juce::String& suffix) { return fields_.placed(section_ + " " + suffix); };
    const auto knobs = knobHeight(id("Wavetable Position") != nullptr ? id("Wavetable Position") : id("Noise Width"));
    const auto cell = tokens::editor::knobDiameter;
    const auto dial = tokens::size::compactKnobDiameter;

    // The MORE button sits at the top right, above the groups.
    const auto button = moreButton_.preferredWidth(tokens::space::sm);
    moreHelp_.setBounds(getWidth() - pad - button, tokens::editor::selectionAccent + pad / 2, button, line);

    // Wavetable: the display at the left, then one row of six controls under the group title.
    const auto group = local(canvas::wavetableGroup);
    wavetable_.setBounds(group);
    wavetableDisplay_.setBounds(local(canvas::wavetableDisplay) - group.getPosition());
    auto controls = wavetable_.getLocalBounds().reduced(pad).withLeft(wavetableDisplay_.getRight() + gap);
    controls.removeFromTop(title);
    const auto top = controls.getCentreY() - knobs / 2;
    // The dials sit at one equal pitch. The first and last captions touch the ends of the row, so the long
    // Symmetry caption has room between its neighbours and is not clipped.
    const std::pair<const char*, const char*> cells[] { { "Wavetable Position", "WT Pos" },
                                                        { "Wavetable Morph", "MORPH" },
                                                        { "Wavetable Detune", "Detune" },
                                                        { "Wavetable Unison", "Unison" },
                                                        { "Wavetable Symmetry", "Symmetry" },
                                                        { "Wavetable Stereo Spread", "Spread" } };
    constexpr auto count = static_cast<int>(std::size(cells));
    int widths[count] {};
    for (int i = 0; i < count; ++i)
        widths[i] = std::max(dial, static_cast<int>(std::ceil(textWidth(cells[i].second, tokens::type::caption))));
    const auto first = controls.getX() + widths[0] / 2.0f;
    const auto pitch = (controls.getWidth() - widths[0] / 2.0f - widths[count - 1] / 2.0f) / (count - 1);
    for (int i = 0; i < count; ++i)
    {
        const auto centre = juce::roundToInt(first + pitch * static_cast<float>(i));
        // A cell is one pitch wide and stays in the row. A wider caption gets its full width.
        const auto room = std::min({ juce::roundToInt(pitch) / 2, centre - controls.getX(), controls.getRight() - centre });
        const auto width = std::max(room * 2, widths[i]);
        if (auto* control = id(cells[i].first))
        {
            // MORPH is a switch at the height of the dials. The panel draws its caption under it.
            if (i == 1)
                control->setBounds(juce::Rectangle<int>(centre - width / 2, top, width, dial)
                                       .withSizeKeepingCentre(tokens::size::switchWidth, tokens::size::switchHeight));
            else
                control->setBounds(centre - width / 2, top, width, knobs);
        }
    }

    // FM and RING MOD: a title, then the selectors and the amount knobs on one line.
    const auto row = [&](juce::Component& box, canvas::Bounds bounds,
                         std::vector<std::pair<juce::Component*, int>> items)
    {
        const auto area = local(bounds);
        box.setBounds(area);
        auto inner = box.getLocalBounds().reduced(pad);
        inner.removeFromTop(title + gap);
        const auto knobTop = inner.getCentreY() - knobs / 2;
        placeRow(items, inner.withY(knobTop), knobs);
        // A selector sits at the height of the dial centre.
        for (auto& [component, itemWidth] : items)
            if (component != nullptr && itemWidth == 0)
                component->setBounds(component->getBounds().withY(knobTop + dial / 2 - line / 2).withHeight(line));
    };
    row(fm_, canvas::fmGroup,
        { { id("FM Modulator 1"), 0 }, { id("FM Source Amount 1"), cell }, { id("FM Modulator 2"), 0 },
          { id("FM Source Amount 2"), cell } });
    row(ringMod_, canvas::ringModGroup, { { id("Ring Mod Source"), 0 }, { id("Ring Mod Amount"), cell } });

    // Noise: a title, the display at the left, and the type, Width, and Density at the right.
    noise_.setBounds(local(canvas::sourceDisplay));
    auto noise = noise_.getLocalBounds().reduced(pad);
    noise.removeFromTop(title + gap);
    auto column = noise.removeFromRight(cell * 2 + gap * 3);
    noiseDisplay_.setBounds(noise.withTrimmedRight(gap));
    if (auto* type = id("Noise Type"))
        type->setBounds(column.removeFromTop(line));
    column.removeFromTop(gap * 2);
    placeRow({ { id("Noise Width"), cell }, { id("Noise Density"), cell } }, column.withHeight(knobs), knobs);

    // Sampler and Granular: the display at the top with the content name at its lower right, as in Equator2. A Sampler
    // source shows its two fields in one row under a tall display. A Granular source shows a short display and three
    // control columns.
    sample_.setBounds(local(canvas::sourceDisplay));
    {
        const auto inGroup = [this](canvas::Bounds bounds) { return local(bounds) - sample_.getPosition(); };
        if (kind_ == SourceKind::Granular)
        {
            sampleDisplay_.setBounds(inGroup(canvas::granularDisplay).reduced(pad));
            const auto columns = inGroup(canvas::granularLeft).getUnion(inGroup(canvas::granularRight));
            granular_.setBounds(columns);
            sampler_.setBounds({});
            layoutGranular(knobs);
        }
        else
        {
            sampleDisplay_.setBounds(inGroup(canvas::samplerDisplay).reduced(pad));
            sampler_.setBounds(inGroup(canvas::samplerControls));
            granular_.setBounds({});
            // The caption of the switch sits above it, so the row is one caption taller than the knob.
            const auto rowHeight = knobs + tokens::type::caption.lineHeight;
            const auto boost = static_cast<int>(std::ceil(textWidth(boostCaption, tokens::type::caption)));
            const auto offsetWidth = std::max(cell, static_cast<int>(std::ceil(textWidth("Start Offset", tokens::type::caption))));
            auto samplerRow = sampler_.getLocalBounds().withSizeKeepingCentre(offsetWidth + gap * 4 + boost, rowHeight);
            if (auto* offset = id("Sampler Start Offset"))
                offset->setBounds(samplerRow.removeFromLeft(offsetWidth).withTrimmedTop(rowHeight - knobs));
            samplerRow.removeFromLeft(gap * 4);
            if (auto* toggle = id("Sampler Normalisation Gain"))
                toggle->setBounds(samplerRow.withTrimmedTop(tokens::type::caption.lineHeight + tokens::space::xs)
                                      .withHeight(tokens::size::switchHeight)
                                      .withSizeKeepingCentre(tokens::size::switchWidth, tokens::size::switchHeight));
        }
        const auto display = sampleDisplay_.getBounds().reduced(tokens::space::sm, tokens::space::xs);
        contentLine_.setBounds(display.withTrimmedLeft(display.getWidth() / 2)
                                   .removeFromBottom(tokens::type::detail.lineHeight));
    }

    // Read-only: the type, the content, and the badge on the top line, the display, and the reason on the bottom line.
    readOnly_.setBounds(local(canvas::sourceDisplay));
    auto stored = readOnly_.getLocalBounds().reduced(pad);
    auto firstLine = stored.removeFromTop(line).withTrimmedRight(button + gap);
    const auto badge = readOnlyBadge_.preferredWidth();
    placeRow({ { id("Type"), cell * 2 }, { contentClip_.get(), 0 }, { &readOnlyBadge_, badge } }, firstLine, line);
    reason_.setBounds(stored.removeFromBottom(title));
    stored.removeFromTop(gap);
    stored.removeFromBottom(gap);
    readOnlyDisplay_.setBounds(stored + readOnly_.getPosition());
    filter_.setBounds(kind_ == SourceKind::Wavetable ? local(canvas::sourceFilter) : local(canvas::displaySourceFilter));

    moreView_->setBounds(getLocalBounds().withTrimmedTop(moreHelp_.getBottom() + gap));
    moreView_->relayout();
}

void SourcePanel::layoutGranular(int knobs)
{
    const auto id = [this](const juce::String& suffix) { return fields_.placed(section_ + " Granular " + suffix); };
    const auto column = [this](canvas::Bounds bounds)
    { return local(bounds) - sample_.getPosition() - granular_.getPosition(); };
    // Three rows in each column. A slot is one row of a column, or one third of a row of the middle column.
    const auto rows = [](juce::Rectangle<int> area)
    {
        const auto height = area.getHeight() / 3;
        return std::array<juce::Rectangle<int>, 3> { area.removeFromTop(height), area.removeFromTop(height), area };
    };
    const auto thirds = [](juce::Rectangle<int> row)
    {
        const auto width = row.getWidth() / 3;
        return std::array<juce::Rectangle<int>, 3> { row.removeFromLeft(width), row.removeFromLeft(width), row };
    };
    const auto knob = [knobs](juce::Component* control, juce::Rectangle<int> slot)
    {
        if (control != nullptr)
            control->setBounds(slot.withSizeKeepingCentre(slot.getWidth(), knobs));
    };
    // A switch or a segment strip sits under its caption, which the panel draws.
    const auto captioned = [](juce::Component* control, juce::Rectangle<int> slot, int width, int height)
    {
        if (control == nullptr)
            return;
        const auto caption = tokens::type::caption.lineHeight + tokens::space::xs;
        auto block = slot.withSizeKeepingCentre(slot.getWidth(), caption + height);
        block.removeFromTop(caption);
        control->setBounds(block.withSizeKeepingCentre(width, height));
    };

    const auto left = rows(column(canvas::granularLeft).reduced(tokens::editor::panelPaddingX, 0));
    knob(id("Sampler Index"), left[0]);
    captioned(id("Note or Index"), left[1], left[1].getWidth() - tokens::space::md * 2,
              tokens::size::compactControlHeight);
    knob(id("Grain Direction"), left[2]);

    const auto middle = rows(column(canvas::granularMiddle));
    const auto scan = thirds(middle[0]);
    knob(id("Scan Rate"), scan[0]);
    knob(id("Position"), scan[1]);
    knob(id("Start Position Random Depth"), scan[2]);
    const auto rate = thirds(middle[1]);
    knob(id("Rate"), rate[0]);
    captioned(id("BPM Sync Enabled"), rate[1], tokens::size::switchWidth, tokens::size::switchHeight);
    knob(id("Grain Size"), rate[2]);
    const auto shape = thirds(middle[2]);
    knob(id("Grain Shape"), shape[0]);
    // The preview sits at the height of the dials beside it.
    const auto dialCentre = shape[0].getCentreY() - knobs / 2 + tokens::size::compactKnobDiameter / 2;
    grainShape_.setBounds(juce::Rectangle<int>(canvas::grainShapeWidth, canvas::grainShapeHeight)
                              .withCentre({ shape[1].getCentreX(), dialCentre }));
    knob(id("Grain Tilt"), shape[2]);

    const auto right = rows(column(canvas::granularRight).reduced(tokens::editor::panelPaddingX, 0));
    knob(id("Stereo Width"), right[0]);
    captioned(id("Update Grain Pitch"), right[1], tokens::size::switchWidth, tokens::size::switchHeight);
    knob(id("Pitch Random Depth"), right[2]);
}

void SourcePanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    const auto off = isPoweredOff();
    const auto ink = colour(model_.enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);
    const auto surface = [&graphics, off](const juce::Component& group)
    {
        const auto area = group.getBounds().toFloat();
        graphics.setColour(colour(off ? tokens::colour::inactivePanel : tokens::colour::panel));
        graphics.fillRoundedRectangle(area, tokens::size::tileRadius);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::tileRadius,
                                      tokens::size::hairline);
    };
    const auto caption = [&](const juce::Component& group, const juce::String& text, int left)
    {
        const auto area = group.getBounds().reduced(tokens::editor::panelPaddingX).withTrimmedLeft(left);
        drawText(graphics, text, area.withHeight(tokens::type::sectionTitle.lineHeight), tokens::type::sectionTitle, ink);
    };

    for (const auto* group : { &wavetable_, &fm_, &ringMod_, &noise_, &sample_, &readOnly_ })
        if (group->isVisible())
            surface(*group);

    if (wavetable_.isVisible())
    {
        caption(wavetable_, "WAVETABLE", wavetableDisplay_.getRight());
        caption(fm_, "FM", 0);
        caption(ringMod_, "RING MOD", 0);
        if (const auto* morph = fields_.placed(section_ + " Wavetable Morph"); morph != nullptr && morph->isVisible())
        {
            const auto area = morph->getBounds() + wavetable_.getPosition();
            drawText(graphics, "MORPH",
                     juce::Rectangle<int>(area.getX() - tokens::space::md, area.getBottom() + tokens::space::sm,
                                          area.getWidth() + tokens::space::md * 2, tokens::type::caption.lineHeight),
                     tokens::type::caption, ink, juce::Justification::centred);
        }
    }

    if (noise_.isVisible())
        caption(noise_, "NOISE", 0);
    // The caption of a switch or a segment strip sits centred above it.
    const auto above = [&](const juce::String& suffix, const juce::String& text)
    {
        const auto* control = fields_.placed(section_ + " " + suffix);
        for (auto* part = control; part != nullptr && part != this; part = part->getParentComponent())
            if (!part->isVisible())
                return;
        if (control == nullptr)
            return;
        const auto area = getLocalArea(control->getParentComponent(), control->getBounds());
        drawText(graphics, text,
                 juce::Rectangle<int>(area.getCentreX() - getWidth() / 2,
                                      area.getY() - tokens::space::xs - tokens::type::caption.lineHeight, getWidth(),
                                      tokens::type::caption.lineHeight),
                 tokens::type::caption, ink, juce::Justification::centred);
    };
    above("Sampler Normalisation Gain", boostCaption);
    above("Granular Note or Index", "MODE");
    above("Granular BPM Sync Enabled", "SYNC");
    above("Granular Update Grain Pitch", "UPDATE PITCH");

    // Hairlines part the Granular display and its three columns, as in Equator2.
    if (granular_.isVisible() && sample_.isVisible())
    {
        graphics.setColour(colour(tokens::colour::hairline));
        const auto columns = getLocalArea(&sample_, granular_.getBounds()).toFloat();
        graphics.fillRect(columns.withHeight(tokens::size::hairline));
        for (const auto bounds : { canvas::granularMiddle, canvas::granularRight })
            graphics.fillRect(columns.withX(static_cast<float>(local(bounds).getX()) - tokens::size::hairline)
                                  .withWidth(tokens::size::hairline));
    }

    // The accent line marks the top of the center while a source is expanded.
    graphics.setColour(colour(tokens::colour::primaryInk));
    graphics.fillRect(getLocalBounds().removeFromTop(tokens::editor::selectionAccent));
}

juce::Range<double> SourcePanel::grainWindow() const
{
    if (kind_ != SourceKind::Granular)
        return {};
    // Each grain starts a random amount up to Rnd. Pos. to each side of Position. The engine uses the same limits.
    const auto position = juce::jlimit(0.0, 1.0, storedRaw(model_.values, section_ + " Granular Position", 0.0));
    const auto random = juce::jlimit(0.0, 1.0,
                                     storedRaw(model_.values, section_ + " Granular Start Position Random Depth", 0.1));
    return { std::max(0.0, position - random), std::min(1.0, position + random) };
}

void SourcePanel::paintOverChildren(juce::Graphics& graphics)
{
    paintSampleRange(graphics);
    if (isPoweredOff())
    {
        // The local filter draws its own veil when both power switches are off.
        if (!moreOpen_)
        {
            if (filter_.poweredOff())
                graphics.excludeClipRegion(filter_.getBounds());
            else if (const auto* power = filter_.control(filter_.prefix() + "Enabled"))
                graphics.excludeClipRegion(getLocalArea(power, power->getLocalBounds()));
        }
        graphics.fillAll(colour(tokens::colour::inactiveVeil));
    }
}

void SourcePanel::paintSampleRange(juce::Graphics& graphics)
{
    if (!sample_.isVisible() || !sampleDisplay_.isVisible())
        return;
    const auto plot = getLocalArea(&sampleDisplay_, sampleDisplay_.plotBounds());
    const auto x = [&plot](double position)
    { return plot.getX() + plot.getWidth() * static_cast<float>(juce::jlimit(0.0, 1.0, position)); };
    const auto dimmed = !model_.enabled || isPoweredOff();

    if (kind_ == SourceKind::Granular)
    {
        // The grain window covers the part of the sample where grains can start, as in Equator2.
        const auto window = grainWindow();
        const auto left = x(window.getStart());
        const auto width = std::max(x(window.getEnd()) - left, tokens::size::hairline * 2.0f);
        graphics.setColour(colour(tokens::colour::grainWindow));
        graphics.fillRect(plot.withX(left).withWidth(width));
    }
    else if (kind_ == SourceKind::Sampler)
    {
        // The line marks Start Offset, where each note starts in the sample.
        const auto offset = storedRaw(model_.values, section_ + " Sampler Start Offset", 0.0);
        graphics.setColour(colour(dimmed ? tokens::colour::disabledInk : tokens::colour::secondaryInk));
        graphics.fillRect(plot.withX(x(offset)).withWidth(tokens::size::hairline));
    }
}
} // namespace solstice::ui
