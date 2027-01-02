// A very small web server for the updater's tests: it stands in for the release service. It listens on 127.0.0.1 only, on a
// port the system picks, and lives as long as the object.
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class LocalServer {
 public:
  struct Answer {
    int status = 200;
    std::string body;
    size_t cut_after = std::string::npos;  // the connection is closed after so many bytes of the body
    bool say_length = true;                // false: no Content-Length, so that the end of the connection is the end of the body
    bool slow = false;                     // in pieces, with a rest after each
  };

  LocalServer() {
#ifdef _WIN32
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    listen_ = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in at = {};
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // never another address: nobody outside this machine is meant
    at.sin_port = 0;
    socklen_t size = sizeof(at);
    if (bind(listen_, reinterpret_cast<sockaddr*>(&at), sizeof(at)) == 0 && listen(listen_, 16) == 0 &&
        getsockname(listen_, reinterpret_cast<sockaddr*>(&at), &size) == 0) {
      port_ = ntohs(at.sin_port);
      accepting_ = std::thread([this] { accept_all(); });
    }
  }

  ~LocalServer() {
    stop_ = true;
#ifndef _WIN32
    shutdown(listen_, SHUT_RDWR);
#endif
    shut(listen_);
    if (accepting_.joinable()) {
      accepting_.join();
    }
    for (std::thread& t : answering_) {
      t.join();
    }
#ifdef _WIN32
    WSACleanup();
#endif
  }

  LocalServer(const LocalServer&) = delete;
  LocalServer& operator=(const LocalServer&) = delete;

  int port() const { return port_; }
  std::string url() const { return "http://127.0.0.1:" + std::to_string(port_); }

  // What is not set is a 404.
  void set(const std::string& path, Answer answer) {
    std::lock_guard<std::mutex> lock(mutex_);
    answers_[path] = std::move(answer);
  }
  void clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    answers_.clear();
    requests_.clear();
  }
  // The whole request texts, in order.
  std::vector<std::string> requests() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_;
  }
  int asked_for(const std::string& text) const {
    int n = 0;
    for (const std::string& r : requests()) {
      n += r.substr(0, r.find('\r')).find(text) != std::string::npos ? 1 : 0;
    }
    return n;
  }

 private:
#ifdef _WIN32
  using Socket = SOCKET;
  static constexpr Socket kNone = INVALID_SOCKET;
  static void shut(Socket s) { closesocket(s); }
#else
  using Socket = int;
  static constexpr Socket kNone = -1;
  static void shut(Socket s) { close(s); }
#endif

  void accept_all() {
    while (!stop_) {
      const Socket client = accept(listen_, nullptr, nullptr);
      if (client == kNone) {
        return;
      }
      answering_.emplace_back([this, client] {
        answer(client);
        shut(client);
      });
    }
  }

  static bool send_all(Socket to, const char* data, size_t size) {
    while (size > 0) {
      const auto n = send(to, data, static_cast<int>(std::min<size_t>(size, 1 << 20)), 0);
      if (n <= 0) {
        return false;  // the other side went away
      }
      data += n;
      size -= static_cast<size_t>(n);
    }
    return true;
  }

  void answer(Socket client) {
    std::string request;
    char chunk[4096];
    while (request.find("\r\n\r\n") == std::string::npos) {
      const auto n = recv(client, chunk, sizeof(chunk), 0);
      if (n <= 0) {
        return;
      }
      request.append(chunk, static_cast<size_t>(n));
    }
    const size_t from = request.find(' ') + 1;
    const std::string path = request.substr(from, request.find_first_of(" ?", from) - from);
    Answer a;
    a.status = 404;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      requests_.push_back(request);
      const auto it = answers_.find(path);
      if (it != answers_.end()) {
        a = it->second;
      }
    }
    std::string head = "HTTP/1.1 " + std::to_string(a.status) + " Answer\r\nConnection: close\r\n";
    if (a.say_length) {
      head += "Content-Length: " + std::to_string(a.body.size()) + "\r\n";
    }
    head += "\r\n";
    if (!send_all(client, head.data(), head.size())) {
      return;
    }
    const size_t size = std::min(a.body.size(), a.cut_after);
    const size_t step = a.slow ? 64 * 1024 : std::max<size_t>(size, 1);
    for (size_t i = 0; i < size && !stop_; i += step) {
      if (!send_all(client, a.body.data() + i, std::min(step, size - i))) {
        return;
      }
      if (a.slow) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
    }
#ifdef _WIN32
    shutdown(client, SD_SEND);
#else
    shutdown(client, SHUT_WR);
#endif
    while (recv(client, chunk, sizeof(chunk), 0) > 0) {
    }
  }

  Socket listen_ = kNone;
  int port_ = 0;
  std::atomic<bool> stop_{false};
  std::thread accepting_;
  std::vector<std::thread> answering_;  // touched by the accepting thread, and after its end by the destructor
  mutable std::mutex mutex_;
  std::map<std::string, Answer> answers_;
  std::vector<std::string> requests_;
};
