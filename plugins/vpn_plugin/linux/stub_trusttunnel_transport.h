#ifndef VPN_PLUGIN_STUB_TRUSTTUNNEL_TRANSPORT_H_
#define VPN_PLUGIN_STUB_TRUSTTUNNEL_TRANSPORT_H_

#include "trusttunnel_transport.h"

namespace vpn_plugin {

// Honest stub used until the TrustTunnel Linux backend is available: it
// reports no backend and never fakes a connection, so the UI stays in the
// disconnected state.
class StubTrustTunnelTransport : public TrustTunnelTransport {
 public:
  bool Init() override;
  TransportCallResult Start(const std::string& config) override;
  TransportCallResult Stop() override;
  int GetState() override;
  void ClearLogs() override;
  void SetHandlers(TransportHandlers handlers) override;
};

}  // namespace vpn_plugin

#endif  // VPN_PLUGIN_STUB_TRUSTTUNNEL_TRANSPORT_H_
