#pragma once

// BambuOrca-Studio does not port Orca's IPrinterAgent / Orca Cloud device stack.
// The type remains so a plugin that subclasses it gets an explicit error.

#include "slic3r/plugin/PythonPluginInterface.hpp"

namespace pybind11 { class module_; }

namespace Slic3r {

class PrinterAgentPluginCapability : public PluginCapabilityInterface
{
public:
    static void RegisterBindings(pybind11::module_ &module);
    PluginCapabilityType get_type() const override { return PluginCapabilityType::PrinterConnection; }
    std::string get_name() const override { return "printer-agent-disabled"; }
};

} // namespace Slic3r
