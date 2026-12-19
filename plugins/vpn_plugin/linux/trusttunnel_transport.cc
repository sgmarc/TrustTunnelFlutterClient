#include "trusttunnel_transport.h"

#ifdef VPN_PLUGIN_LINUX_MOCK_TRANSPORT
#include "mock_trusttunnel_transport.h"
#else
#include "stub_trusttunnel_transport.h"
#endif

namespace vpn_plugin {

std::unique_ptr<TrustTunnelTransport> CreateTrustTunnelTransport() {
#ifdef VPN_PLUGIN_LINUX_MOCK_TRANSPORT
  return std::make_unique<MockTrustTunnelTransport>();
#else
  return std::make_unique<StubTrustTunnelTransport>();
#endif
}

}  // namespace vpn_plugin
