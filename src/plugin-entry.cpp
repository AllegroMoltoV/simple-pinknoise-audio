// SPDX-License-Identifier: MIT
// clap-wrapper compiles this file into both the CLAP and the VST 3 module.

#include <clap/clap.h>

#include "plugin-entry.h"

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, spn_entry_init, spn_entry_deinit,
                                                               spn_entry_get_factory};
