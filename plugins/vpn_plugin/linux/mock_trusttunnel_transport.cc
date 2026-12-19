#include "mock_trusttunnel_transport.h"

namespace vpn_plugin {

namespace {

// How long the fake session stays in CONNECTING before it becomes CONNECTED.
constexpr int kMockConnectDelayMs = 500;

}  // namespace

MockTrustTunnelTransport::MockTrustTunnelTransport()
    : connect_delay_ms_(kMockConnectDelayMs) {}

MockTrustTunnelTransport::~MockTrustTunnelTransport() {
  if (connect_timeout_id_ != 0) {
    g_source_remove(connect_timeout_id_);
    connect_timeout_id_ = 0;
  }
}

bool MockTrustTunnelTransport::Init() { return true; }

TransportCallResult MockTrustTunnelTransport::Start(const std::string& /*config*/) {
  if (connect_timeout_id_ != 0) {
    g_source_remove(connect_timeout_id_);
    connect_timeout_id_ = 0;
  }
  state_ = kEngineStateConnecting;
  Publish(kEngineStateConnecting);
  connect_timeout_id_ = g_timeout_add(connect_delay_ms_, OnConnectTimeout, this);
  return TransportCallResult::kSuccess;
}

TransportCallResult MockTrustTunnelTransport::Stop() {
  if (connect_timeout_id_ != 0) {
    g_source_remove(connect_timeout_id_);
    connect_timeout_id_ = 0;
  }
  state_ = kEngineStateDisconnected;
  Publish(kEngineStateDisconnected);
  return TransportCallResult::kSuccess;
}

int MockTrustTunnelTransport::GetState() { return state_; }

void MockTrustTunnelTransport::ClearLogs() {}

void MockTrustTunnelTransport::SetHandlers(TransportHandlers handlers) {
  handlers_ = std::move(handlers);
}

gboolean MockTrustTunnelTransport::OnConnectTimeout(gpointer user_data) {
  auto* self = static_cast<MockTrustTunnelTransport*>(user_data);
  self->connect_timeout_id_ = 0;
  self->state_ = kEngineStateConnected;
  self->Publish(kEngineStateConnected);
  return G_SOURCE_REMOVE;
}

void MockTrustTunnelTransport::Publish(int state) {
  if (handlers_.on_state != nullptr) {
    handlers_.on_state(state);
  }
}

}  // namespace vpn_plugin
