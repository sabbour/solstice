#include "panels/AudioMidiSettings.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
struct SelectorSpec
{
    const char* id;
    const char* label;
    AudioMidiAction::Kind kind;
};

constexpr std::array<SelectorSpec, 4> selectorSpecs { {
    { "audio.driver", "Driver type", AudioMidiAction::Kind::Driver },
    { "audio.device", "Output device", AudioMidiAction::Kind::Device },
    { "audio.sampleRate", "Sample rate", AudioMidiAction::Kind::SampleRate },
    { "audio.bufferSize", "Buffer size", AudioMidiAction::Kind::BufferSize },
} };

const juce::String titleText { "AUDIO AND MIDI SETTINGS" };
const juce::String subtitleText { "Solstice plays the hosted VST3 through these devices." };
const juce::String audioTitle { "AUDIO OUTPUT" };
const juce::String midiTitle { "MIDI INPUTS" };
const juce::String noInputsText { "No MIDI inputs are connected." };
const juce::String mpeNoteText { "Each input and the piano strip use this MPE layout." };

const juce::String mpeOffReason { "MPE is off, so each input channel plays." };
const juce::String tuningAction { "Select the Solstice engine in the app menu." };
const juce::String approximationText { "50-cent approximation" };
const juce::String mpeOffAction { "Turn on MPE to set the zone and the member channels." };

constexpr int meterSegments { 30 };
constexpr int rowHeight { tokens::size::compactControlHeight };
constexpr int padding { tokens::space::tilePaddingX };

juce::String onOff(bool on)
{
    return on ? "On" : "Off";
}

// The help of a selector gives the shown choice and the full choice list.
std::optional<HelpModel> selectorHelp(std::string_view id, const juce::StringArray& options, int selected,
                                      std::vector<HelpNotice> notices)
{
    // With no options or no selection, the help names no value.
    const auto shown = juce::isPositiveAndBelow(selected, options.size()) ? std::optional<juce::String>(options[selected])
                                                                          : std::nullopt;
    auto help = catalogHelp(id, shown, std::move(notices));
    if (help.has_value())
        help->domain = HelpChoices { options };
    return help;
}
} // namespace

juce::StringArray tuningModeNames()
{
    return { "Standard", "Quarter-tone keys", "Maqam" };
}

juce::StringArray maqamProfileNames()
{
    return {
        "Rast (Upper Rast)", "Bayati (Nahawand)", "Hijaz (Rast)",
        "Suznak", "Bayati (Rast)", "Nairuz"
    };
}

juce::StringArray tonicNames()
{
    return { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

namespace
{
ControlModel settingsSelector(const char* id, const char* label, const juce::StringArray& options, int selected,
                            std::vector<HelpNotice> notices)
{
    ControlModel control;
    control.id = id;
    control.label = label;
    control.maximum = options.size() - 1;
    control.step = 1.0;
    control.value = juce::jlimit(0, options.size() - 1, selected);
    control.compact = true;
    control.help = selectorHelp(id, options, juce::roundToInt(control.value), std::move(notices));
    return control;
}
} // namespace

ControlModel tuningModeControl(const TuningModel& model)
{
    std::vector<HelpNotice> notices;
    if (!model.available && model.unavailableText.isNotEmpty())
        notices.push_back({ HelpNoticeKind::DisabledDependency, model.unavailableText, tuningAction });
    auto control = settingsSelector("midi.tuningMode", "Tuning mode", tuningModeNames(), static_cast<int>(model.mode),
                                  std::move(notices));
    control.enabled = model.available;
    return control;
}

ControlModel maqamProfileControl(const TuningModel& model)
{
    auto control = settingsSelector("midi.maqamProfile", "Maqam profile", maqamProfileNames(), model.profile, {});
    control.enabled = model.available;
    return control;
}

ControlModel maqamTonicControl(const TuningModel& model)
{
    auto control = settingsSelector("midi.maqamTonic", "Tonic", tonicNames(), model.tonic, {});
    control.enabled = model.available;
    return control;
}

void connectTuningSelectors(ComboBox& mode, ComboBox& profile, ComboBox& tonic,
                            std::function<void(const AudioMidiAction&)> send)
{
    const std::array<std::pair<ComboBox*, AudioMidiAction::Kind>, 3> selectors { {
        { &mode, AudioMidiAction::Kind::TuningMode },
        { &profile, AudioMidiAction::Kind::MaqamProfile },
        { &tonic, AudioMidiAction::Kind::MaqamTonic },
    } };
    mode.setOptions(tuningModeNames());
    profile.setOptions(maqamProfileNames());
    tonic.setOptions(tonicNames());
    for (const auto& [selector, kind] : selectors)
        selector->setEventCallback([send, kind = kind](const ControlEvent& event)
        {
            if (event.gesture == ControlGesture::Commit && send)
                send({ kind, juce::roundToInt(event.value), {}, false });
        });
}

void showTuningSelectors(ComboBox& mode, ComboBox& profile, ComboBox& tonic, const TuningModel& model)
{
    mode.setModel(tuningModeControl(model));
    profile.setModel(maqamProfileControl(model));
    tonic.setModel(maqamTonicControl(model));
    const auto maqam = model.mode == TuningModeChoice::Maqam;
    const auto hiddenFocus = !maqam && (profile.hasKeyboardFocus(true) || tonic.hasKeyboardFocus(true));
    profile.setVisible(maqam);
    tonic.setVisible(maqam);
    if (hiddenFocus && mode.isShowing())
        mode.grabKeyboardFocus();
}

void layoutTuningSelectors(juce::Rectangle<int>& area, int columnWidth, ComboBox& mode, ComboBox& profile,
                           ComboBox& tonic)
{
    mode.setBounds(area.removeFromTop(mode.preferredHeight()).withWidth(columnWidth));
    if (!profile.isVisible())
        return;
    area.removeFromTop(tokens::space::sm);
    auto row = area.removeFromTop(profile.preferredHeight());
    profile.setBounds(row.removeFromLeft(columnWidth));
    row.removeFromLeft(tokens::space::md);
    tonic.setBounds(row.removeFromLeft(columnWidth));
}

void drawTuningNotes(juce::Graphics& graphics, const TuningModel& model, const ComboBox& mode, const ComboBox& tonic,
                     int right)
{
    // Each note sits on the line of the selector box beside it, under the label line.
    const auto boxTop = [](const ComboBox& box) { return box.getY() + tokens::type::controlLabel.lineHeight + tokens::space::xs; };
    const auto boxHeight = mode.getBottom() - boxTop(mode);
    if (!model.available)
        drawText(graphics, model.unavailableText, tuningNoteBounds(mode, right), tokens::type::caption,
                 colour(tokens::colour::warning));
    if (model.mode == TuningModeChoice::Maqam && tonic.isVisible())
        drawText(graphics, approximationText,
                 juce::Rectangle<int>(tonic.getRight() + tokens::space::md, boxTop(tonic),
                                      right - tonic.getRight() - tokens::space::md, boxHeight),
                 tokens::type::caption);
}

juce::Rectangle<int> tuningNoteBounds(const ComboBox& mode, int right)
{
    const auto top = mode.getY() + tokens::type::controlLabel.lineHeight + tokens::space::xs;
    const auto left = mode.getRight() + tokens::space::md;
    return { left, top, juce::jmax(0, right - left), juce::jmax(0, mode.getBottom() - top) };
}

juce::String tuningUnavailableAction()
{
    return tuningAction;
}

// The meter draws the level of the test tone and the plugin output in lit segments.
class AudioMidiSettings::Meter final : public juce::Component, public SettableHelpTarget
{
public:
    Meter()
    {
        setTitle("Output level");
        // The meter takes the pointer only for its help. A click on it does nothing.
        setInterceptsMouseClicks(true, false);
        // The description gives the level, so the meter keeps only the help model.
        setHelpModel(catalogHelp("audio.meter"));
    }

    void setLevel(double level)
    {
        const auto lit = juce::jlimit(0, meterSegments, juce::roundToInt(level * meterSegments));
        if (lit == lit_)
            return;
        lit_ = lit;
        setDescription(juce::String(juce::roundToInt(level * 100.0)) + "%");
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto width = static_cast<float>(getWidth()) / meterSegments;
        const auto height = static_cast<float>(getHeight()) * 0.6f;
        const auto top = (static_cast<float>(getHeight()) - height) * 0.5f;
        for (auto segment = 0; segment < meterSegments; ++segment)
        {
            graphics.setColour(colour(segment < lit_ ? tokens::colour::success : tokens::colour::activeTrack));
            graphics.fillRect(juce::Rectangle<float>(static_cast<float>(segment) * width, top, width * 0.6f, height));
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::progressBar);
    }

private:
    int lit_ { -1 };
};

// One MIDI input: the checkbox with the input name and the dot for incoming notes.
struct AudioMidiSettings::InputRow
{
    Checkbox checkbox;
    bool active { false };
};

AudioMidiSettings::AudioMidiSettings() : meter_(std::make_unique<Meter>())
{
    setTitle("Audio and MIDI Settings");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    for (std::size_t index = 0; index < selectors_.size(); ++index)
        selectors_[index].setEventCallback([this, kind = selectorSpecs[index].kind](const ControlEvent& event)
        {
            if (event.gesture == ControlGesture::Commit)
                send({ kind, juce::roundToInt(event.value), {}, false });
        });
    testTone_.onClick = [this] { send({ AudioMidiAction::Kind::PlayTestTone, 0, {}, false }); };
    mpe_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeEnabled, 0, {}, event.value >= 0.5 });
    });
    zone_.setOptions({ "Lower", "Upper" });
    zone_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeZone, juce::roundToInt(event.value), {}, false });
    });
    juce::StringArray counts;
    for (auto count = 1; count <= 15; ++count)
        counts.add(juce::String(count));
    channels_.setOptions(counts);
    channels_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::MpeChannels, juce::roundToInt(event.value), {}, false });
    });
    connectTuningSelectors(tuningMode_, maqamProfile_, maqamTonic_, [this](const AudioMidiAction& action) { send(action); });
    reset_.onClick = [this] { send({ AudioMidiAction::Kind::ResetDefaults, 0, {}, false }); };
    done_.onClick = [this] { send({ AudioMidiAction::Kind::Done, 0, {}, false }); };
    for (auto* button : { &testTone_, &reset_, &prism_, &license_, &tokens_, &save_, &remove_, &audio_, &done_ })
        button->setCompact(true);
    prism_.onClick = [this] { showPrismSettings(); };
    noteModel_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            send({ AudioMidiAction::Kind::NoteModel, juce::roundToInt(event.value), {}, false });
    });
    audio_.onClick = [this] { setPrismSection(false); };
    license_.onClick = [this] { send({ AudioMidiAction::Kind::OpenMuScriptorLicense }); };
    tokens_.onClick = [this] { send({ AudioMidiAction::Kind::OpenHuggingFaceTokens }); };
    save_.onClick = [this] { saveToken(); };
    remove_.onClick = [this] { clearToken(); send({ AudioMidiAction::Kind::RemoveHuggingFaceToken }); };
    attachHelp(prism_, catalogHelp("audio.prism"));
    attachHelp(license_, catalogHelp("prism.license"));
    attachHelp(tokens_, catalogHelp("prism.tokens"));
    attachHelp(save_, catalogHelp("prism.save-token"));
    attachHelp(remove_, catalogHelp("prism.remove-token"));
    attachHelp(audio_, catalogHelp("prism.audio"));
    token_.setTitle("Hugging Face read token");
    token_.setPasswordCharacter(0x2022);
    token_.setFont(font(tokens::type::controlValue));
    token_.setJustification(juce::Justification::centredLeft);
    token_.setIndents(tokens::space::sm, 0);
    token_.setTextToShowWhenEmpty("Paste a read token", colour(tokens::colour::caption));
    token_.onTextChange = [this] { save_.setEnabled(token_.getText().trim().isNotEmpty()); };
    token_.onReturnKey = [this] { saveToken(); };
    token_.onEscapeKey = [this] { done_.onClick(); };
    save_.setEnabled(false);
    attachHelp(reset_, catalogHelp("audio.reset"));
    attachHelp(done_, catalogHelp("audio.done"));

    for (auto& selector : selectors_)
        addAndMakeVisible(selector);
    addAndMakeVisible(testTone_);
    addAndMakeVisible(*meter_);
    addAndMakeVisible(mpe_);
    addAndMakeVisible(zone_);
    addAndMakeVisible(channels_);
    addAndMakeVisible(tuningMode_);
    addChildComponent(maqamProfile_);
    addChildComponent(maqamTonic_);
    addAndMakeVisible(reset_);
    addAndMakeVisible(prism_);
    addChildComponent(noteModel_);
    for (auto* button : { &license_, &tokens_, &save_, &remove_, &audio_ })
        addChildComponent(button);
    addChildComponent(token_);
    addAndMakeVisible(done_);
    setModel({});
}

AudioMidiSettings::~AudioMidiSettings() = default;

std::optional<HelpModel> AudioMidiSettings::helpModel() const
{
    return catalogHelp(prismSection_ ? "audio.prism" : "dialog.audio-midi");
}

void AudioMidiSettings::setModel(AudioMidiModel model)
{
    const auto relayout = model.inputs.size() != model_.inputs.size()
                       || (model.tuning.mode == TuningModeChoice::Maqam) != (model_.tuning.mode == TuningModeChoice::Maqam);
    model_ = std::move(model);
    if (prismSection_)
    {
        const juce::StringArray options { "Small (412 MB)", "Medium (1.23 GB)", "Large (5.47 GB)" };
        noteModel_.setOptions(options);
        auto control = settingsSelector("prism.noteModel", "Note model", options, model_.noteModel, {});
        control.enabled = !model_.noteModelLocked;
        noteModel_.setModel(control);
        save_.setButtonText(model_.hasHuggingFaceToken ? "Replace token" : "Save token");
        save_.setTitle(save_.getButtonText());
        remove_.setEnabled(model_.hasHuggingFaceToken);
        token_.setDescription(model_.huggingFaceTokenError);
        resized();
        repaint();
        return;
    }

    const std::array<const AudioChoice*, 4> choices { &model_.driver, &model_.device, &model_.sampleRate, &model_.bufferSize };
    std::vector<HelpNotice> unavailable;
    if (!model_.available && model_.unavailableText.isNotEmpty())
        unavailable.push_back({ HelpNoticeKind::DisabledDependency, model_.unavailableText, model_.unavailableAction });
    for (std::size_t index = 0; index < selectors_.size(); ++index)
    {
        const auto& choice = *choices[index];
        ControlModel control;
        control.id = selectorSpecs[index].id;
        control.label = selectorSpecs[index].label;
        control.minimum = 0.0;
        control.maximum = juce::jmax(0, choice.options.size() - 1);
        control.step = 1.0;
        control.value = juce::jmax(0, choice.selected);
        control.compact = true;
        control.enabled = model_.available && !choice.options.isEmpty();
        control.help = selectorHelp(selectorSpecs[index].id, choice.options, choice.selected, unavailable);
        selectors_[index].setOptions(choice.options);
        selectors_[index].setModel(control);
    }
    testTone_.setEnabled(model_.available);
    attachHelp(testTone_, catalogHelp("audio.test-tone", std::nullopt, unavailable));

    ControlModel mpe;
    mpe.id = "midi.mpe";
    mpe.label = "MPE";
    mpe.value = model_.mpe.enabled ? 1.0 : 0.0;
    mpe.step = 1.0;
    mpe.compact = true;
    mpe.help = catalogHelp("midi.mpe", onOff(model_.mpe.enabled));
    mpe_.setModel(mpe);
    std::vector<HelpNotice> mpeOff;
    if (!model_.mpe.enabled)
        mpeOff.push_back({ HelpNoticeKind::DisabledDependency, mpeOffReason, mpeOffAction });

    ControlModel zone;
    zone.id = "midi.mpeZone";
    zone.label = "Zone";
    zone.maximum = 1.0;
    zone.step = 1.0;
    zone.value = model_.mpe.upperZone ? 1.0 : 0.0;
    zone.compact = true;
    zone.enabled = model_.mpe.enabled;
    zone.help = selectorHelp("midi.mpeZone", { "Lower", "Upper" }, model_.mpe.upperZone ? 1 : 0, mpeOff);
    zone_.setModel(zone);

    ControlModel channels;
    channels.id = "midi.mpeMemberChannels";
    channels.label = "Member channels";
    channels.maximum = 14.0;
    channels.step = 1.0;
    channels.value = juce::jlimit(1, 15, model_.mpe.memberChannels) - 1;
    channels.compact = true;
    channels.enabled = model_.mpe.enabled;
    juce::StringArray counts;
    for (auto count = 1; count <= 15; ++count)
        counts.add(juce::String(count));
    channels.help = selectorHelp("midi.mpeMemberChannels", counts, juce::roundToInt(channels.value), mpeOff);
    channels_.setModel(channels);
    showTuningSelectors(tuningMode_, maqamProfile_, maqamTonic_, model_.tuning);

    updateInputs();
    meter_->setLevel(model_.level);
    if (relayout)
        resized();
    repaint();
}

void AudioMidiSettings::updateInputs()
{
    while (inputs_.size() > model_.inputs.size())
        inputs_.pop_back();

    while (inputs_.size() < model_.inputs.size())
    {
        auto row = std::make_unique<InputRow>();
        const auto index = inputs_.size();
        row->checkbox.setEventCallback([this, index](const ControlEvent& event)
        {
            if (event.gesture == ControlGesture::Commit && index < model_.inputs.size())
                send({ AudioMidiAction::Kind::MidiInput, static_cast<int>(index), model_.inputs[index].id, event.value >= 0.5 });
        });
        addAndMakeVisible(row->checkbox);
        inputs_.push_back(std::move(row));
    }

    // The MIDI rows follow the audio controls in the Tab order, before Reset to Defaults and Done.
    auto order = 1;
    for (auto* control : controls())
        control->setExplicitFocusOrder(order++);

    for (std::size_t index = 0; index < inputs_.size(); ++index)
    {
        const auto& input = model_.inputs[index];
        auto& row = *inputs_[index];
        ControlModel checkbox;
        checkbox.id = "midi.input." + input.id;
        checkbox.label = input.name;
        checkbox.value = input.enabled ? 1.0 : 0.0;
        checkbox.step = 1.0;
        checkbox.compact = true;
        // The input rows share one topic. The title names the input.
        checkbox.help = catalogHelp("midi.input", onOff(input.enabled));
        if (checkbox.help.has_value())
            checkbox.help->title = input.name;
        row.checkbox.setModel(checkbox);
        row.active = input.active;
    }
}

void AudioMidiSettings::setActivity(double level, const std::vector<bool>& active)
{
    meter_->setLevel(level);
    model_.level = level;
    auto changed = false;
    for (std::size_t index = 0; index < inputs_.size() && index < active.size(); ++index)
    {
        changed = changed || inputs_[index]->active != active[index];
        inputs_[index]->active = active[index];
        model_.inputs[index].active = active[index];
    }
    if (changed)
        repaint();
}

void AudioMidiSettings::setActionCallback(std::function<void(const AudioMidiAction&)> callback)
{
    callback_ = std::move(callback);
}

void AudioMidiSettings::send(AudioMidiAction action)
{
    if (action.kind == AudioMidiAction::Kind::Done)
        clearToken();
    if (callback_)
        callback_(action);
}

void AudioMidiSettings::clearToken()
{
    token_.clear();
    save_.setEnabled(false);
}

void AudioMidiSettings::saveToken()
{
    if (!prismSection_)
        return;
    auto token = token_.getText().trim();
    clearToken();
    if (token.isNotEmpty())
        send({ AudioMidiAction::Kind::SaveHuggingFaceToken, 0, {}, false, std::move(token) });
}

void AudioMidiSettings::showPrismSettings()
{
    setPrismSection(true);
}

void AudioMidiSettings::parentHierarchyChanged()
{
    if (getParentComponent() == nullptr && prismSection_)
        setPrismSection(false);
}

void AudioMidiSettings::setPrismSection(bool show)
{
    clearToken();
    for (auto* control : controls())
        control->setVisible(false);
    prismSection_ = show;
    setModel(model_);
    auto order = 1;
    for (auto* control : controls())
    {
        control->setExplicitFocusOrder(order++);
        control->setVisible(true);
    }
    resized();
    if (isShowing())
    {
        if (show)
            token_.grabKeyboardFocus();
        else
            prism_.grabKeyboardFocus();
    }
}

std::vector<juce::Component*> AudioMidiSettings::controls()
{
    if (prismSection_)
        return { &noteModel_, &license_, &tokens_, &token_, &save_, &remove_, &audio_, &done_ };
    std::vector<juce::Component*> result { &selectors_[0], &selectors_[1], &selectors_[2], &selectors_[3], &testTone_,
                                           meter_.get(), &mpe_, &zone_, &channels_, &tuningMode_ };
    if (model_.tuning.mode == TuningModeChoice::Maqam)
    {
        result.push_back(&maqamProfile_);
        result.push_back(&maqamTonic_);
    }
    for (auto& row : inputs_)
        result.push_back(&row->checkbox);
    result.push_back(&reset_);
    result.push_back(&prism_);
    result.push_back(&done_);
    return result;
}

ComboBox& AudioMidiSettings::selector(int index) noexcept
{
    return selectors_[static_cast<std::size_t>(juce::jlimit(0, 3, index))];
}

juce::Component& AudioMidiSettings::meter() noexcept
{
    return *meter_;
}

Checkbox& AudioMidiSettings::inputCheckbox(std::size_t index) noexcept
{
    jassert(index < inputs_.size());
    return inputs_[juce::jmin(index, inputs_.size() - 1)]->checkbox;
}

int AudioMidiSettings::cardHeight() const
{
    const auto title = tokens::type::sectionTitle.lineHeight;
    const auto line = tokens::type::detail.lineHeight;
    if (prismSection_)
        return padding * 2 + title + line * 3 + tokens::space::xs * 3 + tokens::space::md * 5 + rowHeight * 3
             + noteModel_.preferredHeight();
    const auto selectorRow = selectors_[0].preferredHeight();
    const auto inputRows = juce::jmax<int>(1, static_cast<int>(inputs_.size())) * rowHeight;
    const auto tuningRows = model_.tuning.mode == TuningModeChoice::Maqam ? selectorRow * 2 + tokens::space::sm : selectorRow;
    return padding + title + tokens::space::xs + line + tokens::space::md + title + tokens::space::xs + selectorRow * 2
         + tokens::space::sm + rowHeight + tokens::space::md + title + tokens::space::xs + selectorRow + tokens::space::sm
         + tuningRows + tokens::space::sm + inputRows + tokens::space::xs + line
         + tokens::space::md * 2 + rowHeight + padding;
}

juce::Rectangle<int> AudioMidiSettings::cardBounds() const
{
    return getLocalBounds().withSizeKeepingCentre(tokens::canvas::dialogWidth, cardHeight());
}

void AudioMidiSettings::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
    const auto card = cardBounds();
    drawTileFrame(graphics, card.toFloat());

    auto area = card.reduced(padding);
    const auto title = tokens::type::sectionTitle.lineHeight;
    const auto line = tokens::type::detail.lineHeight;
    if (prismSection_)
    {
        drawText(graphics, "PRISM SETTINGS", area.removeFromTop(title), tokens::type::sectionTitle);
        area.setTop(noteModel_.getBottom() + tokens::space::xs);
        drawText(graphics, model_.noteModelLocked ? "Finish or cancel the PRISM job to change the note model."
                                                  : "Accept the model license on Hugging Face. Then create a read token.",
                 area.removeFromTop(line), tokens::type::detail);
        area.setTop(license_.getBottom() + tokens::space::md);
        drawText(graphics, token_.getTitle(), area.removeFromTop(line), tokens::type::controlLabel);
        area.setTop(token_.getBottom() + tokens::space::xs);
        const auto& error = model_.huggingFaceTokenError;
        const auto status = model_.hasHuggingFaceToken ? "Token saved in Windows Credential Manager."
                                                       : "Solstice saves the token in Windows Credential Manager.";
        drawText(graphics, error.isEmpty() ? juce::String(status) : error, area.removeFromTop(line),
                 tokens::type::detail, colour(error.isEmpty() ? tokens::colour::secondaryInk : tokens::colour::warning));
        return;
    }
    drawText(graphics, titleText, area.removeFromTop(title), tokens::type::sectionTitle);
    area.removeFromTop(tokens::space::xs);
    if (model_.available)
        drawText(graphics, subtitleText, area.removeFromTop(line), tokens::type::detail);
    else
        drawText(graphics, model_.unavailableText, area.removeFromTop(line), tokens::type::detail, colour(tokens::colour::warning));
    area.removeFromTop(tokens::space::md);
    drawText(graphics, audioTitle, area.removeFromTop(title), tokens::type::sectionTitle);

    // The MIDI title and the MPE note sit around the input rows.
    const auto midiTop = selectors_[0].getY() + selectors_[0].getHeight() * 2 + tokens::space::sm + rowHeight + tokens::space::md;
    drawText(graphics, midiTitle, area.withY(midiTop).withHeight(title), tokens::type::sectionTitle);
    const auto& lastTuning = maqamTonic_.isVisible() ? maqamTonic_ : tuningMode_;
    const auto rowsTop = lastTuning.getBottom() + tokens::space::sm;
    drawTuningNotes(graphics, model_.tuning, tuningMode_, maqamTonic_, area.getRight());
    if (inputs_.empty())
        drawText(graphics, noInputsText, area.withY(rowsTop).withHeight(rowHeight), tokens::type::detail);

    for (const auto& row : inputs_)
    {
        if (!row->active)
            continue;
        const auto centre = row->checkbox.getBounds().getCentre().withX(card.getRight() - padding - tokens::space::xs);
        drawStatusDot(graphics, centre.toFloat(), StatusTone::Success);
    }

    const auto inputRows = juce::jmax<int>(1, static_cast<int>(inputs_.size())) * rowHeight;
    const auto noteTop = rowsTop + inputRows + tokens::space::xs;
    drawText(graphics, mpeNoteText, area.withY(noteTop).withHeight(line), tokens::type::caption);

    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(juce::Rectangle<float>(static_cast<float>(area.getX()),
                                             static_cast<float>(done_.getY() - tokens::space::md),
                                             static_cast<float>(area.getWidth()), tokens::size::hairline));
}

void AudioMidiSettings::resized()
{
    auto area = cardBounds().reduced(padding);
    const auto title = tokens::type::sectionTitle.lineHeight;
    auto buttons = area.removeFromBottom(rowHeight);
    done_.setBounds(buttons.removeFromRight(juce::jmax(done_.preferredWidth(tokens::space::md), tokens::size::controlColumn)));
    if (prismSection_)
    {
        area.removeFromTop(title + tokens::space::md);
        noteModel_.setBounds(area.removeFromTop(noteModel_.preferredHeight()));
        area.removeFromTop(tokens::space::xs + tokens::type::detail.lineHeight + tokens::space::md);
        auto links = area.removeFromTop(rowHeight);
        license_.setBounds(links.removeFromLeft(license_.preferredWidth(tokens::space::md)));
        links.removeFromLeft(tokens::space::sm);
        tokens_.setBounds(links.removeFromLeft(tokens_.preferredWidth(tokens::space::md)));
        area.removeFromTop(tokens::space::md + tokens::type::controlLabel.lineHeight + tokens::space::xs);
        auto entry = area.removeFromTop(rowHeight);
        remove_.setBounds(entry.removeFromRight(remove_.preferredWidth(tokens::space::md)));
        entry.removeFromRight(tokens::space::sm);
        save_.setBounds(entry.removeFromRight(save_.preferredWidth(tokens::space::md)));
        entry.removeFromRight(tokens::space::sm);
        token_.setBounds(entry);
        audio_.setBounds(buttons.removeFromLeft(audio_.preferredWidth(tokens::space::md)));
        return;
    }
    area.removeFromTop(title + tokens::space::xs + tokens::type::detail.lineHeight + tokens::space::md + title + tokens::space::xs);

    // Two columns of selectors: the driver and the device, then the sample rate and the buffer size.
    const auto selectorHeight = selectors_[0].preferredHeight();
    const auto columnWidth = (area.getWidth() - tokens::space::md) / 2;
    for (auto rowIndex = 0; rowIndex < 2; ++rowIndex)
    {
        auto row = area.removeFromTop(selectorHeight);
        selectors_[static_cast<std::size_t>(rowIndex * 2)].setBounds(row.removeFromLeft(columnWidth));
        row.removeFromLeft(tokens::space::md);
        selectors_[static_cast<std::size_t>(rowIndex * 2 + 1)].setBounds(row);
    }
    area.removeFromTop(tokens::space::sm);

    auto tone = area.removeFromTop(rowHeight);
    testTone_.setBounds(tone.removeFromLeft(testTone_.preferredWidth(tokens::space::md)));
    tone.removeFromLeft(tokens::space::md);
    meter_->setBounds(tone);
    area.removeFromTop(tokens::space::md + title + tokens::space::xs);

    // The MPE switch sits on the line of the selector boxes, under their labels.
    auto layout = area.removeFromTop(selectorHeight);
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
    area.removeFromTop(tokens::space::sm);

    auto rows = area.removeFromTop(juce::jmax<int>(1, static_cast<int>(inputs_.size())) * rowHeight);
    for (auto& input : inputs_)
    {
        auto row = rows.removeFromTop(rowHeight);
        // The dot of incoming notes takes the right end.
        row.removeFromRight(tokens::space::md);
        input->checkbox.setBounds(row);
    }

    reset_.setBounds(buttons.removeFromLeft(reset_.preferredWidth(tokens::space::md)));
    buttons.removeFromLeft(tokens::space::sm);
    prism_.setBounds(buttons.removeFromLeft(prism_.preferredWidth(tokens::space::md)));
}

bool AudioMidiSettings::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        done_.onClick();
        return true;
    }

    return false;
}
} // namespace solstice::ui
