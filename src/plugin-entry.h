// SPDX-License-Identifier: MIT
#pragma once

// Implemented in plugin.cpp and exported by plugin-entry.cpp, as clap-wrapper's clap-first layout expects.
bool spn_entry_init(const char *pluginPath);
void spn_entry_deinit(void);
const void *spn_entry_get_factory(const char *factoryId);
