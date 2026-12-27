#include "shell/HelpView.h"

#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
const juce::String regionKey { "solstice.region" };
const juce::String sideKey { "solstice.side" };
const juce::String occurrenceKey { "solstice.occurrence" };
const juce::String pageKey { "solstice.page" };
const juce::String controlKey { "solstice.control" };

constexpr int padding { tokens::space::sm };
constexpr int scrollBarThickness { static_cast<int>(tokens::size::trackWidth) };

void append(juce::AttributedString& text, const juce::String& line, const tokens::TypeRole& role, std::uint32_t ink)
{
    if (line.isEmpty())
        return;
    if (!text.getText().isEmpty())
        text.append("\n", font(role), colour(ink));
    text.append(line, font(role), colour(ink));
}

juce::AttributedString attributed(const HelpModel& model)
{
    juce::AttributedString text;
    text.setWordWrap(juce::AttributedString::byWord);
    append(text, model.value.has_value() ? model.title + ": " + *model.value : model.title, tokens::type::itemTitle,
           tokens::colour::primaryInk);
    for (const auto& notice : model.notices)
    {
        auto line = noticeName(notice.kind) + ". " + notice.reason;
        if (notice.nextAction.isNotEmpty())
            line << " " << notice.nextAction;
        // The notice name is in the text, so the ink is not the only cue. A PRISM notice is not a warning.
        append(text, line, tokens::type::detail,
               notice.kind == HelpNoticeKind::Prism ? tokens::colour::information : tokens::colour::warning);
    }
    append(text, model.summary, tokens::type::detail, tokens::colour::primaryInk);
    append(text, model.detail, tokens::type::detail, tokens::colour::secondaryInk);
    append(text, domainText(model), tokens::type::caption, tokens::colour::caption);
    return text;
}
} // namespace

class HelpView::Body final : public juce::Component
{
public:
    Body()
    {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }

    void setText(juce::AttributedString text)
    {
        text_ = std::move(text);
        layoutText();
    }

    void setTextWidth(int width)
    {
        width_ = juce::jmax(0, width);
        layoutText();
    }

    void paint(juce::Graphics& graphics) override
    {
        layout_.draw(graphics, getLocalBounds().reduced(padding, 0).toFloat());
    }

private:
    void layoutText()
    {
        layout_.createLayout(text_, static_cast<float>(juce::jmax(1, width_ - padding * 2)));
        setSize(width_, static_cast<int>(std::ceil(layout_.getHeight())));
        repaint();
    }

    juce::AttributedString text_;
    juce::TextLayout layout_;
    int width_ { 0 };
};

HelpView::HelpView() : body_(std::make_unique<Body>())
{
    setTitle("Help");
    // Only F1 moves the focus in. A click keeps the focus on the control that has it.
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    getProperties().set(controlKey, "Read-only text");

    viewport_.setViewedComponent(body_.get(), false);
    // A thin vertical scroll bar shows only when the text is taller than the panel.
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(scrollBarThickness);
    viewport_.setWantsKeyboardFocus(false);
    viewport_.setAccessible(false);
    addAndMakeVisible(viewport_);
}

HelpView::~HelpView()
{
    viewport_.setViewedComponent(nullptr, false);
}

void HelpView::setModel(std::optional<HelpModel> model)
{
    const auto sameTopic = model.has_value() && model_.has_value() && model->id == model_->id;
    model_ = std::move(model);
    setDescription(model_.has_value() ? helpText(*model_) : juce::String());
    updateBody();
    if (!sameTopic)
        viewport_.setViewPosition(0, 0);
}

void HelpView::setPlace(HelpPlace place, const juce::String& stripPage)
{
    place_ = place;
    auto& values = getProperties();
    const auto dash = juce::String::fromUTF8("\xe2\x80\x94");
    switch (place)
    {
        case HelpPlace::InfoPanel:
            values.set(pageKey, "Lower workspace");
            values.set(regionKey, "Footer/Info");
            values.set(sideKey, "Left");
            setTitle("Control help");
            break;
        case HelpPlace::ModeBox:
            values.set(pageKey, "Preset browser");
            values.set(regionKey, "Info");
            values.set(sideKey, "Right");
            setTitle("Control help");
            break;
        case HelpPlace::Strip:
            values.set(pageKey, stripPage);
            values.set(regionKey, "Help strip");
            values.set(sideKey, "Bottom");
            setTitle("Help");
            break;
        case HelpPlace::None:
            values.remove(pageKey);
            values.remove(regionKey);
            values.remove(sideKey);
            setTitle("Help");
            break;
    }
    if (place != HelpPlace::None)
        values.set(occurrenceKey, dash);
    else
        values.remove(occurrenceKey);
    repaint();
}

void HelpView::setReturnCallback(std::function<void()> callback)
{
    returnCallback_ = std::move(callback);
}

void HelpView::announce()
{
    if (!model_.has_value())
        return;
    juce::AccessibilityHandler::postAnnouncement(helpText(*model_), juce::AccessibilityHandler::AnnouncementPriority::medium);
    ++announcements_;
}

int HelpView::scrollPosition() const
{
    return viewport_.getViewPositionY();
}

int HelpView::contentHeight() const
{
    return body_->getHeight();
}

void HelpView::paint(juce::Graphics& graphics)
{
    const auto area = getLocalBounds().toFloat();
    if (place_ == HelpPlace::Strip)
    {
        graphics.fillAll(colour(tokens::colour::chrome));
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(area.withHeight(tokens::size::hairline));
        return;
    }
    drawTileFrame(graphics, area);
}

void HelpView::resized()
{
    // The text clips inside the padding, not at the frame border.
    viewport_.setBounds(getLocalBounds().reduced(0, padding));
    layoutBody();
}

bool HelpView::keyPressed(const juce::KeyPress& key)
{
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::F1Key || code == juce::KeyPress::escapeKey || code == juce::KeyPress::tabKey)
    {
        if (returnCallback_)
            returnCallback_();
        return true;
    }

    const auto line = tokens::type::detail.lineHeight;
    const auto page = juce::jmax(line, viewport_.getHeight());
    if (code == juce::KeyPress::upKey)
        scrollBy(-line);
    else if (code == juce::KeyPress::downKey)
        scrollBy(line);
    else if (code == juce::KeyPress::pageUpKey)
        scrollBy(-page);
    else if (code == juce::KeyPress::pageDownKey)
        scrollBy(page);
    else
        return false;
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> HelpView::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

void HelpView::scrollBy(int delta)
{
    const auto limit = juce::jmax(0, body_->getHeight() - viewport_.getHeight());
    viewport_.setViewPosition(0, juce::jlimit(0, limit, viewport_.getViewPositionY() + delta));
}

void HelpView::updateBody()
{
    body_->setText(model_.has_value() ? attributed(*model_) : juce::AttributedString());
    layoutBody();
}

void HelpView::layoutBody()
{
    body_->setTextWidth(getWidth());
    // The scroll bar takes width from the text. The text then wraps again at the smaller width.
    if (body_->getHeight() > viewport_.getHeight())
        body_->setTextWidth(getWidth() - scrollBarThickness);
}

bool HelpView::showsScrollBar() const
{
    return viewport_.isVerticalScrollBarShown() && viewport_.canScrollVertically();
}

int HelpView::visibleHeight() const
{
    return viewport_.getHeight();
}
} // namespace solstice::ui
