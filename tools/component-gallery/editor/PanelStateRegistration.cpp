#include "editor/GalleryRegistration.h"
#include "editor/PanelStateFixture.h"

#include "theme/SolsticeTheme.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <type_traits>
#include <variant>

namespace solstice::gallery::editor
{
namespace
{
namespace tokens = ui::tokens;

using Buttons = std::vector<std::unique_ptr<ui::ActionButton>>;

std::unique_ptr<ui::ActionButton> makeButton(juce::String text, std::function<void()> onClick)
{
    auto button = std::make_unique<ui::ActionButton>(std::move(text), ui::ActionButton::Variant::Secondary);
    button->setCompact(true);
    button->onClick = std::move(onClick);
    return button;
}

void markSelected(ui::ActionButton& button, bool selected)
{
    button.setVariant(selected ? ui::ActionButton::Variant::Primary : ui::ActionButton::Variant::Secondary);
}

int padding()
{
    return tokens::space::sm;
}

// Places the items from left to right and wraps them at the right edge. Returns the used height.
int flow(const std::vector<juce::Component*>& items, juce::Rectangle<int> area, bool place)
{
    auto x = area.getX();
    auto y = area.getY();
    auto rowHeight = 0;
    for (auto* item : items)
    {
        auto width = 0;
        auto height = 0;
        if (auto* button = dynamic_cast<ui::ActionButton*>(item))
        {
            width = button->preferredWidth(padding());
            height = button->preferredHeight();
        }
        else if (dynamic_cast<ui::TextLine*>(item) != nullptr)
        {
            width = area.getWidth();
            height = tokens::type::caption.lineHeight;
        }
        else if (dynamic_cast<ui::XyPad*>(item) != nullptr)
        {
            width = tokens::size::compactXyPad;
            height = tokens::size::compactXyPad;
        }
        else if (dynamic_cast<ui::PianoKeyboard*>(item) != nullptr)
        {
            width = area.getWidth();
            height = tokens::size::compactPianoKeyHeight;
        }
        else
        {
            width = tokens::size::knobDiameter * 2;
            height = tokens::size::knobDiameter;
        }

        if (x > area.getX() && x + width > area.getRight())
        {
            x = area.getX();
            y += rowHeight + tokens::space::xs;
            rowHeight = 0;
        }
        if (place)
            item->setBounds(x, y, juce::jmin(width, area.getRight() - x), height);
        x += width + tokens::space::xs;
        rowHeight = juce::jmax(rowHeight, height);
    }
    return y + rowHeight - area.getY();
}

std::vector<juce::Component*> pointers(const Buttons& buttons)
{
    std::vector<juce::Component*> result;
    for (const auto& button : buttons)
        result.push_back(button.get());
    return result;
}

std::unique_ptr<ui::TextLine> makeText()
{
    return std::make_unique<ui::TextLine>(tokens::type::caption);
}

juce::String envelopeName(int index)
{
    return index == 0 ? juce::String("AMP ENV") : "ENV " + juce::String(index + 1);
}

juce::String lfoName(int index)
{
    return index < 5 ? "LFO " + juce::String(index + 1) : "MULTI-MOD " + juce::String(index - 4);
}

juce::String sourceName(const ui::ModulationSourceId& source)
{
    switch (source.kind)
    {
        case ui::ModulatorKind::Envelope:
            return envelopeName(source.index);
        case ui::ModulatorKind::Lfo:
            return lfoName(source.index);
        case ui::ModulatorKind::Macro:
            return "MACRO " + juce::String(source.index + 1);
        case ui::ModulatorKind::Expression:
            return "EXPRESSION " + juce::String(source.index + 1);
        case ui::ModulatorKind::Math:
            return "MATH " + juce::String(source.index + 1);
        case ui::ModulatorKind::Random:
            return "RANDOM " + juce::String(source.index + 1);
        case ui::ModulatorKind::Keytracking:
            return "KEYTRACKING";
    }
    return {};
}

juce::String expansionName(ui::WorkspaceExpansion panel)
{
    switch (panel)
    {
        case ui::WorkspaceExpansion::None:
            return "TABS";
        case ui::WorkspaceExpansion::Expression:
            return "EXPRESSION";
        case ui::WorkspaceExpansion::Envelopes:
            return "ENVELOPES";
        case ui::WorkspaceExpansion::Lfos:
            return "LFOS";
    }
    return {};
}

constexpr std::array<ui::WorkspaceExpansion, 3> expansions { ui::WorkspaceExpansion::Expression,
                                                             ui::WorkspaceExpansion::Envelopes,
                                                             ui::WorkspaceExpansion::Lfos };
const std::array<juce::String, 2> destinationIds { "Source 1 Level", "Source 1 Pan" };
const std::array<juce::String, 3> wavetables { "Basic Shapes", "Formant Vox", "Glass Bell" };

// A panel with a caption and a flow of fixture controls.
class FlowPanel : public juce::Component
{
public:
    explicit FlowPanel(juce::String caption) : caption_(std::move(caption)) {}

    int heightForWidth(int width)
    {
        return captionHeight() + flow(items(), juce::Rectangle<int>(0, 0, width, 0).reduced(padding(), 0), false)
             + padding();
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(juce::Colour(tokens::colour::panel));
        ui::drawText(graphics, caption_, getLocalBounds().reduced(padding(), 0).withHeight(captionHeight()),
                     tokens::type::sectionTitle);
    }

    void resized() override
    {
        flow(items(), getLocalBounds().reduced(padding(), 0).withTrimmedTop(captionHeight()), true);
    }

protected:
    virtual std::vector<juce::Component*> items() = 0;

    template <typename Child>
    Child& add(std::unique_ptr<Child>& child)
    {
        addAndMakeVisible(*child);
        return *child;
    }

    void add(Buttons& buttons)
    {
        for (auto& button : buttons)
            addAndMakeVisible(*button);
    }

private:
    static int captionHeight()
    {
        return tokens::type::sectionTitle.lineHeight + tokens::space::sm;
    }

    juce::String caption_;
};
} // namespace

DestinationFixture::DestinationFixture(juce::String id, ui::EditorPanelCallback send)
    : id_(std::move(id)), send_(std::move(send))
{
    setComponentID(id_);
    setTitle(id_);
    setWantsKeyboardFocus(true);
}

void DestinationFixture::setShown(double value, double ring, bool highlighted)
{
    value_ = value;
    ring_ = ring;
    highlighted_ = highlighted;
    repaint();
}

void DestinationFixture::paint(juce::Graphics& graphics)
{
    const auto knob = getLocalBounds().removeFromLeft(getHeight()).reduced(tokens::space::xs).toFloat();
    graphics.setColour(juce::Colour(tokens::colour::raisedControl));
    graphics.fillEllipse(knob);
    if (ring_ != 0.0)
    {
        juce::Path arc;
        const auto turn = juce::MathConstants<float>::pi * 0.75f;
        arc.addCentredArc(knob.getCentreX(), knob.getCentreY(), knob.getWidth() / 2, knob.getHeight() / 2, 0.0f,
                          -turn, -turn + static_cast<float>(ring_ / 100.0) * turn * 2.0f, true);
        graphics.setColour(juce::Colour(tokens::colour::glide));
        graphics.strokePath(arc, juce::PathStrokeType(2.0f));
    }
    if (highlighted_)
    {
        graphics.setColour(juce::Colour(tokens::colour::focus));
        graphics.drawEllipse(knob, 1.0f);
    }
    auto text = getLocalBounds().withTrimmedLeft(getHeight());
    ui::drawText(graphics, id_.fromFirstOccurrenceOf("Source 1 ", false, false),
                 text.removeFromTop(getHeight() / 2), tokens::type::caption);
    ui::drawText(graphics, juce::String(value_, 2), text, tokens::type::controlValue);
}

void DestinationFixture::mouseDown(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu())
        send_(ui::OpenModulation { { ui::FocusArea::Page, id_ } });
}

bool DestinationFixture::keyPressed(const juce::KeyPress& key)
{
    if (key != juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0))
        return false;
    send_(ui::OpenModulation { { ui::FocusArea::Page, id_ } });
    return true;
}

void DestinationFixture::mouseUp(const juce::MouseEvent& event)
{
    if (event.mods.isPopupMenu() || event.getDistanceFromDragStartY() == 0)
        return;
    // The ring adds 0.9% for each canvas px of upward travel, as the CP10 capture shows.
    send_(ui::RingDrag { id_, -0.9 * event.getDistanceFromDragStartY(), ui::ControlGesture::Commit });
}

void DestinationFixture::mouseEnter(const juce::MouseEvent&)
{
    send_(ui::PointControl { id_, true });
}

void DestinationFixture::mouseExit(const juce::MouseEvent&)
{
    send_(ui::PointControl { id_, false });
}

class PanelStateFixture::SynthPage final : public FlowPanel
{
public:
    explicit SynthPage(PanelStateFixture& owner) : FlowPanel("SYNTH")
    {
        for (int source = 0; source < ui::editorSourceCount; ++source)
        {
            badges.push_back(makeButton(juce::String(source + 1), [&owner, source]
            {
                owner.send(ui::SelectSource { source, ui::SourceClick::Badge,
                                              owner.value("Source " + juce::String(source + 1) + " Enabled") == 0.0 });
            }));
            rows.push_back(makeButton("SOURCE " + juce::String(source + 1), [&owner, source]
            {
                owner.send(ui::SelectSource { source, ui::SourceClick::Row,
                                              owner.value("Source " + juce::String(source + 1) + " Enabled") == 0.0 });
            }));
        }
        analyzer = makeButton("ANALYZER", [&owner] { owner.send(ui::ShowAnalyzer {}); });
        filterType = makeButton("FILTER 1 TYPE", [&owner]
        {
            owner.send(ui::EditPreset { ui::ControlEvent { "Filter 1 Type", ui::ControlGesture::Commit,
                                                           owner.value("Filter 1 Type") + 1.0 } });
        });
        nextWavetable = makeButton("NEXT WAVETABLE", [&owner]
        {
            const auto& state = owner.state();
            if (!state.source)
                return;
            const auto id = "Source " + juce::String(*state.source + 1) + " Wavetable";
            const auto next = std::fmod(owner.value(id) + 1.0, static_cast<double>(wavetables.size()));
            owner.send(ui::EditPreset { ui::ControlEvent { id, ui::ControlGesture::Commit, next } });
        });
        for (const auto& id : destinationIds)
            destinations.push_back(std::make_unique<DestinationFixture>(id, [&owner](const ui::EditorPanelAction& action)
            {
                owner.send(action);
            }));

        add(badges);
        add(rows);
        add(analyzer);
        add(filterType);
        add(nextWavetable);
        add(center);
        add(content);
        for (auto& destination : destinations)
            addAndMakeVisible(*destination);
    }

    Buttons badges;
    Buttons rows;
    std::unique_ptr<ui::ActionButton> analyzer;
    std::unique_ptr<ui::ActionButton> filterType;
    std::unique_ptr<ui::ActionButton> nextWavetable;
    std::unique_ptr<ui::TextLine> center { makeText() };
    std::unique_ptr<ui::TextLine> content { makeText() };
    std::vector<std::unique_ptr<DestinationFixture>> destinations;

protected:
    std::vector<juce::Component*> items() override
    {
        std::vector<juce::Component*> result;
        for (std::size_t index = 0; index < badges.size(); ++index)
        {
            result.push_back(badges[index].get());
            result.push_back(rows[index].get());
        }
        for (auto* item : std::initializer_list<juce::Component*> { analyzer.get(), filterType.get(),
                                                                     nextWavetable.get(), center.get(), content.get() })
            result.push_back(item);
        for (auto& destination : destinations)
            result.push_back(destination.get());
        return result;
    }
};

class PanelStateFixture::RoutingPage final : public FlowPanel
{
public:
    explicit RoutingPage(PanelStateFixture& owner) : FlowPanel("ROUTING")
    {
        send = makeButton("SOURCE 1 TO FILTER 1", [&owner]
        {
            owner.send(ui::EditPreset { ui::ControlEvent { "Source 1 to Filter 1", ui::ControlGesture::Commit,
                                                           owner.value("Source 1 to Filter 1") + 0.25 } });
        });
        add(send);
        add(text);
    }

    std::unique_ptr<ui::ActionButton> send;
    std::unique_ptr<ui::TextLine> text { makeText() };

protected:
    std::vector<juce::Component*> items() override { return { send.get(), text.get() }; }
};

class PanelStateFixture::EffectsPage final : public FlowPanel
{
public:
    explicit EffectsPage(PanelStateFixture& owner) : FlowPanel("EFFECTS")
    {
        for (int slot = 0; slot < ui::editorEffectSlotCount; ++slot)
            slots.push_back(makeButton("SLOT " + juce::String(slot + 1),
                                       [&owner, slot] { owner.send(ui::SelectEffectSlot { slot }); }));
        add(slots);
        add(inspector);
    }

    Buttons slots;
    std::unique_ptr<ui::TextLine> inspector { makeText() };

protected:
    std::vector<juce::Component*> items() override
    {
        auto result = pointers(slots);
        result.push_back(inspector.get());
        return result;
    }
};

class PanelStateFixture::Workspace final : public FlowPanel
{
public:
    explicit Workspace(PanelStateFixture& owner) : FlowPanel("LOWER WORKSPACE")
    {
        for (int index = 0; index < ui::editorEnvelopeCount; ++index)
            envelopes.push_back(makeButton(envelopeName(index), [&owner, index]
            {
                owner.send(ui::SelectModulator { { ui::ModulatorKind::Envelope, index } });
            }));
        for (int index = 0; index < ui::editorLfoTabCount; ++index)
            lfos.push_back(makeButton(lfoName(index), [&owner, index]
            {
                owner.send(ui::SelectModulator { { ui::ModulatorKind::Lfo, index } });
            }));
        for (int index = 0; index < ui::editorCurveCount; ++index)
            curves.push_back(makeButton("CURVE " + juce::String(index + 1),
                                        [&owner, index] { owner.send(ui::SelectCurve { index }); }));
        math = makeButton("MATH", [&owner] { owner.send(ui::SelectMathTab { ui::MathTab::Math }); });
        random = makeButton("RANDOM", [&owner] { owner.send(ui::SelectMathTab { ui::MathTab::Random }); });
        macroDot = makeButton("MACRO 1", [&owner]
        {
            owner.send(ui::SelectModulator { { ui::ModulatorKind::Macro, 0 } });
        });
        for (const auto panel : expansions)
            expand.push_back(makeButton("EXPAND " + expansionName(panel),
                                        [&owner, panel] { owner.send(ui::ToggleExpansion { panel }); }));
        curveEdit = makeButton("KEYTRACKING NODE", [&owner]
        {
            owner.send(ui::EditPreset { ui::NodeEvent { "Keytracking 1", 1, ui::ControlGesture::Commit, { 0.5, 0.75 } } });
        });

        pad->setModel({ "Macro pad", "Macro X/Y pad", "Macro X", "Macro Y", 0.5, 0.5, 0.5, 0.5, true, false, true });
        pad->setEventCallback([&owner](const ui::XyEvent& event)
        {
            owner.send(ui::MoveMacro { { 0, event.gesture, event.x, 1 } });
            owner.send(ui::MoveMacro { { 1, event.gesture, event.y, 1 } });
        });
        ui::PianoKeyboardModel pianoModel;
        pianoModel.id = "Keytracking piano";
        pianoModel.label = "Keytracking piano";
        pianoModel.compact = true;
        piano->setModel(pianoModel);
        piano->setGestureCallback([&owner](const ui::PianoGestureAction& action) { owner.send(ui::PlayNote { action }); });

        add(envelopes);
        add(lfos);
        add(curves);
        for (auto* child : { math.get(), random.get(), macroDot.get(), curveEdit.get() })
            addAndMakeVisible(*child);
        add(expand);
        for (auto* text : { envelopeView.get(), lfoView.get(), rows.get(), help.get(), matrix.get(), macros.get() })
            addAndMakeVisible(*text);
        addAndMakeVisible(*pad);
        addAndMakeVisible(*piano);
    }

    Buttons envelopes;
    Buttons lfos;
    Buttons curves;
    std::unique_ptr<ui::ActionButton> math;
    std::unique_ptr<ui::ActionButton> random;
    std::unique_ptr<ui::ActionButton> macroDot;
    Buttons expand;
    std::unique_ptr<ui::ActionButton> curveEdit;
    std::unique_ptr<ui::TextLine> envelopeView { makeText() };
    std::unique_ptr<ui::TextLine> lfoView { makeText() };
    std::unique_ptr<ui::TextLine> rows { makeText() };
    std::unique_ptr<ui::TextLine> help { makeText() };
    std::unique_ptr<ui::TextLine> matrix { makeText() };
    std::unique_ptr<ui::TextLine> macros { makeText() };
    std::unique_ptr<ui::XyPad> pad { std::make_unique<ui::XyPad>() };
    std::unique_ptr<ui::PianoKeyboard> piano { std::make_unique<ui::PianoKeyboard>() };

protected:
    std::vector<juce::Component*> items() override
    {
        auto result = pointers(envelopes);
        for (auto* item : pointers(lfos))
            result.push_back(item);
        for (auto* item : pointers(curves))
            result.push_back(item);
        for (auto* item : { static_cast<juce::Component*>(math.get()), static_cast<juce::Component*>(random.get()),
                            static_cast<juce::Component*>(macroDot.get()) })
            result.push_back(item);
        for (auto* item : pointers(expand))
            result.push_back(item);
        result.push_back(curveEdit.get());
        for (auto* item : { envelopeView.get(), lfoView.get(), rows.get(), help.get(), matrix.get(), macros.get() })
            result.push_back(item);
        result.push_back(pad.get());
        result.push_back(piano.get());
        return result;
    }
};

// A modal card over the canvas with a dim scrim.
class PanelStateFixture::Overlay final : public juce::Component
{
public:
    Overlay(juce::String title, Buttons actions) : buttons(std::move(actions)), title_(std::move(title))
    {
        setWantsKeyboardFocus(false);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        for (auto& button : buttons)
            addAndMakeVisible(*button);
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(juce::Colour(tokens::colour::scrim));
        graphics.setColour(juce::Colour(tokens::colour::panel));
        graphics.fillRect(card());
        ui::drawText(graphics, title_, card().reduced(padding()).withHeight(tokens::type::sectionTitle.lineHeight),
                     tokens::type::sectionTitle);
    }

    void resized() override
    {
        auto area = card().reduced(padding()).withTrimmedTop(tokens::type::sectionTitle.lineHeight + padding());
        flow(pointers(buttons), area, true);
    }

    // A click outside the card closes the overlay, as in Equator2.
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!card().contains(event.getPosition()) && !buttons.empty())
            buttons.back()->onClick();
    }

    Buttons buttons;

private:
    juce::Rectangle<int> card() const
    {
        return getLocalBounds().withSizeKeepingCentre(juce::jmin(getWidth(), tokens::size::splitPanelMinWidth / 2),
                                                      tokens::size::controlHeight * 3);
    }

    juce::String title_;
};

PanelStateFixture::PanelStateFixture()
{
    setTitle("Shared selection");
    synth_ = std::make_unique<SynthPage>(*this);
    routing_ = std::make_unique<RoutingPage>(*this);
    effects_ = std::make_unique<EffectsPage>(*this);
    workspace_ = std::make_unique<Workspace>(*this);

    Buttons globalButtons;
    globalButtons.push_back(makeButton("Close", [this] { send(ui::CloseOverlay {}); }));
    global_ = std::make_unique<Overlay>("GLOBAL PRESET SETTINGS", std::move(globalButtons));

    popup_.setActionCallback([this](const ui::ModulationPopupAction& action) { apply(action); });

    // Source 5 starts powered off, so a click on its row also turns it on.
    for (int source = 1; source <= ui::editorSourceCount; ++source)
        values_["Source " + juce::String(source) + " Enabled"] = source == 5 ? 0.0 : 1.0;
    values_["Source 1 Level"] = 0.8;
    values_["Source 1 Pan"] = 0.5;
    connections_.push_back({ { ui::ModulatorKind::Envelope, 1 }, "Source 1 Pan", 25.0 });

    shell_.setNavigationVisible(true);
    shell_.setTabCallback([this](ui::EditorTab tab) { send(ui::SelectPage { tab }); });
    shell_.setGlobalCallback([this] { send(ui::ToggleGlobal {}); });
    addAndMakeVisible(shell_);
    showPage();
    update();
    juce::Desktop::getInstance().addFocusChangeListener(this);
}

PanelStateFixture::~PanelStateFixture()
{
    juce::Desktop::getInstance().removeFocusChangeListener(this);
    shell_.closeModal();
    shell_.setPage(nullptr, {});
}

void PanelStateFixture::send(const ui::EditorPanelAction& action)
{
    const auto page = state_.page;
    const auto overlay = state_.overlay;
    const auto result = ui::applyPanelAction(state_, action);
    apply(result.request);
    if (state_.page != page)
        showPage();
    showOverlay(overlay);
    update();
}

void PanelStateFixture::setFocusedControl(juce::Component* focused)
{
    globalFocusChanged(focused);
}

void PanelStateFixture::globalFocusChanged(juce::Component* focused)
{
    send(ui::FocusControl { ui::focusTargetOf(shell_, focused) });
}

double PanelStateFixture::value(const juce::String& id) const
{
    const auto found = values_.find(id);
    return found == values_.end() ? 0.0 : found->second;
}

void PanelStateFixture::apply(const ui::EditorRequest& request)
{
    std::visit(
        [this](const auto& value)
        {
            using Request = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Request, ui::SynthPageAction>)
            {
                if (const auto* event = std::get_if<ui::ControlEvent>(&value))
                {
                    if (event->gesture == ui::ControlGesture::Commit && this->value(event->id) != event->value)
                    {
                        values_[event->id] = event->value;
                        ++presetWrites_;
                    }
                }
                else if (std::holds_alternative<ui::NodeEvent>(value))
                {
                    ++presetWrites_;
                }
            }
            else if constexpr (std::is_same_v<Request, ui::ConnectionEdit>)
            {
                if (ui::applyConnectionEdit(connections_, value))
                    ++presetWrites_;
            }
            else if constexpr (std::is_same_v<Request, ui::MacroAction>)
            {
                macros_[static_cast<std::size_t>(juce::jlimit(0, 1, value.macro))] = value.value;
                ++hostCalls_;
            }
            else if constexpr (std::is_same_v<Request, ui::PianoGestureAction>)
            {
                ++hostCalls_;
            }
        },
        request);
}

juce::Component* PanelStateFixture::pageFor(ui::EditorTab tab) noexcept
{
    switch (tab)
    {
        case ui::EditorTab::Synth:
            return synth_.get();
        case ui::EditorTab::Routing:
            return routing_.get();
        case ui::EditorTab::Effects:
            return effects_.get();
        case ui::EditorTab::Install:
            return &install_;
    }
    return synth_.get();
}

void PanelStateFixture::showPage()
{
    const auto editor = state_.page != ui::EditorTab::Install;
    // The workspace releases its held notes when it leaves the canvas.
    if (!editor)
        workspace_->piano->releaseGestures();
    shell_.setSelectedTab(state_.page);
    shell_.setPage(pageFor(state_.page), ui::editorTabName(state_.page), editor ? workspace_.get() : nullptr);
}

DestinationFixture* PanelStateFixture::destinationFor(const juce::String& id) noexcept
{
    for (auto& destination : synth_->destinations)
    {
        if (destination->id() == id)
            return destination.get();
    }
    return nullptr;
}

void PanelStateFixture::showOverlay(ui::EditorOverlay before)
{
    if (state_.overlay == before)
        return;
    if (state_.overlay == ui::EditorOverlay::Global)
        shell_.showModal(global_.get(), &shell_.globalButton());
    else if (state_.overlay == ui::EditorOverlay::Modulation)
        shell_.showModal(&popup_, destinationFor(state_.modulationTarget));
    else
        shell_.closeModal();
}

void PanelStateFixture::update()
{
    auto& synth = *synth_;
    for (int source = 0; source < ui::editorSourceCount; ++source)
    {
        const auto index = static_cast<std::size_t>(source);
        const auto selected = state_.source == source;
        markSelected(*synth.badges[index], selected);
        markSelected(*synth.rows[index], selected);
        const auto on = value("Source " + juce::String(source + 1) + " Enabled") != 0.0;
        synth.rows[index]->setButtonText("SOURCE " + juce::String(source + 1) + (on ? "" : " OFF"));
    }
    markSelected(*synth.analyzer, !state_.source);
    synth.center->setText(centerText());
    synth.content->setText(contentText());
    synth.filterType->setButtonText("FILTER 1 TYPE " + juce::String(static_cast<int>(value("Filter 1 Type"))));
    const auto highlighted = ui::activeDestinations(state_, connections_);
    for (auto& destination : synth.destinations)
    {
        auto ring = 0.0;
        for (const auto& link : connections_)
        {
            if (link.destination == destination->id())
                ring += link.amount;
        }
        destination->setShown(value(destination->id()), ring,
                              std::find(highlighted.begin(), highlighted.end(), destination->id()) != highlighted.end());
    }

    routing_->text->setText(routingText());
    for (int slot = 0; slot < ui::editorEffectSlotCount; ++slot)
        markSelected(*effects_->slots[static_cast<std::size_t>(slot)], state_.effectSlot == slot);
    effects_->inspector->setText(inspectorText());

    auto& workspace = *workspace_;
    for (int index = 0; index < ui::editorEnvelopeCount; ++index)
        markSelected(*workspace.envelopes[static_cast<std::size_t>(index)], state_.envelope == index);
    for (int index = 0; index < ui::editorLfoTabCount; ++index)
        markSelected(*workspace.lfos[static_cast<std::size_t>(index)], state_.lfo == index);
    for (int index = 0; index < ui::editorCurveCount; ++index)
        markSelected(*workspace.curves[static_cast<std::size_t>(index)], state_.curve == index);
    markSelected(*workspace.math, state_.math == ui::MathTab::Math);
    markSelected(*workspace.random, state_.math == ui::MathTab::Random);
    for (std::size_t index = 0; index < expansions.size(); ++index)
        markSelected(*workspace.expand[index], state_.expansion == expansions[index]);
    workspace.envelopeView->setText(envelopeText());
    workspace.lfoView->setText(lfoText());
    workspace.rows->setText(lowerRowsText());
    workspace.help->setText(helpText());
    workspace.matrix->setText(matrixText());
    workspace.macros->setText(macroText());
    ui::XyPadModel padModel { "Macro pad", "Macro X/Y pad", "Macro X", "Macro Y", macros_[0], macros_[1],
                              0.5, 0.5, true, false, true };
    workspace.pad->setModel(padModel);

    ui::ModulationPopupModel popup;
    popup.target = state_.modulationTarget;
    for (const auto& link : connections_)
        if (link.destination == popup.target)
            popup.rows.push_back({ ui::modulationSourceName(link.source), link.source, link.amount });
    popup_.setModel(std::move(popup));

    for (auto* panel : std::initializer_list<juce::Component*> { synth_.get(), routing_.get(), effects_.get(),
                                                                  workspace_.get() })
        panel->resized();
    repaint();
}

juce::Component& PanelStateFixture::synthPage() noexcept { return *synth_; }
juce::Component& PanelStateFixture::routingPage() noexcept { return *routing_; }
juce::Component& PanelStateFixture::effectsPage() noexcept { return *effects_; }
juce::Component& PanelStateFixture::workspace() noexcept { return *workspace_; }
juce::Component& PanelStateFixture::globalPanel() noexcept { return *global_; }
ui::ModulationPopup& PanelStateFixture::modulationPopup() noexcept { return popup_; }
ui::ActionButton& PanelStateFixture::sourceBadge(int source) { return *synth_->badges.at(static_cast<std::size_t>(source)); }
ui::ActionButton& PanelStateFixture::sourceRow(int source) { return *synth_->rows.at(static_cast<std::size_t>(source)); }
ui::ActionButton& PanelStateFixture::analyzerButton() { return *synth_->analyzer; }
ui::ActionButton& PanelStateFixture::filterTypeButton() { return *synth_->filterType; }
ui::ActionButton& PanelStateFixture::nextWavetableButton() { return *synth_->nextWavetable; }
DestinationFixture& PanelStateFixture::destination(int index) { return *synth_->destinations.at(static_cast<std::size_t>(index)); }
ui::ActionButton& PanelStateFixture::sendButton() { return *routing_->send; }
ui::ActionButton& PanelStateFixture::effectSlot(int slot) { return *effects_->slots.at(static_cast<std::size_t>(slot)); }
ui::ActionButton& PanelStateFixture::envelopeTab(int index) { return *workspace_->envelopes.at(static_cast<std::size_t>(index)); }
ui::ActionButton& PanelStateFixture::lfoTab(int index) { return *workspace_->lfos.at(static_cast<std::size_t>(index)); }
ui::ActionButton& PanelStateFixture::curveTab(int index) { return *workspace_->curves.at(static_cast<std::size_t>(index)); }
ui::ActionButton& PanelStateFixture::mathTab(ui::MathTab tab) { return tab == ui::MathTab::Math ? *workspace_->math : *workspace_->random; }
ui::ActionButton& PanelStateFixture::macroDot() { return *workspace_->macroDot; }
ui::ActionButton& PanelStateFixture::curveEditButton() { return *workspace_->curveEdit; }
ui::XyPad& PanelStateFixture::macroPad() { return *workspace_->pad; }
ui::PianoKeyboard& PanelStateFixture::piano() { return *workspace_->piano; }
ui::ActionButton& PanelStateFixture::globalCloseButton() { return *global_->buttons.at(0); }

void PanelStateFixture::apply(const ui::ModulationPopupAction& action)
{
    const auto target = state_.modulationTarget;
    std::vector<ui::ModulationLink> links;
    std::copy_if(connections_.begin(), connections_.end(), std::back_inserter(links),
                 [&target](const ui::ModulationLink& link) { return link.destination == target; });
    const auto row = action.row >= 0 && action.row < static_cast<int>(links.size())
                         ? std::optional<ui::ModulationLink>(links[static_cast<std::size_t>(action.row)])
                         : std::nullopt;

    switch (action.request)
    {
        case ui::ModulationPopupRequest::Add:
            if (action.source)
                send(ui::EditConnection { { ui::ConnectionChange::Set, { *action.source, target, action.amount } } });
            break;
        case ui::ModulationPopupRequest::Amount:
            if (row && action.gesture == ui::ControlGesture::Commit)
                send(ui::EditConnection { { ui::ConnectionChange::Set, { row->source, target, action.amount } } });
            break;
        case ui::ModulationPopupRequest::Source:
            if (row && action.source)
            {
                send(ui::EditConnection { { ui::ConnectionChange::Delete, *row } });
                send(ui::EditConnection { { ui::ConnectionChange::Set, { *action.source, target, row->amount } } });
            }
            break;
        case ui::ModulationPopupRequest::Delete:
            if (row)
                send(ui::EditConnection { { ui::ConnectionChange::Delete, *row } });
            break;
        case ui::ModulationPopupRequest::Close:
            send(ui::CloseOverlay {});
            break;
    }
}

ui::ActionButton& PanelStateFixture::expandButton(ui::WorkspaceExpansion panel)
{
    const auto found = std::find(expansions.begin(), expansions.end(), panel);
    return *workspace_->expand.at(static_cast<std::size_t>(std::distance(expansions.begin(), found)));
}

juce::String PanelStateFixture::centerText() const
{
    return state_.source ? "SOURCE " + juce::String(*state_.source + 1) : juce::String("ANALYZER");
}

juce::String PanelStateFixture::contentText() const
{
    if (!state_.source)
        return {};
    const auto index = static_cast<std::size_t>(value("Source " + juce::String(*state_.source + 1) + " Wavetable"));
    return wavetables.at(juce::jmin(index, wavetables.size() - 1));
}

juce::String PanelStateFixture::routingText() const
{
    return "SENDS OF SOURCE 1 TO FILTER 1 " + juce::String(value("Source 1 to Filter 1"), 2)
         + ". SYNTH SELECTION " + centerText();
}

juce::String PanelStateFixture::inspectorText() const
{
    return "INSPECTOR SLOT " + juce::String(state_.effectSlot + 1);
}

juce::String PanelStateFixture::envelopeText() const
{
    return "ENVELOPE VALUES " + envelopeName(state_.envelope);
}

juce::String PanelStateFixture::lfoText() const
{
    return (state_.lfo < 5 ? "LFO VALUES " : "MULTI-MOD VALUES ") + lfoName(state_.lfo);
}

juce::String PanelStateFixture::lowerRowsText() const
{
    juce::String active = state_.activeSource ? sourceName(*state_.activeSource) : juce::String("NONE");
    return "LOWER ROWS " + expansionName(state_.expansion) + ". CURVE " + juce::String(state_.curve + 1) + ". "
         + (state_.math == ui::MathTab::Math ? "MATH" : "RANDOM") + ". ACTIVE SOURCE " + active;
}

juce::String PanelStateFixture::helpText() const
{
    const auto control = ui::helpControl(state_);
    return control.isEmpty() ? juce::String("VOICE MODE  PRESET SLIDE MODE") : "HELP " + control;
}

juce::String PanelStateFixture::matrixText() const
{
    juce::StringArray rows;
    for (const auto& link : connections_)
        rows.add(sourceName(link.source) + " > " + link.destination + " " + juce::String(link.amount, 0));
    return "MATRIX " + rows.joinIntoString(", ");
}

juce::String PanelStateFixture::macroText() const
{
    return "MACRO X " + juce::String(juce::roundToInt(macros_[0] * 100)) + "%  MACRO Y "
         + juce::String(juce::roundToInt(macros_[1] * 100)) + "%";
}

int PanelStateFixture::heightForWidth(int width)
{
    return shell_.topBarHeight(width) + tokens::canvas::topPanel.height + workspace_->heightForWidth(width);
}

void PanelStateFixture::resized()
{
    shell_.setBounds(getLocalBounds());
}

void addPanelStateSections(std::vector<SectionEntry>& sections)
{
    sections.push_back({ "panel-state", [] { return std::unique_ptr<GallerySection>(std::make_unique<PanelStateFixture>()); } });
}
} // namespace solstice::gallery::editor
