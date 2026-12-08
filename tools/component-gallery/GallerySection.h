#pragma once

#include "components/SectionTile.h"
#include "theme/Tokens.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

/**
 * Component gallery fixtures. The gallery app and the snapshot test both use
 * these types. They are not part of the product. Construct and use every type
 * on the JUCE message thread. No type writes disk state or fails.
 */
namespace solstice::gallery
{
/** Visual state of one gallery cell. */
enum class CellState
{
    Normal,
    Hover,
    Focus,
    Disabled,
    ReadOnly,
    Invalid,
    Busy,
    Compact
};

/** Returns the visible caption of a cell state. */
juce::String cellStateName(CellState state);

/** One gallery section. Its owner is the gallery page or the snapshot test. */
class GallerySection : public juce::Component
{
public:
    /** Returns the section height for a width. */
    virtual int heightForWidth(int width) = 0;
};

/** One entry of the gallery section list. */
struct SectionEntry
{
    const char* name;
    std::unique_ptr<GallerySection> (*create)();
};

/** Returns the gallery sections in display order. The list has static lifetime. */
const std::vector<SectionEntry>& gallerySections();

/**
 * One control with a state caption under it. A Hover cell sets the hover
 * fixture property. A Focus cell asks its tile to draw the focus ring around
 * the first child that takes keyboard focus. The cell owns the control.
 */
class StateCell final : public juce::Component
{
public:
    /** Takes ownership of the control. The height function returns the control height. */
    StateCell(CellState state, std::unique_ptr<juce::Component> control, std::function<int()> controlHeight);
    /** Makes a cell with a caption that is not a state name. */
    StateCell(juce::String caption, std::unique_ptr<juce::Component> control, std::function<int()> controlHeight);

    /** Returns the cell height. */
    int preferredHeight() const;
    /** Returns the component that gets the fixture focus ring, or nullptr. */
    juce::Component* focusTarget() const;

    /** JUCE calls this method on the message thread for painting. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    juce::String caption_;
    bool focus_ { false };
    std::unique_ptr<juce::Component> control_;
    std::function<int()> controlHeight_;
};

/** Minimum cell width for value controls. 96 px fits a slider, a combo box, and a stepper. At 1024 px this gives eight columns. */
inline constexpr int valueCellWidth { ui::tokens::space::xxl * 3 };
/** Minimum cell width for workflow controls. 224 px fits a path, two tags, or a list row. At 1024 px this gives four columns. */
inline constexpr int workflowCellWidth { ui::tokens::space::xxl * 7 };

/** Section tile with a flow grid of state cells. The tile owns the cells. */
class StateTile final : public ui::SectionTile
{
public:
    /** Copies the title. Each column is at least the minimum cell width. */
    explicit StateTile(juce::String title, int minimumCellWidth = valueCellWidth);

    /** Takes ownership of a cell and adds it to the grid. */
    void addCell(std::unique_ptr<StateCell> cell);
    /** Returns the tile height for a width. */
    int heightForWidth(int width) const;

    /** JUCE calls this method on the message thread for layout. */
    void resized() override;
    /** Draws the fixture focus ring of each Focus cell. */
    void paintOverChildren(juce::Graphics&) override;

private:
    int minimumCellWidth_;
    std::vector<std::unique_ptr<StateCell>> cells_;
};

/** Gallery section with a title and a column of tiles. The section owns the tiles. */
class TileSection : public GallerySection
{
public:
    /** Copies the title. */
    explicit TileSection(juce::String title);

    /** Takes ownership of a tile and adds it under the last tile. */
    void addTile(std::unique_ptr<StateTile> tile);

    /** Returns the section height for a width. */
    int heightForWidth(int width) override;
    /** JUCE calls this method on the message thread for painting. */
    void paint(juce::Graphics&) override;
    /** JUCE calls this method on the message thread for layout. */
    void resized() override;

private:
    juce::String title_;
    std::vector<std::unique_ptr<StateTile>> tiles_;
};

/** Makes the value control section. */
std::unique_ptr<GallerySection> makeValueSection();
/** Makes the curve graph section. */
std::unique_ptr<GallerySection> makeGraphSection();
/** Makes the routing and performance section. */
std::unique_ptr<GallerySection> makePerformanceSection();
/** Makes the workflow control section. */
std::unique_ptr<GallerySection> makeWorkflowSection();
/** Makes the effects and global composite section. Its ID stays "routing", so the snapshot names do not change. */
std::unique_ptr<GallerySection> makeRoutingSection();
/** Makes the source, filter, and macro composite section. */
std::unique_ptr<GallerySection> makeSourceSection();
/** Makes the Soundpack composite section. */
std::unique_ptr<GallerySection> makeInstallSection();
/** Makes the modulation composite section. */
std::unique_ptr<GallerySection> makeModulationSection();
/** Makes the shell section. It shows the top bar in each VST3 status state. */
std::unique_ptr<GallerySection> makeShellSection();
/** Makes the editing section. It shows the generated control states and the top bar file actions. */
std::unique_ptr<GallerySection> makeEditingSection();
/** Makes the cover art crop section. It shows the crop modal over a shell with the INSTALL tab, as in mock 41. */
std::unique_ptr<GallerySection> makeCoverCropSection();
} // namespace solstice::gallery
