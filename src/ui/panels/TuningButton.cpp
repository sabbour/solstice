#include "panels/TuningButton.h"

#include "components/ActionButton.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
bool operator==(const TuningButtonModel& a, const TuningButtonModel& b) noexcept
{
    return a.text == b.text && a.setting == b.setting && a.settingsName == b.settingsName
        && a.unavailableText == b.unavailableText;
}

TuningButtonModel tuningButtonModel(const TuningModel& tuning, const juce::String& settingsName)
{
    TuningButtonModel model;
    model.settingsName = settingsName;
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

TuningButton::TuningButton() : button_(std::make_unique<Press>())
{
    setTitle("Tuning");
    button_->onClick = [this]
    {
        if (callback_)
            callback_();
    };
    addAndMakeVisible(*button_);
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

void TuningButton::setCallback(std::function<void()> callback)
{
    callback_ = std::move(callback);
}

juce::Button& TuningButton::button() noexcept
{
    return *button_;
}

int TuningButton::preferredHeight() const
{
    return tokens::type::controlLabel.lineHeight + tokens::space::xs + button_->preferredHeight();
}

void TuningButton::update()
{
    button_->setButtonText(model_.text);
    // The button text is the mode. The screen reader reads the title, then the full setting and the card name.
    button_->setTitle("Tuning");
    std::vector<HelpNotice> notices;
    if (model_.unavailableText.isNotEmpty())
        notices.push_back({ HelpNoticeKind::DisabledDependency, model_.unavailableText, tuningUnavailableAction() });
    // While the mode cannot change, the reason replaces the setting, so the screen reader reads it first.
    const auto value = model_.unavailableText.isEmpty() ? std::optional<juce::String>(model_.setting) : std::nullopt;
    auto help = catalogHelp("seaboard.tuning", value, std::move(notices));
    // While the mode cannot change, the card takes the focus in place of the disabled Tuning mode.
    if (help.has_value())
        help->summary = model_.unavailableText.isEmpty()
                          ? "Opens " + model_.settingsName + " with the focus on Tuning mode."
                          : "Opens " + model_.settingsName + ". The card takes the focus and gives the reason.";
    attachHelp(*button_, help);
    repaint();
}

void TuningButton::paint(juce::Graphics& graphics)
{
    drawText(graphics, "Tuning", getLocalBounds().removeFromTop(tokens::type::controlLabel.lineHeight),
             tokens::type::controlLabel);
}

void TuningButton::resized()
{
    button_->setBounds(getLocalBounds()
                           .withTrimmedTop(tokens::type::controlLabel.lineHeight + tokens::space::xs)
                           .withHeight(button_->preferredHeight()));
}
} // namespace solstice::ui
