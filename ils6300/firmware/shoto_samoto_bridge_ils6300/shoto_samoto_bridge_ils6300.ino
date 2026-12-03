// Sketch ILS6300. bridge_source.hpp menunjuk ke kode bridge bersama.
#ifndef SITE_PROFILE_ILS6300
#define SITE_PROFILE_ILS6300
#endif
#include "config.h"

#if ENABLE_HA_MQTT && !__has_include("secrets.h")
#error "Link or copy the existing bridge secrets.h into the ILS6300 sketch folder."
#else
#include "bridge_source.hpp"
#endif
