#include "sync_server.h"

#include <fcntl.h>
#include <unistd.h>
#ifdef ARDUINO
#include <lwip/sockets.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <new>

extern "C" const char writer_web[], writer_web_end[];

namespace writer {
namespace {
using View = std::string_view;
using std::to_string;

constexpr View kFile = "/api/file?name=";
constexpr View kJson = "application/json; charset=utf-8";
constexpr View kText = "text/plain; charset=utf-8";
constexpr size_t kHeaderLimit = 3072;

int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string decodeName(View value) {
  std::string name;
  if (value.size() > kMaxName * 3) return {};
  for (size_t i = 0; i < value.size(); ++i) {
    if (value[i] == '%') {
      if (i + 2 >= value.size()) return {};
      int a = hex(value[i + 1]), b = hex(value[i + 2]);
      if (a < 0 || b < 0) return {};
      name += static_cast<char>(a * 16 + b);
      i += 2;
    } else {
      if (value[i] == '&' || value[i] == '#') return {};
      name += value[i] == '+' ? ' ' : value[i];
    }
  }
  return name;
}

bool equalHeader(View a, View b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < b.size(); ++i) {
    char c = a[i];
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (c != b[i]) return false;
  }
  return true;
}

bool retry() {
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

bool ensureNonblocking(int fd) {
#ifdef SO_NOSIGPIPE
  const int yes = 1;
  if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes)) != 0) return false;
#endif
  return fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

View take(View& input, View separator) {
  auto pos = input.find(separator);
  if (pos == View::npos) return {};
  const auto value = input.substr(0, pos);
  input.remove_prefix(pos + separator.size());
  return value;
}

struct Request {
  View method, target, token, match, create;
  size_t length = 0;
  bool hasLength = false;

  bool parse(View headers) {
    auto line = take(headers, "\r\n");
    method = take(line, " ");
    target = take(line, " ");
    if (method.empty() || target.empty() || (line != "HTTP/1.1" && line != "HTTP/1.0")) return false;
    while (headers != "\r\n") {
      auto value = take(headers, "\r\n");
      auto key = take(value, ":");
      if (key.empty() || key.find_first_of(" \t\r\n") != View::npos) return false;
      for (unsigned char c : value)
        if ((c < 32 && c != '\t') || c == 127) return false;
      while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
      while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
      if (equalHeader(key, "content-length")) {
        if (hasLength || value.empty()) return false;
        hasLength = true;
        for (char c : value) {
          if (c < '0' || c > '9') return false;
          if (length <= kMaxBytes) length = length * 10 + c - '0';
        }
      } else if (equalHeader(key, "x-writer-token")) {
        if (!token.empty() || value.empty()) return false;
        token = value;
      } else if (equalHeader(key, "if-match")) {
        if (!match.empty() || value.empty()) return false;
        match = value;
      } else if (equalHeader(key, "if-none-match")) {
        if (!create.empty() || value.empty()) return false;
        create = value;
      } else if (equalHeader(key, "transfer-encoding") || equalHeader(key, "content-encoding") ||
                 equalHeader(key, "expect")) {
        return false;
      }
    }
    return true;
  }
};

const char* reason(int code) {
  switch (code) {
    case 200:
      return "OK";
    case 201:
      return "Created";
    case 204:
      return "No Content";
    case 400:
      return "Bad Request";
    case 401:
      return "Unauthorized";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    case 409:
      return "Conflict";
    case 411:
      return "Length Required";
    case 412:
      return "Precondition Failed";
    case 413:
      return "Content Too Large";
    case 428:
      return "Precondition Required";
    case 431:
      return "Request Header Fields Too Large";
    case 503:
      return "Service Unavailable";
    default:
      return "Internal Server Error";
  }
}

int status(Error e) {
  switch (e) {
    case Error::NotFound:
      return 404;
    case Error::TooLarge:
      return 413;
    case Error::Conflict:
      return 412;
    case Error::InvalidName:
    case Error::InvalidText:
      return 400;
    case Error::Full:
      return 409;
    case Error::Memory:
      return 503;
    default:
      return 500;
  }
}
}  // namespace

struct SyncServer::Client {
  SyncServer& owner;
  int fd;
  uint32_t start;
  enum class Phase { Headers, Upload, Reply } phase = Phase::Headers;
  char headers[kHeaderLimit];
  size_t received = 0;
  std::string name, base, listing, response;
  Buffer data;
  View head, body;

  Client(SyncServer& server, int socket, uint32_t now) : owner(server), fd(socket), start(now) {}
  ~Client() { close(fd); }

  void reply(int code, View content, View type = kText, const std::string& etag = {}) {
    phase = Phase::Reply;
    response = "HTTP/1.1 " + to_string(code) + " " + reason(code) + "\r\nContent-Type: " + std::string(type) +
               "\r\nContent-Length: " + to_string(content.size()) +
               "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
               "Referrer-Policy: no-referrer\r\n"
               "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
               "style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; "
               "base-uri 'none'; form-action 'none'\r\n";
    if (!etag.empty()) response += "ETag: \"" + etag + "\"\r\n";
    response += "\r\n";
    head = response;
    body = content;  // Static strings, embedded assets or buffers owned by this client.
  }

  void fail(Error e) { reply(status(e), explain(e)); }

  void list(bool details) {
    std::vector<FileInfo> files;
    if (auto e = owner.docs_.list(files); e != Error::Ok) return fail(e);
    if (details) {
      listing = "{\"api\":1,\"mode\":\"sync\",\"count\":" + to_string(files.size()) +
                ",\"maxFiles\":" + to_string(kMaxFiles) +
                ",\"maxChars\":" + to_string(szvim::Editor::kMaxText) +
                ",\"maxBytes\":" + to_string(kMaxBytes) + "}";
    } else {
      listing.reserve(24 + files.size() * (kMaxName + 44));
      listing = "{\"api\":1,\"files\":[";
      for (const auto& file : files) {
        // validName excludes controls, backslash and double quotes.
        if (&file != files.data()) listing += ',';
        listing += "{\"name\":\"" + file.name + "\",\"size\":" + to_string(file.size) + "}";
      }
      listing += "]}";
    }
    reply(200, listing, kJson);
  }

  void publish() {
    auto version = digest(data.view());
    if (version.empty()) return fail(Error::Io);
    if (auto e = owner.docs_.put(name, data.view(), base); e != Error::Ok) return fail(e);
    ++owner.uploads_;
    reply(base.empty() ? 201 : 200, {}, kText, version);
  }

  void route(View header, View tail, uint32_t now) {
    Request req;
    if (!req.parse(header)) return reply(400, "请求头格式错误");
    if (req.method == "GET" && req.target == "/")
      return reply(200, {writer_web, static_cast<size_t>(writer_web_end - writer_web)},
                   "text/html; charset=utf-8");
    if (req.method == "GET" && req.target == "/favicon.ico") return reply(204, {});
    if (req.token != owner.token_) return reply(401, "请核对设备屏幕上的同步码");
    owner.lastActivity_ = now;
    if (req.method != "GET" && req.method != "PUT") return reply(405, "仅支持 GET 和 PUT");
    if (req.method == "GET") {
      if (!tail.empty() || req.length) return reply(400, "读取请求不应携带内容");
      if (req.target == "/api/status") return list(true);
      if (req.target == "/api/files") return list(false);
    }
    if (req.target.substr(0, kFile.size()) != kFile) return reply(404, "接口不存在");
    name = decodeName(req.target.substr(kFile.size()));
    if (!validName(name)) return fail(Error::InvalidName);
    if (req.method == "GET") {
      if (auto e = owner.docs_.get(name, data); e != Error::Ok) return fail(e);
      auto version = digest(data.view());
      if (version.empty()) return fail(Error::Io);
      ++owner.downloads_;
      return reply(200, data.view(), kText, version);
    }
    if (!req.hasLength) return reply(411, "请指定 Content-Length");
    if (req.length > kMaxBytes) return fail(Error::TooLarge);
    if (!req.create.empty() && !req.match.empty()) return reply(400, "不能同时指定新建和替换");
    if (!req.match.empty()) {
      if (req.match.size() != 66 || req.match.front() != '"' || req.match.back() != '"')
        return reply(400, "版本号格式错误");
      base = req.match.substr(1, 64);
      for (char c : base)
        if (hex(c) < 0) return reply(400, "版本号格式错误");
    } else if (req.create != "*") {
      return reply(428, "新建请提供 If-None-Match，替换请提供 If-Match");
    }
    if (tail.size() > req.length) return reply(400, "请求体太长");
    if (auto e = data.allocate(req.length); e != Error::Ok) return fail(e);
    phase = Phase::Upload;
    received = tail.size();
    if (received) std::memcpy(data.data.get(), tail.data(), received);
    if (received == data.size) publish();
  }

  bool poll(uint32_t now) {
    // Idle browser preconnects must not occupy the only connection.
    if (now - start > 10000 || (phase == Phase::Headers && !received && now - start > 650)) return false;
    if (phase == Phase::Reply) {
      auto& pending = head.empty() ? body : head;
      if (pending.empty()) return false;
#ifdef MSG_NOSIGNAL
      constexpr int flags = MSG_NOSIGNAL;
#else
      constexpr int flags = 0;
#endif
      auto n = send(fd, pending.data(), std::min<size_t>(4096, pending.size()), flags);
      if (n <= 0) return n < 0 && retry();
      pending.remove_prefix(n);
      return !head.empty() || !body.empty();
    }
    if (phase == Phase::Headers) {
      auto n = recv(fd, headers + received, sizeof(headers) - received, 0);
      if (n <= 0) return n < 0 && retry();
      received += n;
      View buffer(headers, received);
      auto end = buffer.find("\r\n\r\n");
      if (end != View::npos)
        route(buffer.substr(0, end + 4), buffer.substr(end + 4), now);
      else if (received == sizeof(headers))
        reply(431, "请求头太长");
    } else {
      auto n = recv(fd, data.data.get() + received, data.size - received, 0);
      if (n <= 0) return n < 0 && retry();
      received += n;
      if (received == data.size) publish();
    }
    return true;
  }
};

SyncServer::SyncServer(Documents& docs) : docs_(docs) {
}
SyncServer::~SyncServer() {
  stop();
}

bool SyncServer::start(uint16_t port, std::string token, uint32_t now) {
  stop();
  if (token.empty()) return false;
  listener_ = socket(AF_INET, SOCK_STREAM, 0);
  if (listener_ < 0) return false;
  int yes = 1;
  setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
#ifdef ARDUINO
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
#else
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#endif
  socklen_t size = sizeof(addr);
  if (!ensureNonblocking(listener_) || bind(listener_, reinterpret_cast<sockaddr*>(&addr), size) < 0 ||
      listen(listener_, 3) < 0 || getsockname(listener_, reinterpret_cast<sockaddr*>(&addr), &size) < 0) {
    stop();
    return false;
  }
  port_ = ntohs(addr.sin_port);
  token_ = std::move(token);
  lastActivity_ = now;
  uploads_ = downloads_ = 0;
  return true;
}

void SyncServer::stop() {
  client_.reset();
  if (listener_ >= 0) close(listener_);
  listener_ = -1;
  port_ = 0;
  token_.clear();
}

void SyncServer::poll(uint32_t now) {
  if (listener_ < 0) return;
  if (!client_) {
    int fd = accept(listener_, nullptr, nullptr);
    if (fd < 0) return;
    if (ensureNonblocking(fd)) client_.reset(new (std::nothrow) Client(*this, fd, now));
    if (!client_) {
      close(fd);
      return;
    }
  }
  if (!client_->poll(now)) client_.reset();
}
}  // namespace writer
