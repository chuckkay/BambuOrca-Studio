#include "PrinterAgentPluginCapability.hpp"

#include "slic3r/plugin/BambuOrcaPidT.hpp"
#include <pybind11/pybind11.h>

#include <string>

namespace py = pybind11;

namespace Slic3r {

void PrinterAgentPluginCapability::RegisterBindings(pybind11::module_ &module)
{
    auto printer_agent = module.def_submodule(
        "printer_agent",
        "Printer-agent plugins are not available in BambuOrca-Studio. "
        "Orca Cloud hub login and Orca's IPrinterAgent are not linked. "
        "Bambu Lab printer, H3C, H2D, and AMS control stay on the built-in Bambu network plugin.");
    printer_agent.def("available", []() { return false; });
    printer_agent.def("disabled_reason", []() {
        return std::string("Orca printer-agent plugins require Orca Cloud and IPrinterAgent, which BambuOrca-Studio does not include.");
    });
}

} // namespace Slic3r
