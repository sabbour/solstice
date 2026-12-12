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
};

constexpr std::array<RowSpec, 4> rowSpecs { {
    { AppMenuCommand::Open, "Open\xe2\x80\xa6", Icon::Folder, false, "menu.open" },
    { AppMenuCommand::AudioMidiSettings, "Audio and MIDI Settings\xe2\x80\xa6", Icon::Settings, false, "menu.audio-midi" },
    { AppMenuCommand::Manual, "Manual", Icon::Book, true, "menu.manual" },
    { AppMenuCommand::Support, "Support", Icon::Information, true, "menu.support" },
} };

const juce::String animationText { "Animation" };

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

    void paintButton(juce::Graphics& graphics, bool isMouseOver, bool isButtonDown) override
    {
        if (isMouseOver || isButtonDown)
        {
            graphics.setColour(colour(isButtonDown ? tokens::colour::selected : tokens::colour::raisedControl));
            graphics.fillRect(getLocalBounds());
        }

        auto area = getLocalBounds().reduced(tokens::space::md, 0);
        const auto size = iconSize(false);
        drawIcon(graphics, spec_.icon, area.removeFromLeft(size).withSizeKeepingCentre(size, size).toFloat(),
                 colour(tokens::colour::secondaryInk));
        area.removeFromLeft(tokens::space::sm);
        if (spec_.external)
        {
            const auto small = iconSize(true);
            drawIcon(graphics, Icon::External, area.removeFromRight(small).withSizeKeepingCentre(small, small).toFloat(),
                     colour(tokens::colour::caption));
        }
        drawText(graphics, getButtonText(), area, tokens::type::controlValue);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(
            *this, juce::AccessibilityRole::menuItem,
            juce::AccessibilityActions {}.addAction(juce::AccessibilityActionType::press, [this] { triggerClick(); }));
    }

private:
    RowSpec spec_;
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

    auto order = 1;
    for (auto* control : controls())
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
    return { rows_[0].get(), rows_[1].get(), &animation_, rows_[2].get(), rows_[3].get() };
}

juce::Button& AppMenu::row(AppMenuCommand command) noexcept
{
    return *rows_[rowIndex(command)];
}

juce::Rectangle<int> AppMenu::cardBounds() const
{
    const auto& menu = tokens::canvas::appMenu;
    return { getWidth() - rightMargin - menu.width, menu.y, menu.width, menu.height };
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
