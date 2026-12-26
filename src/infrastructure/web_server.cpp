#include "infrastructure/web_server.hpp"

#include <httplib.h>

#include "infrastructure/web_assets.hpp"

namespace swarm {
namespace {

constexpr std::size_t kThreads = 32;
constexpr std::size_t kMaxBodyBytes = 1024 * 1024;
constexpr Millis kKeepAlive = 2 * kSecond;

std::string contentTypeOf(const std::string& path) {
  if (path.ends_with(".html")) return "text/html; charset=utf-8";
  if (path.ends_with(".js")) return "text/javascript; charset=utf-8";
  if (path.ends_with(".css")) return "text/css; charset=utf-8";
  if (path.ends_with(".svg")) return "image/svg+xml";
  return "application/manifest+json";
}

std::string bearerToken(const httplib::Request& request) {
  const std::string scheme = "Bearer ";
  const auto header = request.get_header_value("Authorization");
  return header.starts_with(scheme) ? header.substr(scheme.size()) : std::string();
}

void rejectUnauthorized(httplib::Response& response) {
  response.status = 401;
  response.set_content(R"({"ok":false,"error":"Invalid token"})", "application/json");
}

}

struct WebServer::Http {
  httplib::Server server;
};

WebServer::WebServer(CommandRouter& router, const EventHub& events, const Settings& settings)
    : router_(router), events_(events), http_(std::make_unique<Http>()) {
  auto& server = http_->server;
  server.new_task_queue = [] { return new httplib::ThreadPool(kThreads); };
  server.set_payload_max_length(kMaxBodyBytes);
  server.set_default_headers({{"X-Content-Type-Options", "nosniff"},
                              {"Referrer-Policy", "no-referrer"},
                              {"Cache-Control", "no-store"},
                              {"Content-Security-Policy", "default-src 'self'; style-src 'self'; img-src 'self' data:"}});
  serveAssets();
  serveCommands();
  serveEvents();
  if (!server.bind_to_port(settings.lan ? "0.0.0.0" : "127.0.0.1", settings.webPort))
    throw std::runtime_error("Web port " + std::to_string(settings.webPort) + " is busy");
  thread_ = std::thread([this] { http_->server.listen_after_bind(); });
}

WebServer::~WebServer() {
  stopping_ = true;
  http_->server.wait_until_ready();
  http_->server.stop();
  thread_.join();
}

void WebServer::serveAssets() {
  for (const auto& [path, content] : webAssets()) {
    const auto respond = [path = path, content = content](const httplib::Request&, httplib::Response& response) {
      response.set_content(content.data(), content.size(), contentTypeOf(path));
    };
    http_->server.Get(path, respond);
    if (path == "/index.html") http_->server.Get("/", respond);
  }
}

void WebServer::serveCommands() {
  http_->server.Post("/api/command", [this](const httplib::Request& request, httplib::Response& response) {
    const auto token = bearerToken(request);
    if (!router_.accepts(token)) return rejectUnauthorized(response);
    auto command = Json::parse(request.body, nullptr, false);
    if (command.is_object()) command["token"] = token;
    response.set_content(toText(router_.handle(command)), "application/json");
  });
}

void WebServer::serveEvents() {
  http_->server.Get("/api/events", [this](const httplib::Request& request, httplib::Response& response) {
    if (!router_.accepts(request.get_param_value("token"))) return rejectUnauthorized(response);
    response.set_chunked_content_provider(
        "text/event-stream", [this, last = events_.lastNumber()](std::size_t, httplib::DataSink& sink) mutable {
          if (stopping_) return false;
          const auto events = events_.waitAfter(last, kKeepAlive);
          std::string chunk = events.empty() ? ": alive\n\n" : "";
          for (const auto& event : events) {
            last = event.number;
            chunk += "data: " + toText({{"bus", event.bus}, {"topic", event.topic}}) + "\n\n";
          }
          return sink.write(chunk.data(), chunk.size());
        });
  });
}

std::string lanAddress() {
  const auto probe = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in remote{};
  remote.sin_family = AF_INET;
  remote.sin_port = htons(9);
  inet_pton(AF_INET, "192.0.2.1", &remote.sin_addr);
  sockaddr_in local{};
  socklen_t length = sizeof local;
  char text[INET_ADDRSTRLEN] = "";
  if (connect(probe, reinterpret_cast<sockaddr*>(&remote), sizeof remote) == 0 &&
      getsockname(probe, reinterpret_cast<sockaddr*>(&local), &length) == 0)
    inet_ntop(AF_INET, &local.sin_addr, text, sizeof text);
#ifdef _WIN32
  closesocket(probe);
#else
  close(probe);
#endif
  return text;
}

}
