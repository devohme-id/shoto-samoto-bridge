#include "config.h"

#if defined(SITE_PROFILE_ILS6300)
#error "Remove SITE_PROFILE_ILS6300 from the shared config or build flags to build IHF6200."
#elif ENABLE_HA_MQTT && !__has_include("secrets.h")
#error "Link or copy the existing bridge secrets.h into the IHF6200 sketch folder."
#else
#include "bridge_source.hpp"
#endif
