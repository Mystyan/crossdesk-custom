/*
 * @Author: DI JUNKUN
 * @Date: 2026-10-09
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _SIGNAL_SERVER_SETTINGS_H_
#define _SIGNAL_SERVER_SETTINGS_H_

#include <tuple>

#include "config_center.h"

namespace crossdesk {

// The client always uses the self-hosted identity namespace and endpoint;
// the official public mode has been removed.
inline auto GetSignalServerSettings(const ConfigCenter& config) {
  return std::make_tuple(true, config.GetActiveSignalServerHost(),
                         config.GetActiveSignalServerPort());
}

// The proxy changes the signaling route, but does not change the ID namespace.
inline auto GetSignalingRoute(const ConfigCenter& config) {
  return std::make_pair(GetSignalServerSettings(config), config.GetProxySettings());
}

}  // namespace crossdesk

#endif