#include "editor/PerformanceFixture.h"

#include "components/ComboBox.h"
#include "components/HorizontalSlider.h"
#include "components/IconButton.h"
#include "components/Knob.h"
#include "components/PianoKeyboard.h"
#include "components/SectionTile.h"
#include "components/SegmentedSelector.h"
#include "components/Stepper.h"
#include "components/TabButton.h"
#include "components/Toggle.h"
#include "components/VerticalSlider.h"
#include "components/XyPad.h"
#include "theme/SolsticeTheme.h"

#include <array>
#include <cmath>

namespace solstice::gallery::editor
{
namespace
{
namespace tokens = ui::tokens;

constexpr int arpPositions { 24 };
constexpr int effectRows { 4 };
constexpr int chordDegrees { 7 };

// The header row of a module tile holds the title and compact header controls.
int headerHeight()
{
    return tokens::space::tilePaddingY * 2 + tokens::size::compactControlHeight;
}

// The y of a compact control centred on the title row of a SectionTile.
int headerControlY()
{
    return tokens::space::tilePaddingY + tokens::type::sectionTitle.lineHeight / 2 - tokens::size::compactControlHeight / 2;
}

ui::ControlModel valueModel(juce::String id, juce::String label, double value, double minimum, double maximum,
                            juce::String valueText = {})
{
    ui::ControlModel model;
    model.id = std::move(id);
    model.label = std::move(label);
    model.value = value;
    model.minimum = minimum;
    model.maximum = maximum;
    model.defaultValue = minimum;
    model.step = 1.0;
    model.valueText = std::move(valueText);
    return model;
}

ui::ControlModel choiceModel(juce::String id, juce::String label, int index, int count, juce::String valueText = {})
{
    // The page is dense, so every selector uses the compact box.
    auto model = valueModel(std::move(id), std::move(label), index, 0.0, juce::jmax(0, count - 1), std::move(valueText));
    model.compact = true;
    return model;
}

ui::ControlModel switchModel(juce::String id, juce::String label, bool on)
{
    return valueModel(std::move(id), std::move(label), on ? 1.0 : 0.0, 0.0, 1.0);
}

/** One pattern layer as the ring shows it. */
struct RingLayer
{
    int hits { 0 };
    int offset { 0 };
};

// Spreads the hits as evenly as possible over the positions, then rotates the pattern by the offset.
bool isHit(const RingLayer& layer, int position)
{
    if (layer.hits <= 0)
        return false;
    const auto index = (position - layer.offset + arpPositions) % arpPositions;
    return (index * layer.hits) % arpPositions < layer.hits;
}

/**
 * The three-layer pattern ring of the Arpeggiator. Layer 1 is the outer ring. The selected layer draws its hits in
 * primary ink. The other layers keep their hits in secondary ink, so the player sees all three patterns at once. A
 * silent layer draws only its track. The playhead marks the current position on every ring.
 */
class PatternRing final : public juce::Component
{
public:
    void set(std::array<RingLayer, 3> layers, int selected, int step)
    {
        layers_ = layers;
        selected_ = selected;
        step_ = step;
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        const auto centre = area.getCentre();
        const auto outer = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f - tokens::size::statusDot;
        const auto ringGap = static_cast<float>(tokens::space::lg + tokens::space::xs);

        graphics.setColour(ui::colour(tokens::colour::display));
        graphics.fillEllipse(juce::Rectangle<float>(outer * 2.0f, outer * 2.0f).withCentre(centre).expanded(tokens::size::statusDot));

        const auto angleFor = [](int position)
        { return juce::MathConstants<float>::twoPi * static_cast<float>(position) / static_cast<float>(arpPositions); };
        const auto pointFor = [centre](float radius, float angle)
        { return centre.getPointOnCircumference(radius, angle); };

        // The playhead runs from the inner ring to past the outer ring.
        const auto playhead = angleFor(step_);
        graphics.setColour(ui::colour(tokens::colour::caption));
        graphics.drawLine(juce::Line<float>(pointFor(outer - ringGap * 2.0f - tokens::size::statusDot, playhead),
                                            pointFor(outer + tokens::size::statusDot, playhead)),
                          tokens::size::hairline);

        for (int layer = 2; layer >= 0; --layer)
        {
            const auto radius = outer - ringGap * static_cast<float>(layer);
            const auto selected = layer == selected_;
            const auto& pattern = layers_[static_cast<std::size_t>(layer)];

            graphics.setColour(ui::colour(selected ? tokens::colour::activeTrack : tokens::colour::hairline));
            graphics.drawEllipse(juce::Rectangle<float>(radius * 2.0f, radius * 2.0f).withCentre(centre),
                                 selected ? tokens::size::indicatorWidth : tokens::size::hairline);

            if (pattern.hits == 0)
                continue;

            for (int position = 0; position < arpPositions; ++position)
            {
                const auto point = pointFor(radius, angleFor(position));
                if (!isHit(pattern, position))
                {
                    const auto rest = tokens::size::indicatorWidth * 2.0f;
                    graphics.setColour(ui::colour(tokens::colour::raisedControl));
                    graphics.fillEllipse(juce::Rectangle<float>(rest, rest).withCentre(point));
                    continue;
                }

                const auto diameter = selected ? tokens::size::graphNodeDiameter : tokens::size::graphNodeDiameter * 0.5f;
                graphics.setColour(ui::colour(selected ? tokens::colour::primaryInk : tokens::colour::secondaryInk));
                graphics.fillEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(point));

                // The current hit of the selected layer gets a ring, so the step does not rely on color.
                if (selected && position == step_)
                {
                    graphics.setColour(ui::colour(tokens::colour::primaryInk));
                    graphics.drawEllipse(juce::Rectangle<float>(diameter, diameter).withCentre(point).expanded(tokens::size::focusRingOffset * 2.0f),
                                         tokens::size::indicatorWidth);
                }
            }
        }

        const auto& shown = layers_[static_cast<std::size_t>(selected_)];
        auto text = juce::Rectangle<int>(juce::roundToInt(outer), tokens::type::pageTitle.lineHeight + tokens::type::caption.lineHeight * 2)
                        .withCentre(centre.roundToInt());
        ui::drawText(graphics, juce::String(shown.hits), text.removeFromTop(tokens::type::pageTitle.lineHeight),
                     tokens::type::pageTitle, juce::Justification::centred);
        ui::drawText(graphics, shown.hits == 0 ? "Hits, silent" : "Hits", text.removeFromTop(tokens::type::caption.lineHeight),
                     tokens::type::detail, juce::Justification::centred);
        ui::drawText(graphics, "Layer " + juce::String(selected_ + 1), text, tokens::type::caption, juce::Justification::centred);
    }

private:
    std::array<RingLayer, 3> layers_ {};
    int selected_ { 0 };
    int step_ { 0 };
};

/**
 * A module tile with a power switch at the right end of the title row. An inactive module draws the inactive veil
 * over its body. The controls keep their values under the veil.
 */
class ModuleTile : public ui::SectionTile
{
public:
    explicit ModuleTile(juce::String title) : ui::SectionTile(std::move(title))
    {
        addAndMakeVisible(power_);
    }

    void setActive(const juce::String& id, bool active)
    {
        active_ = active;
        power_.setModel(switchModel(id, active ? "On" : "Off", active));
        repaint();
    }

    bool active() const noexcept { return active_; }

    // The header area right of the title. The power switch takes its right end.
    juce::Rectangle<int> headerArea() const
    {
        return getLocalBounds()
            .reduced(tokens::space::tilePaddingX, 0)
            .withY(headerControlY())
            .withHeight(tokens::size::compactControlHeight);
    }

    juce::Rectangle<int> body() const
    {
        return getLocalBounds().withTrimmedTop(headerHeight()).reduced(tokens::space::tilePaddingX, 0).withTrimmedBottom(tokens::space::tilePaddingY);
    }

    void resized() override
    {
        power_.setBounds(headerArea().removeFromRight(powerWidth()));
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        if (active_)
            return;
        graphics.setColour(ui::colour(tokens::colour::inactiveVeil));
        graphics.fillRect(getLocalBounds().withTrimmedTop(headerHeight()).reduced(1));
    }

    static int powerWidth()
    {
        return tokens::size::switchWidth + tokens::space::sm + tokens::size::controlColumn / 3;
    }

protected:
    ui::Toggle power_;
    bool active_ { true };
};

/** One Audio Effects row: the family, the preset, the axes, and Hold. */
struct EffectRow
{
    const char* family;
    const char* preset;
    const char* x;
    const char* y;
    double padX;
    double padY;
};

constexpr std::array<EffectRow, effectRows> effectRowsFixture { { { "Filter", "Low-pass", "Cutoff", "Resonance", 0.62, 0.35 },
                                                                   { "Reverb", "Variverb", "Decay", "Damping", 0.7, 0.55 },
                                                                   { "Delay", "Fragments", "Brightness", "Speed", 0.5, 0.5 },
                                                                   { "Chorus", "Emulsion", "Intensity", "Vintage", 0.5, 0.5 } } };
} // namespace

/** The PERFORM page preview. The page owns every control. Construct and use it on the JUCE message thread. */
class PerformanceFixture::Page final : public juce::Component
{
public:
    Page()
    {
        setTitle("PERFORM");

        // The macro column: three faders and the X/Y pad, with the live macro names of the reference preset.
        addAndMakeVisible(macros_);
        const std::array<const char*, 3> macroNames { "LPF Cutoff", "LPF Res", "Pluck" };
        for (std::size_t index = 0; index < faders_.size(); ++index)
        {
            auto model = valueModel("macro." + juce::String(index + 1), macroNames[index], 0.0, 0.0, 100.0);
            model.unit = "%";
            faders_[index].setModel(model);
            macros_.addAndMakeVisible(faders_[index]);
        }
        ui::XyPadModel macroPad;
        macroPad.id = "macro.xy";
        macroPad.label = "Macro X and Y";
        macroPad.xLabel = "Driven HPF";
        macroPad.yLabel = "LPF Motion";
        macroPad.x = 0.5;
        macroPad.y = 0.5;
        macroPad.fill = true;
        macroPad_.setModel(macroPad);
        macros_.addAndMakeVisible(macroPad_);

        // The key, scale, and tempo row above the two note modules.
        root_.setOptions({ "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" });
        root_.setModel(choiceModel("chords.root", "Key", 9, 12));
        scale_.setOptions({ "Major", "Minor", "Harmonic Minor", "Pentatonic Neutral", "Pentatonic Major", "Pentatonic Minor",
                            "Blues", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian", "Whole Tone", "Arabic (a)",
                            "Arabic (b)", "Japanese", "Ryukyu", "8-Tone Spanish", "Chromatic" });
        scale_.setModel(choiceModel("chords.scale", "Scale", 1, 19));
        auto tempo = valueModel("arp.tempo", "Tempo", 120.0, 20.0, 300.0);
        tempo.unit = "BPM";
        tempo.compact = true;
        tempo_.setModel(tempo);
        clock_.setOptions({ "Sync", "Free" });
        clock_.setModel(choiceModel("arp.clock", "Clock", 0, 2));
        for (auto* control : std::initializer_list<juce::Component*> { &root_, &scale_, &tempo_, &clock_ })
            addAndMakeVisible(*control);

        // Smart Chords.
        addAndMakeVisible(chords_);
        const std::array<const char*, chordDegrees> degrees { "A", "B", "C", "D", "E", "F", "G" };
        for (std::size_t index = 0; index < shapes_.size(); ++index)
        {
            shapes_[index].setModel(valueModel("chords.shape." + juce::String(index), degrees[index], 0.0, 0.0, 1.0, "5th"));
            chords_.addAndMakeVisible(shapes_[index]);
        }
        bass_.setModel(switchModel("chords.bass", "Add Bass", true));
        invert_.setModel(switchModel("chords.invert", "Auto Invert", false));
        auto strum = valueModel("chords.strum", "Strum", 0.0, -100.0, 100.0);
        strum.unit = "%";
        strum.defaultValue = 0.0;
        strum_.setModel(strum);
        subdivision_.setOptions({ "1/2 beat" });
        subdivision_.setModel(choiceModel("chords.subdivision", "Subdivision", 0, 1));
        for (auto* control : std::initializer_list<juce::Component*> { &bass_, &invert_, &strum_, &subdivision_ })
            chords_.addAndMakeVisible(*control);

        // The Multi-Layer Arpeggiator.
        addAndMakeVisible(arp_);
        pattern_.setOptions({ "Basic Triplets" });
        collapse_.setModel({ "arp.collapse", "Collapse Arpeggiator", ui::Icon::Collapse, true });
        for (std::size_t index = 0; index < layerTabs_.size(); ++index)
            arp_.addAndMakeVisible(layerTabs_[index]);
        feel_.setOptions({ "Straight", "Dotted", "Triplet" });
        order_.setOptions({ "As played", "Up", "Down", "Up Down", "Down Up", "Up Up Down", "Down Down Up", "Random" });
        for (auto* control : std::initializer_list<juce::Component*> { &pattern_, &collapse_, &hits_, &offset_, &rate_, &octave_,
                                                                       &ring_, &feel_, &order_, &gate_, &swing_, &hold_ })
            arp_.addAndMakeVisible(*control);

        // Audio Effects.
        addAndMakeVisible(effects_);
        view_.setOptions({ "Single", "Multi" });
        effects_.addAndMakeVisible(view_);
        effects_.addAndMakeVisible(singlePad_);
        for (std::size_t index = 0; index < effectRowsFixture.size(); ++index)
        {
            const auto& row = effectRowsFixture[index];
            const auto slot = juce::String(index + 1);
            families_[index].setOptions({ "Filter", "Reverb", "Delay", "Chorus" });
            families_[index].setModel(choiceModel("fx." + slot + ".family", "Effect " + slot, static_cast<int>(index), 4));
            presets_[index].setOptions({ row.preset });
            presets_[index].setModel(choiceModel("fx." + slot + ".preset", "Preset", 0, 1));
            arrows_[index].setModel({ "fx." + slot + ".select", "Select effect " + slot, ui::Icon::ChevronLeft, true });
            for (auto* control : std::initializer_list<juce::Component*> { &families_[index], &presets_[index], &holds_[index],
                                                                           &arrows_[index], &pads_[index] })
                effects_.addAndMakeVisible(*control);
        }

        addAndMakeVisible(piano_);
    }

    void show(PerformanceView view)
    {
        const auto single = view == PerformanceView::Single;
        const auto collapsed = view == PerformanceView::Collapsed;

        chords_.setActive("chords.power", !collapsed);
        arp_.setActive("arp.power", true);
        effects_.setActive("fx.power", !collapsed);
        arpCollapsed_ = collapsed;

        // Single shows the Layer 2 edit from the spec: 12 Hits with Offset 1 marks the pattern name.
        const auto selectedLayer = single ? 1 : 0;
        layers_ = { { { 24, 0 }, { single ? 12 : 0, single ? 1 : 0 }, { 0, 0 } } };
        pattern_.setModel(choiceModel("arp.pattern", "Pattern", 0, 1, single ? "Basic Triplets*" : "Basic Triplets"));

        for (std::size_t index = 0; index < layerTabs_.size(); ++index)
            layerTabs_[index].setModel({ "arp.layer." + juce::String(index + 1), "Layer " + juce::String(index + 1), std::nullopt,
                                         static_cast<int>(index) == selectedLayer });

        const auto& layer = layers_[static_cast<std::size_t>(selectedLayer)];
        // Each dial shows its value in the cap, so the value does not need a hover.
        const auto dial = [](juce::String id, juce::String label, double value, double minimum, double maximum, juce::String text)
        {
            auto model = valueModel(std::move(id), std::move(label), value, minimum, maximum, text);
            model.capText = text;
            return model;
        };
        hits_.setModel(dial("arp.hits", "Hits", layer.hits, 0.0, 24.0, juce::String(layer.hits)));
        offset_.setModel(dial("arp.offset", "Offset", layer.offset, 0.0, 23.0, juce::String(layer.offset)));
        rate_.setModel(dial("arp.rate", "Rate", single ? 4.0 : 2.0, 0.0, 6.0, single ? "16" : "8"));
        octave_.setModel(dial("arp.octave", "Octave", 1.0, 1.0, 4.0, "1"));
        feel_.setModel(choiceModel("arp.feel", "Feel", single ? 0 : 2, 3));
        order_.setModel(choiceModel("arp.order", "Order", single ? 1 : 0, 8));
        auto gate = valueModel("arp.gate", "Gate", 50.0, 1.0, 100.0);
        gate.unit = "%";
        gate_.setModel(gate);
        auto swing = valueModel("arp.swing", "Swing", 0.0, 0.0, 100.0);
        swing.unit = "%";
        swing_.setModel(swing);
        hold_.setModel(switchModel("arp.hold", "Hold", false));
        ring_.set(layers_, selectedLayer, single ? 9 : 6);

        // In Single, A plays a Triad: with Add Bass, key 57 gives 45, 57, 60, and 64. In Multi, the 5th gives 45, 57, and 64.
        if (!collapsed)
            shapes_[0].setModel(valueModel("chords.shape.0", "A", single ? 1.0 : 0.0, 0.0, 1.0, single ? "Triad" : "5th"));

        effectsSingle_ = single;
        selectedEffect_ = 0;
        view_.setModel(choiceModel("fx.view", "View", single ? 0 : 1, 2));
        for (std::size_t index = 0; index < effectRowsFixture.size(); ++index)
        {
            const auto& row = effectRowsFixture[index];
            const auto slot = juce::String(index + 1);
            // Reverb stays held in both views. Filter is under the finger in Single.
            holds_[index].setModel(switchModel("fx." + slot + ".hold", row.family + juce::String(" Hold"), index == 1));
            ui::XyPadModel pad;
            pad.id = "fx." + slot + ".pad";
            pad.label = row.family + juce::String(" pad");
            pad.xLabel = row.x;
            pad.yLabel = row.y;
            pad.x = row.padX;
            pad.y = row.padY;
            pad.compact = true;
            pad.fill = true;
            pads_[index].setModel(pad);
            pads_[index].setVisible(!single);
            arrows_[index].setVisible(single);
            auto arrow = arrows_[index].model();
            arrow.selected = static_cast<int>(index) == selectedEffect_;
            arrows_[index].setModel(arrow);
        }

        const auto& active = effectRowsFixture[static_cast<std::size_t>(selectedEffect_)];
        ui::XyPadModel large;
        large.id = "fx.single.pad";
        large.label = active.family + juce::String(" pad");
        large.xLabel = active.x;
        large.yLabel = active.y;
        large.x = single ? 0.62 : active.padX;
        large.y = single ? 0.35 : active.padY;
        large.fill = true;
        singlePad_.setModel(large);
        singlePad_.setVisible(single);

        ui::PianoKeyboardModel piano;
        piano.id = "perform.piano";
        piano.label = "Piano";
        piano.highlightedNotes = collapsed ? std::vector<int> { 57 }
                                       : single ? std::vector<int> { 45, 57, 60, 64 } : std::vector<int> { 45, 57, 64 };
        piano_.setModel(piano);
        ui::PianoNoteFeedback held;
        held.note = 57;
        held.strike = 96;
        held.press = 54;
        piano_.setFeedback({ held });

        resized();
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(ui::colour(tokens::colour::window));
    }

    void paintOverChildren(juce::Graphics& graphics) override
    {
        // The collapsed Arpeggiator keeps its pattern name and shows that it plays.
        if (arpCollapsed_)
        {
            auto area = arp_.headerArea().translated(arp_.getX(), arp_.getY());
            area.removeFromLeft(static_cast<int>(std::ceil(ui::textWidth("ARPEGGIATOR", tokens::type::sectionTitle))) + tokens::space::xl);
            area.removeFromRight(ModuleTile::powerWidth() + tokens::space::sm + tokens::editor::headerButton + tokens::space::xl);
            const auto name = pattern_.shownText();
            ui::drawText(graphics, name, area.removeFromLeft(static_cast<int>(std::ceil(ui::textWidth(name, tokens::type::controlValue)))),
                         tokens::type::controlValue);
            area.removeFromLeft(tokens::space::xl);
            ui::drawStatusDot(graphics, area.removeFromLeft(tokens::space::md).toFloat().getCentre(), ui::StatusTone::Success);
            area.removeFromLeft(tokens::space::xs);
            ui::drawText(graphics, "Playing, Layer 1", area, tokens::type::status);
        }

        // In Single, a line joins the selected row to the large pad.
        if (effectsSingle_)
        {
            const auto row = rowBounds_[static_cast<std::size_t>(selectedEffect_)].translated(effects_.getX(), effects_.getY());
            const auto pad = singlePad_.padBounds().translated(static_cast<float>(effects_.getX() + singlePad_.getX()),
                                                               static_cast<float>(effects_.getY() + singlePad_.getY()));
            const auto y = static_cast<float>(row.getCentreY());
            graphics.setColour(ui::colour(tokens::colour::secondaryInk));
            graphics.drawLine(pad.getRight() + tokens::space::sm, y, static_cast<float>(row.getX() - tokens::space::xs), y, tokens::size::hairline);
        }
    }

    void resized() override
    {
        const auto gap = tokens::space::gutter;
        auto area = getLocalBounds().reduced(gap);

        piano_.setBounds(area.removeFromBottom(piano_.preferredHeight()));
        area.removeFromBottom(gap);

        macros_.setBounds(area.removeFromLeft(tokens::size::controlColumn * 3));
        area.removeFromLeft(gap);
        layoutMacros();

        // The key and scale sit over Smart Chords. The tempo and clock sit over the Arpeggiator.
        auto strip = area.removeFromTop(root_.preferredHeight());
        area.removeFromTop(gap);
        const auto columnWidth = (area.getWidth() - gap) / 2;
        auto chordStrip = strip.removeFromLeft(columnWidth).reduced(tokens::space::tilePaddingX, 0);
        strip.removeFromLeft(gap);
        strip = strip.reduced(tokens::space::tilePaddingX, 0);
        root_.setBounds(chordStrip.removeFromLeft(tokens::size::controlColumn));
        chordStrip.removeFromLeft(tokens::space::md);
        scale_.setBounds(chordStrip.removeFromLeft(tokens::size::controlColumn * 2));
        tempo_.setBounds(strip.removeFromLeft(tokens::size::controlColumn * 3 / 2));
        strip.removeFromLeft(tokens::space::md);
        clock_.setBounds(strip.removeFromLeft(tokens::size::controlColumn * 3 / 2));

        // The modules take the height that the Arpeggiator needs. Audio Effects takes the rest.
        const auto moduleHeight = headerHeight() + layerTabs_[0].preferredHeight() + tokens::space::lg + tokens::size::xyPad * 3 / 2
                                + tokens::space::xl + tokens::space::md + feel_.preferredHeight() + tokens::space::lg
                                + gate_.preferredHeight() + tokens::space::tilePaddingY;
        auto modules = area.removeFromTop(moduleHeight);
        area.removeFromTop(gap);
        effects_.setBounds(area);

        chords_.setBounds(modules.removeFromLeft(columnWidth));
        modules.removeFromLeft(gap);
        arp_.setBounds(arpCollapsed_ ? modules.withHeight(headerHeight()) : modules);
        layoutChords();
        layoutArp();
        layoutEffects();
    }

private:
    void layoutMacros()
    {
        auto body = macros_.contentBounds().withTrimmedTop(tokens::type::sectionTitle.lineHeight + tokens::space::lg);
        const auto faderHeight = faders_[0].preferredHeight();
        auto faders = body.removeFromTop(faderHeight);
        body.removeFromTop(tokens::space::xxl);
        const auto faderWidth = faders.getWidth() / static_cast<int>(faders_.size());
        for (auto& fader : faders_)
            fader.setBounds(faders.removeFromLeft(faderWidth));
        macroPad_.setBounds(body.withHeight(body.getWidth()));
    }

    void layoutChords()
    {
        auto body = chords_.body();
        auto footer = body.removeFromBottom(strum_.preferredHeight());
        body.removeFromBottom(tokens::space::lg);
        auto options = body.removeFromBottom(tokens::size::compactControlHeight);
        body.removeFromBottom(tokens::space::lg);

        const auto subdivisionWidth = tokens::size::controlColumn * 3 / 2;
        subdivision_.setBounds(footer.removeFromRight(subdivisionWidth));
        footer.removeFromRight(tokens::space::xl);
        strum_.setBounds(footer);

        bass_.setBounds(options.removeFromLeft(tokens::size::controlColumn * 3 / 2));
        invert_.setBounds(options.removeFromLeft(tokens::size::controlColumn * 3 / 2));

        const auto faders = body.withSizeKeepingCentre(body.getWidth(), shapes_[0].preferredHeight());
        auto column = faders;
        const auto faderWidth = column.getWidth() / chordDegrees;
        for (auto& shape : shapes_)
            shape.setBounds(column.removeFromLeft(faderWidth));
    }

    void layoutArp()
    {
        auto header = arp_.headerArea();
        header.removeFromRight(ModuleTile::powerWidth() + tokens::space::sm);
        collapse_.setBounds(header.removeFromRight(tokens::editor::headerButton)
                                .withSizeKeepingCentre(tokens::editor::headerButton, tokens::editor::headerButton));

        auto model = collapse_.model();
        model.icon = arpCollapsed_ ? ui::Icon::Expand : ui::Icon::Collapse;
        model.label = arpCollapsed_ ? "Expand Arpeggiator" : "Collapse Arpeggiator";
        collapse_.setModel(model);

        const auto expanded = !arpCollapsed_;
        for (auto* control : std::initializer_list<juce::Component*> { &pattern_, &hits_, &offset_, &rate_, &octave_, &ring_, &feel_,
                                                                       &order_, &gate_, &swing_, &hold_, &layerTabs_[0],
                                                                       &layerTabs_[1], &layerTabs_[2] })
            control->setVisible(expanded);
        if (!expanded)
            return;

        // The pattern selector sits in the title row, so the layer tabs read as its three parts.
        auto title = arp_.headerArea();
        title.removeFromLeft(static_cast<int>(std::ceil(ui::textWidth("ARPEGGIATOR", tokens::type::sectionTitle))) + tokens::space::xl);
        const auto patternTop = title.getY() - tokens::type::controlLabel.lineHeight - tokens::space::xs;
        pattern_.setBounds(title.getX(), patternTop, tokens::size::controlColumn * 2, pattern_.preferredHeight());

        auto body = arp_.body();
        auto tabs = body.removeFromTop(layerTabs_[0].preferredHeight());
        const auto tabWidth = tabs.getWidth() / static_cast<int>(layerTabs_.size());
        for (auto& tab : layerTabs_)
            tab.setBounds(tabs.removeFromLeft(tabWidth));
        body.removeFromTop(tokens::space::lg);

        auto footer = body.removeFromBottom(gate_.preferredHeight());
        body.removeFromBottom(tokens::space::lg);
        const auto footerColumn = (footer.getWidth() - tokens::space::xl * 2) / 3;
        gate_.setBounds(footer.removeFromLeft(footerColumn));
        footer.removeFromLeft(tokens::space::xl);
        swing_.setBounds(footer.removeFromLeft(footerColumn));
        footer.removeFromLeft(tokens::space::xl);
        hold_.setBounds(footer.withTrimmedTop(footer.getHeight() - hold_.preferredHeight()));

        auto selectors = body.removeFromBottom(feel_.preferredHeight());
        body.removeFromBottom(tokens::space::md);
        const auto knobColumn = tokens::size::controlColumn;
        auto left = body.removeFromLeft(knobColumn);
        auto right = body.removeFromRight(knobColumn);
        const auto knobHeight = hits_.preferredHeight();
        const auto knobsTop = left.getCentreY() - knobHeight - tokens::space::md;
        hits_.setBounds(left.withY(knobsTop).withHeight(knobHeight));
        offset_.setBounds(left.withY(knobsTop + knobHeight + tokens::space::xl).withHeight(knobHeight));
        rate_.setBounds(right.withY(knobsTop).withHeight(knobHeight));
        octave_.setBounds(right.withY(knobsTop + knobHeight + tokens::space::xl).withHeight(knobHeight));

        const auto side = juce::jmin(body.getWidth(), body.getHeight());
        ring_.setBounds(body.withSizeKeepingCentre(side, side));

        const auto selectorWidth = (body.getWidth() - tokens::space::md) / 2;
        selectors = selectors.withX(body.getX()).withWidth(body.getWidth());
        feel_.setBounds(selectors.removeFromLeft(selectorWidth));
        selectors.removeFromLeft(tokens::space::md);
        order_.setBounds(selectors);
    }

    void layoutEffects()
    {
        auto body = effects_.body();
        const auto padArea = body.removeFromLeft(body.getHeight());
        body.removeFromLeft(tokens::space::xxl + tokens::space::xl);

        singlePad_.setBounds(padArea);
        const auto cellSide = (padArea.getHeight() - tokens::space::gutter) / 2;
        for (int index = 0; index < effectRows; ++index)
        {
            const auto column = index % 2;
            const auto row = index / 2;
            pads_[static_cast<std::size_t>(index)].setBounds(padArea.getX() + column * (cellSide + tokens::space::gutter),
                                                             padArea.getY() + row * (cellSide + tokens::space::gutter),
                                                             cellSide,
                                                             cellSide);
        }

        auto rows = body;
        view_.setBounds(rows.removeFromRight(tokens::size::controlColumn * 2).withHeight(view_.preferredHeight()));
        rows.removeFromRight(tokens::space::xl);

        const auto rowHeight = families_[0].preferredHeight();
        const auto lead = tokens::editor::headerButton + tokens::space::md;
        for (std::size_t index = 0; index < effectRowsFixture.size(); ++index)
        {
            auto row = rows.removeFromTop(rowHeight);
            rows.removeFromTop(tokens::space::xs);
            const auto boxCentre = row.getBottom() - tokens::size::compactControlHeight / 2;
            rowBounds_[index] = row.withTrimmedLeft(-lead).withY(boxCentre - tokens::size::compactControlHeight / 2)
                                    .withHeight(tokens::size::compactControlHeight);
            arrows_[index].setBounds(juce::Rectangle<int>(tokens::editor::headerButton, tokens::editor::headerButton)
                                         .withCentre({ row.getX() - lead + tokens::editor::headerButton / 2, boxCentre }));
            families_[index].setBounds(row.removeFromLeft(tokens::size::controlColumn * 3 / 2));
            row.removeFromLeft(tokens::space::md);
            presets_[index].setBounds(row.removeFromLeft(tokens::size::controlColumn * 2));
            row.removeFromLeft(tokens::space::xl);
            holds_[index].setBounds(row.removeFromLeft(tokens::size::controlColumn * 2)
                                        .withTrimmedTop(row.getHeight() - holds_[index].preferredHeight() - tokens::space::xs / 2));
        }
    }

    ui::SectionTile macros_ { "Macros" };
    std::array<ui::VerticalSlider, 3> faders_;
    ui::XyPad macroPad_;

    ui::ComboBox root_;
    ui::ComboBox scale_;
    ui::Stepper tempo_;
    ui::SegmentedSelector clock_;

    ModuleTile chords_ { "Smart Chords" };
    std::array<ui::VerticalSlider, chordDegrees> shapes_;
    ui::Toggle bass_ { ui::Toggle::Style::Checkbox };
    ui::Toggle invert_ { ui::Toggle::Style::Checkbox };
    ui::HorizontalSlider strum_;
    ui::ComboBox subdivision_;

    ModuleTile arp_ { "Arpeggiator" };
    ui::ComboBox pattern_;
    ui::IconButton collapse_;
    std::array<ui::TabButton, 3> layerTabs_;
    ui::Knob hits_;
    ui::Knob offset_;
    ui::Knob rate_;
    ui::Knob octave_;
    PatternRing ring_;
    ui::ComboBox feel_;
    ui::ComboBox order_;
    ui::HorizontalSlider gate_;
    ui::HorizontalSlider swing_;
    ui::Toggle hold_;
    std::array<RingLayer, 3> layers_ {};
    bool arpCollapsed_ { false };

    ModuleTile effects_ { "Audio Effects" };
    ui::SegmentedSelector view_;
    ui::XyPad singlePad_;
    std::array<ui::ComboBox, effectRows> families_;
    std::array<ui::ComboBox, effectRows> presets_;
    std::array<ui::Toggle, effectRows> holds_;
    std::array<ui::IconButton, effectRows> arrows_;
    std::array<ui::XyPad, effectRows> pads_;
    std::array<juce::Rectangle<int>, effectRows> rowBounds_ {};
    bool effectsSingle_ { false };
    int selectedEffect_ { 0 };

    ui::PianoKeyboard piano_;
};

const std::vector<PerformanceViewEntry>& performanceViews()
{
    static const std::vector<PerformanceViewEntry> views { { "perform-multi", PerformanceView::Multi },
                                                           { "perform-single", PerformanceView::Single },
                                                           { "perform-collapsed", PerformanceView::Collapsed } };
    return views;
}

PerformanceFixture::PerformanceFixture(PerformanceView view) : page_(std::make_unique<Page>())
{
    setTitle("PERFORM");
    page_->show(view);
    shell_.setFixedCanvas(true);
    shell_.setNavigationVisible(true);
    shell_.setHostStatus({ ui::HostState::Ready, "VST3 Ready", {} });
    shell_.setPage(page_.get(), "PERFORM");
    addAndMakeVisible(shell_);
}

PerformanceFixture::~PerformanceFixture()
{
    shell_.setPage(nullptr, {});
}

int PerformanceFixture::heightForWidth(int width)
{
    return juce::roundToInt(static_cast<double>(width) * tokens::canvas::height / tokens::canvas::width);
}

void PerformanceFixture::resized()
{
    shell_.setBounds(getLocalBounds());
}
} // namespace solstice::gallery::editor
