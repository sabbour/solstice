#include "panels/MidiSettingsPanel.h"

#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
const juce::String titleText { "MIDI SETTINGS" };
const juce::String zoneOptions[] { "Lower", "Upper" };
const juce::String mpeOffReason { "MPE is off, so each input channel plays." };
const juce::String mpeOffAction { "Turn on MPE to set the zone and the member channels." };

constexpr int padding { tokens::space::tilePaddingX };
constexpr int rowHeight { tokens::size::compactControlHeight };

juce::StringArray channelCounts()
{
    juce::StringArray counts;
    for (auto count = 1; count <= 15; ++count)
        counts.add(juce::String(count));
    return counts;
}

// The help of a selector gives the shown choice and the full choice list.
std::optional<HelpModel> selectorHelp(std::string_view id, const juce::StringArray& options, int selected,
                                      std::vector<HelpNotice> notices)
{
    auto help = catalogHelp(id, options[selected], std::move(notices));
    if (help.has_value())
        help->domain = HelpChoices { options };
    return help;
}
} // namespace

MidiSettingsPanel::MidiSettingsPanel()
{
    setTitle("MIDI Settings");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    mpe_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeEnabled, 0, {}, event.value >= 0.5 });
    });
    zone_.setOptions({ zoneOptions[0], zoneOptions[1] });
    zone_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeZone, juce::roundToInt(event.value), {}, false });
    });
    channels_.setOptions(channelCounts());
    channels_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeChannels, juce::roundToInt(event.value), {}, false });
    });
    connectTuningSelectors(tuningMode_, maqamProfile_, maqamTonic_, [this](const AudioMidiAction& action) { send(action); });
    reset_.onClick = [this] { send({ AudioMidiAction::Kind::ResetDefaults, 0, {}, false }); };
    done_.onClick = [this] { send({ AudioMidiAction::Kind::Done, 0, {}, false }); };
    for (auto* button : { &reset_, &done_ })
        button->setCompact(true);
    attachHelp(reset_, catalogHelp("midi-settings.reset"));
    attachHelp(done_, catalogHelp("midi-settings.done"));

    auto order = 1;
    // The profile and tonic follow the mode in the Tab order. setModel shows them only in Maqam.
    for (auto* control : std::initializer_list<juce::Component*> { &mpe_, &zone_, &channels_, &tuningMode_, &maqamProfile_,
                                                                    &maqamTonic_, &reset_, &done_ })
    {
        control->setExplicitFocusOrder(order++);
        addAndMakeVisible(control);
    }
    setModel({});
}

MidiSettingsPanel::~MidiSettingsPanel() = default;

std::optional<HelpModel> MidiSettingsPanel::helpModel() const
{
    return catalogHelp("dialog.midi-settings");
}

void MidiSettingsPanel::setModel(const MidiSettingsModel& settings)
{
    const auto relayout = (settings.tuning.mode == TuningModeChoice::Maqam) != (model_.tuning.mode == TuningModeChoice::Maqam);
    model_ = settings;
    const auto& model = model_.mpe;

    ControlModel mpe;
    mpe.id = "midi.mpe";
    mpe.label = "MPE";
    mpe.value = model.enabled ? 1.0 : 0.0;
    mpe.step = 1.0;
    mpe.compact = true;
    mpe.help = catalogHelp("midi.mpe", juce::String(model.enabled ? "On" : "Off"));
    mpe_.setModel(mpe);
    std::vector<HelpNotice> mpeOff;
    if (!model.enabled)
        mpeOff.push_back({ HelpNoticeKind::DisabledDependency, mpeOffReason, mpeOffAction });

    ControlModel zone;
    zone.id = "midi.mpeZone";
    zone.label = "Zone";
    zone.maximum = 1.0;
    zone.step = 1.0;
    zone.value = model.upperZone ? 1.0 : 0.0;
    zone.compact = true;
    zone.enabled = model.enabled;
    zone.help = selectorHelp("midi.mpeZone", { zoneOptions[0], zoneOptions[1] }, model.upperZone ? 1 : 0, mpeOff);
    zone_.setModel(zone);

    ControlModel channels;
    channels.id = "midi.mpeMemberChannels";
    channels.label = "Member channels";
    channels.maximum = 14.0;
    channels.step = 1.0;
    channels.value = juce::jlimit(1, 15, model.memberChannels) - 1;
    channels.compact = true;
    channels.enabled = model.enabled;
    channels.help = selectorHelp("midi.mpeMemberChannels", channelCounts(), juce::roundToInt(channels.value), mpeOff);
    channels_.setModel(channels);
    showTuningSelectors(tuningMode_, maqamProfile_, maqamTonic_, model_.tuning);
    if (relayout)
        resized();
    repaint();
}

void MidiSettingsPanel::setActionCallback(std::function<void(const AudioMidiAction&)> callback)
{
    callback_ = std::move(callback);
}

void MidiSettingsPanel::send(AudioMidiAction action)
{
    if (callback_)
        callback_(action);
}

std::vector<juce::Component*> MidiSettingsPanel::controls()
{
    std::vector<juce::Component*> result { &mpe_, &zone_, &channels_, &tuningMode_ };
    if (model_.tuning.mode == TuningModeChoice::Maqam)
    {
        result.push_back(&maqamProfile_);
        result.push_back(&maqamTonic_);
    }
    result.push_back(&reset_);
    result.push_back(&done_);
    return result;
}

int MidiSettingsPanel::cardHeight() const
{
    const auto selectorRow = zone_.preferredHeight();
    const auto tuningRows = model_.tuning.mode == TuningModeChoice::Maqam ? selectorRow * 2 + tokens::space::sm : selectorRow;
    return padding + tokens::type::sectionTitle.lineHeight + tokens::space::md + selectorRow
         + tokens::space::sm + tuningRows + tokens::space::md * 2 + rowHeight + padding;
}

juce::Rectangle<int> MidiSettingsPanel::cardBounds() const
{
    return getLocalBounds().withSizeKeepingCentre(tokens::canvas::dialogWidth, cardHeight());
}

void MidiSettingsPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
    const auto card = cardBounds();
    drawTileFrame(graphics, card.toFloat());

    auto area = card.reduced(padding);
    drawText(graphics, titleText, area.removeFromTop(tokens::type::sectionTitle.lineHeight), tokens::type::sectionTitle);
    drawTuningNotes(graphics, model_.tuning, tuningMode_, maqamTonic_, area.getRight());
    if (tuningFocus_.shows(*this))
        drawFocusRing(graphics, tuningNoteBounds(tuningMode_, area.getRight()).toFloat(), false);

    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(juce::Rectangle<float>(static_cast<float>(area.getX()),
                                             static_cast<float>(done_.getY() - tokens::space::md),
                                             static_cast<float>(area.getWidth()), tokens::size::hairline));
}

void MidiSettingsPanel::resized()
{
    auto area = cardBounds().reduced(padding);
    area.removeFromTop(tokens::type::sectionTitle.lineHeight + tokens::space::md);

    // The MPE switch sits on the line of the selector boxes, under their labels.
    auto layout = area.removeFromTop(zone_.preferredHeight());
    const auto third = (layout.getWidth() - tokens::space::md * 2) / 3;
    const auto boxTop = layout.getY() + tokens::type::controlLabel.lineHeight + tokens::space::xs;
    mpe_.setBounds(layout.removeFromLeft(third).withY(boxTop).withHeight(mpe_.preferredHeight()));
    layout.removeFromLeft(tokens::space::md);
    zone_.setBounds(layout.removeFromLeft(third));
    layout.removeFromLeft(tokens::space::md);
    channels_.setBounds(layout);
    area.removeFromTop(tokens::space::sm);
    // Tuning applies in Standard and MPE modes, so it has its own line under the MPE layout.
    layoutTuningSelectors(area, third, tuningMode_, maqamProfile_, maqamTonic_);

    auto buttons = cardBounds().reduced(padding).removeFromBottom(rowHeight);
    reset_.setBounds(buttons.removeFromLeft(reset_.preferredWidth(tokens::space::md)));
    done_.setBounds(buttons.removeFromRight(juce::jmax(done_.preferredWidth(tokens::space::md), tokens::size::controlColumn)));
}

bool MidiSettingsPanel::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send({ AudioMidiAction::Kind::Done, 0, {}, false });
        return true;
    }
    return tuningFocus_.keyPressed(*this, key);
}

juce::Component& MidiSettingsPanel::tuningFocusTarget()
{
    return tuningFocus_.target(*this, tuningMode_, model_.tuning);
}

void MidiSettingsPanel::focusGained(FocusChangeType)
{
    repaint();
}

void MidiSettingsPanel::focusLost(FocusChangeType)
{
    tuningFocus_.focusLost(*this);
}
} // namespace solstice::ui
