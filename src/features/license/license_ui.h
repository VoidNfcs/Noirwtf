#pragma once

#include <string>

#include "license.h"

namespace license_ui
{
    enum class GateOutcome
    {
        Validated,
        Cancelled
    };

    struct GateResult
    {
        GateOutcome outcome = GateOutcome::Cancelled;
        license::ValidationResult validation{};
    };

    // Runs the modal startup license gate using the already initialized overlay
    // window + ImGui context. Caller must have called render->set_license_gate_mode(true)
    // before and set_license_gate_mode(false) after.
    //
    // prefill        saved key for auto-fill (may be empty)
    // hwid           current machine HWID
    // initial_error  validation error from the automatic saved-key check, if any
    // initial_code   error code for initial_error
    GateResult RunStartupGate(const std::string& prefill,
                              const std::string& hwid,
                              const std::string& initial_error = {},
                              const std::string& initial_code = {});
}
