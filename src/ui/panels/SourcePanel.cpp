#include "panels/SourcePanel.h"

#include "panels/ControlFactory.h"
#include "panels/SourceCard.h"
#include "theme/SolsticeTheme.h"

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

// The stored source types that have their own fields in the catalog.
constexpr const char* storedTypes[] { "Noise", "Sampler", "Granular" };

// The grid labels drop the source type and the unit words, for example "Rate" for "Granular Rate".
ControlLabel sampleLabel(const juce::String& type)
{
    return [type](const ControlSpec& spec)
    {
        return specText(spec.label)
            .replace(type + " ", "")
            .replace(" Gain", "")
            .replace(" Enabled", "")
            .replace("Start Position", "Start")
            .replace(" Depth", "");
    };
}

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

    // The sample group shows the stored fields of the Granular type. sourceTypeControls gives a spec for each field of
    // Source N. The other leftover fields go to MORE. The mixer sends are on ROUTING.
    const auto forward = [this](const ControlEvent& event) { send(event); };
    const auto typeControls = [valid, source](const char* type)
    {
        return valid ? sourceTypeControls(source, type) : std::vector<const ControlSpec*> {};
    };
    granularGrid_ = std::make_unique<SchemaControlGrid>(typeControls("Granular"), forward, sampleLabel("Granular"));

    granularView_ = std::make_unique<ScrollPanel>(*granularGrid_,
                                                  [this](int width) { return granularGrid_->heightForWidth(width); });
    contentLine_.setName("Content name");
    sample_.addAndMakeVisible(contentLine_);
    sample_.addAndMakeVisible(sampleDisplay_);
    sample_.addAndMakeVisible(sampleHelp_);
    sampler_.setInterceptsMouseClicks(false, true);
    sample_.addChildComponent(sampler_);
    sample_.addChildComponent(*granularView_);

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

    granularGrid_->setValues(model_.values, model_.enabled);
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
        shown.readOnly = true;
        shown.enabled = model_.enabled && !off;
        graph.setModel(std::move(shown));
    };
    display(wavetableDisplay_, "Wavetable Display", "Waveform");
    display(noiseDisplay_, "Noise Display", "Noise waveform");
    display(sampleDisplay_, "Sample Display", "Sample waveform");
    display(readOnlyDisplay_, "Stored Display", "Source waveform");
    contentLine_.setText(model_.contentName);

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
    granularView_->setVisible(kind_ == SourceKind::Granular);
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

    if (auto* found = granularGrid_->control(schemaId))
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

    // Sampler and Granular: the title and the content name on the top line. A Sampler source shows the display across
    // the group and its two stored fields in one row under it, as in Equator2. A Granular source has more fields, so
    // they go under a short display and scroll if they need more height.
    sample_.setBounds(local(canvas::sourceDisplay));
    {
        auto area = sample_.getLocalBounds().reduced(pad);
        const auto heading = kind_ == SourceKind::Granular ? "GRANULAR" : "SAMPLER";
        const auto headingWidth = static_cast<int>(std::ceil(textWidth(heading, tokens::type::sectionTitle)));
        contentLine_.setBounds(area.removeFromTop(title).withTrimmedLeft(headingWidth + gap * 2).withTrimmedRight(button + gap));
        area.removeFromTop(gap);
        if (kind_ == SourceKind::Granular)
        {
            const auto split = local(canvas::granularDisplay).getBottom() - sample_.getY();
            sampleDisplay_.setBounds(area.withBottom(split - pad));
            granularView_->setBounds(area.withTop(split));
            sampler_.setBounds({});
        }
        else
        {
            // The caption of the switch sits above it, so the row is one caption taller than the knob.
            const auto rowHeight = knobs + tokens::type::caption.lineHeight;
            sampler_.setBounds(area.removeFromBottom(rowHeight));
            sampleDisplay_.setBounds(area.withTrimmedBottom(gap));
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
            granularView_->setBounds({});
        }
        granularView_->relayout();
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

void SourcePanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::window));

    // A powered-off source draws its groups as one dimmed unit: the well surface and the disabled ink.
    const auto off = isPoweredOff();
    const auto ink = colour(model_.enabled && !off ? tokens::colour::secondaryInk : tokens::colour::disabledInk);
    const auto surface = [&graphics, off](const juce::Component& group)
    {
        const auto area = group.getBounds().toFloat();
        graphics.setColour(colour(off ? tokens::colour::controlWell : tokens::colour::panel));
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
    if (sample_.isVisible())
        caption(sample_, kind_ == SourceKind::Granular ? "GRANULAR" : "SAMPLER", 0);
    if (const auto* boost = fields_.placed(section_ + " Sampler Normalisation Gain");
        boost != nullptr && sampler_.isVisible() && boost->isVisible())
    {
        const auto area = getLocalArea(&sampler_, boost->getBounds());
        drawText(graphics, boostCaption,
                 juce::Rectangle<int>(area.getCentreX() - getWidth() / 2, area.getY() - tokens::space::xs - tokens::type::caption.lineHeight,
                                      getWidth(), tokens::type::caption.lineHeight),
                 tokens::type::caption, ink, juce::Justification::centred);
    }

    // The accent line marks the top of the center while a source is expanded.
    graphics.setColour(colour(tokens::colour::primaryInk));
    graphics.fillRect(getLocalBounds().removeFromTop(tokens::editor::selectionAccent));
}
} // namespace solstice::ui
