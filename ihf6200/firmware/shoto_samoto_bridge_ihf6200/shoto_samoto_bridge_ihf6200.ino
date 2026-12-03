// Sketch IHF6200. bridge_source.hpp menunjuk ke kode bridge bersama.
#ifndef SITE_PROFILE_IHF6200
#define SITE_PROFILE_IHF6200
#endif
#include "config.h"

#if ENABLE_HA_MQTT && !__has_include("secrets.h")
#error "Link or copy the existing bridge secrets.h into the IHF6200 sketch folder."
#else
#include "bridge_source.hpp"
#endif
