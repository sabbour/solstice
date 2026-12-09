#pragma once

#include "panels/SaveAsModel.h"

#include <string>
#include <vector>

namespace solstice::gallery::editor
{
/** One SAVE AS state for the snapshots and the tests. */
struct SaveAsState
{
    const char* name;
    ui::SaveAsModel model;
};

/**
 * The SAVE AS states of mock 08: a new name with `Save As`, and an existing
 * name with `Update` and the replacement warning. Any thread can call it.
 * Allocation can throw an exception.
 */
inline std::vector<SaveAsState> saveAsStates()
{
    ui::SaveAsModel copy;
    copy.request.name = "Night Keys Copy";
    copy.request.type = ui::SaveAsPresetType::Mpe;
    copy.request.tags = { "Digital", "Keys", "Sustained", "Warm" };
    copy.request.description = "Soft keys with a slow filter swell.";
    const std::string folder { "C:\\Users\\Player\\Documents\\ROLI\\Equator2\\Presets\\MPE\\" };
    copy.target = std::filesystem::u8path(folder + "Night Keys Copy.equatorpreset");
    copy.mode = ui::SaveAsMode::SaveAs;
    copy.available = true;

    auto update = copy;
    update.request.name = "Night Keys";
    update.target = std::filesystem::u8path(folder + "Night Keys.equatorpreset");
    update.mode = ui::SaveAsMode::Update;

    return { { "preset-save-as", copy }, { "preset-save-as-update", update } };
}
} // namespace solstice::gallery::editor
