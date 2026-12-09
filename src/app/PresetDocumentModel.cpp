#include "PresetDocumentModel.h"

#include <iterator>

namespace solstice::app
{
namespace
{
juce::String text(const std::filesystem::path& path)
{
    return juce::String(path.wstring().c_str());
}

// The factory collection is the first folder under the Factory Library.
juce::String factoryCollection(const PresetSession& session)
{
    if (!session.path())
        return {};
    const auto relative = session.path()->lexically_relative(session.factoryRoot());
    if (relative.empty() || *relative.begin() == ".." || std::distance(relative.begin(), relative.end()) < 2)
        return {};
    return text(*relative.begin());
}

juce::String sourceText(const PresetSession& session)
{
    juce::StringArray parts;
    switch (session.source())
    {
        case PresetSource::FactoryLibrary:
            parts.add("Equator2 Factory");
            parts.add(factoryCollection(session));
            break;
        case PresetSource::UserFile:
            if (session.path())
                parts.add(text(session.path()->parent_path().filename()));
            break;
        case PresetSource::Draft: parts.add("New preset"); break;
    }
    parts.add("version " + juce::String(session.document()->version().value));
    parts.removeEmptyStrings();
    return parts.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "));
}
} // namespace

ui::DocumentModel documentModel(const PresetSession& session, juce::String name)
{
    ui::DocumentModel model;
    model.name = std::move(name);
    model.unsaved = session.unsaved();
    model.canSave = session.canSave();
    model.canSaveAs = session.canSaveAs();

    const auto document = session.document();
    if (document == nullptr)
        return model;
    if (const auto notice = presetNotice(session))
        model.notices.push_back(*notice);

    switch (presetAccess(*document, session.source()))
    {
        case PresetAccess::ReadOnly:
            model.bannerText = sourceText(session);
            model.bannerReason = "Factory preset. The original stays read-only. Use Save As to open an editable copy in My presets.";
            model.bannerTone = ui::StatusTone::Information;
            break;
        case PresetAccess::PlayOnly:
            model.bannerText = sourceText(session);
            model.bannerReason = session.canSaveAs()
                ? "Play only. Use Save As to open an editable 2.0.11 copy in My presets."
                : "Play only. Solstice edits version 2.0.11 presets.";
            model.bannerTone = ui::StatusTone::Warning;
            break;
        case PresetAccess::Editable:
        case PresetAccess::Unreadable: break;
    }
    return model;
}

std::optional<ui::HelpNotice> presetNotice(const PresetSession& session)
{
    const auto document = session.document();
    if (document == nullptr)
        return std::nullopt;
    switch (presetAccess(*document, session.source()))
    {
        case PresetAccess::Editable: return std::nullopt;
        case PresetAccess::ReadOnly:
            return ui::HelpNotice {
                ui::HelpNoticeKind::FactoryReadOnly,
                "The original stays read-only.",
                "Use Save As to open an editable copy."
            };
        case PresetAccess::PlayOnly:
        case PresetAccess::Unreadable: break;
    }
    if (session.canSaveAs())
    {
        return ui::HelpNotice {
            ui::HelpNoticeKind::PlayOnly,
            "The preset is play-only.",
            "Use Save As to open an editable 2.0.11 copy."
        };
    }
    return ui::HelpNotice {
        ui::HelpNoticeKind::PlayOnly,
        "The preset is play-only.",
        "Open a format 2.0.11 preset to edit."
    };
}
} // namespace solstice::app
