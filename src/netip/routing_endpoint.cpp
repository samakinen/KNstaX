// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

#include "knx/netip/routing_endpoint.hpp"

#include "knx/netip/core_server_responder.hpp"
#include "knx/netip/detail/polling.hpp"
#include "knx/netip/secure_udp_datagram_channel.hpp"

#include "knx/util/log.hpp"
#include "knx/util/result.hpp"

#include <algorithm>

namespace knx {
namespace netip {

static const char* TAG = "KNX.RoutingEndpoint";

/// ETS repeats a secured scan every second or so. Once, then a heartbeat, says
/// the same thing without burying the rest of the log.
static constexpr uint32_t kSecureDropLogIntervalMs = 30000u;

RoutingEndpoint::RoutingEndpoint()
    : sock_(nullptr)
    , options_()
{
}

RoutingEndpoint::~RoutingEndpoint()
{
    close();
}

uint32_t RoutingEndpoint::nowMs() const
{
    return detail::nowMs(timingPlatform_);
}

util::Result<void> RoutingEndpoint::open(platform::NetworkInterface& network, const Options& options)
{
    close();
    options_ = options;
    {
        std::lock_guard<std::mutex> lock(flowMutex_);
        flowControl_ = RoutingFlowControl(options_.flowControl);
    }
    {
        std::lock_guard<std::mutex> lock(securityMutex_);
        security_ = options_.security;
    }

    std::lock_guard<std::mutex> membershipLock(membershipMutex_);
    multicastRaw_.store(options_.multicastGroup.raw);
    interfaceAddr_ = options_.interfaceAddress;
    if (options_.multicastGroup.isZero()) {
        uint8_t a = 0, b = 0, c = 0, d = 0;
        options_.multicastGroup.toOctets(a, b, c, d);
        KNX_LOGE(TAG, "Invalid multicast group '%u.%u.%u.%u'",
                 static_cast<unsigned>(a), static_cast<unsigned>(b),
                 static_cast<unsigned>(c), static_cast<unsigned>(d));
        return util::ErrorCode::InvalidAddress;
    }

    sock_ = network.createUdpSocket();
    if (!sock_) return util::ErrorCode::ResourceUnavailable;
    auto openRes = sock_->open(options_.port.value());
    if (openRes.isError()) {
        sock_.reset();
        return openRes.error();
    }

    (void)sock_->setMulticastInterface(interfaceAddr_);
    (void)sock_->setMulticastLoopback(options_.loopback ? platform::MulticastLoopbackMode::Enable : platform::MulticastLoopbackMode::Disable);
    (void)sock_->setMulticastTtl(options_.ttl);

    network_ = &network;

    // A failed join is not a failed open. The interface may simply not be up
    // yet -- a device whose access point is down at power-up still has to run
    // its application with the parameters ETS gave it, not with compiled
    // defaults, and a stack that refused to start here is a stack that stays
    // unstarted until someone reboots the device. The socket is bound and
    // usable; what is missing is the group membership, and
    // refreshMulticastMembership() completes it when the interface arrives.
    auto joinRes = sock_->joinMulticast(group(), interfaceAddr_);
    joined_ = !joinRes.isError();
    if (!joined_) {
        KNX_LOGW(TAG, "Routing group not joined yet (no interface?) -- the socket is "
                      "open and the membership is retried when the host reports one");
    }

    // Preferred over the interface address in the options because that one is
    // allowed to be 0.0.0.0 ("system default"), which is not an address a
    // client can send a search response to.
    localAddr_ = interfaceAddr_.isZero() ? network.ipAddress() : interfaceAddr_;

    return util::Result<void>::ok();
}

util::Result<void> RoutingEndpoint::refreshMulticastMembership()
{
    std::lock_guard<std::mutex> membershipLock(membershipMutex_);
    if (!sock_ || !sock_->isOpen()) {
        return util::ErrorCode::NotInitialized;
    }

    // Dropped first when one is held: an interface that changed address keeps
    // the old membership alive on a route that no longer carries traffic, and
    // joining again on top of it is a no-op rather than a repair. Leaving a
    // group that was never joined is what the flag guards against.
    if (joined_) {
        sock_->leaveMulticast(group(), interfaceAddr_);
        joined_ = false;
    }

    (void)sock_->setMulticastInterface(interfaceAddr_);

    auto joinRes = sock_->joinMulticast(group(), interfaceAddr_);
    if (joinRes.isError()) {
        return joinRes.error();
    }
    joined_ = true;

    // The address the search responses advertise is read from here, and this is
    // the moment it is known to have changed.
    if (interfaceAddr_.isZero() && network_ != nullptr) {
        localAddr_ = network_->ipAddress();
    }

    return util::Result<void>::ok();
}

util::Result<void> RoutingEndpoint::setMulticastGroup(IpAddress multicastGroup)
{
    if (multicastGroup.isZero()) {
        return util::ErrorCode::InvalidAddress;
    }
    std::lock_guard<std::mutex> membershipLock(membershipMutex_);
    if (!sock_ || !sock_->isOpen()) {
        return util::ErrorCode::NotInitialized;
    }
    if (multicastGroup == group()) {
        return util::Result<void>::ok();
    }

    // Leave first: a membership kept on the old group goes on delivering an
    // installation this device no longer belongs to, and every one of those
    // datagrams would reach the stack as if it were addressed here.
    if (joined_) {
        sock_->leaveMulticast(group(), interfaceAddr_);
        joined_ = false;
    }
    // Sends pick the new group up from here on, joined or not: the group is
    // the device's configuration, the membership only its reception.
    multicastRaw_.store(multicastGroup.raw);

    auto joinRes = sock_->joinMulticast(multicastGroup, interfaceAddr_);
    if (joinRes.isError()) {
        // As in open(): the interface may be down. refreshMulticastMembership()
        // joins the new group once it is back.
        return joinRes.error();
    }
    joined_ = true;
    return util::Result<void>::ok();
}

IpAddress RoutingEndpoint::multicastGroup() const
{
    return group();
}

void RoutingEndpoint::close()
{
    std::lock_guard<std::mutex> membershipLock(membershipMutex_);
    if (sock_ && joined_) {
        sock_->leaveMulticast(group(), interfaceAddr_);
    }
    if (sock_) {
        sock_->close();
        sock_.reset();
    }
    joined_ = false;
    network_ = nullptr;
    multicastRaw_.store(0u);
    interfaceAddr_ = IpAddress(0);
    localAddr_ = IpAddress(0);
    {
        std::lock_guard<std::mutex> lock(securityMutex_);
        security_ = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(flowMutex_);
        flowControl_.reset();
    }
}

bool RoutingEndpoint::isOpen() const
{
    return sock_ && sock_->isOpen();
}

void RoutingEndpoint::setSecurity(RoutingSecurity* security)
{
    std::lock_guard<std::mutex> lock(securityMutex_);
    security_ = security;
}

bool RoutingEndpoint::hasSecurity() const
{
    std::lock_guard<std::mutex> lock(securityMutex_);
    return security_ != nullptr;
}

void RoutingEndpoint::sendDueTimerNotify(RoutingSecurity& security)
{
    std::array<uint8_t, ip_secure::SecureWrapper::kTimerNotifyLen> notify{};
    auto due = security.takeDueTimerNotify(notify);
    if (due.isError() || due.value() == 0) {
        return;
    }
    // Sent in the clear to the routing group (03_08_09 §2.2.2.4.1): the frame
    // is its own authentication. It is not a ROUTING_INDICATION, so it is not
    // charged to the routing egress budget either.
    const auto frame = std::span<const uint8_t>(notify).first(due.value());
    if (sock_->send(group(), options_.port.value(), frame) == static_cast<int>(frame.size())) {
        timerNotifiesSent_.fetch_add(1);
    }
}

IpAddress RoutingEndpoint::localAddress() const
{
    return localAddr_;
}

bool RoutingEndpoint::isSendBlocked() const
{
    std::lock_guard<std::mutex> lock(flowMutex_);
    return !flowControl_.canSend(nowMs());
}

uint32_t RoutingEndpoint::millisecondsUntilSendable() const
{
    std::lock_guard<std::mutex> lock(flowMutex_);
    return flowControl_.millisecondsUntilSendable(nowMs());
}

util::Result<void> RoutingEndpoint::sendToGroup(std::span<const uint8_t> datagram, bool allowSecure)
{
    if (!sock_ || !sock_->isOpen()) return util::ErrorCode::NotInitialized;

    const uint32_t now = nowMs();
    bool sendable = false;
    {
        std::lock_guard<std::mutex> lock(flowMutex_);
        sendable = flowControl_.canSend(now);
    }
    if (!sendable) {
        txDeferred_.fetch_add(1);
        return util::ErrorCode::Busy;
    }

    std::lock_guard<std::mutex> lock(securityMutex_);
    RoutingSecurity* const security = security_;

    util::Result<void> result = util::Result<void>::ok();
    if (allowSecure && security) {
        SecureUdpDatagramChannel secureChannel(*sock_,
                                               *security,
                                               secureWrapBuffer_.span(),
                                               securePlainBuffer_.span());
        result = secureChannel.send(UdpDatagramEndpoint{group(), options_.port}, datagram);
    } else {
        const int sent = sock_->send(group(), options_.port.value(), datagram);
        if (sent != static_cast<int>(datagram.size())) {
            result = util::Result<void>::err(util::ErrorCode::TransmissionFailed);
        }
    }

    if (result.isOk()) {
        std::lock_guard<std::mutex> flowLock(flowMutex_);
        flowControl_.noteSent(now);
    }
    return result;
}

util::Result<void> RoutingEndpoint::sendCemiCarrier(NetIpServiceType serviceType,
                                                    std::span<const uint8_t> cemi,
                                                    bool allowSecure)
{
    if (!sock_ || !sock_->isOpen()) return util::ErrorCode::NotInitialized;

    auto pktResult = (serviceType == RoutingCodec::ST_ROUTING_SYSTEM_BROADCAST)
        ? RoutingCodec::encodeRoutingSystemBroadcast(cemi, txBuffer_.span())
        : RoutingCodec::encodeRoutingIndication(cemi, txBuffer_.span());
    if (pktResult.isError()) {
        return pktResult.error();
    }

    return sendToGroup(txBuffer_.span().first(pktResult.value()), allowSecure);
}

util::Result<void> RoutingEndpoint::sendRoutingIndication(std::span<const uint8_t> cemi)
{
    return sendCemiCarrier(RoutingCodec::ST_ROUTING_INDICATION, cemi, /*allowSecure=*/true);
}

util::Result<void> RoutingEndpoint::sendRoutingSystemBroadcast(std::span<const uint8_t> cemi)
{
    // "Even if secure routing is enabled, a ROUTING_SYSTEM_BROADCAST shall not
    // be wrapped in a SECURE_WRAPPER" (03/02/06 §4.1.3). The payload carries
    // its own protection through the Security Control Field instead.
    return sendCemiCarrier(RoutingCodec::ST_ROUTING_SYSTEM_BROADCAST, cemi, /*allowSecure=*/false);
}

util::Result<void> RoutingEndpoint::sendRoutingLostMessage(const RoutingLostMessageInfo& info)
{
    if (!sock_ || !sock_->isOpen()) return util::ErrorCode::NotInitialized;

    std::array<uint8_t, RoutingCodec::ROUTING_LOST_MESSAGE_FRAME_LEN> pkt{};
    auto pktResult = RoutingCodec::encodeRoutingLostMessage(info, pkt);
    if (pktResult.isError()) {
        return pktResult.error();
    }

    return sendToGroup(pkt, /*allowSecure=*/true);
}

util::Result<void> RoutingEndpoint::sendDatagram(IpAddress address,
                                                 NetIpPort port,
                                                 std::span<const uint8_t> datagram)
{
    if (!sock_ || !sock_->isOpen()) return util::ErrorCode::NotInitialized;
    if (address.isZero() || !port.isValid()) return util::ErrorCode::InvalidAddress;

    // Deliberately outside the routing budget: that budget exists to protect
    // media couplers on the multicast group, and a unicast search response
    // reaches none of them.
    const int sent = sock_->send(address, port.value(), datagram);
    if (sent != static_cast<int>(datagram.size())) return util::ErrorCode::TransmissionFailed;
    return util::Result<void>::ok();
}

util::Result<RoutingEndpoint::Inbound> RoutingEndpoint::receive(std::span<uint8_t> cemiOut, uint32_t timeoutMs)
{
    if (!sock_ || !sock_->isOpen()) {
        return util::ErrorCode::NotInitialized;
    }

    // A TIMER_NOTIFY that falls due while this task sleeps in the socket would
    // go out late by up to the caller's whole timeout, so the wait is cut to
    // the notify deadline and a due notify is sent on either side of it.
    {
        std::lock_guard<std::mutex> lock(securityMutex_);
        if (security_ != nullptr) {
            sendDueTimerNotify(*security_);
            timeoutMs = std::min(timeoutMs, security_->millisecondsUntilTimerNotify());
        }
    }

    auto waitResult = detail::waitUntilReadable(timingPlatform_, static_cast<int>(timeoutMs), *sock_);
    if (waitResult.isError()) {
        return waitResult.error();
    }
    if (!waitResult.value()) {
        std::lock_guard<std::mutex> lock(securityMutex_);
        if (security_ != nullptr) {
            sendDueTimerNotify(*security_);
        }
        return util::ErrorCode::Timeout;
    }

    IpAddress srcAddr(0);
    uint16_t srcPort = 0;
    std::span<uint8_t> inData = rxBuffer_.span();
    const int received = sock_->receive(inData, srcAddr, srcPort);
    if (received <= 0) {
        return util::ErrorCode::ResourceUnavailable;
    }
    size_t inLen = static_cast<size_t>(received);

    KnxNetIpHeader hdr;
    if (RoutingCodec::decodeHeader(inData.first(inLen), hdr).isError()) {
        return util::ErrorCode::DecodeFailed;
    }

    // Decrypt only what was actually encrypted. Classifying first is what lets
    // discovery and the system-broadcast domain keep working on a secured
    // group: both are specified to travel in the clear there.
    // Held until the datagram is plaintext, so a rekey cannot destroy the
    // context in the middle of an unwrap.
    std::unique_lock<std::mutex> securityLock(securityMutex_);
    RoutingSecurity* const security = security_;

    if (hdr.serviceType == ip_secure::SecureWrapper::kServiceTypeTimerNotify) {
        // "If the KNXnet/IP Routing Service Family is set to not require
        // secure communication ... no TimerNotify frames may be sent or
        // received" (03_08_09 §2.2.1.4.5).
        if (security == nullptr) {
            return Inbound{};
        }
        auto handled = security->handleTimerNotify(inData.first(inLen));
        if (handled.isError()) {
            return handled.error();
        }
        timerNotifiesAccepted_.fetch_add(1);
        // E04 schedules an answer at least 100 ms out, so nothing is due yet;
        // asking costs nothing and keeps the send path in one place.
        sendDueTimerNotify(*security);
        return Inbound{};
    }

    if (hdr.serviceType == ip_secure::SecureWrapper::kServiceTypeSecureWrapper) {
        if (!security) {
            // Worth a warning rather than a debug line, and worth it in a
            // release image. This is what a device looks like when the
            // installation secured its backbone and this one was never given
            // the key: discovery still answers, because it travels in the
            // clear, so the device is visible in every scanner and deaf to
            // everything else. Nothing else in the log says so.
            const uint64_t dropped = secureWrappersUnreadable_.fetch_add(1) + 1;
            const uint32_t now = nowMs();
            if (!secureDropEverLogged_ || (now - secureDropLoggedMs_) >= kSecureDropLogIntervalMs) {
                secureDropEverLogged_ = true;
                secureDropLoggedMs_ = now;
                KNX_LOGW(TAG,
                         "SECURE_WRAPPER on the routing group but no backbone key is loaded "
                         "-- dropped %llu so far. The group is running KNX/IP Secure Routing "
                         "and this device cannot read it.",
                         static_cast<unsigned long long>(dropped));
            }
            return util::ErrorCode::OperationNotSupported;
        }
        SecurePacketCodec codec(*security, secureWrapBuffer_.span(), securePlainBuffer_.span());
        auto unwrapped = codec.unwrapInPlace(inData.first(inLen), inData);
        if (unwrapped.isError()) {
            return unwrapped.error();
        }
        inLen = unwrapped.value();
        if (RoutingCodec::decodeHeader(inData.first(inLen), hdr).isError()) {
            return util::ErrorCode::DecodeFailed;
        }
    } else if (security && (hdr.serviceType == RoutingCodec::ST_ROUTING_INDICATION ||
                            hdr.serviceType == RoutingCodec::ST_ROUTING_BUSY ||
                            hdr.serviceType == RoutingCodec::ST_ROUTING_LOST_MESSAGE)) {
        // A secured installation does not accept plain process data; taking it
        // would make the encryption advisory (03_08_09 §2.2.1.4.5). The same
        // goes for the flow-control messages: an unauthenticated ROUTING_BUSY
        // silences every sender on the group for as long as anyone keeps
        // sending it. Only the system-broadcast domain and discovery travel in
        // the clear on a secured group.
        plainOnSecuredDropped_.fetch_add(1);
        KNX_LOGD(TAG, "Dropping unsecured routing service 0x%04X on a secured group",
                 static_cast<unsigned>(hdr.serviceType.value()));
        return util::ErrorCode::AccessDenied;
    }
    securityLock.unlock();

    const auto frame = inData.first(inLen);

    if (hdr.serviceType == RoutingCodec::ST_ROUTING_INDICATION ||
        hdr.serviceType == RoutingCodec::ST_ROUTING_SYSTEM_BROADCAST) {
        const bool systemBroadcast = (hdr.serviceType == RoutingCodec::ST_ROUTING_SYSTEM_BROADCAST);
        auto cemiResult = systemBroadcast ? RoutingCodec::decodeRoutingSystemBroadcast(frame)
                                          : RoutingCodec::decodeRoutingIndication(frame);
        if (cemiResult.isError()) {
            return util::ErrorCode::DecodeFailed;
        }
        const auto cemi = cemiResult.value();
        if (cemi.size() > cemiOut.size()) {
            return util::ErrorCode::BufferTooSmall;
        }
        std::copy(cemi.begin(), cemi.end(), cemiOut.begin());
        return Inbound{
            .kind = systemBroadcast ? InboundKind::SystemBroadcast : InboundKind::RoutingIndication,
            .cemiLength = cemi.size(),
        };
    }

    if (hdr.serviceType == RoutingCodec::ST_ROUTING_LOST_MESSAGE) {
        RoutingLostMessageInfo info{};
        if (RoutingCodec::decodeRoutingLostMessage(frame, info).isOk()) {
            lostMessagesSeen_.fetch_add(1);
            lostCountTotal_.fetch_add(info.lostMessages);
            KNX_LOGW(TAG, "ROUTING_LOST_MESSAGE: lost=%u state=0x%02X",
                     static_cast<unsigned>(info.lostMessages),
                     static_cast<unsigned>(info.deviceState));
        }
        return Inbound{};
    }

    if (hdr.serviceType == RoutingCodec::ST_ROUTING_BUSY) {
        RoutingBusyInfo info{};
        if (RoutingCodec::decodeRoutingBusy(frame, info).isOk()) {
            busySeen_.fetch_add(1);
            // trandom draws from the injected source, or the fallback: a fixed
            // draw would resume every device on the group in the same
            // millisecond, which is the re-congestion trandom exists to avoid.
            const float draw = randomUnit(random_);
            {
                std::lock_guard<std::mutex> lock(flowMutex_);
                flowControl_.noteBusyReceived(info, nowMs(), draw);
            }
            KNX_LOGD(TAG, "ROUTING_BUSY: wait=%u ms control=0x%04X",
                     static_cast<unsigned>(info.waitTimeMs),
                     static_cast<unsigned>(info.controlField));
        }
        return Inbound{};
    }

    // Discovery, and the connection services a KNXnet/IP device answers on
    // its control endpoint (Device Management, 03/08/03): neither is routing.
    if (controlHandler_ && (CoreServerResponder::handlesServiceType(hdr.serviceType)
                            || isControlEndpointService(hdr.serviceType))) {
        controlHandler_(frame, srcAddr, srcPort);
        return Inbound{};
    }

    return Inbound{};
}

} // namespace netip
} // namespace knx
