#include "stub_trusttunnel_transport.h"

namespace vpn_plugin {

bool StubTrustTunnelTransport::Init() { return true; }

TransportCallResult StubTrustTunnelTransport::Start(const std::string& /*config*/) {
  return TransportCallResult::kUnavailable;
}

TransportCallResult StubTrustTunnelTransport::Stop() {
  return TransportCallResult::kSuccess;
}

int StubTrustTunnelTransport::GetState() { return kEngineStateDisconnected; }

void StubTrustTunnelTransport::ClearLogs() {}

void StubTrustTunnelTransport::SetHandlers(TransportHandlers /*handlers*/) {}

}  // namespace vpn_plugin
