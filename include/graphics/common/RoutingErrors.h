#pragma once

#include "lv_i18n.h"
#include <stdint.h>

// short text of a meshtastic_Routing_Error
inline const char *routingErrorText(uint8_t error)
{
    switch (error) {
    case 1:
        return _("no route");
    case 2:
        return _("rejected");
    case 3:
        return _("timeout");
    case 4:
        return _("no interface");
    case 5:
        return _("max retries");
    case 6:
        return _("no channel");
    case 7:
        return _("too large");
    case 8:
        return _("no response");
    case 9:
        return _("duty cycle limit");
    case 32:
        return _("bad request");
    case 33:
        return _("not authorized");
    case 34:
        return _("encryption failed");
    case 35:
    case 39:
        return _("no public key");
    case 38:
        return _("rate limited");
    default:
        return _("failed");
    }
}
