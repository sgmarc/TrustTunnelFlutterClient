#include "linux_vpn_engine.h"

#include <chrono>
#include <thread>
#include <utility>

namespace vpn_plugin {

namespace {

// Poll step while waiting out a backend-side stop.
constexpr int kDisconnectPollStepMs = 100;

}  // namespace

LinuxVpnEngine::LinuxVpnEngine(TrustTunnelTransport* transport,
                               VpnEngineStateCallback callback,
                               void* user_data,
                               int already_running_wait_timeout_ms)
    : transport_(transport),
      callback_(callback),
      user_data_(user_data),
      state_(kEngineStateDisconnected),
      already_running_wait_timeout_ms_(already_running_wait_timeout_ms) {
  if (transport_ != nullptr) {
    TransportHandlers handlers;
    handlers.on_state = [this](int state) { OnDaemonState(state); };
    handlers.on_connection_info = [this](const std::string& json) {
      OnDaemonConnectionInfo(json);
    };
    transport_->SetHandlers(std::move(handlers));
    // Idempotent: the transport stays uninitialized if the backend is absent
    // yet; Start() retries the attachment.
    transport_->Init();
  }
}

LinuxVpnEngine::~LinuxVpnEngine() {
  // Drop the transport callbacks so a live transport cannot touch this engine
  // after the destructor starts.
  if (transport_ != nullptr) {
    transport_->SetHandlers({});
  }
}

void LinuxVpnEngine::SetConnectionInfoSink(ConnectionInfoSink sink) {
  connection_info_sink_ = std::move(sink);
}

void LinuxVpnEngine::OnDaemonState(int state) {
  // Unknown values must not reach Dart: the Pigeon enum only defines 0..5.
  // Silently ignored: the transport already logs backend problems.
  if (state < kEngineStateDisconnected || state > kEngineStateWaitingForNetwork) {
    return;
  }
  ++state_generation_;
  const int prev = state_.exchange(state);
  if (prev != state && callback_ != nullptr) {
    callback_(user_data_, state);
  }
}

void LinuxVpnEngine::OnDaemonConnectionInfo(const std::string& json) {
  if (connection_info_sink_ != nullptr) {
    connection_info_sink_(json);
  }
}

bool LinuxVpnEngine::WaitForDaemonDisconnected(int timeout_ms) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  const auto step = std::chrono::milliseconds(kDisconnectPollStepMs);
  while (true) {
    if (transport_->GetState() == kEngineStateDisconnected) {
      return true;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      break;
    }
    std::this_thread::sleep_for(step);
  }
  return transport_->GetState() == kEngineStateDisconnected;
}

void LinuxVpnEngine::ApplyDaemonStateIfUnchanged(uint64_t generation) {
  if (state_generation_.load(std::memory_order_relaxed) != generation) {
    // A newer transport event (e.g. the CONNECTING/CONNECTED signal delivered
    // while the synchronous call was in flight) has already been applied.
    return;
  }
  const int transport_state = transport_->GetState();
  if (transport_state >= 0) {
    OnDaemonState(transport_state);
  }
}

bool LinuxVpnEngine::Start(const std::string& config, std::string* error_message) {
  if (transport_ == nullptr) {
    if (error_message != nullptr) {
      *error_message = "the VPN transport is not available";
    }
    return false;
  }
  // Retry attaching in case the backend was not present during construction.
  if (!transport_->Init()) {
    if (error_message != nullptr) {
      *error_message = "the VPN transport is not available";
    }
    return false;
  }

  // Report a consistent in-flight state while the request is being processed.
  const int prev = state_.exchange(kEngineStateConnecting);
  if (prev != kEngineStateConnecting && callback_ != nullptr) {
    callback_(user_data_, kEngineStateConnecting);
  }

  uint64_t generation = state_generation_.load(std::memory_order_relaxed);
  TransportCallResult result = transport_->Start(config);
  if (result == TransportCallResult::kAlreadyRunning) {
    // An explicit Start(config) must replace the existing session: adopting a
    // live one would silently keep the old configuration in effect while the
    // UI reports the new one. Stop the session first (harmless when it is
    // already being torn down), wait out the backend-side stop, and retry the
    // start once. Adopting a running session is reserved for the state
    // synchronization in GetCurrentState().
    if (transport_->Stop() != TransportCallResult::kSuccess) {
      if (error_message != nullptr) {
        *error_message = "the VPN transport is not available";
      }
      RollBackToActualState();
      return false;
    } else if (!WaitForDaemonDisconnected(already_running_wait_timeout_ms_)) {
      if (error_message != nullptr) {
        *error_message = "a previous VPN session is still stopping; try again shortly";
      }
      RollBackToActualState();
      return false;
    } else {
      // Re-snapshot the generation: a transport state event may have been
      // applied while waiting out the stop, and the stale guard would skip
      // the synchronization after a successful retry.
      generation = state_generation_.load(std::memory_order_relaxed);
      result = transport_->Start(config);
      if (result == TransportCallResult::kAlreadyRunning) {
        if (error_message != nullptr) {
          *error_message = "the previous VPN session did not stop in time; try again shortly";
        }
        RollBackToActualState();
        return false;
      }
    }
  }

  switch (result) {
    case TransportCallResult::kSuccess: {
      // A session started: synchronize with the transport-reported state,
      // since a transition may have happened while this request was in flight.
      ApplyDaemonStateIfUnchanged(generation);
      return true;
    }
    case TransportCallResult::kInvalidConfig:
      if (error_message != nullptr) {
        *error_message = "the backend rejected the configuration (invalid config)";
      }
      break;
    case TransportCallResult::kUnavailable:
      if (error_message != nullptr) {
        *error_message = "the VPN transport is not available";
      }
      break;
    case TransportCallResult::kAlreadyRunning:
      // Unreachable: handled above. Kept for -Wswitch completeness.
      break;
  }

  RollBackToDisconnected();
  return false;
}

void LinuxVpnEngine::RollBackToDisconnected() {
  const int restored = state_.exchange(kEngineStateDisconnected);
  if (restored != kEngineStateDisconnected && callback_ != nullptr) {
    callback_(user_data_, kEngineStateDisconnected);
  }
}

void LinuxVpnEngine::RollBackToActualState() {
  const int actual = transport_ != nullptr ? transport_->GetState() : -1;
  if (actual < 0 || actual == kEngineStateDisconnected) {
    RollBackToDisconnected();
    return;
  }
  // The backend already has a live session: publish the real state instead of
  // reporting a disconnection that never happened.
  OnDaemonState(actual);
}

bool LinuxVpnEngine::Stop(std::string* error_message) {
  if (transport_ == nullptr) {
    if (error_message != nullptr) {
      *error_message = "the VPN transport is not available";
    }
    return false;
  }
  if (transport_->Stop() != TransportCallResult::kSuccess) {
    // The stop request did not reach the backend: the final DISCONNECTED state
    // would never arrive, so the cached state must not change.
    if (error_message != nullptr) {
      *error_message = "the VPN transport is not available";
    }
    return false;
  }
  const int prev = state_.exchange(kEngineStateDisconnected);
  if (prev != kEngineStateDisconnected && callback_ != nullptr) {
    callback_(user_data_, kEngineStateDisconnected);
  }
  return true;
}

int LinuxVpnEngine::GetCurrentState() {
  if (transport_ != nullptr) {
    // Initial sync / refresh: adopt the transport-reported state (e.g. a
    // session started by another client or a previous app run). OnDaemonState
    // deduplicates and notifies the listener only on real transitions.
    const int transport_state = transport_->GetState();
    if (transport_state >= 0) {
      OnDaemonState(transport_state);
    }
    // transport_state < 0 means the backend is unreachable: keep the cached
    // value.
  }
  return state_.load();
}

void LinuxVpnEngine::ClearLogs() {
  if (transport_ != nullptr) {
    transport_->ClearLogs();
  }
}

}  // namespace vpn_plugin
