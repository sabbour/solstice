#include "PresetDocumentModel.h"

#include <iterator>

namespace solstice::editor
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
    const auto& version = session.upgradedFrom().empty()
        ? session.document()->version().value
        : session.upgradedFrom();
    parts.add("version " + juce::String(version));
    parts.removeEmptyStrings();
    return parts.joinIntoString(juce::String::fromUTF8(" \xc2\xb7 "));
}
} // namespace

ui::DocumentModel documentModel(const PresetSession& session, juce::String name, const ui::HostStatusModel& engine)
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
    if (engine.state == ui::HostState::Error && engine.presetBlocked)
    {
        // The previous sound continues, so the banner must not show the selected preset as loaded.
        model.bannerText = "Failed to load " + model.name;
        model.bannerReason = engine.detail;
        model.bannerTone = ui::StatusTone::Error;
        return model;
    }

    switch (presetAccess(*document))
    {
        case PresetAccess::Editable:
        {
            juce::StringArray reasons;
            if (session.source() == PresetSource::FactoryLibrary)
                reasons.add("Factory preset. Save replaces this file. Use Save As to keep the original and save a copy in My presets.");
            if (!session.upgradedFrom().empty())
            {
                const juce::String version(session.upgradedFrom());
                reasons.add("Format " + version
                    + " opens as format 2.0.11. Save writes format 2.0.11. A setting that format "
                    + version + " does not store has no value until you set it.");
            }
            if (reasons.isEmpty())
                break;
            model.bannerText = sourceText(session);
            model.bannerReason = reasons.joinIntoString(" ");
            model.bannerTone = ui::StatusTone::Information;
            break;
        }
        case PresetAccess::PlayOnly:
            model.bannerText = sourceText(session);
            model.bannerReason = "Play only. Solstice edits formats 2.0.6 to 2.0.11.";
            model.bannerTone = ui::StatusTone::Warning;
            break;
        case PresetAccess::Unreadable: break;
    }
    return model;
}

std::optional<ui::HelpNotice> presetNotice(const PresetSession& session)
{
    const auto document = session.document();
    if (document == nullptr)
        return std::nullopt;
    switch (presetAccess(*document))
    {
        case PresetAccess::Editable: return std::nullopt;
        case PresetAccess::PlayOnly:
        case PresetAccess::Unreadable: break;
    }
    return ui::HelpNotice {
        ui::HelpNoticeKind::PlayOnly,
        "The preset is play-only.",
        "Open a preset in format 2.0.6 to 2.0.11 to edit."
    };
}
} // namespace solstice::editor
