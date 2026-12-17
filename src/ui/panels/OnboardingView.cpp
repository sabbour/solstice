#include "panels/OnboardingView.h"

#include "components/StatusBadge.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace solstice::ui
{
namespace
{
juce::String utf8(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size()));
}

juce::String utf8(const char* text)
{
    return juce::String(juce::CharPointer_UTF8(text));
}

const juce::String separator { utf8(" \xC2\xB7 ") };

std::unique_ptr<juce::AccessibilityHandler> groupHandler(juce::Component& component)
{
    return std::make_unique<juce::AccessibilityHandler>(component, juce::AccessibilityRole::group);
}

HelpNotice blockedNotice(juce::String reason, juce::String nextAction = {})
{
    return { HelpNoticeKind::DisabledDependency, std::move(reason), std::move(nextAction) };
}

HelpNotice busyNotice()
{
    return blockedNotice("Setup is running.", "Wait for the current task to end.");
}

bool blockedTarget(const OnboardingTargetViewModel& target)
{
    return target.state == TargetState::Missing || target.state == TargetState::Unsupported
        || target.state == TargetState::Busy || target.state == TargetState::Unreadable;
}

// The reasons follow the rules of deriveControls in the same order, so each notice names the rule that blocks the action.
std::vector<HelpNotice> patchNotices(const OnboardingViewModel& viewModel, const OnboardingControls& controls)
{
    if (controls.patchEnabled)
        return {};
    if (viewModel.busy)
        return { busyNotice() };
    if (viewModel.pendingRecovery)
        return { blockedNotice("Setup stopped before it was complete.", "Recover the original files first.") };
    if (blockedTarget(viewModel.exeTarget) || blockedTarget(viewModel.vst3Target))
        return { blockedNotice("A file is not found, not supported, in use, or cannot be read.",
                               "Correct the problem that the file row shows.") };
    if (viewModel.exeTarget.backupState == BackupState::Mismatch || viewModel.vst3Target.backupState == BackupState::Mismatch)
        return { blockedNotice("A backup does not match its file.", "Correct the problem that the file row shows.") };
    return { blockedNotice("Both files are patched.") };
}

std::vector<HelpNotice> continueNotices(const OnboardingViewModel& viewModel, const OnboardingControls& controls)
{
    if (controls.continueEnabled)
        return {};
    if (viewModel.busy)
        return { busyNotice() };
    if (viewModel.journalCheckFailed)
        return { blockedNotice("The setup recovery journal cannot be checked.",
                               "Check the journal again.") };
    if (viewModel.pendingRecovery)
        return { blockedNotice("Setup stopped before it was complete.", "Recover the original files.") };
    return {};
}

std::vector<HelpNotice> createFoldersNotices(const OnboardingViewModel& viewModel, const OnboardingControls& controls)
{
    if (controls.createFoldersEnabled)
        return {};
    if (viewModel.busy)
        return { busyNotice() };
    return { blockedNotice("A folder path is not valid.", "Change the folder that is not valid.") };
}

std::vector<HelpNotice> idleNotices(bool enabled)
{
    return enabled ? std::vector<HelpNotice> {} : std::vector { busyNotice() };
}
} // namespace

class OnboardingView::TargetRow final : public juce::Component, public SettableHelpTarget
{
public:
    explicit TargetRow(std::string_view helpId)
        : helpId_(helpId)
    {
        addAndMakeVisible(status_);
    }

    static int preferredHeight()
    {
        // The row reserves one line for label, path, and status.
        return tokens::space::rowPaddingY + tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight
            + tokens::space::xs + tokens::type::detail.lineHeight + tokens::space::sm;
    }

    void setViewModel(const OnboardingTargetViewModel& viewModel)
    {
        label_ = utf8(viewModel.label);
        path_ = utf8(viewModel.path);
        const auto presentation = presentTarget(viewModel);
        status_.setStatus(utf8(presentation.label), presentation.tone);
        setTitle(label_);
        auto description = path_ + separator + status_.getTitle();

        if (!viewModel.shortHash.empty())
            description << separator << "Hash " << utf8(viewModel.shortHash);

        // The help value is the path, the state, and the hash, so the accessible description keeps them.
        attachHelp(*this, catalogHelp(helpId_, description));
        repaint();
    }

    void resized() override
    {
        status_.setBounds(textArea()
                              .withTrimmedTop(tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight
                                              + tokens::space::xs)
                              .withHeight(tokens::type::detail.lineHeight));
    }

    void paint(juce::Graphics& graphics) override
    {
        drawInsetFrame(graphics, getLocalBounds().toFloat());
        auto text = textArea();
        drawText(graphics, label_, text.removeFromTop(tokens::type::itemTitle.lineHeight), tokens::type::itemTitle);
        drawText(graphics, path_, text.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return groupHandler(*this);
    }

private:
    juce::Rectangle<int> textArea() const
    {
        return getLocalBounds()
            .reduced(tokens::space::rowPaddingX, 0)
            .withTrimmedTop(tokens::space::rowPaddingY);
    }

    std::string_view helpId_;
    juce::String label_;
    juce::String path_;
    StatusBadge status_;
};

class OnboardingView::FolderRow final : public juce::Component, public SettableHelpTarget
{
public:
    explicit FolderRow(std::size_t index)
        : changeButton_("Change", ActionButton::Variant::Secondary)
    {
        changeButton_.setComponentID("changeFolder" + juce::String(static_cast<int>(index)));
        changeButton_.setCompact(true);
        addAndMakeVisible(changeButton_);
    }

    static int preferredHeight()
    {
        return tokens::space::rowPaddingY * 2 + tokens::type::itemTitle.lineHeight + tokens::type::detail.lineHeight;
    }

    void setViewModel(const OnboardingFolderViewModel& viewModel)
    {
        label_ = utf8(viewModel.label);
        path_ = utf8(viewModel.path);
        const auto presentation = presentFolder(viewModel);
        tone_ = presentation.tone;
        status_ = viewModel.state == FolderState::Ready ? juce::String() : utf8(presentation.label);
        setTitle(label_);
        attachHelp(*this, catalogHelp("onboarding.folder", path_ + separator + utf8(presentation.label)));
        canChange_ = viewModel.canChange;
        changeButton_.setVisible(canChange_);
        changeButton_.setTitle("Change " + label_ + " folder");
        repaint();
    }

    ActionButton& changeButton()
    {
        return changeButton_;
    }

    bool canChange() const noexcept
    {
        return canChange_;
    }

    void resized() override
    {
        const auto width = changeButton_.preferredWidth(tokens::space::md);
        changeButton_.setBounds(getLocalBounds()
                                    .reduced(tokens::space::md, 0)
                                    .removeFromRight(width)
                                    .withSizeKeepingCentre(width, changeButton_.preferredHeight()));
    }

    void paint(juce::Graphics& graphics) override
    {
        drawInsetFrame(graphics, getLocalBounds().toFloat());
        auto text = getLocalBounds()
                        .withTrimmedTop(tokens::space::rowPaddingY)
                        .withTrimmedLeft(tokens::space::rowPaddingX)
                        .withRight(canChange_ ? changeButton_.getX() - tokens::space::md
                                              : getWidth() - tokens::space::rowPaddingX);
        auto title = text.removeFromTop(tokens::type::itemTitle.lineHeight);
        drawStatusDot(graphics,
                      { static_cast<float>(title.getX()) + tokens::size::statusDot * 0.5f,
                        static_cast<float>(title.getCentreY()) },
                      tone_);
        text.removeFromLeft(StatusBadge::textOffset());
        title.removeFromLeft(StatusBadge::textOffset());
        drawText(graphics, label_, title, tokens::type::itemTitle);

        // Invalid folder text follows the label because the button already uses the row's right side.
        if (status_.isNotEmpty())
        {
            const auto titleWidth = static_cast<int>(std::ceil(textWidth(label_, tokens::type::itemTitle)));
            drawText(graphics, status_, title.withTrimmedLeft(titleWidth + tokens::space::sm), tokens::type::detail);
        }

        drawText(graphics, path_, text.removeFromTop(tokens::type::detail.lineHeight), tokens::type::detail);
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return groupHandler(*this);
    }

private:
    juce::String label_;
    juce::String path_;
    juce::String status_;
    StatusTone tone_ { StatusTone::Caption };
    bool canChange_ { false };
    ActionButton changeButton_;
};

OnboardingView::OnboardingView()
    : header_("ROLI Setup", "Prepare Studio Player 1.4.1 and the ROLI content folders for use with Solstice."),
      patchTile_(utf8("Step 1 \xC2\xB7 Patch ROLI Studio Player")),
      folderTile_(utf8("Step 2 \xC2\xB7 Folders")),
      exeRow_(std::make_unique<TargetRow>("onboarding.exe")),
      vst3Row_(std::make_unique<TargetRow>("onboarding.vst3")),
      folderRows_ { std::make_unique<FolderRow>(0), std::make_unique<FolderRow>(1) },
      backupNote_(tokens::type::detail),
      continueHint_(tokens::type::caption, juce::Justification::centredRight),
      patchButton_("Patch (administrator needed)"),
      recoverButton_("Recover Original Files"),
      createFoldersButton_("Create Folders"),
      retryButton_("Check Again"),
      continueButton_("Return to Editor")
{
    addAndMakeVisible(header_);
    addChildComponent(banner_);
    addAndMakeVisible(patchTile_);
    addAndMakeVisible(folderTile_);
    addAndMakeVisible(continueButton_);
    addAndMakeVisible(continueHint_);

    patchTile_.addAndMakeVisible(*exeRow_);
    patchTile_.addAndMakeVisible(*vst3Row_);
    patchTile_.addAndMakeVisible(backupNote_);
    patchTile_.addAndMakeVisible(patchButton_);

    for (std::size_t index = 0; index < folderRows_.size(); ++index)
    {
        folderTile_.addAndMakeVisible(*folderRows_[index]);
        // A row without Change hides its button. The guard also stops a call from a test or an accessibility client.
        folderRows_[index]->changeButton().onClick = [this, index]
        {
            if (folderRows_[index]->canChange())
                emit({ OnboardingAction::ChangeFolder, index });
        };
    }

    folderTile_.addChildComponent(createFoldersButton_);

    // The backup note stays outside the actionable target rows.
    backupNote_.setText("A backup of each file is saved next to it before patching.");
    progressBar_.setTitle("Setup progress");
    recoverButton_.setCompact(true);

    patchButton_.onClick = [this] { emit({ OnboardingAction::PatchPair }); };
    recoverButton_.onClick = [this] { emit({ OnboardingAction::RecoverPair }); };
    createFoldersButton_.onClick = [this] { emit({ OnboardingAction::CreateFolders }); };
    retryButton_.onClick = [this] { emit({ OnboardingAction::RetryInspection }); };
    continueButton_.onClick = [this] { emit({ OnboardingAction::Continue }); };

    setTitle("ROLI Setup");
    setViewModel({});
}

OnboardingView::~OnboardingView() = default;

void OnboardingView::setViewModel(const OnboardingViewModel& viewModel)
{
    viewModel_ = viewModel;
    exeRow_->setViewModel(viewModel.exeTarget);
    vst3Row_->setViewModel(viewModel.vst3Target);

    for (std::size_t index = 0; index < folderRows_.size(); ++index)
        folderRows_[index]->setViewModel(viewModel.folders[index]);

    progressBar_.setValue(viewModel.progress);
    updateControls();
    resized();
}

void OnboardingView::setActionCallback(std::function<void(const OnboardingActionEvent&)> callback)
{
    actionCallback_ = std::move(callback);
}

void OnboardingView::resized()
{
    // The two setup tiles share equal columns, while the header spans the page.
    auto body = pageBodyBounds(getLocalBounds());
    header_.setBounds(body.removeFromTop(PageHeader::preferredHeight()));
    body.removeFromTop(tokens::space::xxl);

    if (banner_.isVisible())
    {
        banner_.setBounds(body.removeFromTop(MessageBanner::preferredHeight()));
        body.removeFromTop(tokens::space::md);
    }

    // Progress replaces the recovery action while the one setup job runs.
    if (viewModel_.busy)
        banner_.setTrailing(&progressBar_, banner_.getWidth() / 3);
    else if (viewModel_.pendingRecovery)
        banner_.setTrailing(&recoverButton_, recoverButton_.preferredWidth(tokens::space::md));
    else if (viewModel_.journalCheckFailed)
        banner_.setTrailing(&retryButton_, retryButton_.preferredWidth(tokens::space::md));
    else
        banner_.setTrailing(nullptr, 0);

    // Tile height comes from rows, notes, and controls rather than a fixed total.
    const auto rowGap = tokens::space::gutter;
    const auto patchContentHeight = TargetRow::preferredHeight() * 2 + rowGap + tokens::space::lg
        + tokens::type::detail.lineHeight + tokens::space::md + tokens::size::controlHeight;
    const auto columns = splitColumns(body.removeFromTop(SectionTile::heightForContent(patchContentHeight)));
    patchTile_.setBounds(columns.left);
    folderTile_.setBounds(columns.right);

    auto patchContent = patchTile_.contentBounds();
    exeRow_->setBounds(patchContent.removeFromTop(TargetRow::preferredHeight()));
    patchContent.removeFromTop(rowGap);
    vst3Row_->setBounds(patchContent.removeFromTop(TargetRow::preferredHeight()));
    patchButton_.setBounds(patchContent.removeFromBottom(tokens::size::controlHeight));
    patchContent.removeFromBottom(tokens::space::md);
    backupNote_.setBounds(patchContent.removeFromBottom(tokens::type::detail.lineHeight));

    auto folderContent = folderTile_.contentBounds();
    createFoldersButton_.setBounds(folderContent.removeFromBottom(tokens::size::controlHeight));

    for (auto& row : folderRows_)
    {
        row->setBounds(folderContent.removeFromTop(FolderRow::preferredHeight()));
        folderContent.removeFromTop(rowGap);
    }

    body.removeFromTop(tokens::space::xl);
    // Continue aligns to the folder column because folders are the final setup step.
    const auto continueWidth = continueButton_.preferredWidth(tokens::space::xxl);
    continueButton_.setBounds(body.removeFromTop(tokens::size::controlHeight)
                                  .withLeft(columns.right.getRight() - continueWidth)
                                  .withWidth(continueWidth));
    body.removeFromTop(tokens::space::sm);
    continueHint_.setBounds(body.removeFromTop(tokens::type::caption.lineHeight).withLeft(columns.right.getX()));
}

void OnboardingView::updateControls()
{
    controls_ = deriveControls(viewModel_);
    patchButton_.setEnabled(controls_.patchEnabled);
    recoverButton_.setEnabled(controls_.recoverEnabled);
    createFoldersButton_.setVisible(controls_.createFoldersShown);
    createFoldersButton_.setEnabled(controls_.createFoldersEnabled);
    createFoldersButton_.setVariant(controls_.primaryAction == OnboardingAction::CreateFolders
                                        ? ActionButton::Variant::Primary
                                        : ActionButton::Variant::Secondary);
    continueButton_.setEnabled(controls_.continueEnabled);
    continueHint_.setText(utf8(controls_.continueHint));
    retryButton_.setEnabled(controls_.retryEnabled);

    // A disabled button keeps its help, so the pointer shows the reason and the next action.
    attachHelp(patchButton_, catalogHelp("onboarding.patch", std::nullopt, patchNotices(viewModel_, controls_)));
    attachHelp(recoverButton_, catalogHelp("onboarding.recover", std::nullopt, idleNotices(controls_.recoverEnabled)));
    attachHelp(createFoldersButton_,
               catalogHelp("onboarding.create-folders", std::nullopt, createFoldersNotices(viewModel_, controls_)));
    attachHelp(continueButton_, catalogHelp("onboarding.continue", std::nullopt, continueNotices(viewModel_, controls_)));
    attachHelp(retryButton_, catalogHelp("onboarding.retry", std::nullopt, idleNotices(controls_.retryEnabled)));

    // Folder choice stays available unless a setup job owns the model.
    for (auto& row : folderRows_)
    {
        row->changeButton().setEnabled(controls_.changeFolderEnabled && row->canChange());
        attachHelp(row->changeButton(),
                   catalogHelp("onboarding.change-folder", std::nullopt, idleNotices(controls_.changeFolderEnabled)));
    }

    // Busy progress wins first. An error then takes priority over recovery guidance.
    const auto hasError = !viewModel_.errorText.empty();
    banner_.setVisible(viewModel_.busy || viewModel_.pendingRecovery || hasError || viewModel_.journalCheckFailed);

    if (viewModel_.busy)
        banner_.setMessage(utf8(viewModel_.progressText), StatusTone::Information);
    else if (viewModel_.pendingRecovery && !hasError)
        banner_.setMessage("Setup stopped before it was complete. Recover the original files to continue.",
                           StatusTone::Warning);
    else
        banner_.setMessage(utf8(viewModel_.errorText), StatusTone::Error);
}

std::optional<HelpModel> OnboardingView::pageHelp() const
{
    return catalogHelp("workflow.onboarding", std::nullopt, continueNotices(viewModel_, controls_));
}

void OnboardingView::emit(OnboardingActionEvent event) const
{
    if (actionCallback_)
        actionCallback_(event);
}
} // namespace solstice::ui
