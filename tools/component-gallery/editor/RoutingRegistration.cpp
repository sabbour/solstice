#include "editor/GalleryRegistration.h"
#include "editor/RoutingFixture.h"

namespace solstice::gallery::editor
{
void applyRoutingFixture(ui::RoutingPage& page)
{
    ui::RoutingPageModel model;
    model.structure = ui::synthStructureFixture();
    for (int source = 1; source <= 6; ++source)
        model.values["Source " + juce::String(source) + " Enabled"] = source == 1 ? 1.0 : 0.0;
    model.values["Filter 1 Enabled"] = 1.0;
    model.values["Filter 2 Enabled"] = 0.0;

    auto& modulation = model.structure.modulation;
    modulation.destinations.add("Input 1 to FX 1 Mixer Gain");
    ui::ModulationConnectionModel connection;
    connection.id = "Routing Connection";
    connection.destination = modulation.destinations.size() - 1;
    connection.weight = 0.4;
    modulation.connections.push_back(connection);

    page.setModel(std::move(model));
    page.setSelectedSource(0);
}

// The ROUTING page is a full canvas page. The editor snapshot test renders it with applyRoutingFixture, so this slice
// adds no gallery section of its own.
void addRoutingSections(std::vector<SectionEntry>&)
{
}
} // namespace solstice::gallery::editor
