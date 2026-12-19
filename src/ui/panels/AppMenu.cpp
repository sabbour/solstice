#include "panels/AppMenu.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"

namespace solstice::ui
{
namespace
{
struct RowSpec
{
    AppMenuCommand command;
    const char* text;
    Icon icon;
    bool external;
    const char* help;
    // An engine row shows a check mark in place of its icon while its engine is active.
    bool engine { false };
};

constexpr std::array<RowSpec, 12> rowSpecs { {
    { AppMenuCommand::Open, "Open\xe2\x80\xa6", Icon::Folder, false, "menu.open" },
    { AppMenuCommand::AudioMidiSettings, "Audio and MIDI Settings\xe2\x80\xa6", Icon::Settings, false, "menu.audio-midi" },
    { AppMenuCommand::RoliSetup, "ROLI Setup", Icon::Settings, false, "menu.roli-setup" },
    { AppMenuCommand::SolsticeEngine, "Solstice Engine", Icon::Check, false, "menu.engine-solstice", true },
    { AppMenuCommand::Vst3Engine, "VST3 Engine", Icon::Check, false, "menu.engine-vst3", true },
    { AppMenuCommand::SelectVst3, "Select VST3\xe2\x80\xa6", Icon::Import, false, "menu.select-vst3" },
    { AppMenuCommand::TouchSettings, "Touch Settings", Icon::Settings, true, "menu.touch-settings" },
    { AppMenuCommand::Manual, "Manual", Icon::Book, true, "menu.manual" },
    { AppMenuCommand::Support, "Support", Icon::Information, true, "menu.support" },
    { AppMenuCommand::CheckForUpdates, "Check for Updates", Icon::Reset, false, "menu.check-updates" },
    { AppMenuCommand::ViewRelease, "View Release", Icon::Import, true, "menu.view-release" },
    { AppMenuCommand::About, "About Solstice", Icon::Information, false, "menu.about" },
} };

const juce::String animationText { "Animation" };
const juce::String checkingReason { "Solstice is checking GitHub for updates." };

// The card keeps the distance of tokens::canvas::appMenu from the right edge of the canvas.
constexpr int rightMargin { tokens::canvas::width - tokens::canvas::appMenu.x - tokens::canvas::appMenu.width };

std::size_t rowIndex(AppMenuCommand command)
{
    for (std::size_t index = 0; index < rowSpecs.size(); ++index)
        if (rowSpecs[index].command == command)
            return index;
    jassertfalse;
    return 0;
}
} // namespace

// One command row: the icon, the text, and an external link icon for a browser target.
class AppMenu::Row final : public juce::Button, public SettableHelpTarget
{
public:
    explicit Row(const RowSpec& spec) : juce::Button(juce::String::fromUTF8(spec.text)), spec_(spec)
    {
        setTitle(getButtonText());
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        attachHelp(*this, catalogHelp(spec.help));
    }

    void setText(const juce::String& label, const char* help)
    {
        setButtonText(label);
        setTitle(label);
        attachHelp(*this, catalogHelp(help));
    }

    // The value text shows at the right end of the row, and the help gives the value and the notices.
    void setValue(const juce::String& value, std::optional<juce::String> helpValue, std::vector<HelpNotice> notices)
    {
        value_ = value;
        attachHelp(*this, catalogHelp(spec_.help, std::move(helpValue), std::move(notices)));
        repaint();
    }

    void paintButton(juce::Graphics& graphics, bool isMouseOver, bool isButtonDown) override
    {
        if (isMouseOver || isButtonDown)
        {
            graphics.setColour(colour(isButtonDown ? tokens::colour::selected : tokens::colour::raisedControl));
            graphics.fillRect(getLocalBounds());
        }

        auto area = getLocalBounds().reduced(tokens::space::md, 0);
        const auto size = iconSize(false);
        const auto iconArea = area.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat();
        const auto ink = colour(isEnabled() ? tokens::colour::secondaryInk : tokens::colour::disabledInk);
        if (!spec_.engine || getToggleState())
            drawIcon(graphics, spec_.icon, iconArea, ink);
        area.removeFromLeft(tokens::space::sm);
        if (spec_.external)
        {
            const auto small = iconSize(true);
            drawIcon(graphics, Icon::External, area.removeFromRight(small).withSizeKeepingCentre(small, small).toFloat(),
                     colour(tokens::colour::caption));
            area.removeFromRight(tokens::space::xs);
        }
        if (value_.isNotEmpty())
            drawText(graphics, value_, area, tokens::type::caption, colour(tokens::colour::caption), juce::Justification::centredRight);
        drawText(graphics, getButtonText(), area, tokens::type::controlValue,
                 colour(isEnabled() ? tokens::colour::primaryInk : tokens::colour::disabledInk));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<Handler>(*this);
    }

    bool isEngine() const noexcept { return spec_.engine; }

private:
    // An engine row reports a checked state, as a radio item in a native menu does.
    class Handler final : public juce::AccessibilityHandler
    {
    public:
        explicit Handler(Row& row)
            : juce::AccessibilityHandler(
                  row, juce::AccessibilityRole::menuItem,
                  juce::AccessibilityActions {}.addAction(juce::AccessibilityActionType::press, [&row] { row.triggerClick(); })),
              row_(row)
        {
        }

        juce::AccessibleState getCurrentState() const override
        {
            auto state = juce::AccessibilityHandler::getCurrentState();
            if (!row_.isEngine())
                return state;
            state = state.withCheckable();
            return row_.getToggleState() ? state.withChecked() : state;
        }

    private:
        Row& row_;
    };

    RowSpec spec_;
    juce::String value_;
};

AppMenu::AppMenu()
{
    setTitle("Menu");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    for (std::size_t index = 0; index < rowSpecs.size(); ++index)
    {
        rows_[index] = std::make_unique<Row>(rowSpecs[index]);
        rows_[index]->onClick = [this, command = rowSpecs[index].command] { send(command); };
    }
    animation_.setEventCallback([this](const ControlEvent&) { send(AppMenuCommand::Animation); });

    std::vector<juce::Component*> all { rows_[0].get(), rows_[1].get(), rows_[2].get(), &animation_ };
    for (std::size_t index = 3; index < rows_.size(); ++index)
        all.push_back(rows_[index].get());
    auto order = 1;
    for (auto* control : all)
    {
        control->setExplicitFocusOrder(order++);
        addAndMakeVisible(control);
    }
    setModel({});
}

AppMenu::~AppMenu() = default;

std::optional<HelpModel> AppMenu::helpModel() const
{
    return catalogHelp("dialog.app-menu");
}

void AppMenu::setModel(AppMenuModel model)
{
    profile_ = model.profile;
    ControlModel toggle;
    toggle.id = "menu.animation";
    toggle.label = animationText;
    toggle.value = model.animation ? 1.0 : 0.0;
    toggle.step = 1.0;
    toggle.compact = true;
    toggle.enabled = model.animationEnabled;
    std::vector<HelpNotice> notices;
    if (!model.animationEnabled && model.animationReason.isNotEmpty())
        notices.push_back({ HelpNoticeKind::Unsupported, model.animationReason, {} });
    toggle.help = catalogHelp("menu.animation", juce::String(model.animation ? "On" : "Off"), notices);
    animation_.setModel(toggle);
    animation_.setTooltip(model.animationEnabled ? juce::String() : model.animationReason);
    // The DAW owns the audio device in the plug-in, so the settings row names only the MIDI settings.
    if (model.profile == ShellProfile::Plugin)
        rows_[1]->setText(juce::String::fromUTF8("MIDI Settings\xe2\x80\xa6"), "menu.midi-settings");
    else
        rows_[1]->setText(juce::String::fromUTF8(rowSpecs[1].text), rowSpecs[1].help);
    // The plug-in owns neither ROLI setup nor the desktop engine selection.
    const auto engines = profile_ == ShellProfile::Desktop;
    row(AppMenuCommand::RoliSetup).setVisible(engines);
    for (const auto command : { AppMenuCommand::SolsticeEngine, AppMenuCommand::Vst3Engine, AppMenuCommand::SelectVst3 })
        row(command).setVisible(engines);
    row(AppMenuCommand::SolsticeEngine).setToggleState(model.engine == AppMenuEngine::Solstice, juce::dontSendNotification);
    row(AppMenuCommand::Vst3Engine).setToggleState(model.engine == AppMenuEngine::Vst3, juce::dontSendNotification);
    touchSettings_ = model.touchSettings;
    row(AppMenuCommand::TouchSettings).setVisible(touchSettings_);
    // Only the desktop app checks for updates. The VST3 has no update rows.
    const auto& updates = model.updates;
    const auto showUpdates = engines && updates.shown;
    const auto showRelease = showUpdates && updates.release.isNotEmpty();
    std::vector<HelpNotice> checking;
    if (updates.checking)
        checking.push_back({ HelpNoticeKind::DisabledDependency, checkingReason, {} });
    auto& check = *rows_[rowIndex(AppMenuCommand::CheckForUpdates)];
    check.setVisible(showUpdates);
    check.setEnabled(!updates.checking);
    check.setValue({}, std::nullopt, checking);
    auto& release = *rows_[rowIndex(AppMenuCommand::ViewRelease)];
    release.setVisible(showRelease);
    release.setEnabled(!updates.checking);
    release.setValue(updates.release, showRelease ? std::optional<juce::String>(updates.detail) : std::nullopt, checking);
    updateRows_ = (showUpdates ? 1 : 0) + (showRelease ? 1 : 0);
    resized();
    repaint();
}

void AppMenu::setCommandCallback(std::function<void(AppMenuCommand)> callback)
{
    callback_ = std::move(callback);
}

void AppMenu::send(AppMenuCommand command)
{
    if (callback_)
        callback_(command);
}

std::vector<juce::Component*> AppMenu::controls()
{
    std::vector<juce::Component*> result { rows_[0].get(), rows_[1].get(), rows_[2].get(), &animation_ };
    for (std::size_t index = 3; index < rows_.size(); ++index)
        if (rows_[index]->isVisible())
            result.push_back(rows_[index].get());
    if (!rows_[2]->isVisible())
        result.erase(result.begin() + 2);
    return result;
}

juce::Button& AppMenu::row(AppMenuCommand command) noexcept
{
    return *rows_[rowIndex(command)];
}

juce::Rectangle<int> AppMenu::cardBounds() const
{
    const auto& menu = tokens::canvas::appMenu;
    // The plug-in omits ROLI Setup and the three engine rows. The token height has no Touch Settings or update rows.
    const auto rows = (touchSettings_ ? 1 : 0) + updateRows_ - (profile_ == ShellProfile::Desktop ? 0 : 4);
    return { getWidth() - rightMargin - menu.width, menu.y, menu.width, menu.height + rows * tokens::canvas::appMenuRowHeight };
}

void AppMenu::paint(juce::Graphics& graphics)
{
    drawTileFrame(graphics, cardBounds().toFloat());

    // The Animation row draws its icon and text here. The toggle at the right end is the control.
    auto row = animation_.getBounds().withX(cardBounds().getX()).withWidth(animation_.getRight() - cardBounds().getX());
    row.reduce(tokens::space::md, 0);
    const auto size = iconSize(false);
    const auto enabled = animation_.model().enabled;
    drawIcon(graphics, Icon::Analyzer, row.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(),
             colour(enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk));
    row.removeFromLeft(tokens::space::sm);
    drawText(graphics, animationText, row, tokens::type::controlValue,
             colour(enabled ? tokens::colour::primaryInk : tokens::colour::disabledInk));
}

void AppMenu::resized()
{
    auto card = cardBounds().reduced(0, tokens::space::xs);
    for (auto* control : controls())
    {
        const auto row = card.removeFromTop(tokens::canvas::appMenuRowHeight);
        if (control == &animation_)
            animation_.setBounds(row.withTrimmedLeft(row.getWidth() - tokens::space::md - tokens::size::switchWidth)
                                     .withTrimmedRight(tokens::space::md)
                                     .withSizeKeepingCentre(tokens::size::switchWidth, animation_.preferredHeight()));
        else
            control->setBounds(row);
    }
}

void AppMenu::mouseDown(const juce::MouseEvent& event)
{
    if (!cardBounds().contains(event.getPosition()))
        send(AppMenuCommand::Close);
}

bool AppMenu::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send(AppMenuCommand::Close);
        return true;
    }

    // Up and Down move between the rows, as in a native menu. The movement stops at the first and last rows.
    if (key.isKeyCode(juce::KeyPress::upKey) || key.isKeyCode(juce::KeyPress::downKey))
    {
        const auto all = controls();
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        auto index = 0;
        for (std::size_t item = 0; item < all.size(); ++item)
            if (all[item] == focused || all[item]->isParentOf(focused))
                index = static_cast<int>(item);
        // A disabled row is not a stop.
        const auto direction = key.isKeyCode(juce::KeyPress::upKey) ? -1 : 1;
        for (auto next = index + direction; next >= 0 && next < static_cast<int>(all.size()); next += direction)
        {
            if (all[static_cast<std::size_t>(next)]->isEnabled())
            {
                all[static_cast<std::size_t>(next)]->grabKeyboardFocus();
                break;
            }
        }
        return true;
    }

    return false;
}
} // namespace solstice::ui
