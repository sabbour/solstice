#include "components/PathField.h"

namespace solstice::ui
{
PathField::PathField()
{
    browse_.onClick = [this] { requestBrowse(); };
    addAndMakeVisible(field_);
    addAndMakeVisible(browse_);
    setModel({});
}

void PathField::setModel(TextModel model)
{
    setComponentID(model.id);
    setTitle(model.label);
    browse_.setComponentID(model.id + ".browse");
    browse_.setTitle("Browse for " + model.label);
    browse_.setCompact(model.compact);
    field_.setModel(std::move(model));
    browse_.setEnabled(acceptsInput());
    resized();
}

void PathField::setEventCallback(TextEventCallback callback)
{
    field_.setEventCallback(std::move(callback));
}

void PathField::setBrowseCallback(BrowseCallback callback)
{
    callback_ = std::move(callback);
}

bool PathField::acceptsInput() const noexcept
{
    const auto& current = model();
    return current.enabled && !current.readOnly && !current.busy;
}

int PathField::preferredHeight() const
{
    return field_.preferredHeight();
}

void PathField::requestBrowse()
{
    // The request carries the editor text, so a typed path that is not committed yet is the dialog start path.
    if (acceptsInput() && callback_)
        callback_({ model().id, field_.text() });
}

void PathField::resized()
{
    const auto buttonWidth = browse_.preferredWidth(tokens::space::md);
    auto area = getLocalBounds();
    field_.setBounds(area.withTrimmedRight(buttonWidth + tokens::space::sm));
    // The button aligns with the field well, not with the label line above it.
    browse_.setBounds(area.removeFromRight(buttonWidth)
                          .withY(field_.getY() + field_.wellBounds().getY())
                          .withHeight(field_.wellBounds().getHeight()));
}
} // namespace solstice::ui
