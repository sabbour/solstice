#include "panels/SourceParts.h"

#include "components/Icons.h"
#include "panels/ControlFactory.h"
#include "theme/SolsticeTheme.h"

#include <algorithm>

namespace solstice::ui
{
namespace
{
// The divider sits in the middle of the gap between two items on one line.
constexpr int itemGap { tokens::space::xl };

int captionHeight(const FlowItem& item)
{
    return item.caption.isEmpty() ? 0 : tokens::type::sectionTitle.lineHeight + tokens::space::xs;
}

// Returns the index of the first matching rule, or -1.
int ruleFor(const ControlSpec& spec, const std::vector<LabelGroupRule>& rules)
{
    const auto label = specText(spec.label);
    for (std::size_t index = 0; index < rules.size(); ++index)
        if (label.startsWith(rules[index].prefix))
            return static_cast<int>(index);

    return -1;
}
} // namespace

SplitSpecs splitSpecs(const std::vector<const ControlSpec*>& specs,
                      const std::vector<LabelGroupRule>& rules,
                      const juce::String& defaultCaption)
{
    SplitSpecs split;
    // Slot 0 is the default group. Slot N + 1 belongs to rule N.
    std::vector<SpecGroup> groups(rules.size() + 1);
    groups[0].caption = defaultCaption;
    for (std::size_t index = 0; index < rules.size(); ++index)
        groups[index + 1].caption = rules[index].caption;

    for (const auto* spec : specs)
    {
        const auto rule = ruleFor(*spec, rules);

        if (spec->placement == ControlPlacement::Advanced)
            split.advanced.push_back(spec);
        // Discrete default controls, such as the type and its switches, go into the header row.
        else if (rule < 0 && spec->kind != ControlKind::Knob)
            split.header.push_back(spec);
        else
            groups[static_cast<std::size_t>(rule + 1)].specs.push_back(spec);
    }

    for (auto& group : groups)
        if (!group.specs.empty())
            split.groups.push_back(std::move(group));

    return split;
}

ControlLabel ruleLabel(std::vector<LabelGroupRule> rules)
{
    return [rules = std::move(rules)](const ControlSpec& spec)
    {
        auto label = specText(spec.label);
        const auto rule = ruleFor(spec, rules);
        if (rule < 0 || !rules[static_cast<std::size_t>(rule)].strip)
            return label;

        // The group caption names the prefix, so the shown label drops it.
        const auto& match = rules[static_cast<std::size_t>(rule)];
        label = label.substring(match.prefix.length());
        if (match.suffix.isNotEmpty() && label.endsWith(match.suffix))
            label = label.dropLastCharacters(match.suffix.length());
        return label.trim();
    };
}

int layoutFlow(std::vector<FlowItem>& items, juce::Rectangle<int> area, bool apply)
{
    auto x = area.getX();
    auto y = area.getY();
    auto lineBottom = y;

    for (auto& item : items)
    {
        const auto width = juce::jmin(item.width(), area.getWidth());
        const auto height = item.height(width);
        if (height <= 0)
        {
            if (apply)
                item.bounds = {};
            continue;
        }

        // An item starts a new line when it does not fit after the items before it.
        if (x > area.getX() && x + width > area.getRight())
        {
            x = area.getX();
            y = lineBottom + tokens::space::md;
        }

        const auto top = y + captionHeight(item);

        if (apply)
        {
            item.divider = x > area.getX();
            item.captionBounds = { x, y, width, captionHeight(item) };
            item.bounds = { x, top, width, height };
            item.component->setBounds(item.bounds);
        }

        lineBottom = juce::jmax(lineBottom, top + height);
        x += width + itemGap;
    }

    return lineBottom - area.getY();
}

void paintFlow(juce::Graphics& graphics, const std::vector<FlowItem>& items, bool enabled)
{
    const auto ink = colour(enabled ? tokens::colour::secondaryInk : tokens::colour::disabledInk);

    for (const auto& item : items)
    {
        if (item.bounds.isEmpty())
            continue;

        if (item.divider)
        {
            graphics.setColour(colour(tokens::colour::hairline));
            graphics.drawVerticalLine(item.bounds.getX() - itemGap / 2,
                                      static_cast<float>(item.captionBounds.getY()),
                                      static_cast<float>(item.bounds.getBottom()));
        }

        drawText(graphics, item.caption.toUpperCase(), item.captionBounds, tokens::type::sectionTitle, ink);
    }
}

int layoutComposite(SchemaControlGrid& header,
                    std::vector<FlowItem>& body,
                    AdvancedArea& advanced,
                    juce::Rectangle<int> content,
                    bool apply)
{
    auto y = content.getY();
    const auto headerHeight = header.heightForWidth(content.getWidth());

    if (headerHeight > 0)
    {
        if (apply)
            header.setBounds(content.getX(), y, content.getWidth(), headerHeight);
        y += headerHeight + tokens::space::md;
    }

    y += layoutFlow(body, content.withY(y), apply);

    // The advanced area grows when it opens. The owner lays out the composite again after an AdvancedEvent.
    const auto advancedHeight = advanced.heightForWidth(content.getWidth());
    if (advancedHeight > 0)
    {
        y += tokens::space::md;
        if (apply)
            advanced.setBounds(content.getX(), y, content.getWidth(), advancedHeight);
        y += advancedHeight;
    }

    return y - content.getY();
}

void drawPreviewWell(juce::Graphics& graphics,
                     juce::Rectangle<float> area,
                     const std::vector<GraphPoint>& points,
                     bool enabled)
{
    const auto frame = area.reduced(tokens::size::hairline * 0.5f);
    graphics.setColour(colour(tokens::colour::display));
    graphics.fillRoundedRectangle(frame, tokens::size::insetRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(frame, tokens::size::insetRadius, tokens::size::hairline);

    // The trace keeps one small space from the frame, so a peak at 0 or 1 does not touch the outline.
    const auto plot = area.reduced(static_cast<float>(tokens::space::sm));
    const auto toLocal = [plot](GraphPoint point)
    {
        return juce::Point<float>(plot.getX() + static_cast<float>(point.x) * plot.getWidth(),
                                  plot.getBottom() - static_cast<float>(point.y) * plot.getHeight());
    };

    juce::Path path;
    if (points.size() < 2)
    {
        path.startNewSubPath(toLocal({ 0.0, 0.5 }));
        path.lineTo(toLocal({ 1.0, 0.5 }));
    }
    else
    {
        path.startNewSubPath(toLocal(points.front()));
        for (std::size_t index = 1; index < points.size(); ++index)
            path.lineTo(toLocal(points[index]));
    }

    // A preview is smaller than a graph, so its trace uses the thinner pointer width.
    graphics.setColour(colour(enabled ? tokens::colour::secondaryInk : tokens::colour::activeTrack));
    graphics.strokePath(path, juce::PathStrokeType(tokens::size::indicatorWidth * 0.75f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
}

namespace
{
juce::Path glyphPath(GlyphButton::Glyph glyph, juce::Rectangle<float> area)
{
    juce::Path path;
    const auto left = area.getX();
    const auto right = area.getRight();
    const auto top = area.getY();
    const auto bottom = area.getBottom();
    const auto middle = area.getCentreY();
    const auto centre = area.getCentreX();

    switch (glyph)
    {
        case GlyphButton::Glyph::Previous:
            path.startNewSubPath(centre + area.getWidth() * 0.25f, top);
            path.lineTo(centre - area.getWidth() * 0.25f, middle);
            path.lineTo(centre + area.getWidth() * 0.25f, bottom);
            break;
        case GlyphButton::Glyph::Next:
            path.startNewSubPath(centre - area.getWidth() * 0.25f, top);
            path.lineTo(centre + area.getWidth() * 0.25f, middle);
            path.lineTo(centre - area.getWidth() * 0.25f, bottom);
            break;
        case GlyphButton::Glyph::Keyboard:
        {
            // A key bed with three black keys, as on a piano.
            path.addRectangle(area);
            const auto key = area.getWidth() / 4.0f;
            for (int index = 1; index <= 3; ++index)
            {
                path.startNewSubPath(left + key * static_cast<float>(index), middle);
                path.lineTo(left + key * static_cast<float>(index), top);
            }
            break;
        }
        case GlyphButton::Glyph::PitchBend:
            path.startNewSubPath(left + area.getWidth() * 0.4f, top);
            path.lineTo(left, middle);
            path.lineTo(left + area.getWidth() * 0.4f, bottom);
            path.startNewSubPath(right - area.getWidth() * 0.4f, top);
            path.lineTo(right, middle);
            path.lineTo(right - area.getWidth() * 0.4f, bottom);
            break;
        case GlyphButton::Glyph::Text:
            break;
    }

    return path;
}

juce::String specLabel(std::string_view text)
{
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}
} // namespace

std::optional<HelpModel> catalogHelp(const juce::String& id, std::optional<juce::String> value, std::vector<HelpNotice> notices)
{
    const auto* topic = findSourceHelp(id.toStdString());
    if (topic == nullptr)
        return std::nullopt;

    auto help = helpModel(*topic);
    if (value.has_value() && value->isNotEmpty())
        help.value = std::move(value);
    help.notices = std::move(notices);
    return help;
}

std::optional<HelpModel> fieldHelp(const ControlModel& model, const std::vector<HelpNotice>& notices)
{
    auto help = model.help;
    if (!help.has_value())
        return help;
    if (!help->value.has_value() && model.valueText.isNotEmpty())
        help->value = model.valueText;
    help->notices.insert(help->notices.end(), notices.begin(), notices.end());
    return help;
}

GlyphButton::GlyphButton(Glyph glyph, Role role, juce::String text)
    : juce::Button(text), glyph_(glyph), role_(role), text_(std::move(text))
{
    // A read-only badge only names its row, so it takes no focus and no click.
    setWantsKeyboardFocus(role_ != Role::ReadOnlyBadge);
    if (role_ == Role::ReadOnlyBadge)
        setInterceptsMouseClicks(false, false);
    // A mouse click does not show the focus ring. The ring is for keyboard use, as with IconButton.
    setMouseClickGrabsKeyboardFocus(false);
    setClickingTogglesState(false);
    model_.maximum = 1.0;
}

void GlyphButton::setModel(ControlModel model)
{
    const auto wasEnabled = model_.enabled;
    model_ = std::move(model);
    setComponentID(model_.id);
    setTitle(model_.label);
    setTooltip(model_.label);
    // JUCE gives no keyboard focus to a disabled component, so the button stays enabled and refuses input itself.
    // Keyboard and screen reader users can then reach the help of an unavailable button.
    setEnabled(true);
    setToggleState(isOn(), juce::dontSendNotification);
    setControlFlags(*this, model_.readOnly, model_.invalid, model_.busy, model_.compact);
    if (wasEnabled != model_.enabled)
        invalidateAccessibilityHandler();
    repaint();
}

void GlyphButton::setEventCallback(ControlEventCallback callback)
{
    callback_ = std::move(callback);
}

void GlyphButton::setHelp(std::optional<HelpModel> help)
{
    setDescription(help.has_value() ? helpText(*help) : juce::String());
    setHelpModel(std::move(help));
}

bool GlyphButton::isOn() const noexcept
{
    return role_ != Role::Button && model_.value >= (model_.minimum + model_.maximum) * 0.5;
}

bool GlyphButton::acceptsInput() const noexcept
{
    return model_.enabled && !model_.readOnly && !model_.busy;
}

void GlyphButton::clicked()
{
    if (!acceptsInput() || !callback_ || role_ == Role::Badge || role_ == Role::ReadOnlyBadge)
        return;

    const auto value = role_ == Role::Toggle ? (isOn() ? model_.minimum : model_.maximum) : pressValue_;
    callback_({ model_.id, ControlGesture::Commit, value });
}

void GlyphButton::mouseDown(const juce::MouseEvent& event)
{
    // A disabled model does not press the button, so onClick does not run. The mouse listeners of the row still get the
    // event.
    if (model_.enabled)
        juce::Button::mouseDown(event);
}

void GlyphButton::mouseDrag(const juce::MouseEvent& event)
{
    if (model_.enabled)
        juce::Button::mouseDrag(event);
}

void GlyphButton::mouseUp(const juce::MouseEvent& event)
{
    if (model_.enabled)
        juce::Button::mouseUp(event);
}

bool GlyphButton::keyPressed(const juce::KeyPress& key)
{
    return model_.enabled && juce::Button::keyPressed(key);
}

std::unique_ptr<juce::AccessibilityHandler> GlyphButton::createAccessibilityHandler()
{
    if (model_.enabled)
        return juce::Button::createAccessibilityHandler();
    // An unavailable button keeps its title and its help description, and gives no press or toggle action.
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
}

void GlyphButton::paintButton(juce::Graphics& graphics, bool isMouseOver, bool isButtonDown)
{
    const auto area = getLocalBounds().toFloat().reduced(tokens::size::hairline * 0.5f);
    const auto enabled = isEnabled() && model_.enabled;
    const auto hover = (isMouseOver || isButtonDown) && enabled && acceptsInput();
    const auto on = isOn();
    // The selected badge uses the accent fill. An on toggle uses the selected surface.
    const auto accent = (role_ == Role::Badge || role_ == Role::ReadOnlyBadge) && on;
    const auto fill = accent              ? tokens::colour::primaryInk
                    : !enabled            ? tokens::colour::controlWell
                    : on || hover         ? tokens::colour::activeTrack
                                          : tokens::colour::raisedControl;
    const auto ink = accent ? tokens::colour::window
                   : !enabled ? tokens::colour::disabledInk
                   : on || hover ? tokens::colour::primaryInk
                                 : tokens::colour::secondaryInk;

    graphics.setColour(colour(fill));
    graphics.fillRoundedRectangle(area, tokens::size::controlRadius);
    graphics.setColour(colour(tokens::colour::hairline));
    graphics.drawRoundedRectangle(area, tokens::size::controlRadius, tokens::size::hairline);

    if (glyph_ == Glyph::Text)
    {
        drawText(graphics, text_, getLocalBounds(), tokens::type::compactButton, colour(ink), juce::Justification::centred);
        return;
    }

    const auto size = static_cast<float>(iconSize(true));
    const auto box = area.withSizeKeepingCentre(size, size * 0.75f);
    graphics.setColour(colour(ink));
    graphics.strokePath(glyphPath(glyph_, box),
                        juce::PathStrokeType(tokens::size::hairline, juce::PathStrokeType::mitered,
                                             juce::PathStrokeType::rounded));
}

SendCell::SendCell()
{
    setInterceptsMouseClicks(false, true);
}

void SendCell::setRole(Role role)
{
    role_ = role;
    // The look and feel reads the property from an ancestor of the dial.
    getProperties().set(property::brightArc, role_ == Role::FilterSend);
    repaint();
}

void SendCell::setModulated(bool modulated)
{
    if (modulated_ == modulated)
        return;

    modulated_ = modulated;
    repaint();
}

Knob* SendCell::knob() const
{
    for (auto* child : getChildren())
        if (auto* found = dynamic_cast<Knob*>(child))
            return found;
    return nullptr;
}

void SendCell::resized()
{
    if (auto* control = knob())
    {
        const auto height = juce::jmin(getHeight(), control->preferredHeight());
        control->setBounds(0, (getHeight() - height) / 2, getWidth(), height);
    }
}

void SendCell::paintOverChildren(juce::Graphics& graphics)
{
    const auto* control = knob();
    if (!modulated_ || control == nullptr || !control->isVisible())
        return;

    // The ring circles the dial outside the focus ring. The dial is the top square of the knob.
    const auto diameter = static_cast<float>(control->model().compact ? tokens::size::compactKnobDiameter
                                                                      : tokens::size::knobDiameter);
    const auto bounds = control->getBounds().toFloat();
    const auto dial = juce::Rectangle<float>(diameter, diameter)
                          .withCentre({ bounds.getCentreX(), bounds.getY() + diameter * 0.5f })
                          .expanded(static_cast<float>(tokens::space::xs) + tokens::size::hairline);
    juce::Path ring;
    ring.addEllipse(dial);
    const float dashes[] { tokens::size::trackWidth, tokens::size::indicatorWidth };
    juce::Path dashed;
    juce::PathStrokeType(tokens::size::hairline).createDashedStroke(dashed, ring, dashes, 2);
    graphics.setColour(colour(control->model().enabled ? tokens::colour::primaryInk : tokens::colour::disabledInk));
    graphics.fillPath(dashed);
}

LabelClip::LabelClip(std::unique_ptr<juce::Component> control) : control_(std::move(control))
{
    // The holder has no input of its own. A click outside the control reaches the component under the holder.
    setInterceptsMouseClicks(false, true);
    addAndMakeVisible(*control_);
}

void LabelClip::resized()
{
    // The label line and its space sit above the visible area, so only the field shows.
    const auto label = tokens::type::controlLabel.lineHeight + tokens::space::xs;
    control_->setBounds(0, -label, getWidth(), label + getHeight());
}

HelpZone::HelpZone(juce::Component& display) : display_(display)
{
    setInterceptsMouseClicks(true, false);
    setWantsKeyboardFocus(false);
    display_.addComponentListener(this);
    follow();
}

HelpZone::~HelpZone()
{
    display_.removeComponentListener(this);
}

void HelpZone::setHelp(std::optional<HelpModel> help)
{
    display_.setDescription(help.has_value() ? helpText(*help) : juce::String());
    setHelpModel(std::move(help));
}

void HelpZone::parentHierarchyChanged()
{
    follow();
}

void HelpZone::componentMovedOrResized(juce::Component&, bool, bool)
{
    follow();
}

void HelpZone::componentVisibilityChanged(juce::Component&)
{
    follow();
}

std::unique_ptr<juce::AccessibilityHandler> HelpZone::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::ignored);
}

void HelpZone::follow()
{
    setBounds(display_.getBounds());
    setVisible(display_.isVisible());
}

HelpFrame::HelpFrame(juce::Component& control) : control_(control)
{
    // The frame has no input of its own. A click outside the control reaches the component under the frame.
    setInterceptsMouseClicks(false, true);
    addChildComponent(control_);
}

void HelpFrame::setHelp(std::optional<HelpModel> help)
{
    control_.setDescription(help.has_value() ? helpText(*help) : juce::String());
    setHelpModel(std::move(help));
}

void HelpFrame::resized()
{
    control_.setBounds(getLocalBounds());
}

FieldControls::FieldControls(ControlEventCallback callback) : callback_(std::move(callback)) {}

FieldControls::Entry* FieldControls::add(const juce::String& id, const juce::String& label)
{
    const auto* spec = findSourceControl(id.toStdString());
    if (spec == nullptr || spec->placement == ControlPlacement::Hidden)
        return nullptr;

    entries_.push_back({ spec, label, nullptr, nullptr, true, true });
    return &entries_.back();
}

Knob* FieldControls::knob(juce::Component& parent, const juce::String& id, const juce::String& label)
{
    auto* entry = add(id, label);
    if (entry == nullptr)
        return nullptr;

    auto* knob = own(std::make_unique<Knob>());
    knob->setEventCallback([this](const ControlEvent& event) { callback_(event); });
    parent.addAndMakeVisible(knob);
    entry->control = entry->placed = knob;
    return knob;
}

Toggle* FieldControls::toggle(juce::Component& parent, const juce::String& id, const juce::String& label)
{
    auto* entry = add(id, label);
    if (entry == nullptr)
        return nullptr;

    auto* toggle = own(std::make_unique<Toggle>());
    toggle->setEventCallback([this](const ControlEvent& event) { callback_(event); });
    parent.addAndMakeVisible(toggle);
    entry->control = entry->placed = toggle;
    return toggle;
}

GlyphButton* FieldControls::glyph(juce::Component& parent,
                                  const juce::String& id,
                                  const juce::String& label,
                                  GlyphButton::Glyph glyph,
                                  GlyphButton::Role role,
                                  const juce::String& text)
{
    auto* entry = add(id, label);
    if (entry == nullptr)
        return nullptr;

    auto* button = own(std::make_unique<GlyphButton>(glyph, role, text));
    button->setEventCallback([this](const ControlEvent& event) { callback_(event); });
    parent.addAndMakeVisible(button);
    entry->control = entry->placed = button;
    return button;
}

LabelClip* FieldControls::selector(juce::Component& parent, const juce::String& id, const juce::String& label)
{
    auto* entry = add(id, label);
    if (entry == nullptr)
        return nullptr;

    // The shared selector of ControlFactory gives the stored choice values, the menu style, and the closed text case.
    auto model = makeControlModel(*entry->spec, FieldValue { entry->spec->fixtureValue });
    model.label = label;
    model.compact = true;
    auto control = makeControl(*entry->spec, std::move(model), [this](const ControlEvent& event) { callback_(event); });
    entry->control = control.get();
    auto* clip = own(std::make_unique<LabelClip>(std::move(control)));
    parent.addAndMakeVisible(clip);
    entry->placed = clip;
    return clip;
}

LabelClip* FieldControls::segments(juce::Component& parent,
                                   const juce::String& id,
                                   const juce::String& label,
                                   juce::StringArray options)
{
    auto* entry = add(id, label);
    if (entry == nullptr)
        return nullptr;

    auto selector = std::make_unique<SegmentedSelector>();
    selector->setOptions(std::move(options));
    selector->setEventCallback([this](const ControlEvent& event) { callback_(event); });
    entry->control = selector.get();
    auto* clip = own(std::make_unique<LabelClip>(std::move(selector)));
    parent.addAndMakeVisible(clip);
    entry->placed = clip;
    return clip;
}

void FieldControls::apply(Entry& entry, const ControlValues& values, bool enabled)
{
    const auto field = fieldValue(values, *entry.spec);
    auto model = makeControlModel(*entry.spec, field);
    model.label = entry.label;
    model.compact = true;
    model.enabled = model.enabled && enabled;
    entry.present = field.present || field.settable;
    if (entry.adjust)
        entry.adjust(model, values);
    // A selector clip holds a primitive that is its own help target, so only the glyph buttons need help here.
    if (auto* knob = dynamic_cast<Knob*>(entry.control))
        knob->setModel(std::move(model));
    else if (auto* toggle = dynamic_cast<Toggle*>(entry.control))
        toggle->setModel(std::move(model));
    else if (auto* button = dynamic_cast<GlyphButton*>(entry.control))
    {
        auto help = fieldHelp(model);
        button->setModel(std::move(model));
        button->setHelp(std::move(help));
    }
    else if (auto* box = dynamic_cast<ComboBox*>(entry.control))
        box->setModel(std::move(model));
    else if (auto* segments = dynamic_cast<SegmentedSelector*>(entry.control))
        segments->setModel(std::move(model));

    entry.placed->setVisible(entry.shown && entry.present);
}

void FieldControls::setValues(const ControlValues& values, bool enabled, const juce::StringArray& unavailable)
{
    for (auto& entry : entries_)
        apply(entry, values, enabled && !unavailable.contains(specLabel(entry.spec->schemaId)));
}

void FieldControls::setModelAdjuster(const juce::String& id,
                                     std::function<void(ControlModel&, const ControlValues&)> adjust)
{
    for (auto& entry : entries_)
        if (specLabel(entry.spec->schemaId) == id)
            entry.adjust = adjust;
}

void FieldControls::show(const juce::String& id, bool shown)
{
    for (auto& entry : entries_)
        if (specLabel(entry.spec->schemaId) == id)
        {
            entry.shown = shown;
            entry.placed->setVisible(entry.shown && entry.present);
        }
}

juce::Component* FieldControls::placed(const juce::String& id) const
{
    for (const auto& entry : entries_)
        if (specLabel(entry.spec->schemaId) == id)
            return entry.placed;
    return nullptr;
}

juce::StringArray FieldControls::ids() const
{
    juce::StringArray result;
    for (const auto& entry : entries_)
        result.addIfNotAlreadyThere(specLabel(entry.spec->schemaId));
    return result;
}

SourceKind sourceKind(const ControlValues& values, int source)
{
    const auto* spec = findControl(("Source " + juce::String(source) + " Type").toStdString());
    if (spec == nullptr)
        return SourceKind::Unknown;

    const auto field = fieldValue(values, *spec);
    if (!field.present)
        return SourceKind::Unknown;

    switch (juce::roundToInt(field.raw))
    {
        case 0:
            return SourceKind::Wavetable;
        case 1:
            return SourceKind::Sampler;
        case 2:
            return SourceKind::Noise;
        case 3:
            return SourceKind::Granular;
        default:
            return SourceKind::Unknown;
    }
}
} // namespace solstice::ui
