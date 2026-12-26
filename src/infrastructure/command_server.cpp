#include "infrastructure/command_server.hpp"

#include <cerrno>
#include <chrono>
#include <zmq.hpp>

namespace swarm {
namespace {

constexpr std::int64_t kMaxRequestBytes = 4 * 1024 * 1024;

bool receive(zmq::socket_t& socket, zmq::message_t& message) {
  try {
    return socket.recv(message).has_value();
  } catch (const zmq::error_t& error) {
    if (error.num() == EINTR) return false;
    throw;
  }
}

}

struct CommandServer::Socket {
  zmq::context_t context{1};
  zmq::socket_t replies{context, zmq::socket_type::rep};
};

CommandServer::CommandServer(CommandRouter& router, const std::string& endpoint)
    : router_(router), socket_(std::make_unique<Socket>()) {
  socket_->replies.set(zmq::sockopt::linger, 200);
  socket_->replies.set(zmq::sockopt::maxmsgsize, kMaxRequestBytes);
  socket_->replies.bind(endpoint);
}

CommandServer::~CommandServer() = default;

void CommandServer::serveFor(Millis timeout) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout);
  while (!router_.isStopRequested()) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    if (left.count() <= 0) return;
    socket_->replies.set(zmq::sockopt::rcvtimeo, static_cast<int>(left.count()));
    zmq::message_t request;
    if (!receive(socket_->replies, request)) return;
    const auto reply = toText(router_.handle(Json::parse(request.to_string_view(), nullptr, false)));
    socket_->replies.send(zmq::buffer(reply), zmq::send_flags::none);
  }
}

}
