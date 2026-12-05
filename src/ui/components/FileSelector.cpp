#include "components/FileSelector.h"

#include "components/ValueControl.h"

namespace solstice::ui
{
class FileSelector::Well final : public juce::Component
{
public:
    explicit Well(FileSelector& owner) : owner_(owner)
    {
        setWantsKeyboardFocus(true);
        // A click opens the owner's dialog. A focus ring on a mouse click adds no information.
        setMouseClickGrabsKeyboardFocus(false);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto& model = owner_.model();
        const auto palette = controlPalette(primitiveState(owner_, *this));
        drawFieldWell(graphics, getLocalBounds(), palette);

        auto area = getLocalBounds();
        const auto button = area.removeFromRight(getHeight());

        // A read-only selector shows the path only. The folder segment marks the area that browses.
        if (!model.readOnly)
        {
            graphics.setColour(palette.outline);
            graphics.fillRect(juce::Rectangle<float>(static_cast<float>(button.getX()), tokens::size::hairline,
                                                     tokens::size::hairline,
                                                     static_cast<float>(getHeight()) - tokens::size::hairline * 2.0f));
            const auto size = iconSize(model.compact);
            const auto ink = owner_.acceptsInput() && controlState(owner_).hover ? palette.ink : palette.labelInk;
            drawIcon(graphics, Icon::Folder, button.withSizeKeepingCentre(size, size).toFloat(), ink);
        }

        area = area.withTrimmedLeft(tokens::space::md).withTrimmedRight(tokens::space::sm);

        if (model.text.isEmpty())
            drawText(graphics, model.placeholder, area, tokens::type::controlValue, colour(tokens::colour::caption));
        else
            drawText(graphics, model.text, area, tokens::type::controlValue, palette.ink);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (event.mouseWasClicked() && getLocalBounds().contains(event.getPosition()))
            owner_.requestBrowse();
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (!key.isKeyCode(juce::KeyPress::returnKey) && !key.isKeyCode(juce::KeyPress::spaceKey))
            return false;

        owner_.requestBrowse();
        return true;
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(
            *this,
            juce::AccessibilityRole::button,
            juce::AccessibilityActions {}.addAction(juce::AccessibilityActionType::press,
                                                    [this] { owner_.requestBrowse(); }));
    }

private:
    FileSelector& owner_;
};

FileSelector::FileSelector() : well_(std::make_unique<Well>(*this))
{
    addAndMakeVisible(*well_);
    setModel({});
}

FileSelector::~FileSelector() = default;

void FileSelector::setModel(TextModel model)
{
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setEnabled(model_.enabled);
    well_->setTitle(model_.label);
    well_->setDescription(model_.invalid ? model_.errorText : model_.text);
    setControlFlags(*well_, model_.readOnly, model_.invalid, model_.busy, model_.compact);
    setTooltip(fieldTooltip(model_.label, model_.text, model_.invalid, model_.errorText));
    resized();
    repaint();
}

void FileSelector::setBrowseCallback(BrowseCallback callback)
{
    callback_ = std::move(callback);
}

bool FileSelector::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly && !model_.busy;
}

int FileSelector::preferredHeight() const
{
    return fieldLabelHeight(model_.labelVisible) + fieldWellHeight(model_.compact) + fieldFooterHeight(model_.compact);
}

void FileSelector::requestBrowse()
{
    if (acceptsInput() && callback_)
        callback_({ model_.id, model_.text });
}

void FileSelector::paint(juce::Graphics& graphics)
{
    const auto palette = controlPalette(primitiveState(*this, *well_));

    if (model_.labelVisible)
        drawFieldLabel(graphics, model_.label, model_.busy,
                       getLocalBounds().withHeight(tokens::type::controlLabel.lineHeight), palette.labelInk);

    drawFieldFooter(graphics,
                    getLocalBounds().withTop(well_->getBottom()).withHeight(fieldFooterHeight(model_.compact)),
                    model_.enabled, model_.invalid, model_.errorText, model_.detail);
}

void FileSelector::resized()
{
    well_->setBounds(getLocalBounds()
                         .withTrimmedTop(fieldLabelHeight(model_.labelVisible))
                         .withHeight(fieldWellHeight(model_.compact)));
}

std::unique_ptr<juce::AccessibilityHandler> FileSelector::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}
} // namespace solstice::ui
