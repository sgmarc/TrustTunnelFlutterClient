#ifndef VPN_PLUGIN_TRUSTTUNNEL_TRANSPORT_H_
#define VPN_PLUGIN_TRUSTTUNNEL_TRANSPORT_H_

#include <functional>
#include <memory>
#include <string>

namespace vpn_plugin {

// Matches Pigeon enum VpnManagerState (platform_api.g.h). Kept here (not in
// linux_vpn_engine.h) so the transports do not depend on the engine.
enum VpnEngineState {
  kEngineStateDisconnected = 0,
  kEngineStateConnecting = 1,
  kEngineStateConnected = 2,
  kEngineStateWaitingForRecovery = 3,
  kEngineStateRecovering = 4,
  kEngineStateWaitingForNetwork = 5,
};

// Result of an engine-issued Start/Stop request to the VPN transport.
enum class TransportCallResult {
  kSuccess,
  kAlreadyRunning,
  kInvalidConfig,
  kUnavailable,
};

// Handlers invoked by the transport whenever the backend publishes events.
// The transport delivers them on the default GLib main context (UI thread).
struct TransportHandlers {
  // VPN session state change; the value is a VpnEngineState.
  std::function<void(int state)> on_state;
  // JSON-encoded connection telemetry record (query log entry).
  std::function<void(const std::string& json)> on_connection_info;
};

// Transport interface between the VPN engine and the TrustTunnel backend.
// Implemented by a stub (no backend yet), an optional mock (local UI work)
// and, later, a D-Bus transport to trusttunneld. The engine logic stays
// hermetic: tests inject a mock implementation of this interface.
//
// Threading: the Pigeon GObject generator has no @TaskQueue support, so the
// engine methods run on the Flutter platform thread; a real transport must use
// bounded timeouts. Backend events arrive on the main GLib context.
class TrustTunnelTransport {
 public:
  virtual ~TrustTunnelTransport() = default;

  // Attaches to the backend. Returns false if it cannot be reached.
  virtual bool Init() = 0;

  // Starts a VPN session with the provided TOML configuration.
  virtual TransportCallResult Start(const std::string& config) = 0;

  // Requests the backend to stop the running VPN session.
  virtual TransportCallResult Stop() = 0;

  // Current backend-reported session state (VpnEngineState) or -1 on failure.
  virtual int GetState() = 0;

  // Requests the backend to clear its accumulated logs.
  // No-op when the backend does not support it.
  virtual void ClearLogs() = 0;

  // Replaces the event handlers. Call before Init().
  virtual void SetHandlers(TransportHandlers handlers) = 0;
};

// Creates the transport selected at build time: the mock when
// VPN_PLUGIN_LINUX_MOCK_TRANSPORT is defined, the stub otherwise.
std::unique_ptr<TrustTunnelTransport> CreateTrustTunnelTransport();

}  // namespace vpn_plugin

#endif  // VPN_PLUGIN_TRUSTTUNNEL_TRANSPORT_H_
