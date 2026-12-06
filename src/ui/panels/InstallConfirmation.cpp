#include "panels/InstallConfirmation.h"

#include "components/Checkbox.h"
#include "components/Icons.h"
#include "components/StatusBadge.h"
#include "theme/SolsticeTheme.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
// A row thumbnail is half of the pack details well, so the two previews keep one scale.
constexpr int thumbnailSize { tokens::size::coverArt / 2 };
constexpr int groupTitleHeight { tokens::type::sectionTitle.lineHeight + tokens::space::sm };
constexpr int headerHeight { tokens::space::tilePaddingY + tokens::type::pageTitle.lineHeight
                             + tokens::type::pageSubtitle.lineHeight + tokens::space::sm
                             + tokens::type::detail.lineHeight + tokens::space::md };
constexpr int footerHeight { tokens::space::md + tokens::size::controlHeight + tokens::space::lg };

const juce::String snapshotNote { "Solstice freezes the packs as they are now. Edits after this point go into the next install." };

int cardWidth(int panelWidth)
{
    return juce::jmax(0, juce::jmin(tokens::size::modalMaxWidth, panelWidth - tokens::space::pageMinMargin * 2));
}

// The card starts under the top bar, so the selected tab stays visible through the scrim.
constexpr int cardTop()
{
    return tokens::size::topBarHeight + tokens::space::gutter;
}

// Splits text into lines that fit the width. A word that is wider than the width gets its own line.
juce::StringArray wrap(const juce::String& text, const tokens::TypeRole& role, int width)
{
    juce::StringArray lines;
    juce::String line;

    for (const auto& word : juce::StringArray::fromTokens(text, " ", {}))
    {
        const auto candidate = line.isEmpty() ? word : line + " " + word;

        if (line.isNotEmpty() && textWidth(candidate, role) > static_cast<float>(width))
        {
            lines.add(line);
            line = word;
        }
        else
        {
            line = candidate;
        }
    }

    if (line.isNotEmpty())
        lines.add(line);

    return lines;
}

int wrappedHeight(const juce::String& text, const tokens::TypeRole& role, int width)
{
    return wrap(text, role, width).size() * role.lineHeight;
}

void drawWrapped(juce::Graphics& graphics, const juce::String& text, juce::Rectangle<int> area,
                 const tokens::TypeRole& role, juce::Colour ink)
{
    for (const auto& line : wrap(text, role, area.getWidth()))
        drawText(graphics, line, area.removeFromTop(role.lineHeight), role, ink);
}

juce::String summaryText(const PlannedPack& pack)
{
    const juce::String separator { juce::CharPointer_UTF8(" \xC2\xB7 ") };
    PackItem item;
    item.mpeCount = pack.mpeCount;
    item.standardCount = pack.standardCount;
    auto text = packContentsText(item);

    for (const auto& part : { pack.manifestId, pack.version })
        if (part.isNotEmpty())
            text << separator << part;

    return text;
}

// Returns the line under the summary. A replacement uses the note in its approval box.
juce::String messageText(const PlannedPack& pack)
{
    switch (pack.action)
    {
        case PlannedAction::New:
            return "Installs to " + pack.installPath;
        case PlannedAction::Replace:
            return "Installed version " + pack.installedVersion
                 + " moves to a backup before the new pack goes in. Solstice keeps the backup.";
        case PlannedAction::Skip:
            return "Version " + pack.installedVersion + " is installed. Solstice keeps it and skips this pack.";
        case PlannedAction::Blocked:
            return pack.errorText;
    }

    return {};
}
} // namespace

/**
 * One planned pack: the thumbnail, the name and the action badge, the
 * contents, and the message. A replacement row adds a box with the backup
 * path and the approval checkbox. Only the checkbox takes focus.
 */
class InstallConfirmation::PackRow final : public juce::Component
{
public:
    std::function<void(bool)> onApprove;

    PackRow()
    {
        approve_.setEventCallback([this](const ControlEvent& event)
        {
            if ((event.gesture == ControlGesture::Commit || event.gesture == ControlGesture::Reset) && onApprove)
                onApprove(event.value >= 0.5);
        });
        addAndMakeVisible(status_);
        addChildComponent(approve_);
    }

    void setPack(const PlannedPack& pack, const juce::String& ownerId)
    {
        pack_ = pack;
        setComponentID(ownerId + ".pack." + pack_.packId);
        setTitle(pack_.name);
        status_.setStatus(plannedActionText(pack_.action), plannedActionTone(pack_.action));

        ControlModel approve;
        approve.id = ownerId + ".approve." + pack_.packId;
        approve.label = "Replace " + pack_.name + " and keep the backup";
        approve.value = pack_.approved ? 1.0 : 0.0;
        approve.maximum = 1.0;
        approve_.setModel(approve);
        approve_.setVisible(replaces());

        auto description = status_.text() + ". " + summaryText(pack_) + ". " + messageText(pack_);
        if (replaces())
            description << " Backup: " << pack_.backupPath;
        setDescription(description);
        resized();
        repaint();
    }

    int heightForWidth(int width) const
    {
        return tokens::space::rowPaddingY * 2 + juce::jmax(thumbnailSize, textHeight(textColumnWidth(width)));
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto bounds = getLocalBounds().toFloat();
        drawInsetFrame(graphics, bounds);

        // A replacement or an error gets a colored edge, and its badge also names the state.
        if (pack_.action == PlannedAction::Replace || pack_.action == PlannedAction::Blocked)
        {
            graphics.setColour(colour(toneColour(plannedActionTone(pack_.action))));
            graphics.fillRect(bounds.withWidth(tokens::size::indicatorWidth));
        }

        const auto thumb = thumbnailBounds().toFloat();
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(thumb, tokens::size::insetRadius);
        drawInsetFrame(graphics, thumb);
        if (pack_.coverArt.isValid())
            graphics.drawImage(pack_.coverArt, thumb.reduced(tokens::size::hairline), juce::RectanglePlacement::centred);

        auto text = textColumn();
        auto title = text.removeFromTop(tokens::type::itemTitle.lineHeight);
        drawText(graphics, pack_.name, title.withTrimmedRight(status_.getWidth() + tokens::space::sm), tokens::type::itemTitle);
        text.removeFromTop(tokens::space::xs);
        drawText(graphics, summaryText(pack_), text.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);

        if (!replaces())
        {
            text.removeFromTop(tokens::space::xs);
            const auto ink = pack_.action == PlannedAction::Blocked ? tokens::colour::error : tokens::colour::secondaryInk;
            drawWrapped(graphics, messageText(pack_), text, tokens::type::detail, colour(ink));
            return;
        }

        text.removeFromTop(tokens::space::sm);
        const auto box = text.withHeight(boxHeight(text.getWidth()));
        drawInsetFrame(graphics, box.toFloat());

        auto inner = box.reduced(tokens::space::md, tokens::space::sm);
        const auto note = messageText(pack_);
        drawWrapped(graphics, note, inner, tokens::type::detail, colour(tokens::colour::secondaryInk));
        inner.removeFromTop(wrappedHeight(note, tokens::type::detail, inner.getWidth()) + tokens::space::sm);

        auto backup = inner.removeFromTop(tokens::type::detail.lineHeight);
        const auto icon = iconSize(false);
        drawIcon(graphics, Icon::Folder, backup.removeFromLeft(icon).toFloat(), colour(tokens::colour::secondaryInk));
        backup.removeFromLeft(tokens::space::sm);
        const juce::String label { "Backup" };
        drawText(graphics, label, backup.removeFromLeft(static_cast<int>(std::ceil(textWidth(label, tokens::type::controlLabel)))),
                 tokens::type::controlLabel, colour(tokens::colour::primaryInk));
        backup.removeFromLeft(tokens::space::sm);
        drawText(graphics, pack_.backupPath, backup, tokens::type::detail);
    }

    void resized() override
    {
        const auto title = textColumn().withHeight(tokens::type::itemTitle.lineHeight);
        const auto width = juce::jmin(title.getWidth(), status_.preferredWidth());
        status_.setBounds(title.withLeft(title.getRight() - width));

        if (!replaces())
            return;

        auto text = textColumn().withTrimmedTop(tokens::type::itemTitle.lineHeight + tokens::space::xs
                                                + tokens::type::detail.lineHeight + tokens::space::sm);
        auto inner = text.withHeight(boxHeight(text.getWidth())).reduced(tokens::space::md, tokens::space::sm);
        inner.removeFromTop(wrappedHeight(messageText(pack_), tokens::type::detail, inner.getWidth()) + tokens::space::sm
                            + tokens::type::detail.lineHeight + tokens::space::sm);
        approve_.setBounds(inner.removeFromTop(approve_.preferredHeight()));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

private:
    bool replaces() const noexcept
    {
        return pack_.action == PlannedAction::Replace;
    }

    static int textColumnWidth(int width)
    {
        return juce::jmax(0, width - tokens::space::rowPaddingX * 2 - thumbnailSize - tokens::space::md);
    }

    juce::Rectangle<int> thumbnailBounds() const
    {
        return { tokens::space::rowPaddingX, tokens::space::rowPaddingY, thumbnailSize, thumbnailSize };
    }

    juce::Rectangle<int> textColumn() const
    {
        return getLocalBounds()
            .reduced(tokens::space::rowPaddingX, tokens::space::rowPaddingY)
            .withTrimmedLeft(thumbnailSize + tokens::space::md);
    }

    int boxHeight(int width) const
    {
        const auto inner = width - tokens::space::md * 2;
        return tokens::space::sm + wrappedHeight(messageText(pack_), tokens::type::detail, inner) + tokens::space::sm
             + tokens::type::detail.lineHeight + tokens::space::sm + approve_.preferredHeight() + tokens::space::sm;
    }

    int textHeight(int width) const
    {
        const auto top = tokens::type::itemTitle.lineHeight + tokens::space::xs + tokens::type::detail.lineHeight;

        if (replaces())
            return top + tokens::space::sm + boxHeight(width);

        return top + tokens::space::xs + wrappedHeight(messageText(pack_), tokens::type::detail, width);
    }

    PlannedPack pack_;
    StatusBadge status_;
    Checkbox approve_;
};

/** Scrolling part of the card: the pack rows, the batch validation, and the snapshot note. */
class InstallConfirmation::Body final : public juce::Component
{
public:
    explicit Body(InstallConfirmation& owner) : owner_(owner)
    {
        addAndMakeVisible(validation_);
    }

    void update()
    {
        const auto& model = owner_.model_;

        while (rows_.size() < model.packs.size())
        {
            auto row = std::make_unique<PackRow>();
            addChildComponent(*row);
            rows_.push_back(std::move(row));
        }

        for (std::size_t index = 0; index < rows_.size(); ++index)
        {
            const auto shown = index < model.packs.size();
            rows_[index]->setVisible(shown);

            if (!shown)
                continue;

            const auto packId = model.packs[index].packId;
            rows_[index]->onApprove = [this, packId](bool approved)
            { owner_.send({ ConfirmationAction::Approve, owner_.model_.previewId, packId, approved, {} }); };
            rows_[index]->setPack(model.packs[index], model.id);
        }

        validation_.setModel(model.validation);
    }

    int heightForWidth(int width) const
    {
        auto height = 0;

        for (std::size_t index = 0; index < owner_.model_.packs.size(); ++index)
            height += rows_[index]->heightForWidth(width) + tokens::space::sm;

        return height + tokens::space::md + groupTitleHeight + validation_.preferredHeight() + tokens::space::md
             + wrappedHeight(snapshotNote, tokens::type::detail, width);
    }

    void paint(juce::Graphics& graphics) override
    {
        drawText(graphics, "VALIDATION", validationTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
                 tokens::type::sectionTitle);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(validationTitle_.withTop(validationTitle_.getBottom() - static_cast<int>(tokens::size::hairline))
                              .withHeight(static_cast<int>(tokens::size::hairline)));
        drawWrapped(graphics, snapshotNote, note_, tokens::type::detail, colour(tokens::colour::secondaryInk));
    }

    void resized() override
    {
        auto area = getLocalBounds();

        for (std::size_t index = 0; index < owner_.model_.packs.size(); ++index)
        {
            rows_[index]->setBounds(area.removeFromTop(rows_[index]->heightForWidth(area.getWidth())));
            area.removeFromTop(tokens::space::sm);
        }

        area.removeFromTop(tokens::space::md);
        validationTitle_ = area.removeFromTop(groupTitleHeight);
        validation_.setBounds(area.removeFromTop(validation_.preferredHeight()));
        area.removeFromTop(tokens::space::md);
        note_ = area;
    }

private:
    InstallConfirmation& owner_;
    std::vector<std::unique_ptr<PackRow>> rows_;
    ValidationMessage validation_;
    juce::Rectangle<int> validationTitle_;
    juce::Rectangle<int> note_;
};

/** Modal card. It draws the header and the footer text. The viewport and the buttons are its children. */
class InstallConfirmation::Card final : public juce::Component
{
public:
    explicit Card(InstallConfirmation& owner) : owner_(owner) {}

    void paint(juce::Graphics& graphics) override
    {
        drawTileFrame(graphics, getLocalBounds().toFloat());

        auto header = getLocalBounds().reduced(tokens::space::tilePaddingX, 0).withTrimmedTop(tokens::space::tilePaddingY);
        drawText(graphics, owner_.readiness_.buttonText, header.removeFromTop(tokens::type::pageTitle.lineHeight),
                 tokens::type::pageTitle);
        drawText(graphics, "Solstice validated the selected packs. Check the plan, then install.",
                 header.removeFromTop(tokens::type::pageSubtitle.lineHeight), tokens::type::pageSubtitle);
        header.removeFromTop(tokens::space::sm);

        auto target = header.removeFromTop(tokens::type::detail.lineHeight);
        const juce::String label { "Target" };
        drawText(graphics, label, target.removeFromLeft(static_cast<int>(std::ceil(textWidth(label, tokens::type::controlLabel)))),
                 tokens::type::controlLabel);
        target.removeFromLeft(tokens::space::md);
        drawText(graphics, owner_.model_.target, target, tokens::type::detail);

        // A hairline separates the footer from the scrolling rows.
        const auto footer = getLocalBounds().removeFromBottom(footerHeight).reduced(tokens::space::tilePaddingX, 0);
        graphics.setColour(colour(tokens::colour::hairline));
        graphics.fillRect(footer.withHeight(static_cast<int>(tokens::size::hairline)));

        const auto hint = footer.withTrimmedTop(tokens::space::md)
                              .withHeight(tokens::size::controlHeight)
                              .withRight(owner_.cancel_.getX() - tokens::space::md);
        drawText(graphics, owner_.readiness_.text, hint, tokens::type::detail,
                 colour(owner_.readiness_.enabled ? tokens::colour::secondaryInk : tokens::colour::caption));
    }

private:
    InstallConfirmation& owner_;
};

InstallConfirmation::InstallConfirmation()
    : card_(std::make_unique<Card>(*this)), body_(std::make_unique<Body>(*this))
{
    setTitle("Confirm installation");
    // The panel is a focus container, so Tab and Shift+Tab stay in the modal card.
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(false);

    cancel_.onClick = [this] { cancel(); };
    install_.onClick = [this] { install(); };
    cancel_.setDescription("Close the confirmation and install nothing.");

    viewport_.setViewedComponent(body_.get(), false);
    viewport_.setScrollBarsShown(true, false);
    // The viewport is not a Tab stop. AppShell scrolls it to the focused control.
    viewport_.setWantsKeyboardFocus(false);
    card_->addAndMakeVisible(viewport_);
    card_->addAndMakeVisible(cancel_);
    card_->addAndMakeVisible(install_);
    addAndMakeVisible(*card_);
    setModel({});
}

InstallConfirmation::~InstallConfirmation()
{
    cancel_.onClick = nullptr;
    install_.onClick = nullptr;
    viewport_.setViewedComponent(nullptr, false);
}

void InstallConfirmation::setModel(InstallConfirmationModel model)
{
    model_ = std::move(model);
    readiness_ = confirmationReadiness(model_);
    setComponentID(model_.id);
    body_->update();

    cancel_.setComponentID(model_.id + ".cancel");
    install_.setComponentID(model_.id + ".install");
    install_.setButtonText(readiness_.buttonText);
    install_.setDescription(readiness_.text);
    install_.setEnabled(readiness_.enabled);
    resized();
    repaint();
}

void InstallConfirmation::setEventCallback(ConfirmationCallback callback)
{
    callback_ = std::move(callback);
}

void InstallConfirmation::send(ConfirmationEvent event)
{
    if (callback_)
        callback_(event);
}

void InstallConfirmation::cancel()
{
    send({ ConfirmationAction::Cancel, model_.previewId, {}, false, {} });
}

void InstallConfirmation::install()
{
    if (!readiness_.enabled)
        return;

    juce::StringArray approved;

    for (const auto& pack : model_.packs)
        if (pack.action == PlannedAction::Replace && pack.approved)
            approved.add(pack.packId);

    send({ ConfirmationAction::Install, model_.previewId, {}, false, approved });
}

int InstallConfirmation::cardHeightForWidth(int width) const
{
    return headerHeight + body_->heightForWidth(width - tokens::space::tilePaddingX * 2) + footerHeight;
}

juce::Rectangle<int> InstallConfirmation::cardBounds() const
{
    const auto width = cardWidth(getWidth());
    // A short window gives the card less height. The viewport in the card then scrolls the rows.
    const auto height = juce::jmin(cardHeightForWidth(width), getHeight() - cardTop() - tokens::space::gutter);
    return { (getWidth() - width) / 2, cardTop(), width, juce::jmax(0, height) };
}

int InstallConfirmation::naturalHeight(int width) const
{
    return cardTop() + cardHeightForWidth(cardWidth(width)) + tokens::space::gutter;
}

void InstallConfirmation::paint(juce::Graphics& graphics)
{
    graphics.fillAll(colour(tokens::colour::scrim));
}

void InstallConfirmation::resized()
{
    card_->setBounds(cardBounds());

    auto content = card_->getLocalBounds().reduced(tokens::space::tilePaddingX, 0);
    content.removeFromTop(headerHeight);
    auto footer = content.removeFromBottom(footerHeight).withTrimmedTop(tokens::space::md).withHeight(tokens::size::controlHeight);
    install_.setBounds(footer.removeFromRight(install_.preferredWidth(tokens::space::lg)));
    footer.removeFromRight(tokens::space::sm);
    cancel_.setBounds(footer.removeFromRight(cancel_.preferredWidth(tokens::space::lg)));

    viewport_.setBounds(content);

    // A vertical scroll bar takes width from the rows. They then lay out again at the smaller width.
    auto width = content.getWidth();
    auto height = body_->heightForWidth(width);
    if (height > content.getHeight())
    {
        width -= viewport_.getScrollBarThickness();
        height = body_->heightForWidth(width);
    }
    body_->setSize(width, height);
}

bool InstallConfirmation::keyPressed(const juce::KeyPress& key)
{
    // Escape from any control in the card comes here, because the controls do not use it.
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        cancel();
        return true;
    }

    return false;
}
} // namespace solstice::ui
