// Sketch IHF6200. bridge_source.hpp adalah salinan kode bridge khusus model ini.
#ifndef SITE_PROFILE_IHF6200
#define SITE_PROFILE_IHF6200
#endif
#include "config.h"

#if ENABLE_HA_MQTT && !__has_include("secrets.h")
#error "Copy secrets.h.example to secrets.h in this IHF6200 sketch folder."
#else
#include "bridge_source.hpp"
#endif
