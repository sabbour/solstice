#pragma once

#include "components/HelpModel.h"
#include "components/IconButton.h"
#include "components/LinkButton.h"
#include "components/TextLine.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace solstice::ui
{
/**
 * View model of About Solstice. The version is the full version from
 * SolsticeVersion.h, for example "0.1.0-alpha.4". The commit is the
 * seven-character Git commit of the build, or empty when the build has no
 * commit. A value type. Any thread can make and copy it. Copy can throw an
 * allocation exception.
 */
struct AboutModel
{
    juce::String version;
    juce::String commit;
};

/** The GitHub repository of Solstice. Static data. Any thread can read it. */
inline constexpr const char* solsticeRepositoryUrl { "https://github.com/sabbour/solstice" };

/** The GitHub Issues page of Solstice. Static data. Any thread can read it. */
inline constexpr const char* solsticeIssuesUrl { "https://github.com/sabbour/solstice/issues" };

/**
 * Returns the notices page of a build: THIRD_PARTY_NOTICES.md at the build
 * commit, or at main when the model has no commit. Any thread can call it.
 * Allocation can throw an exception.
 */
juce::String licensesUrl(const AboutModel& model);

/** One action from About Solstice. A link action carries its URL. Any thread can copy it. */
struct AboutAction
{
    enum class Kind
    {
        Close,
        OpenLink
    };

    Kind kind { Kind::Close };
    juce::String url;
};

/**
 * About Solstice. It covers the whole canvas with the scrim and shows one
 * card of tokens::canvas::aboutCard size at the centre. The card shows the
 * banner with a Close button, the version, the build, the author, the
 * credits with the Licenses link, the source line with the repository link,
 * the feedback line with the GitHub Issues link, and the trademark note. The build line hides when the model has no commit.
 * AppShell::showModal shows the panel. The panel is a keyboard focus
 * container, so Tab stays in the card.
 *
 * Close and Escape send Close. A link sends OpenLink with its URL. A click on
 * the scrim does nothing. The panel does not remove itself and opens no
 * browser. The owner closes the modal and opens the link.
 *
 * Help: each control has the catalog help of its ID. The panel itself is a
 * help target with the dialog topic, so the text and the card give that
 * topic. Reading the help sends no action.
 *
 * The app owns the panel. Construct, update, and use it on the JUCE message
 * thread. It writes no disk state. Allocation can throw an exception. Other
 * operations cannot fail.
 */
class AboutPanel final : public juce::Component, public HelpTarget
{
public:
    /** Returns the dialog topic. Called on the JUCE message thread. It sends no action. */
    std::optional<HelpModel> helpModel() const override;
    /** Makes the panel with an empty model. */
    AboutPanel();
    /** Destruction cannot fail. */
    ~AboutPanel() override;

    /** Shows a model. The panel copies it. */
    void setModel(AboutModel model);
    /** Returns the model that shows now. */
    const AboutModel& model() const noexcept { return model_; }
    /** Sets the callback for each action. An empty callback drops each action. */
    void setActionCallback(std::function<void(const AboutAction&)> callback);

    /** Returns the card bounds in local coordinates. */
    juce::Rectangle<int> cardBounds() const;
    /** Returns the controls of the card in reading order. The panel owns them. */
    std::vector<juce::Component*> controls();
    /** Returns the Close button. The panel owns it. */
    IconButton& closeButton() noexcept { return close_; }
    /** Returns the Licenses link. The panel owns it. */
    LinkButton& licensesLink() noexcept { return licenses_; }
    /** Returns the repository link. The panel owns it. */
    LinkButton& repositoryLink() noexcept { return repository_; }
    /** Returns the GitHub Issues link. The panel owns it. */
    LinkButton& issuesLink() noexcept { return issues_; }

    /** Draws the scrim, the card, and the divider. JUCE calls it on the message thread. It cannot fail. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. It cannot fail. */
    void resized() override;
    /** Escape sends Close. JUCE calls it on the message thread. */
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Banner;
    class Paragraph;

    void send(AboutAction action);

    AboutModel model_;
    std::unique_ptr<Banner> banner_;
    IconButton close_;
    TextLine version_ { tokens::type::itemTitle, juce::Justification::centred };
    TextLine build_ { tokens::type::caption, juce::Justification::centred };
    TextLine author_ { tokens::type::detail, juce::Justification::centred };
    TextLine credits_ { tokens::type::detail };
    LinkButton licenses_ { "Licenses", tokens::type::detail };
    TextLine source_ { tokens::type::detail };
    LinkButton repository_ { "github.com/sabbour/solstice", tokens::type::detail };
    TextLine feedback_ { tokens::type::detail };
    LinkButton issues_ { "GitHub Issues", tokens::type::detail };
    std::unique_ptr<Paragraph> trademarks_;
    std::function<void(const AboutAction&)> callback_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AboutPanel)
};
} // namespace solstice::ui
