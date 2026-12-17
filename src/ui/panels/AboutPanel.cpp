#include "panels/AboutPanel.h"

#include "components/Icons.h"
#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
const juce::String authorText { "Created by Ahmed Sabbour." };
const juce::String creditsText { "Made with JUCE. Solstice is MIT licensed." };
const juce::String sourceText { "Source code:" };
const juce::String feedbackText { "Send feedback or report a problem in" };
const juce::String trademarkText { "ROLI, Equator2, and Studio Player are trademarks of their owners." };
const juce::String affiliationText { "Solstice is not affiliated with ROLI." };

// The banner art is 720 by 190 units.
constexpr float bannerRatio { 190.0f / 720.0f };

int widthOf(const juce::String& text, const tokens::TypeRole& role)
{
    return static_cast<int>(std::ceil(textWidth(text, role)));
}

// The gap between a line of text and the link that continues it. It is the width of one space in the detail role.
int linkGap()
{
    return widthOf(" ", tokens::type::detail);
}
} // namespace

juce::String licensesUrl(const AboutModel& model)
{
    const auto reference = model.commit.isNotEmpty() ? model.commit : juce::String("main");
    return "https://github.com/sabbour/solstice/blob/" + reference + "/THIRD_PARTY_NOTICES.md";
}

// The banner carries the SOLSTICE wordmark, so the card has no separate title.
class AboutPanel::Banner final : public juce::Component
{
public:
    Banner()
    {
        setTitle("Solstice banner");
        setInterceptsMouseClicks(false, false);
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto* banner = aboutBanner();
        if (banner == nullptr)
            return;
        // Fit the SVG viewBox, not the path bounds, so the art fills the banner as the SVG lays it out.
        const auto* composite = dynamic_cast<const juce::DrawableComposite*>(banner);
        const auto viewBox = composite != nullptr ? composite->getContentArea() : banner->getDrawableBounds();
        banner->draw(graphics, 1.0f,
                     juce::RectanglePlacement(juce::RectanglePlacement::centred).getTransformToFit(viewBox, getLocalBounds().toFloat()));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
    }
};

// The trademark note is one read-only text on two lines.
class AboutPanel::Paragraph final : public juce::Component
{
public:
    Paragraph()
    {
        setTitle("Trademark note");
        setDescription(trademarkText + " " + affiliationText);
        setInterceptsMouseClicks(false, false);
    }

    static int preferredHeight()
    {
        return tokens::type::caption.lineHeight * 2;
    }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        const auto line = tokens::type::caption.lineHeight;
        drawText(graphics, trademarkText, area.removeFromTop(line), tokens::type::caption, juce::Justification::centred);
        drawText(graphics, affiliationText, area.removeFromTop(line), tokens::type::caption, juce::Justification::centred);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    }
};

AboutPanel::AboutPanel() : banner_(std::make_unique<Banner>()), trademarks_(std::make_unique<Paragraph>())
{
    setTitle("About Solstice");
    // The panel is a focus container, so Tab and Shift+Tab stay in the card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    IconButtonModel close;
    close.id = "about.close";
    close.label = "Close";
    close.icon = Icon::Close;
    close.compact = true;
    close_.setModel(close);
    close_.setEventCallback([this](const ItemEvent&) { send({ AboutAction::Kind::Close, {} }); });
    attachHelp(close_, catalogHelp("about.close"));

    version_.setAccessibleName("Version");
    build_.setAccessibleName("Build");
    author_.setAccessibleName("Author");
    author_.setText(authorText);
    credits_.setAccessibleName("Credits");
    credits_.setText(creditsText);
    source_.setAccessibleName("Source code");
    source_.setText(sourceText);
    feedback_.setAccessibleName("Feedback");
    feedback_.setText(feedbackText);
    licenses_.onClick = [this] { send({ AboutAction::Kind::OpenLink, licensesUrl(model_) }); };
    repository_.onClick = [this] { send({ AboutAction::Kind::OpenLink, solsticeRepositoryUrl }); };
    issues_.onClick = [this] { send({ AboutAction::Kind::OpenLink, solsticeIssuesUrl }); };
    attachHelp(licenses_, catalogHelp("about.licenses"));
    attachHelp(repository_, catalogHelp("about.repository"));
    attachHelp(issues_, catalogHelp("about.issues"));

    for (auto* control : controls())
        addAndMakeVisible(control);

    setModel({});
}

AboutPanel::~AboutPanel() = default;

std::optional<HelpModel> AboutPanel::helpModel() const
{
    return catalogHelp("dialog.about");
}

void AboutPanel::setModel(AboutModel model)
{
    model_ = std::move(model);
    version_.setText("Version " + model_.version);
    build_.setText("Build " + model_.commit);
    build_.setVisible(model_.commit.isNotEmpty());
    resized();
}

void AboutPanel::setActionCallback(std::function<void(const AboutAction&)> callback)
{
    callback_ = std::move(callback);
}

void AboutPanel::send(AboutAction action)
{
    if (callback_)
        callback_(action);
}

std::vector<juce::Component*> AboutPanel::controls()
{
    return { banner_.get(), &close_,    &version_,    &build_,    &author_, &credits_,
             &licenses_,    &source_,   &repository_, &feedback_, &issues_, trademarks_.get() };
}

juce::Rectangle<int> AboutPanel::cardBounds() const
{
    return getLocalBounds().withSizeKeepingCentre(tokens::canvas::aboutCard.width, tokens::canvas::aboutCard.height);
}

void AboutPanel::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
    const auto card = cardBounds();
    drawTileFrame(graphics, card.toFloat());

    // The feedback line ends with a period after the link.
    const auto period = issues_.getBounds().withX(issues_.getRight()).withWidth(widthOf(".", tokens::type::detail));
    drawText(graphics, ".", period, tokens::type::detail);

    // A hairline divides the build and support lines from the trademark note.
    const auto divider = trademarks_->getY() - tokens::space::md;
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.fillRect(juce::Rectangle<float>(static_cast<float>(card.getX() + tokens::space::xxl), static_cast<float>(divider),
                                             static_cast<float>(card.getWidth() - tokens::space::xxl * 2), tokens::size::hairline));
}

void AboutPanel::resized()
{
    const auto card = cardBounds();
    auto content = card.reduced(tokens::space::md);

    const auto bannerHeight = juce::roundToInt(static_cast<float>(content.getWidth()) * bannerRatio);
    const auto banner = content.removeFromTop(bannerHeight);
    banner_->setBounds(banner);
    const auto size = close_.preferredSize();
    close_.setBounds(banner.getRight() - tokens::space::sm - size, banner.getY() + tokens::space::sm, size, size);

    // The text block sits at the centre of the space under the banner.
    const auto line = tokens::type::detail.lineHeight;
    const auto showsBuild = build_.isVisible();
    const auto blockHeight = line + (showsBuild ? line : 0) + tokens::space::md + line * 4 + tokens::space::md * 2
                           + static_cast<int>(tokens::size::hairline) + Paragraph::preferredHeight();
    content.removeFromTop(juce::jmax(0, (content.getHeight() - blockHeight) / 2));

    version_.setBounds(content.removeFromTop(line));
    if (showsBuild)
        build_.setBounds(content.removeFromTop(line));
    content.removeFromTop(tokens::space::md);

    // Each credit and support line and its link are one centred group.
    const auto linkRow = [this, line, &content](TextLine& text, LinkButton& link, int trailing)
    {
        const auto textWidth = widthOf(text.getText(), tokens::type::detail);
        const auto total = textWidth + linkGap() + link.preferredWidth() + trailing;
        auto row = content.removeFromTop(line).withSizeKeepingCentre(total, line);
        text.setBounds(row.removeFromLeft(textWidth));
        row.removeFromLeft(linkGap());
        link.setBounds(row.removeFromLeft(link.preferredWidth()));
    };
    author_.setBounds(content.removeFromTop(line));
    linkRow(credits_, licenses_, 0);
    linkRow(source_, repository_, 0);
    linkRow(feedback_, issues_, widthOf(".", tokens::type::detail));

    content.removeFromTop(tokens::space::md * 2 + static_cast<int>(tokens::size::hairline));
    trademarks_->setBounds(content.removeFromTop(Paragraph::preferredHeight()));
}

bool AboutPanel::keyPressed(const juce::KeyPress& key)
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        send({ AboutAction::Kind::Close, {} });
        return true;
    }

    return false;
}
} // namespace solstice::ui
