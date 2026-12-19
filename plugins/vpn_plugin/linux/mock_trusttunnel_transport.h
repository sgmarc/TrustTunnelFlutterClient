#ifndef VPN_PLUGIN_MOCK_TRUSTTUNNEL_TRANSPORT_H_
#define VPN_PLUGIN_MOCK_TRUSTTUNNEL_TRANSPORT_H_

#include <glib.h>

#include "trusttunnel_transport.h"

namespace vpn_plugin {

// Fake transport for local UI work (exit dialog, window states, ...). It is
// compiled and selected only when VPN_PLUGIN_LINUX_MOCK_TRANSPORT is defined.
//
// The fake connect runs on the GLib main context via g_timeout_add, so the
// published events follow the transport contract (UI thread) and no worker
// threads, joins or locks are needed.
class MockTrustTunnelTransport : public TrustTunnelTransport {
 public:
  MockTrustTunnelTransport();
  ~MockTrustTunnelTransport() override;

  MockTrustTunnelTransport(const MockTrustTunnelTransport&) = delete;
  MockTrustTunnelTransport& operator=(const MockTrustTunnelTransport&) = delete;

  bool Init() override;
  TransportCallResult Start(const std::string& config) override;
  TransportCallResult Stop() override;
  int GetState() override;
  void ClearLogs() override;
  void SetHandlers(TransportHandlers handlers) override;

 private:
  static gboolean OnConnectTimeout(gpointer user_data);
  void Publish(int state);

  int state_ = kEngineStateDisconnected;
  TransportHandlers handlers_;
  guint connect_timeout_id_ = 0;
  int connect_delay_ms_;
};

}  // namespace vpn_plugin

#endif  // VPN_PLUGIN_MOCK_TRUSTTUNNEL_TRANSPORT_H_
