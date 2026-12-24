// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file esp32_network.cpp
 * @brief ESP32 network implementation
 */

#include "esp32_network.hpp"

#include <algorithm>
#include <cerrno>
#include "knx/util/log.hpp"
#include "esp_log.h"
#include "esp_event.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include <cstring>
#include <sys/select.h>
#include <fcntl.h>
#include <unistd.h>

static const char* TAG = "KNX.Network";

namespace knx {
namespace platform {

// ===========================================================================
// Esp32UdpSocket
// ===========================================================================

Esp32UdpSocket::Esp32UdpSocket()
    : _socket(-1)
    , _port(0)
{
}

Esp32UdpSocket::~Esp32UdpSocket() {
    close();
}

knx::util::Result<void> Esp32UdpSocket::open(uint16_t port) {
    if (_socket >= 0) {
        KNX_LOGW(TAG, "Socket already open");
        return knx::util::Result<void>::ok();
    }
    
    _socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (_socket < 0) {
        KNX_LOGE(TAG, "Failed to create socket: %d", errno);
        return knx::util::ErrorCode::ResourceUnavailable;
    }
    
    // Set socket options
    int reuse = 1;
    if (setsockopt(_socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        KNX_LOGW(TAG, "Failed to set SO_REUSEADDR: %d", errno);
    }
    
    // Bind to port
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    
    if (bind(_socket, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        KNX_LOGE(TAG, "Failed to bind socket to port %u: %d", port, errno);
        ::close(_socket);
        _socket = -1;
        return knx::util::ErrorCode::OperationFailed;
    }
    
    _port = port;
    KNX_LOGI(TAG, "UDP socket opened on port %u", _port);
    
    return knx::util::Result<void>::ok();
}

void Esp32UdpSocket::close() {
    if (_socket >= 0) {
        // Leave all multicast groups
        for (const auto& addr : _multicastAddresses) {
            leaveMulticast(addr, IpAddress(0));
        }
        
        ::close(_socket);
        _socket = -1;
        _port = 0;
        KNX_LOGI(TAG, "UDP socket closed");
    }
}

bool Esp32UdpSocket::isOpen() const {
    return _socket >= 0;
}

knx::util::Result<void> Esp32UdpSocket::joinMulticast(IpAddress multicastAddr, IpAddress interfaceAddr) {
    if (_socket < 0) {
        return knx::util::ErrorCode::NotInitialized;
    }
    
    struct ip_mreq mreq;
    std::memset(&mreq, 0, sizeof(mreq));
    mreq.imr_multiaddr.s_addr = multicastAddr.raw;
    mreq.imr_interface.s_addr = interfaceAddr.isZero() ? htonl(INADDR_ANY) : interfaceAddr.raw;
    
    if (setsockopt(_socket, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        KNX_LOGE(TAG, "Failed to join multicast group: %d", errno);
        return knx::util::ErrorCode::OperationFailed;
    }
    
    _multicastAddresses.push_back(multicastAddr);
    
    uint8_t a, b, c, d;
    multicastAddr.toOctets(a, b, c, d);
    KNX_LOGI(TAG, "Joined multicast group %u.%u.%u.%u", a, b, c, d);
    
    return knx::util::Result<void>::ok();
}

void Esp32UdpSocket::leaveMulticast(IpAddress multicastAddr, IpAddress interfaceAddr) {
    if (_socket < 0) {
        return;
    }
    
    struct ip_mreq mreq;
    std::memset(&mreq, 0, sizeof(mreq));
    mreq.imr_multiaddr.s_addr = multicastAddr.raw;
    mreq.imr_interface.s_addr = interfaceAddr.isZero() ? htonl(INADDR_ANY) : interfaceAddr.raw;
    
    setsockopt(_socket, IPPROTO_IP, IP_DROP_MEMBERSHIP, &mreq, sizeof(mreq));
    
    auto it = std::find(_multicastAddresses.begin(), _multicastAddresses.end(), multicastAddr);
    if (it != _multicastAddresses.end()) {
        _multicastAddresses.erase(it);
    }
}

knx::util::Result<void> Esp32UdpSocket::setMulticastInterface(IpAddress interfaceAddr) {
    if (_socket < 0) return knx::util::ErrorCode::NotInitialized;
    struct in_addr ifaddr;
    std::memset(&ifaddr, 0, sizeof(ifaddr));
    ifaddr.s_addr = interfaceAddr.isZero() ? htonl(INADDR_ANY) : interfaceAddr.raw;
    return setsockopt(_socket, IPPROTO_IP, IP_MULTICAST_IF, &ifaddr, sizeof(ifaddr)) == 0
        ? knx::util::Result<void>::ok()
        : knx::util::Result<void>::err(knx::util::ErrorCode::OperationFailed);
}

knx::util::Result<void> Esp32UdpSocket::setMulticastLoopback(MulticastLoopbackMode mode) {
    if (_socket < 0) return knx::util::ErrorCode::NotInitialized;
    const bool enable = (mode == MulticastLoopbackMode::Enable);
    const unsigned char loop = enable ? 1 : 0;
    return setsockopt(_socket, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof(loop)) == 0
        ? knx::util::Result<void>::ok()
        : knx::util::Result<void>::err(knx::util::ErrorCode::OperationFailed);
}

knx::util::Result<void> Esp32UdpSocket::setMulticastTtl(uint8_t ttl) {
    if (_socket < 0) return knx::util::ErrorCode::NotInitialized;
    const unsigned char v = ttl;
    return setsockopt(_socket, IPPROTO_IP, IP_MULTICAST_TTL, &v, sizeof(v)) == 0
        ? knx::util::Result<void>::ok()
        : knx::util::Result<void>::err(knx::util::ErrorCode::OperationFailed);
}

int Esp32UdpSocket::send(IpAddress destAddr, uint16_t destPort,
                         std::span<const uint8_t> buffer) {
    if (_socket < 0 || buffer.size() == 0) {
        return -1;
    }
    
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(destPort);
    addr.sin_addr.s_addr = destAddr.raw;
    
    int sent = sendto(_socket, buffer.data(), buffer.size(), 0, (struct sockaddr*)&addr, sizeof(addr));
    if (sent < 0) {
        KNX_LOGE(TAG, "Failed to send UDP packet: %d", errno);
    }
    
    return sent;
}

int Esp32UdpSocket::receive(std::span<uint8_t> buffer) {
    IpAddress srcAddr;
    uint16_t srcPort;
    return receive(buffer, srcAddr, srcPort);
}

int Esp32UdpSocket::receive(std::span<uint8_t> buffer,
                            IpAddress& srcAddr, uint16_t& srcPort) {
    if (_socket < 0 || buffer.size() == 0) {
        return -1;
    }

    struct sockaddr_in addr;
    socklen_t addrLen = sizeof(addr);

    int received = recvfrom(_socket, buffer.data(), buffer.size(), MSG_DONTWAIT,
                           (struct sockaddr*)&addr, &addrLen);

    if (received > 0) {
        srcAddr = IpAddress(addr.sin_addr.s_addr);
        srcPort = ntohs(addr.sin_port);
    }

    return received;
}

size_t Esp32UdpSocket::available() const {
    if (_socket < 0) {
        return 0;
    }

    // Readiness, not a byte count -- and deliberately not ioctl(FIONREAD).
    // lwIP compiles that case in only when LWIP_SO_RCVBUF or
    // LWIP_FIONREAD_LINUXMODE is set, and ESP-IDF leaves both off by default
    // (CONFIG_LWIP_SO_RCVBUF defaults to n). With them off the call does not
    // fail loudly: it returns -1/ENOSYS for every socket, which reads here as
    // "nothing waiting" and silences the entire KNXnet/IP receive path. The
    // device joins the routing group, answers no SEARCH_REQUEST and no
    // DESCRIPTION_REQUEST, and looks unreachable to ETS while it still pings.
    //
    // Every caller asks the same question -- is a datagram waiting? -- so the
    // 1 below is a flag. select() also answers correctly for a zero-length
    // datagram, which a peek-based count would report as an empty queue and
    // then never consume.
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(_socket, &readable);

    struct timeval immediate;
    immediate.tv_sec = 0;
    immediate.tv_usec = 0;

    const int ready = select(_socket + 1, &readable, nullptr, nullptr, &immediate);
    return (ready > 0 && FD_ISSET(_socket, &readable)) ? 1u : 0u;
}

knx::util::Result<bool> Esp32UdpSocket::waitReadable(uint32_t timeoutMs) {
    if (_socket < 0) {
        return knx::util::ErrorCode::NotInitialized;
    }

    // The same select() as available(), with a deadline instead of a zero
    // timeout. This is what keeps the receive task off the CPU: without it the
    // task above has to re-ask on an interval, which is both a wakeup per
    // interval and up to one interval of latency on every telegram.
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(_socket, &readable);

    struct timeval deadline;
    deadline.tv_sec = static_cast<time_t>(timeoutMs / 1000u);
    deadline.tv_usec = static_cast<suseconds_t>((timeoutMs % 1000u) * 1000u);

    const int ready = select(_socket + 1, &readable, nullptr, nullptr, &deadline);
    if (ready < 0) {
        // A signal is not a socket error: report "nothing yet" and let the
        // caller's own deadline decide whether to wait again.
        return (errno == EINTR) ? knx::util::Result<bool>(false)
                                : knx::util::Result<bool>(knx::util::ErrorCode::OperationFailed);
    }
    return ready > 0 && FD_ISSET(_socket, &readable);
}

uint16_t Esp32UdpSocket::localPort() const {
    return _port;
}

// ===========================================================================
// Esp32Network
// ===========================================================================

Esp32Network::Esp32Network()
    : _netif(nullptr)
    , _initialized(false)
{
}

Esp32Network::~Esp32Network() {
    // Network cleanup handled by ESP-IDF
}

esp_netif_t* Esp32Network::stationNetif() const {
    if (_netif == nullptr) {
        _netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    }
    return _netif;
}

knx::util::Result<void> Esp32Network::init() {
    if (_initialized) {
        return knx::util::Result<void>::ok();
    }

    // Idempotent, and deliberately not conditional: the application may already
    // have brought the TCP/IP stack up to run its own Wi-Fi, and calling this
    // again after that is defined to succeed.
    const esp_err_t netifResult = esp_netif_init();
    if (netifResult != ESP_OK && netifResult != ESP_ERR_INVALID_STATE) {
        KNX_LOGE(TAG, "esp_netif_init failed: %d", static_cast<int>(netifResult));
        return knx::util::ErrorCode::OperationFailed;
    }

    // Not an error when it is missing: the interface appears when Wi-Fi is
    // configured, which may be after this point. stationNetif() picks it up.
    if (stationNetif() == nullptr) {
        KNX_LOGW(TAG, "Wi-Fi station interface not up yet — will resolve it when it appears");
    }

    _initialized = true;
    KNX_LOGI(TAG, "Network interface initialized");

    return knx::util::Result<void>::ok();
}

bool Esp32Network::isConnected() const {
    esp_netif_t* netif = stationNetif();
    if (!netif) {
        return false;
    }

    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
        // An interface that exists but holds 0.0.0.0 is associated without a
        // lease, which is not a network a KNX IP device can be reached on.
        return ip_info.ip.addr != 0;
    }

    return false;
}

IpAddress Esp32Network::ipAddress() const {
    esp_netif_t* netif = stationNetif();
    if (!netif) {
        return IpAddress(0);
    }

    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
        return IpAddress(ip_info.ip.addr);
    }

    return IpAddress(0);
}

IpAddress Esp32Network::subnetMask() const {
    esp_netif_t* netif = stationNetif();
    if (!netif) {
        return IpAddress(0);
    }

    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
        return IpAddress(ip_info.netmask.addr);
    }

    return IpAddress(0);
}

IpAddress Esp32Network::gateway() const {
    esp_netif_t* netif = stationNetif();
    if (!netif) {
        return IpAddress(0);
    }

    esp_netif_ip_info_t ip_info;
    if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
        return IpAddress(ip_info.gw.addr);
    }

    return IpAddress(0);
}

void Esp32Network::macAddress(std::span<uint8_t> mac) const {
    esp_netif_t* netif = stationNetif();
    if (netif && mac.size() >= 6) {
        esp_netif_get_mac(netif, mac.data());
    }
}

std::unique_ptr<UdpSocket> Esp32Network::createUdpSocket() {
    return std::make_unique<Esp32UdpSocket>();
}

std::unique_ptr<TcpListener> Esp32Network::createTcpListener() {
    return std::make_unique<Esp32TcpListener>();
}

// ---------------------------------------------------------------------------
// TCP, server side (KNXnet/IP over TCP, 03/08/02 §8.4.3)
// ---------------------------------------------------------------------------

Esp32TcpSocket::Esp32TcpSocket(int acceptedSocket) : _socket(acceptedSocket) {
    const int flags = fcntl(_socket, F_GETFL, 0);
    (void)fcntl(_socket, F_SETFL, flags | O_NONBLOCK);
}

Esp32TcpSocket::~Esp32TcpSocket() {
    close();
}

knx::util::Result<void> Esp32TcpSocket::connect(IpAddress, uint16_t) {
    return knx::util::ErrorCode::OperationNotSupported;
}

void Esp32TcpSocket::close() {
    if (_socket >= 0) {
        ::close(_socket);
        _socket = -1;
    }
}

bool Esp32TcpSocket::isOpen() const {
    return _socket >= 0;
}

int Esp32TcpSocket::send(std::span<const uint8_t> data) {
    if (_socket < 0 || data.empty()) {
        return -1;
    }
    // The socket does not block for reading; a frame is written whole, so
    // wait for room rather than return a partial count to a caller that
    // would have to keep the rest.
    size_t written = 0;
    while (written < data.size()) {
        const int rc = ::send(_socket, data.data() + written, data.size() - written, 0);
        if (rc > 0) {
            written += static_cast<size_t>(rc);
            continue;
        }
        if (rc < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            fd_set writable;
            FD_ZERO(&writable);
            FD_SET(_socket, &writable);
            struct timeval wait;
            wait.tv_sec = 1;
            wait.tv_usec = 0;
            if (select(_socket + 1, nullptr, &writable, nullptr, &wait) > 0) {
                continue;
            }
        }
        return -1;
    }
    return static_cast<int>(written);
}

int Esp32TcpSocket::receive(std::span<uint8_t> buffer) {
    const int rc = readAvailable(buffer);
    return rc > 0 ? rc : -1;
}

size_t Esp32TcpSocket::available() const {
    // Readiness, as for UDP: FIONREAD is compiled out of lwIP by default.
    if (_socket < 0) {
        return 0;
    }
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(_socket, &readable);
    struct timeval immediate;
    immediate.tv_sec = 0;
    immediate.tv_usec = 0;
    const int ready = select(_socket + 1, &readable, nullptr, nullptr, &immediate);
    return (ready > 0 && FD_ISSET(_socket, &readable)) ? 1u : 0u;
}

int Esp32TcpSocket::readAvailable(std::span<uint8_t> buffer) {
    if (_socket < 0 || buffer.empty()) {
        return -1;
    }
    const int rc = recv(_socket, buffer.data(), buffer.size(), MSG_DONTWAIT);
    if (rc > 0) {
        return rc;
    }
    if (rc < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    return -1;  // 0: the peer closed the stream
}

Esp32TcpListener::~Esp32TcpListener() {
    close();
}

knx::util::Result<void> Esp32TcpListener::open(uint16_t port) {
    close();
    _socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (_socket < 0) {
        return knx::util::ErrorCode::ResourceUnavailable;
    }
    const int reuse = 1;
    (void)setsockopt(_socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    struct sockaddr_in local;
    std::memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons(port);
    if (bind(_socket, reinterpret_cast<struct sockaddr*>(&local), sizeof(local)) != 0 || listen(_socket, 2) != 0) {
        close();
        return knx::util::ErrorCode::OperationFailed;
    }
    const int flags = fcntl(_socket, F_GETFL, 0);
    (void)fcntl(_socket, F_SETFL, flags | O_NONBLOCK);
    return knx::util::Result<void>::ok();
}

void Esp32TcpListener::close() {
    if (_socket >= 0) {
        ::close(_socket);
        _socket = -1;
    }
}

bool Esp32TcpListener::isOpen() const {
    return _socket >= 0;
}

std::unique_ptr<TcpSocket> Esp32TcpListener::accept() {
    if (_socket < 0) {
        return nullptr;
    }
    const int accepted = ::accept(_socket, nullptr, nullptr);
    if (accepted < 0) {
        return nullptr;
    }
    return std::make_unique<Esp32TcpSocket>(accepted);
}

} // namespace platform
} // namespace knx
