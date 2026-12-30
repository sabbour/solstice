#include "panels/TuningButton.h"

#include "components/ActionButton.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
bool operator==(const TuningButtonModel& a, const TuningButtonModel& b) noexcept
{
    return a.text == b.text && a.setting == b.setting
        && a.unavailableText == b.unavailableText;
}

TuningButtonModel tuningButtonModel(const TuningModel& tuning)
{
    TuningButtonModel model;
    const auto modes = tuningModeNames();
    const auto mode = juce::jlimit(0, modes.size() - 1, static_cast<int>(tuning.mode));
    model.setting = modes[mode];
    switch (tuning.mode)
    {
        case TuningModeChoice::Standard:
            model.text = "Standard";
            break;
        case TuningModeChoice::QuarterToneKeys:
            model.text = "Quarter tones";
            break;
        case TuningModeChoice::Maqam:
        {
            model.text = "Maqam";
            const auto profiles = maqamProfileNames();
            const auto tonics = tonicNames();
            if (juce::isPositiveAndBelow(tuning.profile, profiles.size()))
                model.setting << ", " << profiles[tuning.profile];
            if (juce::isPositiveAndBelow(tuning.tonic, tonics.size()))
                model.setting << ", " << tonics[tuning.tonic];
            break;
        }
    }
    if (!tuning.available)
    {
        model.text = "Unavailable";
        model.unavailableText = tuning.unavailableText.isNotEmpty() ? tuning.unavailableText
                                                                    : juce::String("Tuning modes require the Solstice engine");
    }
    return model;
}

// An ActionButton that also presses on Space, as the other buttons of the SEABOARD tab do.
class TuningButton::Press final : public ActionButton
{
public:
    Press() : ActionButton("Tuning", Variant::Secondary)
    {
        setCompact(true);
        setComponentID("seaboard.tuning");
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        // Return and Space press the button at once, as a click does.
        if (isEnabled() && (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey)))
        {
            if (onClick)
                onClick();
            return true;
        }
        return ActionButton::keyPressed(key);
    }
};

class TuningButton::LivePanel final : public juce::Component
{
public:
    // The existing selector keeps its accessible label while the frame clips its caption.
    class Field final : public juce::Component
    {
    public:
        Field()
        {
            setInterceptsMouseClicks(false, true);
            addAndMakeVisible(box);
        }
        void resized() override
        {
            const auto caption = tokens::type::controlLabel.lineHeight + tokens::space::xs;
            box.setBounds(0, -caption, getWidth(), getHeight() + caption);
        }
        ComboBox box;
    };

    LivePanel()
    {
        setTitle("Tuning");
        auto order = 1;
        for (auto* field : { &mode, &profile, &tonic })
        {
            addAndMakeVisible(*field);
            field->setExplicitFocusOrder(order++);
        }
        connectTuningSelectors(mode.box, profile.box, tonic.box, [this](const AudioMidiAction& action)
        {
            if (model.available && actionCallback)
                actionCallback(action);
        });
    }

    void setModel(const TuningModel& next)
    {
        const auto hadFocus = hasKeyboardFocus(true);
        model = next;
        showTuningSelectors(mode.box, profile.box, tonic.box, model);
        const auto maqam = model.available && model.mode == TuningModeChoice::Maqam;
        profile.setVisible(maqam);
        tonic.setVisible(maqam);
        setWantsKeyboardFocus(!model.available);
        setDescription(model.available ? juce::String()
            : "Tuning modes require the Solstice engine. " + tuningUnavailableAction());
        if (hadFocus && isShowing() && (!model.available || hasKeyboardFocus(false)))
            focusTarget().grabKeyboardFocus();
        resized();
        repaint();
    }

    juce::Component& focusTarget() noexcept
    {
        return model.available ? static_cast<juce::Component&>(mode.box) : *this;
    }

    void paint(juce::Graphics& graphics) override
    {
        if (!model.available)
        {
            const auto reason = getLocalBounds().removeFromBottom(tokens::size::compactControlHeight);
            drawText(graphics, "Tuning modes require the Solstice engine", reason, tokens::type::caption,
                     colour(tokens::colour::warning));
            if (hasKeyboardFocus(false))
                drawFocusRing(graphics, reason.toFloat(), false);
        }
        else if (model.mode == TuningModeChoice::Maqam)
        {
            auto note = getLocalBounds().removeFromTop(tokens::size::compactControlHeight);
            note.removeFromLeft(tokens::canvas::seaboard::tuningModeWidth + tokens::space::xs);
            drawText(graphics, "50-cent approximation", note, tokens::type::caption);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        mode.setBounds(area.removeFromTop(tokens::size::compactControlHeight)
                          .withWidth(tokens::canvas::seaboard::tuningModeWidth));
        auto row = area.removeFromBottom(tokens::size::compactControlHeight);
        tonic.setBounds(row.removeFromRight(tokens::canvas::seaboard::tuningTonicWidth));
        row.removeFromRight(tokens::space::sm);
        profile.setBounds(row);
    }

    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

    TuningModel model;
    Field mode, profile, tonic;
    std::function<void(const AudioMidiAction&)> actionCallback;
};

TuningButton::TuningButton() : button_(std::make_unique<Press>()), panel_(std::make_unique<LivePanel>())
{
    setTitle("Tuning");
    setInterceptsMouseClicks(false, true);
    button_->onClick = [this] { togglePanel(); };
    addAndMakeVisible(*button_);
    button_->setExplicitFocusOrder(1);
    addChildComponent(*panel_);
    panel_->setExplicitFocusOrder(2);
    update();
}

TuningButton::~TuningButton() = default;

void TuningButton::setModel(TuningButtonModel model)
{
    if (model == model_)
        return;
    model_ = std::move(model);
    update();
}

void TuningButton::setTuning(const TuningModel& model)
{
    setModel(tuningButtonModel(model));
    panel_->setModel(model);
}

void TuningButton::setActionCallback(std::function<void(const AudioMidiAction&)> callback)
{
    if (!callback)
        closePanel();
    setVisible(static_cast<bool>(callback));
    panel_->actionCallback = std::move(callback);
}

void TuningButton::togglePanel()
{
    if (panelOpen())
    {
        closePanel(true);
        return;
    }
    panel_->setVisible(true);
    setSize(preferredWidth(), preferredHeight());
    if (panel_->isShowing())
        panel_->focusTarget().grabKeyboardFocus();
}

void TuningButton::closePanel(bool returnFocus)
{
    if (!panelOpen())
        return;
    panel_->setVisible(false);
    setSize(preferredWidth(), preferredHeight());
    if (returnFocus && button_->isShowing())
        button_->grabKeyboardFocus();
}

bool TuningButton::panelOpen() const noexcept { return panel_->isVisible(); }
juce::Component& TuningButton::panel() noexcept { return *panel_; }
juce::Component& TuningButton::panelFocusTarget() noexcept { return panel_->focusTarget(); }

ComboBox& TuningButton::selector(AudioMidiAction::Kind kind) noexcept
{
    if (kind == AudioMidiAction::Kind::MaqamProfile)
        return panel_->profile.box;
    if (kind == AudioMidiAction::Kind::MaqamTonic)
        return panel_->tonic.box;
    return panel_->mode.box;
}

juce::Button& TuningButton::button() noexcept
{
    return *button_;
}

int TuningButton::preferredHeight() const
{
    return panelOpen() ? tokens::canvas::seaboard::tuningPanel.height
                      : tokens::type::controlLabel.lineHeight + tokens::space::xs + button_->preferredHeight();
}

int TuningButton::preferredWidth() const
{
    const auto& button = tokens::canvas::seaboard::tuningButton;
    const auto& panel = tokens::canvas::seaboard::tuningPanel;
    return panelOpen() ? panel.x + panel.width - button.x : button.width;
}

bool TuningButton::keyPressed(const juce::KeyPress& key)
{
    if (panelOpen() && key.isKeyCode(juce::KeyPress::escapeKey))
    {
        closePanel(true);
        return true;
    }
    return false;
}

void TuningButton::update()
{
    button_->setButtonText(model_.text);
    // The button text is short. Help retains the full profile and tonic.
    button_->setTitle("Tuning");
    std::vector<HelpNotice> notices;
    if (model_.unavailableText.isNotEmpty())
        notices.push_back({ HelpNoticeKind::DisabledDependency, model_.unavailableText, tuningUnavailableAction() });
    // While the mode cannot change, the reason replaces the setting, so the screen reader reads it first.
    const auto value = model_.unavailableText.isEmpty() ? std::optional<juce::String>(model_.setting) : std::nullopt;
    auto help = catalogHelp("seaboard.tuning", value, std::move(notices));
    if (help && model_.unavailableText.isNotEmpty())
        help->summary = "Opens the tuning panel with the reason.";
    attachHelp(*button_, help);
    repaint();
}

void TuningButton::paint(juce::Graphics& graphics)
{
    drawText(graphics, "Tuning", getLocalBounds().withWidth(tokens::canvas::seaboard::tuningButton.width)
                                 .removeFromTop(tokens::type::controlLabel.lineHeight),
             tokens::type::controlLabel);
}

void TuningButton::resized()
{
    button_->setBounds(getLocalBounds()
                           .withWidth(tokens::canvas::seaboard::tuningButton.width)
                           .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                           .withHeight(button_->preferredHeight()));
    const auto& bounds = tokens::canvas::seaboard::tuningPanel;
    panel_->setBounds(bounds.x - tokens::canvas::seaboard::tuningButton.x, 0, bounds.width, bounds.height);
}
} // namespace solstice::ui
