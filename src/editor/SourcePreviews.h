#pragma once

#include "EditorPlatform.h"
#include "panels/SourceParts.h"

#include <array>
#include <memory>
#include <optional>
#include <tuple>

namespace solstice::preset { class PresetDocument; }
namespace solstice::synth { class LocalAssetCatalog; }

namespace solstice::editor
{
/** Owned input to one idle graph. Any thread can copy it. Allocation errors propagate. */
struct PreviewSource
{
    ui::SourceKind kind = ui::SourceKind::Unknown;
    std::string id;
    std::string legacyName;
    std::optional<double> grainIndex;
    double position = 0, symmetry = 0, width = 0, density = 1;
    bool morph = true;
    int noise = 0;

    bool operator==(const PreviewSource& other) const noexcept
    {
        return std::tie(kind, id, legacyName, grainIndex, position, symmetry, width, density, morph, noise)
            == std::tie(other.kind, other.id, other.legacyName, other.grainIndex, other.position, other.symmetry,
                        other.width, other.density, other.morph, other.noise);
    }
};
using PreviewSources = std::array<PreviewSource, 6>;

/** Copies the selected sources on the message thread. Missing IDs stay empty. Allocation errors propagate. */
PreviewSources previewSources(const preset::PresetDocument&, const ui::ControlValues&);

/**
 * Builds owned graph points on a worker thread. The caller keeps the catalog for later selections.
 * Unreadable sources give empty traces. Allocation errors propagate.
 */
std::vector<std::vector<ui::GraphPoint>> sourcePreviews(const PreviewSources&, const ContentRoots&,
                                                       std::shared_ptr<synth::LocalAssetCatalog>&);
}
