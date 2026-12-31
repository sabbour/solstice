#include "panels/SourceCard.h"
#include "components/ComboBox.h"
#include "panels/ControlFactory.h"
#include "theme/SolsticeTheme.h"
#include <algorithm>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace solstice::ui
{
namespace
{
const juce::StringArray& rowSuffixes()
{
    static const juce::StringArray suffixes { "Enabled", "Type", "Noise Type", "Mute", "Solo", "Coarse", "Fine",
                                              "Pitch Keytracking Enabled", "Pan", "Level", "Noise Width",
                                              "Noise Density" };
    return suffixes;
}

// One item of a row line. A width of zero takes a share of the space that the fixed items leave. The weight sets the
// share.
struct LineItem
{
    juce::Component* component;
    int width;
    int height;
    int weight { 1 };
};

// Places the visible items from left to right, centred on the line. Hidden items take no space.
void layoutLine(const std::vector<LineItem>& line, juce::Rectangle<int> area)
{
    std::vector<LineItem> items;
    for (const auto& item : line)
        if (item.component != nullptr && item.component->isVisible())
            items.push_back(item);

    const auto gap = tokens::editor::panelGap;
    auto fixed = gap * juce::jmax(0, static_cast<int>(items.size()) - 1);
    auto weights = 0;
    for (const auto& item : items)
    {
        fixed += item.width;
        weights += item.width == 0 ? item.weight : 0;
    }

    const auto free = juce::jmax(0, area.getWidth() - fixed);
    auto x = area.getX();
    for (const auto& item : items)
    {
        const auto width = item.width == 0 && weights > 0 ? free * item.weight / weights : item.width;
        const auto height = juce::jmin(area.getHeight(), item.height);
        item.component->setBounds(x, area.getCentreY() - height / 2, width, height);
        x += width + gap;
    }
}

int knobHeight(juce::Component* knob)
{
    return knob != nullptr ? controlPreferredHeight(*knob) : 0;
}
} // namespace

// Gets the clicks of the header and sound controls, so a click in a powered-off row can select it.
class SourceCard::RowClicks final : public juce::MouseListener
{
public:
    explicit RowClicks(SourceCard& owner) : owner_(owner) {}

    void mouseDown(const juce::MouseEvent& event) override
    {
        owner_.rowClicked(event);
    }

private:
    SourceCard& owner_;
};

juce::StringArray sourceRowFields(int source)
{
    juce::StringArray ids;
    for (const auto& suffix : rowSuffixes())
        ids.add("Source " + juce::String(source) + " " + suffix);
    return ids;
}

juce::StringArray sourceSendFields(int source)
{
    juce::StringArray ids;
    for (const auto* destination : { "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" })
        ids.add("Source " + juce::String(source) + " to " + destination + " Mixer Gain");
    return ids;
}

SourceCard::SourceCard(int source, Style style)
    : index_(source - 1),
      section_("Source " + juce::String(source)),
      mirrored_(source > 3),
      style_(style),
      fields_([this](const ControlEvent& event) { send(event); }),
      sendFields_([this](const ControlEvent& event) { send(event); }),
      badge_(GlyphButton::Glyph::Text,
             style == Style::Routing ? GlyphButton::Role::ReadOnlyBadge : GlyphButton::Role::Badge,
             juce::String(source)),
      clicks_(std::make_unique<RowClicks>(*this))
{
    const auto routing = style_ == Style::Routing;
    setComponentID(section_);
    setTitle(section_);
    header_.setTitle("Header");
    sound_.setTitle("Sound");
    sends_.setTitle("Sends");
    // The groups have no input of their own, so a click on their background reaches the row.
    header_.setInterceptsMouseClicks(false, true);
    sound_.setInterceptsMouseClicks(false, true);
    sends_.setInterceptsMouseClicks(false, true);
    addAndMakeVisible(header_);
    addAndMakeVisible(routing ? sends_ : sound_);

    const auto id = [this](const juce::String& suffix) { return section_ + " " + suffix; };
    if (source >= 1 && source <= 6)
    {
        fields_.toggle(header_, id("Enabled"), "Power");
        fields_.selector(header_, id("Type"), "Source type");
        fields_.selector(header_, id("Noise Type"), "Noise type");
        fields_.glyph(header_, id("Mute"), "M", GlyphButton::Glyph::Text, GlyphButton::Role::Toggle, "M");
        fields_.glyph(header_, id("Solo"), "S", GlyphButton::Glyph::Text, GlyphButton::Role::Toggle, "S");
    }

    if (source >= 1 && source <= 6 && routing)
    {
        const auto sends = sourceSendFields(source);
        const juce::StringArray labels { "Filter 1", "Filter 2", "FX 1", "FX 2", "Dry" };
        for (int index = 0; index < sendCount; ++index)
        {
            auto& cell = cells_[static_cast<std::size_t>(index)];
            // The first two sends go to Filter 1 and Filter 2.
            cell.setRole(index < 2 ? SendCell::Role::FilterSend : SendCell::Role::OutputSend);
            sends_.addAndMakeVisible(cell);
            sendFields_.knob(cell, sends[index], labels[index]);
        }
    }
    else if (source >= 1 && source <= 6)
    {
        fields_.knob(sound_, id("Coarse"), "Coarse");
        fields_.knob(sound_, id("Fine"), "Fine");
        fields_.glyph(sound_, id("Pitch Keytracking Enabled"), "Pitch keytracking", GlyphButton::Glyph::Keyboard,
                      GlyphButton::Role::Toggle);
        fields_.knob(sound_, id("Noise Width"), "Width");
        fields_.knob(sound_, id("Noise Density"), "Density");
        fields_.knob(sound_, id("Pan"), "Pan");
        fields_.knob(sound_, id("Level"), "Level");
    }

    // The content name is not a schema field, so the card fills the shared ComboBox with the names of the view model.
    auto content = std::make_unique<ComboBox>();
    content_ = content.get();
    content_->setEventCallback([this](const ControlEvent& event)
    {
        if (event.gesture == ControlGesture::Commit)
            sendContent(juce::roundToInt(event.value));
    });
    content_->setOpenCallback([this] { openContentBrowser(); });
    contentClip_ = std::make_unique<LabelClip>(std::move(content));
    header_.addAndMakeVisible(*contentClip_);

    previous_.setEventCallback([this](const ControlEvent&) { sendContent(stepContent(-1)); });
    next_.setEventCallback([this](const ControlEvent&) { sendContent(stepContent(1)); });
    header_.addAndMakeVisible(previous_);
    header_.addAndMakeVisible(next_);
    if (!routing)
        badge_.onClick = [this] { send(SelectSource { index_, SourceClick::Badge, poweredOff() }); };
    header_.addAndMakeVisible(badge_);

    pitchBend_.setEventCallback([this](const ControlEvent& event) { send(event); });
    sound_.addAndMakeVisible(pitchBend_);
    // The source waveform is display only. A click on it selects the row.
    waveform_.setWantsKeyboardFocus(false);
    waveform_.setInterceptsMouseClicks(false, false);
    sound_.addAndMakeVisible(waveform_);

    // The child order is the reading order of the row, so focus and the layout contract read it in the same order.
    const auto order = [](std::initializer_list<juce::Component*> items)
    {
        for (auto* item : items)
            if (item != nullptr)
                item->toFront(false);
    };
    auto* power = fields_.placed(id("Enabled"));
    auto* type = fields_.placed(id("Type"));
    auto* noise = fields_.placed(id("Noise Type"));
    auto* mute = fields_.placed(id("Mute"));
    auto* solo = fields_.placed(id("Solo"));
    auto* coarse = fields_.placed(id("Coarse"));
    auto* fine = fields_.placed(id("Fine"));
    auto* keyboard = fields_.placed(id("Pitch Keytracking Enabled"));
    auto* width = fields_.placed(id("Noise Width"));
    auto* density = fields_.placed(id("Noise Density"));
    auto* pan = fields_.placed(id("Pan"));
    auto* level = fields_.placed(id("Level"));
    if (mirrored_)
    {
        order({ mute, solo, &badge_, power, type, contentClip_.get(), &previous_, &next_, noise });
        order({ level, pan, &waveform_, keyboard, &pitchBend_, coarse, fine, width, density });
    }
    else
    {
        order({ power, type, contentClip_.get(), &previous_, &next_, noise, &badge_, mute, solo });
        order({ coarse, fine, keyboard, &pitchBend_, width, density, &waveform_, pan, level });
    }
    // The header and sound groups pass the clicks of their controls to the row once, so a click in a powered-off row
    // can select it. A click on the row background reaches mouseDown.
    header_.addMouseListener(clicks_.get(), true);
    sound_.addMouseListener(clicks_.get(), true);
    // The help area of the waveform stays above the waveform after the order changes.
    sound_.addAndMakeVisible(waveformHelp_);
    setModel({});
}

SourceCard::~SourceCard()
{
    browserPopup_.reset();
    header_.removeMouseListener(clicks_.get());
    sound_.removeMouseListener(clicks_.get());
}

ContentBrowser* SourceCard::contentBrowser() const noexcept
{
    return browserPopup_ != nullptr && browserPopup_->isOpen() ? browser_ : nullptr;
}

bool SourceCard::listsContent() const
{
    return (kind_ == SourceKind::Wavetable || playsInstrument(kind_)) && model_.contents.size() > 0;
}

int SourceCard::shownContent() const
{
    const auto count = model_.contents.size();
    if (!listsContent())
        return -1;
    if (playsInstrument(kind_))
        return model_.content >= 0 && model_.content < count ? model_.content : -1;
    return juce::jlimit(0, count - 1, model_.content);
}

ContentBrowserModel SourceCard::browserModel() const
{
    ContentBrowserModel browser;
    browser.source = index_;
    browser.kind = playsInstrument(kind_) ? ContentKind::Instrument : ContentKind::Wavetable;
    browser.enabled = model_.enabled;
    browser.userFolder = model_.userFolder;
    browser.current = shownContent();
    for (int index = 0; index < model_.contents.size(); ++index)
    {
        auto item = static_cast<std::size_t>(index) < model_.contentItems.size()
                      ? model_.contentItems[static_cast<std::size_t>(index)]
                      : ContentItem {};
        if (item.name.isEmpty())
            item.name = model_.contents[index];
        item.available = item.available && contentAvailable(index);
        browser.items.push_back(std::move(item));
    }
    return browser;
}

void SourceCard::openContentBrowser()
{
    browserPopup_.reset();
    browser_ = nullptr;
    if (!listsContent() || !model_.enabled)
        return;

    auto browser = std::make_unique<ContentBrowser>();
    browser_ = browser.get();
    browser_->setModel(browserModel());
    browser_->setActionCallback([this](const ContentBrowserAction& action)
    {
        std::visit([this](const auto& value)
                   {
                       if constexpr (std::is_same_v<std::decay_t<decltype(value)>, ContentEvent>)
                           sendContent(value.content);
                       else
                           send(value);
                   },
                   action);
    });
    browser_->setCloseCallback([this]
    {
        if (browserPopup_ != nullptr)
            browserPopup_->close();
    });

    // Equator2 opens the browser at the top of the row, next to the content arrows. Sources 4 to 6 open it to the
    // left of the content name.
    const auto place = [this](juce::Component& parent)
    {
        const auto row = parent.getLocalArea(this, getLocalBounds());
        const auto size = juce::Point<int>(tokens::canvas::contentBrowser::width, tokens::canvas::contentBrowser::height);
        const auto x = mirrored_ ? parent.getLocalArea(&header_, contentClip_->getBounds()).getX() - size.x
                                 : parent.getLocalArea(&header_, next_.getBounds()).getRight();
        return juce::Rectangle<int>(x, row.getY(), size.x, size.y);
    };
    browserPopup_ = std::make_unique<OverlayPopup>(*content_, std::move(browser), place);
    if (!browserPopup_->isOpen())
    {
        browserPopup_.reset();
        browser_ = nullptr;
        return;
    }
    browser_->reset();
    if (browser_->isShowing())
        browser_->grabKeyboardFocus();
}

void SourceCard::setLiveTrace(const std::vector<GraphPoint>& trace)
{
    if (trace == live_)
        return;
    live_ = trace;
    waveform_.setTrace(live_.empty() || poweredOff() ? model_.preview : live_);
}

void SourceCard::setModel(SourceCardModel model)
{
    model_ = std::move(model);
    fields_.setValues(model_.values, model_.enabled);
    updateKind();
    // The type selector always lists the four catalog types. The catalog keeps the type read-only. A structural owner
    // plans each type change, and the preset planner can block it.
    auto* typeClip = dynamic_cast<LabelClip*>(fields_.placed(section_ + " Type"));
    auto* typeBox = typeClip != nullptr ? dynamic_cast<ComboBox*>(&typeClip->control()) : nullptr;
    if (typeBox != nullptr && typeBox->choices().size() != 4)
    {
        if (const auto* spec = findControl((section_ + " Type").toStdString()))
        {
            std::vector<SelectorChoice> choices;
            for (const auto& choice : spec->choices)
                choices.push_back({ juce::String::fromUTF8(choice.label.data(), static_cast<int>(choice.label.size())),
                                    juce::String::fromUTF8(choice.raw.data(), static_cast<int>(choice.raw.size())).getDoubleValue() });
            typeBox->setChoices(std::move(choices));
        }
    }
    if (typeBox != nullptr && model_.typeEditable && typeBox->model().readOnly && typeBox->model().enabled)
    {
        auto shown = typeBox->model();
        shown.readOnly = false;
        if (shown.help.has_value())
            shown.help->notices.erase(std::remove_if(shown.help->notices.begin(), shown.help->notices.end(),
                                                     [](const HelpNotice& notice)
                                                     { return notice.kind == HelpNoticeKind::Unsupported; }),
                                      shown.help->notices.end());
        typeBox->setModel(std::move(shown));
    }
    // A powered-off source sends no signal, so its sends show the disabled state.
    sendFields_.setValues(model_.values, model_.enabled && !poweredOff(), model_.unavailable);
    for (auto& cell : cells_)
        if (const auto* knob = cell.knob())
            cell.setModulated(model_.modulated.contains(knob->model().id));

    // A Wavetable source lists the wavetables. A Sampler or Granular source lists the instruments. A sample source with
    // no stored instrument in the list selects no entry.
    const auto sample = playsInstrument(kind_);
    const auto count = model_.contents.size();
    const auto listed = (kind_ == SourceKind::Wavetable || sample) && count > 0;
    const auto stored = model_.content >= 0 && model_.content < count;
    const auto content = !listed ? 0 : sample ? (stored ? model_.content : -1) : juce::jlimit(0, count - 1, model_.content);

    // The structural controls have no schema field. The content parts and the switch use their UI topics, and the badge
    // and the waveform give the topic of the source type that they show.
    std::vector<HelpNotice> row;
    if (style_ == Style::Synth && poweredOff())
        row.push_back({ HelpNoticeKind::DisabledDependency, section_ + " is off, so it makes no sound.",
                        "Click the row to turn the source on." });
    auto contentNotices = row;
    if (!listed)
        contentNotices.push_back({ HelpNoticeKind::Unsupported,
                                   sample ? juce::String("Solstice has no instrument list for this preset.")
                                          : juce::String("Solstice changes the content only for a Wavetable, Sampler, "
                                                         "or Granular source."),
                                   {} });
    const auto name = listed && content >= 0 ? model_.contents[content] : model_.contentName;
    // A row with no instrument list stays read-only, but it still tells the user that the stored sample set is missing.
    const auto missing = listed ? content >= 0 && !contentAvailable(content) : !model_.storedContentAvailable;
    if (sample && missing)
        contentNotices.push_back({ HelpNoticeKind::DisabledDependency,
                                   "The sample set of " + name + " is not on this computer.",
                                   "Install the pack that has this instrument, or select an available instrument." });
    const auto type = section_ + " Type";
    const juce::String contentTopic { "synth.source-content" };

    ControlModel box;
    box.id = section_ + " Content";
    box.label = "Content name";
    box.compact = true;
    box.enabled = model_.enabled;
    box.readOnly = !listed;
    box.value = content;
    box.maximum = listed ? count - 1 : 0;
    if (listed && content < 0)
        box.valueText = model_.contentName.isNotEmpty() ? model_.contentName : juce::String("No instrument");
    box.help = catalogHelp(contentTopic, name, contentNotices);
    if (sample && listed)
    {
        // An instrument with no sample set on this computer stays in the list. It shows the disabled state and takes no
        // choice.
        std::vector<SelectorChoice> choices;
        for (int index = 0; index < count; ++index)
            choices.push_back({ model_.contents[index], static_cast<double>(index), contentAvailable(index) });
        content_->setChoices(std::move(choices));
    }
    else
    {
        content_->setOptions(listed ? model_.contents : juce::StringArray { model_.contentName });
    }
    content_->setModel(std::move(box));

    const auto arrow = [&](GlyphButton& button, const juce::String& suffix, const juce::String& label, int step,
                           const juce::String& end)
    {
        const auto available = listed && stepContent(step) >= 0;
        ControlModel shown;
        shown.id = section_ + " " + suffix;
        shown.label = label;
        shown.compact = true;
        shown.enabled = model_.enabled && available;
        button.setModel(std::move(shown));
        auto notices = contentNotices;
        if (listed && !available)
            notices.push_back({ HelpNoticeKind::DisabledDependency, end, "Use the other arrow or the content selector." });
        button.setHelp(catalogHelp(contentTopic, name, std::move(notices)));
    };
    const juce::String item = sample ? "available instrument" : "wavetable";
    arrow(previous_, "Previous Content", "Previous content", -1, "This is the first " + item + " in the list.");
    arrow(next_, "Next Content", "Next content", 1, "This is the last " + item + " in the list.");

    ControlModel badge;
    badge.id = section_ + " Number";
    badge.label = "Source number";
    badge.compact = true;
    badge.enabled = model_.enabled;
    badge.value = model_.selected ? 1.0 : 0.0;
    badge_.setModel(std::move(badge));

    ControlModel bend;
    bend.id = section_ + " Pitch Bend";
    bend.label = "Pitch Bend or Glide";
    bend.compact = true;
    bend.value = model_.glide ? 1.0 : 0.0;
    bend.enabled = model_.enabled && model_.glideEditable;
    pitchBend_.setModel(std::move(bend));

    CurveModel wave;
    wave.id = section_ + " Waveform";
    wave.label = "Source waveform";
    wave.traceColour = tokens::colour::signalTrace;
    wave.trace = live_.empty() || poweredOff() ? model_.preview : live_;
    wave.readOnly = true;
    wave.enabled = model_.enabled;
    waveform_.setModel(std::move(wave));

    badge_.setHelp(catalogHelp(type, {}, row));
    waveformHelp_.setHelp(catalogHelp(type, name, row));
    auto bendNotices = row;
    if (!model_.glideEditable)
        bendNotices.push_back({ HelpNoticeKind::Unsupported,
                                "Solstice cannot change the routing of this preset.",
                                "Use a preset that Solstice can edit." });
    pitchBend_.setHelp(catalogHelp(juce::String("synth.pitch-bend"), {}, std::move(bendNotices)));

    // An open browser shows the new list, for example after a scan or an import. A row with no list closes it.
    if (auto* browser = contentBrowser())
    {
        if (listsContent() && model_.enabled)
            browser->setModel(browserModel());
        else
            browserPopup_->close();
    }

    resized();
    repaint();
}

void SourceCard::updateKind()
{
    kind_ = sourceKind(model_.values, index_ + 1);
    const auto noise = kind_ == SourceKind::Noise;
    const auto id = [this](const juce::String& suffix) { return section_ + " " + suffix; };

    // A Noise source has no pitch and no content list. EDITOR_UI.md gives the Noise row.
    for (const auto& suffix : { "Coarse", "Fine", "Pitch Keytracking Enabled" })
        fields_.show(id(suffix), !noise);
    for (const auto& suffix : { "Noise Type", "Noise Width", "Noise Density" })
        fields_.show(id(suffix), noise);

    contentClip_->setVisible(!noise);
    previous_.setVisible(!noise);
    next_.setVisible(!noise);
    pitchBend_.setVisible(!noise);
}

void SourceCard::setActionCallback(SourceCardCallback callback)
{
    callback_ = std::move(callback);
}

juce::Component* SourceCard::control(const juce::String& schemaId) const
{
    if (auto* found = fields_.placed(schemaId))
        return found;
    return sendFields_.placed(schemaId);
}

bool SourceCard::poweredOff() const
{
    const auto* power = findControl((section_ + " Enabled").toStdString());
    return power != nullptr && fieldValue(model_.values, *power).present
        && controlValue(model_.values, *power) < (power->minimum + power->maximum) * 0.5;
}

void SourceCard::send(const SourceCardAction& action)
{
    if (callback_ && model_.enabled)
        callback_(action);
}

bool SourceCard::contentAvailable(int content) const
{
    const auto& available = model_.contentAvailable;
    return content < 0 || static_cast<std::size_t>(content) >= available.size()
        || available[static_cast<std::size_t>(content)];
}

int SourceCard::stepContent(int step) const
{
    const auto sample = playsInstrument(kind_);
    const auto count = model_.contents.size();
    if (count == 0 || (kind_ != SourceKind::Wavetable && !sample))
        return -1;

    // The same entry that setModel shows is the start. An arrow goes past each instrument that is not available.
    const auto stored = model_.content >= 0 && model_.content < count;
    auto index = sample ? (stored ? model_.content : -1) : juce::jlimit(0, count - 1, model_.content);
    for (index += step; index >= 0 && index < count; index += step)
        if (contentAvailable(index))
            return index;
    return -1;
}

void SourceCard::sendContent(int content)
{
    const auto sample = playsInstrument(kind_);
    if ((kind_ != SourceKind::Wavetable && !sample) || content < 0 || content >= model_.contents.size()
        || content == model_.content || !contentAvailable(content))
        return;

    send(ContentEvent { index_, content, sample ? ContentKind::Instrument : ContentKind::Wavetable });
}

void SourceCard::resized()
{
    const auto gap = tokens::editor::panelGap;
    const auto line = tokens::editor::compactControlHeight;
    const auto routing = style_ == Style::Routing;
    auto area = getLocalBounds().reduced(tokens::editor::panelPaddingX, tokens::editor::panelPaddingY);
    if (routing)
    {
        // The measured send group starts one header line under the row top, so the header uses that line.
        const auto sends = canvasRectangle(tokens::canvas::sourceSends)
                         - canvasRectangle(tokens::canvas::leftSources).getPosition();
        header_.setBounds(sends.getX(), tokens::editor::rowPaddingY, sends.getWidth(), sends.getY() - tokens::editor::rowPaddingY);
        sends_.setBounds(sends);
    }
    else
    {
        // Equator2 puts the power switch, type, content, badge, M, and S on one header line on each side.
        header_.setBounds(area.removeFromTop(line));
        area.removeFromTop(gap);
        sound_.setBounds(area);
    }

    const auto id = [this](const juce::String& suffix) { return fields_.placed(section_ + " " + suffix); };
    const auto button = tokens::editor::headerButton;
    const LineItem power { id("Enabled"), tokens::size::switchWidth, tokens::size::switchHeight };
    const LineItem type { id("Type"), 0, line, 2 };
    const LineItem content { contentClip_.get(), 0, line, 3 };
    const LineItem previous { &previous_, button, button };
    const LineItem next { &next_, button, button };
    const LineItem noise { id("Noise Type"), 0, line, 3 };
    const LineItem badge { &badge_, button, button };
    const LineItem mute { id("Mute"), button, button };
    const LineItem solo { id("Solo"), button, button };

    auto header = header_.getLocalBounds();
    // The right stack starts with M, S, and the badge. EDITOR_UI.md gives both orders.
    if (mirrored_)
    {
        layoutLine({ mute, solo, badge, power, type, content, previous, next, noise }, header);
    }
    else
    {
        layoutLine({ power, type, content, previous, next, noise, badge, mute, solo }, header);
    }

    if (routing)
    {
        // Five equal columns. Each cell has the measured send cell size and sits in the centre of its column.
        const auto cellSize = juce::Point<int>(tokens::canvas::sendCell.width, tokens::canvas::sendCell.height);
        for (int index = 0; index < sendCount; ++index)
        {
            const auto left = sends_.getWidth() * index / sendCount;
            const auto right = sends_.getWidth() * (index + 1) / sendCount;
            const auto column = juce::Rectangle<int>(left, 0, right - left, sends_.getHeight());
            cells_[static_cast<std::size_t>(index)].setBounds(column.withSizeKeepingCentre(cellSize.x, cellSize.y));
        }
        return;
    }

    const auto cell = tokens::editor::knobDiameter;
    const auto knobs = knobHeight(id("Level"));
    const LineItem coarse { id("Coarse"), cell, knobs };
    const LineItem fine { id("Fine"), cell, knobs };
    const LineItem width { id("Noise Width"), cell, knobs };
    const LineItem density { id("Noise Density"), cell, knobs };
    const LineItem icons { &pitchBend_, button, button };
    const LineItem wave { &waveform_, 0, knobs };
    const LineItem pan { id("Pan"), cell, knobs };
    const LineItem level { id("Level"), cell, knobs };

    if (mirrored_)
        layoutLine({ level, pan, wave, icons, coarse, fine, width, density }, sound_.getLocalBounds());
    else
        layoutLine({ coarse, fine, width, density, icons, wave, pan, level }, sound_.getLocalBounds());

    // The keyboard icon sits above the Pitch Bend or Glide icon in one column.
    if (pitchBend_.isVisible())
    {
        const auto top = sound_.getHeight() / 2 - (button * 2 + gap) / 2;
        if (auto* keyboard = id("Pitch Keytracking Enabled"))
            keyboard->setBounds(pitchBend_.getX(), top, button, button);
        pitchBend_.setBounds(pitchBend_.getX(), top + button + gap, button, button);
    }
}

void SourceCard::paint(juce::Graphics& graphics)
{
    auto area = getLocalBounds().toFloat();
    graphics.setColour(colour(poweredOff() ? tokens::colour::inactivePanel : tokens::colour::panel));
    graphics.fillRoundedRectangle(area, tokens::size::tileRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(area.reduced(tokens::size::hairline * 0.5f), tokens::size::tileRadius,
                                  tokens::size::hairline);

    // The expanded SYNTH source has an accent on its left edge. On ROUTING the badge shows the selection.
    if (model_.selected && style_ == Style::Synth)
    {
        graphics.setColour(colour(tokens::colour::primaryInk));
        graphics.fillRect(area.removeFromLeft(static_cast<float>(tokens::editor::selectionAccent)));
    }
}

void SourceCard::paintOverChildren(juce::Graphics& graphics)
{
    if (poweredOff())
    {
        juce::Path veil;
        veil.setUsingNonZeroWinding(false);
        veil.addRoundedRectangle(getLocalBounds().toFloat(), tokens::size::tileRadius);
        // Cut the switch out of the painted shape, including when only the switch repaints.
        if (const auto* power = fields_.placed(section_ + " Enabled"))
            veil.addRectangle(getLocalArea(power, power->getLocalBounds()).toFloat());
        graphics.setColour(colour(tokens::colour::inactiveVeil));
        graphics.fillPath(veil);
    }
}

void SourceCard::mouseDown(const juce::MouseEvent& event)
{
    rowClicked(event);
}

void SourceCard::rowClicked(const juce::MouseEvent& event)
{
    // A ROUTING row only names the source. Its selection belongs to SYNTH.
    if (style_ == Style::Routing)
        return;

    auto* origin = event.originalComponent;
    auto* power = fields_.placed(section_ + " Enabled");
    // The power switch and the badge send their own actions.
    if (origin == nullptr || (power != nullptr && (origin == power || power->isParentOf(origin)))
        || origin == &badge_)
        return;

    const auto off = poweredOff();
    // The waveform takes no input. A click on its help area is a click on the row background.
    if (off || origin == this || origin == &waveformHelp_)
        send(SelectSource { index_, SourceClick::Row, off });
}
} // namespace solstice::ui
