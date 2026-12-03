// Sketch ILS6300. bridge_source.hpp adalah salinan kode bridge khusus model ini.
#ifndef SITE_PROFILE_ILS6300
#define SITE_PROFILE_ILS6300
#endif
#include "config.h"

#if ENABLE_HA_MQTT && !__has_include("secrets.h")
#error "Copy secrets.h.example to secrets.h in this ILS6300 sketch folder."
#else
#include "bridge_source.hpp"
#endif
