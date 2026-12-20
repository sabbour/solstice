#include "panels/InstallTarget.h"

#include "theme/SolsticeTheme.h"

#include "components/Icons.h"

#include <cmath>

namespace solstice::ui
{
namespace
{
constexpr int treeRowHeight { tokens::type::detail.lineHeight + tokens::space::xs };
constexpr int treeIndent { tokens::space::lg };
constexpr int groupTitleHeight { tokens::type::sectionTitle.lineHeight + tokens::space::sm };
constexpr int roliStepLines { 3 };
constexpr int progressRowHeight { tokens::type::itemTitle.lineHeight + tokens::space::xs + tokens::type::detail.lineHeight };

int treeHeight(std::size_t nodes)
{
    return tokens::space::sm * 2 + treeRowHeight * static_cast<int>(juce::jmax<std::size_t>(1, nodes));
}

// Returns true if a later node is a child of the same parent at depth level + 1, before the tree leaves that parent.
bool hasLaterSibling(const std::vector<PackageNode>& nodes, std::size_t index, int level)
{
    for (auto next = index + 1; next < nodes.size(); ++next)
    {
        if (nodes[next].depth <= level)
            return false;

        if (nodes[next].depth == level + 1)
            return true;
    }

    return false;
}
} // namespace

/**
 * Read-only tree of the package files. Each depth adds one indent. Guide
 * lines join each node to its parent, as in a file explorer. It takes no input.
 */
class InstallTarget::PackageTree final : public juce::Component
{
public:
    PackageTree()
    {
        setInterceptsMouseClicks(false, false);
        setTitle("Package preview");
    }

    void setNodes(std::vector<PackageNode> nodes)
    {
        nodes_ = std::move(nodes);
        juce::StringArray names;

        for (const auto& node : nodes_)
            names.add(node.name);

        setDescription(names.joinIntoString(", "));
        repaint();
    }

    void paint(juce::Graphics& graphics) override
    {
        const auto area = getLocalBounds().toFloat();
        graphics.setColour(colour(tokens::colour::display));
        graphics.fillRoundedRectangle(area, tokens::size::insetRadius);
        drawInsetFrame(graphics, area);

        auto rows = getLocalBounds().reduced(tokens::space::md, tokens::space::sm);

        if (nodes_.empty())
        {
            drawText(graphics, "Select a pack to show its package.", rows, tokens::type::caption, juce::Justification::centred);
            return;
        }

        const auto icon = static_cast<float>(iconSize(true));
        // A guide line runs through the centre of the parent icon column.
        const auto guideX = [&rows, icon](int level)
        {
            return static_cast<float>(rows.getX() + level * treeIndent) + icon * 0.5f;
        };

        for (std::size_t index = 0; index < nodes_.size(); ++index)
        {
            const auto& node = nodes_[index];
            const auto row = rows.removeFromTop(treeRowHeight);
            const auto top = static_cast<float>(row.getY());
            const auto centre = static_cast<float>(row.getCentreY());
            const auto bottom = static_cast<float>(row.getBottom());

            // Each open ancestor level draws a full-height line. The parent level draws the elbow to this node.
            for (int level = 0; level < node.depth; ++level)
            {
                const auto more = hasLaterSibling(nodes_, index, level);
                const auto x = guideX(level);

                if (level == node.depth - 1)
                {
                    graphics.setColour(colour(tokens::colour::activeTrack));
                    graphics.drawLine(x, top, x, more ? bottom : centre, tokens::size::hairline);
                    // A folder elbow stops at its icon. A file has no icon, so its elbow runs to the text.
                    const auto end = guideX(node.depth) + (node.folder ? -icon * 0.5f : icon * 0.5f);
                    graphics.drawLine(x, centre, end, centre, tokens::size::hairline);
                }
                else if (more)
                {
                    graphics.setColour(colour(tokens::colour::activeTrack));
                    graphics.drawLine(x, top, x, bottom, tokens::size::hairline);
                }
            }

            auto text = row.withTrimmedLeft(node.depth * treeIndent);

            if (node.folder)
                drawIcon(graphics, Icon::Folder, text.removeFromLeft(static_cast<int>(icon)).toFloat(),
                         colour(tokens::colour::secondaryInk));
            else
                text.removeFromLeft(static_cast<int>(icon));

            text.removeFromLeft(tokens::space::xs);
            drawText(graphics, node.name, text, tokens::type::detail,
                     colour(node.folder ? tokens::colour::primaryInk : tokens::colour::secondaryInk));
        }
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::tree);
    }

private:
    std::vector<PackageNode> nodes_;
};

/**
 * One pack of the install job: the name and the state badge, then a progress
 * bar while the job works on the pack, or the detail of its result. It takes
 * no input and no focus.
 */
class InstallTarget::ProgressRow final : public juce::Component
{
public:
    ProgressRow()
    {
        setInterceptsMouseClicks(false, false);
        addAndMakeVisible(status_);
        addChildComponent(bar_);
    }

    void setItem(const PackProgressItem& item, const juce::String& ownerId)
    {
        item_ = item;
        setComponentID(ownerId + ".progress." + item_.packId);
        setTitle(item_.name);
        status_.setStatus(packInstallStateText(item_.state), packInstallStateTone(item_.state));
        bar_.setVisible(isRunningState(item_.state));
        bar_.setValue(item_.progress);
        bar_.setTitle(item_.name + " progress");

        auto description = status_.text();
        if (showsPercent())
            description << ", " << percentText();
        if (item_.detail.isNotEmpty())
            description << ". " << item_.detail;
        setDescription(description);
        resized();
        repaint();
    }

    const PackProgressItem& item() const noexcept { return item_; }

    void paint(juce::Graphics& graphics) override
    {
        auto area = getLocalBounds();
        auto title = area.removeFromTop(tokens::type::itemTitle.lineHeight);
        title.removeFromRight(status_.getWidth() + tokens::space::sm);
        drawText(graphics, item_.name, title, tokens::type::itemTitle);

        area.removeFromTop(tokens::space::xs);
        const auto line = area.removeFromTop(tokens::type::detail.lineHeight);

        if (showsPercent())
            drawText(graphics, percentText(), line.withLeft(bar_.getRight() + tokens::space::sm), tokens::type::detail,
                     juce::Justification::centredRight);
        else if (!bar_.isVisible())
            drawText(graphics, item_.detail, line, tokens::type::detail,
                     colour(packInstallStateTone(item_.state) == StatusTone::Error ? tokens::colour::error
                                                                                   : tokens::colour::secondaryInk));
    }

    void resized() override
    {
        auto area = getLocalBounds();
        const auto title = area.removeFromTop(tokens::type::itemTitle.lineHeight);
        const auto width = juce::jmin(title.getWidth(), status_.preferredWidth());
        status_.setBounds(title.withLeft(title.getRight() - width));

        area.removeFromTop(tokens::space::xs);
        auto line = area.removeFromTop(tokens::type::detail.lineHeight);
        // The percent column keeps the same bar length for each running row.
        line.removeFromRight(static_cast<int>(std::ceil(textWidth("100%", tokens::type::detail))) + tokens::space::sm);
        bar_.setBounds(line.withSizeKeepingCentre(line.getWidth(), tokens::space::sm));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }

private:
    bool showsPercent() const
    {
        return isRunningState(item_.state) && item_.state != PackInstallState::Waiting;
    }

    juce::String percentText() const
    {
        return juce::String(juce::roundToInt(juce::jlimit(0.0, 1.0, item_.progress) * 100.0)) + "%";
    }

    PackProgressItem item_;
    StatusBadge status_;
    ProgressBar bar_;
};

InstallTarget::InstallTarget()
    : SectionTile("Install"), tree_(std::make_unique<PackageTree>())
{
    policy_.setOptions({ collisionPolicyText(CollisionPolicy::BackUpAndReplace), collisionPolicyText(CollisionPolicy::Skip) });
    policy_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;

        // The option index is the enum order: 0 is BackUpAndReplace and 1 is Skip.
        const auto policy = juce::roundToInt(event.value) == 0 ? CollisionPolicy::BackUpAndReplace : CollisionPolicy::Skip;

        if (policy != model_.policy)
            send({ InstallAction::SetPolicy, policy, {} });
    });
    install_.onClick = [this] { installSelected(); };
    roliSetup_.onClick = [this] { openRoliSetup(); };
    openRoliFolder_.onClick = [this] { openRoliFolder(); };
    roliPath_.setAccessibleName("ROLI folder");
    roliSteps_.setMaximumLines(roliStepLines);
    roliSteps_.setText("To restore a ROLI backup, copy the contents of the extracted backup into this folder. "
                       "Keep the Equator2 and Soundpacks folders.");

    addAndMakeVisible(destination_);
    addAndMakeVisible(policy_);
    addAndMakeVisible(*tree_);
    addAndMakeVisible(install_);
    addAndMakeVisible(roliSetup_);
    addAndMakeVisible(roliPath_);
    addAndMakeVisible(roliSteps_);
    addAndMakeVisible(openRoliFolder_);
    setModel({});
}

InstallTarget::~InstallTarget()
{
    install_.onClick = nullptr;
}

void InstallTarget::setModel(InstallTargetModel model)
{
    model_ = std::move(model);
    readiness_ = installReadiness(model_);
    setComponentID(model_.id);

    // Solstice resolves the root. The field is read-only, so it sends no edit and shows no clear or browse button.
    TextModel destination;
    destination.id = model_.id + ".destination";
    destination.label = "Target";
    destination.text = model_.destination;
    destination.placeholder = "Soundpacks folder not found";
    destination.detail = "ROLI Studio Player reads packs from this folder.";
    destination.readOnly = true;
    destination.invalid = model_.destinationError.isNotEmpty();
    destination.errorText = model_.destinationError;
    destination.help = catalogHelp("install.target.destination", std::nullopt,
                                   model_.destinationError.isEmpty()
                                       ? std::vector<HelpNotice> {}
                                       : std::vector { HelpNotice { HelpNoticeKind::InvalidInput, model_.destinationError, {} } });
    destination_.setModel(destination);

    ControlModel policy;
    policy.id = model_.id + ".policy";
    policy.label = "On Collision";
    policy.value = model_.policy == CollisionPolicy::BackUpAndReplace ? 0.0 : 1.0;
    policy.maximum = 1.0;
    policy.enabled = !model_.installing;
    policy.help = catalogHelp("install.target.policy", std::nullopt,
                              model_.installing ? std::vector { installRunningNotice() } : std::vector<HelpNotice> {});
    policy_.setModel(policy);

    shownValidation_ = model_.validation;
    shownValidation_.insert(shownValidation_.end(),
                            model_.previewValidation.begin(), model_.previewValidation.end());

    while (messages_.size() < shownValidation_.size())
    {
        auto message = std::make_unique<ValidationMessage>();
        addChildComponent(*message);
        messages_.push_back(std::move(message));
    }

    for (std::size_t index = 0; index < messages_.size(); ++index)
    {
        const auto shown = index < shownValidation_.size();
        messages_[index]->setVisible(shown);

        if (shown)
            messages_[index]->setModel(shownValidation_[index]);
    }

    while (rows_.size() < model_.progress.size())
    {
        auto row = std::make_unique<ProgressRow>();
        addChildComponent(*row);
        rows_.push_back(std::move(row));
    }

    for (std::size_t index = 0; index < rows_.size(); ++index)
    {
        const auto shown = index < model_.progress.size();
        rows_[index]->setVisible(shown);

        if (shown)
            rows_[index]->setItem(model_.progress[index], model_.id);
    }

    tree_->setNodes(model_.preview);

    while (badges_.size() < model_.patchBadges.size())
    {
        auto badge = std::make_unique<StatusBadge>();
        addChildComponent(*badge);
        badges_.push_back(std::move(badge));
    }

    for (std::size_t index = 0; index < badges_.size(); ++index)
    {
        const auto shown = index < model_.patchBadges.size();
        badges_[index]->setVisible(shown);

        if (shown)
        {
            badges_[index]->setStatus(model_.patchBadges[index].text, model_.patchBadges[index].tone);
            attachHelp(*badges_[index], catalogHelp("install.target.patch", model_.patchBadges[index].text));
            // The badge takes no click. It receives the mouse only so that the pointer finds its help.
            badges_[index]->setInterceptsMouseClicks(true, false);
        }
    }

    const auto count = model_.selectedPackIds.size();
    install_.setButtonText(count > 0 ? "Install Selected (" + juce::String(count) + ")" : juce::String("Install Selected"));
    install_.setComponentID(model_.id + ".install");
    roliSetup_.setComponentID(model_.id + ".roli-setup");
    attachHelp(roliSetup_, catalogHelp("install.target.setup"));
    roliPath_.setComponentID(model_.id + ".roli-folder");
    roliPath_.setText(model_.roliFolder.isNotEmpty() ? model_.roliFolder
                                                     : juce::String("Windows did not report the Public Documents folder."));
    openRoliFolder_.setComponentID(model_.id + ".open-roli-folder");
    attachHelp(openRoliFolder_, catalogHelp("install.target.open-roli-folder"));
    // An enabled button shows what the install does with an existing pack. A disabled button shows the notice.
    attachHelp(install_, catalogHelp("install.target.install",
                                     readiness_.enabled ? std::optional { readiness_.text } : std::nullopt,
                                     readiness_.notice.has_value() ? std::vector { *readiness_.notice }
                                                                   : std::vector<HelpNotice> {}));
    install_.setEnabled(readiness_.enabled);
    resized();
    repaint();
}

void InstallTarget::setEventCallback(InstallTargetCallback callback)
{
    callback_ = std::move(callback);
}

void InstallTarget::send(InstallTargetEvent event)
{
    // The install job owns the policy until it ends.
    if (!model_.installing && callback_)
        callback_(event);
}

void InstallTarget::installSelected()
{
    if (readiness_.enabled)
        send({ InstallAction::InstallSelected, model_.policy, model_.selectedPackIds });
}

void InstallTarget::openRoliSetup()
{
    if (callback_)
        callback_({ InstallAction::OpenRoliSetup, model_.policy, {} });
}

void InstallTarget::openRoliFolder()
{
    if (callback_)
        callback_({ InstallAction::OpenRoliFolder, model_.policy, {} });
}

int InstallTarget::validationHeight() const
{
    if (shownValidation_.empty())
        return tokens::type::detail.lineHeight;

    auto height = 0;

    for (std::size_t index = 0; index < shownValidation_.size(); ++index)
        height += messages_[index]->preferredHeight() + (index > 0 ? tokens::space::xs : 0);

    return height;
}

int InstallTarget::progressHeight() const
{
    if (model_.progress.empty())
        return 0;

    const auto rows = static_cast<int>(model_.progress.size());
    return groupTitleHeight + rows * progressRowHeight + (rows - 1) * tokens::space::sm + tokens::space::lg;
}

int InstallTarget::badgeHeight() const
{
    if (model_.patchBadges.empty())
        return 0;

    const auto rows = static_cast<int>(model_.patchBadges.size());
    return tokens::space::lg + groupTitleHeight + rows * tokens::type::detail.lineHeight + (rows - 1) * tokens::space::xs;
}

int InstallTarget::preferredHeight() const
{
    return heightForContent(destination_.preferredHeight() + tokens::space::sm + policy_.preferredHeight()
                            + tokens::space::sm + groupTitleHeight + validationHeight()
                            + tokens::space::lg + groupTitleHeight + treeHeight(model_.preview.size())
                            + tokens::space::lg + progressHeight()
                            + tokens::size::controlHeight + tokens::space::xs + tokens::type::detail.lineHeight
                            + badgeHeight() + tokens::space::lg + groupTitleHeight + tokens::type::detail.lineHeight
                            + tokens::space::xs + tokens::type::detail.lineHeight * roliStepLines + tokens::space::sm
                            + tokens::size::controlHeight);
}

void InstallTarget::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    drawText(graphics, "VALIDATION", validationTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);
    drawText(graphics, "PACKAGE PREVIEW", treeTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);

    if (shownValidation_.empty())
        drawText(graphics, "Select a pack to validate it.",
                 validationTitle_.translated(0, groupTitleHeight).withHeight(tokens::type::detail.lineHeight),
                 tokens::type::caption);

    if (!model_.progress.empty())
        drawText(graphics, "PROGRESS", progressTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
                 tokens::type::sectionTitle);

    if (!model_.patchBadges.empty())
        drawText(graphics, "ROLI STUDIO PLAYER", badgeTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
                 tokens::type::sectionTitle);

    drawText(graphics, "ROLI FOLDER", roliTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);

    // An enabled button gets a secondary-ink note. A disabled button gets the caption ink, as its next step.
    drawText(graphics, readiness_.text, reasonText_, tokens::type::detail,
             colour(readiness_.enabled ? tokens::colour::secondaryInk : tokens::colour::caption));
}

void InstallTarget::resized()
{
    auto content = contentBounds();
    destination_.setBounds(content.removeFromTop(destination_.preferredHeight()));
    content.removeFromTop(tokens::space::sm);
    policy_.setBounds(content.removeFromTop(policy_.preferredHeight()));
    // The policy reserves an error line under its well, so a small gap is enough.
    content.removeFromTop(tokens::space::sm);

    validationTitle_ = content.removeFromTop(groupTitleHeight);
    auto validation = content.removeFromTop(validationHeight());

    for (std::size_t index = 0; index < shownValidation_.size(); ++index)
    {
        if (index > 0)
            validation.removeFromTop(tokens::space::xs);

        messages_[index]->setBounds(validation.removeFromTop(messages_[index]->preferredHeight()));
    }

    content.removeFromTop(tokens::space::lg);
    treeTitle_ = content.removeFromTop(groupTitleHeight);
    tree_->setBounds(content.removeFromTop(treeHeight(model_.preview.size())));
    content.removeFromTop(tokens::space::lg);

    if (!model_.progress.empty())
    {
        progressTitle_ = content.removeFromTop(groupTitleHeight);

        for (std::size_t index = 0; index < model_.progress.size(); ++index)
        {
            if (index > 0)
                content.removeFromTop(tokens::space::sm);

            rows_[index]->setBounds(content.removeFromTop(progressRowHeight));
        }

        content.removeFromTop(tokens::space::lg);
    }

    install_.setBounds(content.removeFromTop(tokens::size::controlHeight));
    content.removeFromTop(tokens::space::xs);
    reasonText_ = content.removeFromTop(tokens::type::detail.lineHeight);

    if (!model_.patchBadges.empty())
    {
        content.removeFromTop(tokens::space::lg);
        badgeTitle_ = content.removeFromTop(groupTitleHeight);

        for (std::size_t index = 0; index < model_.patchBadges.size(); ++index)
        {
            if (index > 0)
                content.removeFromTop(tokens::space::xs);

            badges_[index]->setBounds(content.removeFromTop(tokens::type::detail.lineHeight));
        }
    }
    content.removeFromTop(tokens::space::lg);
    roliTitle_ = content.removeFromTop(groupTitleHeight);
    roliPath_.setBounds(content.removeFromTop(tokens::type::detail.lineHeight));
    content.removeFromTop(tokens::space::xs);
    roliSteps_.setBounds(content.removeFromTop(tokens::type::detail.lineHeight * roliStepLines));
    content.removeFromTop(tokens::space::sm);
    // Both ROLI actions share one row, so the wide page keeps Install Selected and PRESETS with no scroll.
    auto actions = content.removeFromTop(tokens::size::controlHeight);
    const auto half = (actions.getWidth() - tokens::space::sm) / 2;
    openRoliFolder_.setBounds(actions.removeFromLeft(half));
    actions.removeFromLeft(tokens::space::sm);
    roliSetup_.setBounds(actions);
}
} // namespace solstice::ui
