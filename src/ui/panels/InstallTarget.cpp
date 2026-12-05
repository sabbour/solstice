#include "panels/InstallTarget.h"

#include "theme/SolsticeTheme.h"

#include "components/Icons.h"

namespace solstice::ui
{
namespace
{
constexpr int treeRowHeight { tokens::type::detail.lineHeight + tokens::space::xs };
constexpr int treeIndent { tokens::space::lg };
constexpr int groupTitleHeight { tokens::type::sectionTitle.lineHeight + tokens::space::sm };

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

InstallTarget::InstallTarget()
    : SectionTile("Install"), tree_(std::make_unique<PackageTree>())
{
    destination_.setEventCallback([this](const TextEvent& event)
    {
        if (event.gesture == TextGesture::Commit)
            send({ InstallAction::SetDestination, event.text, model_.policy, {} });
    });
    destination_.setBrowseCallback([this](const BrowseRequested& request)
    {
        send({ InstallAction::BrowseDestination, request.path, model_.policy, {} });
    });
    policy_.setOptions({ collisionPolicyText(CollisionPolicy::BackUpAndReplace), collisionPolicyText(CollisionPolicy::Skip) });
    policy_.setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture != ControlGesture::Commit && event.gesture != ControlGesture::Reset)
            return;

        // The option index is the enum order: 0 is BackUpAndReplace and 1 is Skip.
        const auto policy = juce::roundToInt(event.value) == 0 ? CollisionPolicy::BackUpAndReplace : CollisionPolicy::Skip;

        if (policy != model_.policy)
            send({ InstallAction::SetPolicy, {}, policy, {} });
    });
    install_.onClick = [this] { installSelected(); };

    addAndMakeVisible(destination_);
    addAndMakeVisible(policy_);
    addAndMakeVisible(*tree_);
    addChildComponent(progress_);
    addAndMakeVisible(install_);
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

    TextModel destination;
    destination.id = model_.id + ".destination";
    destination.label = "Target";
    destination.text = model_.destination;
    destination.placeholder = "Select the Soundpacks folder";
    destination.detail = "ROLI Studio Player reads packs from this folder.";
    destination.enabled = !model_.installing;
    destination.invalid = model_.destinationError.isNotEmpty();
    destination.errorText = model_.destinationError;
    destination_.setModel(destination);

    ControlModel policy;
    policy.id = model_.id + ".policy";
    policy.label = "On collision";
    policy.value = model_.policy == CollisionPolicy::BackUpAndReplace ? 0.0 : 1.0;
    policy.maximum = 1.0;
    policy.enabled = !model_.installing;
    policy_.setModel(policy);

    while (messages_.size() < model_.validation.size())
    {
        auto message = std::make_unique<ValidationMessage>();
        addChildComponent(*message);
        messages_.push_back(std::move(message));
    }

    for (std::size_t index = 0; index < messages_.size(); ++index)
    {
        const auto shown = index < model_.validation.size();
        messages_[index]->setVisible(shown);

        if (shown)
            messages_[index]->setModel(model_.validation[index]);
    }

    tree_->setNodes(model_.preview);
    progress_.setVisible(model_.installing);
    progress_.setValue(model_.progress);
    progress_.setTitle("Install progress");

    const auto count = model_.selectedPackIds.size();
    install_.setButtonText(count > 0 ? "Install Selected (" + juce::String(count) + ")" : juce::String("Install Selected"));
    install_.setComponentID(model_.id + ".install");
    install_.setDescription(readiness_.text);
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
    // The install job owns the target and the policy until it ends.
    if (!model_.installing && callback_)
        callback_(event);
}

void InstallTarget::installSelected()
{
    if (readiness_.enabled)
        send({ InstallAction::InstallSelected, model_.destination, model_.policy, model_.selectedPackIds });
}

int InstallTarget::validationHeight() const
{
    if (model_.validation.empty())
        return tokens::type::detail.lineHeight;

    auto height = 0;

    for (std::size_t index = 0; index < model_.validation.size(); ++index)
        height += messages_[index]->preferredHeight() + (index > 0 ? tokens::space::xs : 0);

    return height;
}

int InstallTarget::progressHeight() const
{
    if (!model_.installing)
        return 0;

    return tokens::type::detail.lineHeight + tokens::space::xs + tokens::space::sm + tokens::space::lg;
}

int InstallTarget::preferredHeight() const
{
    return heightForContent(destination_.preferredHeight() + tokens::space::sm + policy_.preferredHeight()
                            + tokens::space::sm + groupTitleHeight + validationHeight()
                            + tokens::space::lg + groupTitleHeight + treeHeight(model_.preview.size())
                            + tokens::space::lg + progressHeight()
                            + tokens::size::controlHeight + tokens::space::xs + tokens::type::detail.lineHeight);
}

void InstallTarget::paint(juce::Graphics& graphics)
{
    SectionTile::paint(graphics);
    drawText(graphics, "VALIDATION", validationTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);
    drawText(graphics, "PACKAGE PREVIEW", treeTitle_.withHeight(tokens::type::sectionTitle.lineHeight),
             tokens::type::sectionTitle);

    if (model_.validation.empty())
        drawText(graphics, "Select a pack to validate it.",
                 validationTitle_.translated(0, groupTitleHeight).withHeight(tokens::type::detail.lineHeight),
                 tokens::type::caption);

    if (model_.installing)
        drawText(graphics, model_.progressText, progressText_, tokens::type::detail);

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

    for (std::size_t index = 0; index < model_.validation.size(); ++index)
    {
        if (index > 0)
            validation.removeFromTop(tokens::space::xs);

        messages_[index]->setBounds(validation.removeFromTop(messages_[index]->preferredHeight()));
    }

    content.removeFromTop(tokens::space::lg);
    treeTitle_ = content.removeFromTop(groupTitleHeight);
    tree_->setBounds(content.removeFromTop(treeHeight(model_.preview.size())));
    content.removeFromTop(tokens::space::lg);

    if (model_.installing)
    {
        progressText_ = content.removeFromTop(tokens::type::detail.lineHeight);
        content.removeFromTop(tokens::space::xs);
        progress_.setBounds(content.removeFromTop(tokens::space::sm));
        content.removeFromTop(tokens::space::lg);
    }

    install_.setBounds(content.removeFromTop(tokens::size::controlHeight));
    content.removeFromTop(tokens::space::xs);
    reasonText_ = content.removeFromTop(tokens::type::detail.lineHeight);
}
} // namespace solstice::ui
