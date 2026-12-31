#include "infrastructure/bus_client.hpp"

#include <thread>
#include <zmq.hpp>

#include "infrastructure/system.hpp"

namespace swarm {
namespace {

constexpr Millis kPingTimeout = 400;
constexpr int kStartAttempts = 25;
constexpr int kAttemptsPerSpawn = 4;
constexpr Millis kQuietPeriod = 30;

}

struct BusClient::Connection {
  zmq::context_t context{1};
};

struct BusEvents::Subscription {
  zmq::socket_t socket;
};

BusClient::BusClient(Settings settings) : settings_(std::move(settings)), connection_(std::make_unique<Connection>()) {}

BusClient::~BusClient() = default;

Json BusClient::call(const std::string& method, const Json& params, Millis timeout) const {
  zmq::socket_t socket(connection_->context, zmq::socket_type::req);
  socket.set(zmq::sockopt::linger, 0);
  socket.set(zmq::sockopt::rcvtimeo, static_cast<int>(timeout));
  socket.connect(settings_.commandEndpoint());
  const auto request = toText({{"token", settings_.token}, {"method", method}, {"params", params}});
  socket.send(zmq::buffer(request), zmq::send_flags::none);
  zmq::message_t reply;
  if (!socket.recv(reply)) throw BusUnavailable();
  const auto response = Json::parse(reply.to_string_view());
  if (!response.value("ok", false)) throw DomainError(response.value("error", "Unknown bus error"));
  return response.at("result");
}

bool BusClient::isDaemonRunning() const {
  try {
    call("daemon.ping", Json::object(), kPingTimeout);
    return true;
  } catch (const BusUnavailable&) {
    return false;
  }
}

void BusClient::ensureDaemon() const {
  if (isDaemonRunning()) return;
  for (int attempt = 0; attempt < kStartAttempts; ++attempt) {
    const bool previousDaemonMayHoldPorts = attempt % kAttemptsPerSpawn == 0;
    if (previousDaemonMayHoldPorts) spawnDetached({executablePath().string(), "serve"});
    if (isDaemonRunning()) return;
  }
  throw BusUnavailable();
}

BusEvents::BusEvents(const BusClient& client)
    : subscription_(new Subscription{zmq::socket_t(client.connection_->context, zmq::socket_type::sub)}) {
  auto& socket = subscription_->socket;
  socket.set(zmq::sockopt::linger, 0);
  socket.set(zmq::sockopt::subscribe, "");
  socket.connect(client.settings().eventEndpoint());
}

BusEvents::~BusEvents() = default;

bool BusEvents::waitForChange(Millis timeout) {
  auto& socket = subscription_->socket;
  zmq::message_t part;
  socket.set(zmq::sockopt::rcvtimeo, static_cast<int>(timeout));
  if (!socket.recv(part)) return false;
  std::this_thread::sleep_for(std::chrono::milliseconds(kQuietPeriod));
  while (socket.recv(part, zmq::recv_flags::dontwait)) {
  }
  return true;
}

}
