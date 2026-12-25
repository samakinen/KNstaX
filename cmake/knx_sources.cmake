# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Sami Mäkinen

# Single source of truth for the KNstaX translation units.
#
# Both build modes (ESP-IDF component and standalone CMake) consume these lists.
# Keeping one list is what makes media gating meaningful: if a group is not in
# the build, its objects never reach the linker in the first place.
#
# Paths are relative to the repository root.

# --- Always built --------------------------------------------------------
set(KNX_SOURCES_CORE
    # Data Link Layer
    "src/datalink/frame_codec.cpp"
    "src/datalink/tp1_data_link_layer.cpp"

    # Network Layer
    "src/network/network_layer.cpp"

    # Transport Layer
    "src/transport/transport_layer.cpp"
    "src/transport/transport_layer_send.cpp"
    "src/transport/transport_layer_receive.cpp"
    "src/transport/connection_state.cpp"
    "src/transport/connection_table.cpp"

    # Application Layer
    "src/application/dpt.cpp"
    "src/application/group_object.cpp"
    "src/application/device_descriptor_service.cpp"
    "src/application/property_gateway.cpp"
    "src/application/property_services.cpp"
    "src/application/address_space.cpp"
    "src/application/memory_service.cpp"
    "src/application/authorization_service.cpp"
    "src/application/restart_service.cpp"
    "src/application/network_parameter_service.cpp"
    "src/application/security_access_policy.cpp"
    "src/application/a_send_pipeline.cpp"
    "src/application/management_server.cpp"
    "src/application/application_layer.cpp"

    # Objects
    "src/objects/device_object.cpp"
    "src/objects/address_table_object.cpp"
    "src/objects/group_object_table_object.cpp"
    "src/objects/application_program_object.cpp"
    "src/objects/association_table_object.cpp"
    "src/objects/object_persistence.cpp"
    "src/objects/interface_object_manager.cpp"

    # BAU
    "src/bau/bau.cpp"
    "src/bau/bau_stack_port.cpp"
    "src/bau/device_model.cpp"
    "src/bau/group_runtime.cpp"
    "src/bau/device_management.cpp"

    # Product runtime (the non-template half of EndpointRuntime)
    "src/product/product_port_core.cpp"
    "src/product/programming_controls.cpp"

    # Utilities
    "src/util/log.cpp"
    "src/util/heap.cpp"
)

# --- TP1 medium ----------------------------------------------------------
# The MAC-side physical layer every TP1 backend sits behind.
set(KNX_SOURCES_TP1_COMMON
    "src/physical/tp1_mac_physical.cpp"
)

# The ESP-IDF bit-bang backend and the factory that creates it. A backend is
# selected at build time; a build that uses another one does not compile these.
set(KNX_SOURCES_TP1_BITBANG_ESPIDF
    "src/physical/bitbang_driver_timer_isr.cpp"
    "src/physical/bitbang_driver_timer_isr_espidf.cpp"
    "src/physical/bitbang_medium_backend_adapter.cpp"
    "src/physical/timer_gpio_hal_espidf.cpp"
    "src/physical/physical_factory.cpp"
)

# The TP-UART backend: portable, over a board's knx_uart_hal_t. Built for
# bare-metal and host builds; the ESP-IDF component does not offer it until
# there is an ESP-IDF UART HAL implementation.
set(KNX_SOURCES_TP1_TPUART
    "src/physical/tpuart_medium_backend.cpp"
)

# Persistence for MCUs without NVS: a log over a board's knx_flash_hal_t.
# Portable; built for bare-metal and host builds. ESP-IDF has NVS.
set(KNX_SOURCES_PERSISTENCE_FLASH_LOG
    "src/objects/flash_log.cpp"
    "src/objects/flash_log_persistence.cpp"
)

# Everything the ESP-IDF and host builds have always built for TP1.
set(KNX_SOURCES_TP1
    ${KNX_SOURCES_TP1_COMMON}
    ${KNX_SOURCES_TP1_BITBANG_ESPIDF}
)

# --- KNXnet/IP medium ----------------------------------------------------
# Gated by KNX_FEATURE_NETIP.  A TP1-only device links none of this.
set(KNX_SOURCES_NETIP
    "src/physical/ip_physical_layer.cpp"
    "src/physical/ip_routing_physical.cpp"
    "src/netip/cemi.cpp"
    "src/netip/header_codec.cpp"
    "src/netip/tunneling_server_endpoint.cpp"
    "src/netip/udp_datagram_channel.cpp"
    "src/netip/routing.cpp"
    "src/netip/routing_endpoint.cpp"
    "src/netip/routing_flow_control.cpp"
    "src/netip/system_broadcast.cpp"
    "src/netip/core_discovery_codec.cpp"
    "src/netip/core_server_responder.cpp"
    "src/netip/device_management_server.cpp"
    "src/netip/tcp_server_endpoint.cpp"
    "src/bau/cemi_local_management.cpp"
)

# The KNXnet/IP client role: discovering a gateway and opening a tunnelling or
# device-management connection to it. A KNX IP device (03/02/06) is never a
# client, so this is built only with tunnelling enabled
# (CONFIG_KNX_ENABLE_TUNNELING / KNX_FEATURE_TUNNELING), and the headers hide
# its entry points behind KNX_IP_TUNNELING.
set(KNX_SOURCES_NETIP_CLIENT
    "src/physical/ip_tunneling_physical.cpp"
    "src/netip/tunneling_session_client.cpp"
    "src/netip/gateway_discovery_client.cpp"
    "src/netip/tcp_frame_channel.cpp"
    "src/netip/device_management.cpp"
    "src/netip/device_management_codec.cpp"
)

# Coupler/bridge code needs both media present.
set(KNX_SOURCES_TP1_NETIP_BRIDGE
    "src/network/tp1_ip_interface_bridge.cpp"
)

# --- KNX Secure ----------------------------------------------------------
# Data Secure (the on-bus S-AL security) needs only AES: CBC-MAC for
# authentication and CTR for confidentiality. With the software AES backend
# (KNX_AES_BACKEND_SOFTWARE) it needs no library at all. aes128_soft.cpp is
# compiled whatever the backend, so the host tests can check it; a link that
# does not use it drops it.
set(KNX_SOURCES_SECURE_DATA
    "src/security/data_secure.cpp"
    "src/security/secure_application_layer.cpp"
    "src/security/aes128_soft.cpp"
    "src/security/aes128_cbc_mac.cpp"
    "src/security/aes128_ctr.cpp"
)

# SHA-256, X25519 and PBKDF2 exist for IP Secure session establishment and
# .knxkeys import, not for Data Secure. They are kept separate so a TP1-only
# build does not pull in crypto it never calls.
set(KNX_SOURCES_SECURE_IP_CRYPTO
    "src/security/sha256.cpp"
    "src/security/x25519.cpp"
    "src/security/key_derivation.cpp"
)

set(KNX_SOURCES_SECURE
    ${KNX_SOURCES_SECURE_DATA}
    ${KNX_SOURCES_SECURE_IP_CRYPTO}
)

# Secure Routing: AES-CCM under a group key ETS downloads. Needs nothing the
# Data Secure set has not already brought in.
set(KNX_SOURCES_SECURE_ROUTING
    "src/netip/secure_wrapper.cpp"
    "src/netip/secure_routing_security.cpp"
    "src/netip/mc_timer_sync.cpp"
)

# Secure Tunnelling: the session half of IP Secure — ECDH key agreement, the
# SESSION_REQUEST handshake, the client that opens one. Split from routing
# because it is what pulls in KNX_SOURCES_SECURE_IP_CRYPTO, and a KNX IP device
# is not a tunnelling client and never opens a session.
set(KNX_SOURCES_SECURE_TUNNELING
    "src/physical/ip_secure_tunneling_physical.cpp"
    "src/netip/secure_session_bootstrap.cpp"
    "src/netip/secure_tunneling_client.cpp"
)

# The session codec both sides share, and the server's session state machine
# (03/08/09 §2.2.3): what secured KNXnet/IP Device Management runs in.
set(KNX_SOURCES_SECURE_SESSION
    "src/netip/secure_session.cpp"
    "src/netip/secure_session_server.cpp"
)

set(KNX_SOURCES_SECURE_NETIP
    ${KNX_SOURCES_SECURE_ROUTING}
    ${KNX_SOURCES_SECURE_SESSION}
    ${KNX_SOURCES_SECURE_TUNNELING}
)

# --- ETS import/migration tooling (host builds only) ---------------------
set(KNX_SOURCES_ETS
    "src/ets/ets_config_loader.cpp"
    "src/ets/ets_format_validator.cpp"
    "src/ets/ets_migration_tool.cpp"
    "src/ets/knxprog_importer.cpp"
)

# --- Virtual TP1 bus simulator (host builds only) ------------------------
set(KNX_SOURCES_VIRTUAL
    "src/physical/timer_gpio_hal_virtual.cpp"
    "src/physical/uart_hal_virtual.cpp"
    "src/physical/virtual_tpuart_chip.cpp"
    "src/objects/flash_hal_virtual.cpp"
    "src/physical/virtual_time_engine.cpp"
    "src/physical/virtual_tp1_bus_peer.cpp"
    "src/physical/virtual_tp1_trace.cpp"
    "src/physical/virtual_tp1_test_runtime.cpp"
    "src/platform/virtual_test_clock.cpp"
    "src/platform/virtual_platform.cpp"
)

# --- Platform backends ---------------------------------------------------
set(KNX_SOURCES_PLATFORM_ESPIDF
    "src/platform/esp32_platform.cpp"
    "src/platform/esp32_network.cpp"
)

set(KNX_SOURCES_PLATFORM_LINUX
    "src/platform/linux_platform.cpp"
)

# Single-threaded targets without an RTOS (KNX_PLATFORM=baremetal). Portable;
# a host build may compile it too, to run the platform's unit tests.
set(KNX_SOURCES_PLATFORM_COOPERATIVE
    "src/platform/cooperative_platform.cpp"
)


# --- Optional features (Kconfig menu "Optional Features" and friends) ----
# A feature that is off is absent: its sources are not in the build, which the
# size gate checks with its forbid list (docs/design/small-target-profile.md
# 3.3, rule 4). knx_optional_sources() adds the groups for the features the
# configuration enables; both build modes call it, so they cannot disagree.

# The router role of a line or backbone coupler (CONFIG_KNX_ENABLE_COUPLER).
set(KNX_SOURCES_COUPLER
    "src/network/filter_table.cpp"
    "src/network/filter_table_load_control.cpp"
    "src/network/routing_table_control.cpp"
    "src/network/coupler_routing.cpp"
    "src/network/two_port_coupler.cpp"
)

# The Security Interface Object (CONFIG_KNX_ENABLE_SECURITY).
set(KNX_SOURCES_SECURITY_OBJECT
    "src/objects/security_failure_log.cpp"
    "src/objects/security_interface_object.cpp"
)

# Extended property services (CONFIG_KNX_ENABLE_PROPERTY_EXT) and the function
# property services (CONFIG_KNX_ENABLE_FUNCTION_PROPERTIES). The memory and
# network parameter services live in files that also hold the basic services,
# so those two switches gate the dispatch and the handlers, not a file.
set(KNX_SOURCES_PROPERTY_EXT
    "src/application/property_ext_services.cpp"
)
set(KNX_SOURCES_FUNCTION_PROPERTIES
    "src/application/function_property_services.cpp"
)

# The optional interface objects and the table of their standard properties
# (CONFIG_KNX_ENABLE_REFERENCE_OBJECTS).
set(KNX_SOURCES_REFERENCE_OBJECTS
    "src/objects/generic_interface_object.cpp"
    "src/objects/reference_object_registry.cpp"
)

# Group object diagnostics (CONFIG_KNX_ENABLE_GO_DIAGNOSTICS).
set(KNX_SOURCES_GO_DIAGNOSTICS
    "src/bau/go_diagnostics.cpp"
)

# Appends to the variable named by `out` the sources of every optional feature
# the CONFIG_KNX_* variables enable.
function(knx_optional_sources out)
    set(_list ${${out}})
    if(CONFIG_KNX_ENABLE_COUPLER)
        list(APPEND _list ${KNX_SOURCES_COUPLER})
    endif()
    if(CONFIG_KNX_ENABLE_SECURITY)
        list(APPEND _list ${KNX_SOURCES_SECURITY_OBJECT})
    endif()
    if(CONFIG_KNX_ENABLE_PROPERTY_EXT)
        list(APPEND _list ${KNX_SOURCES_PROPERTY_EXT})
    endif()
    if(CONFIG_KNX_ENABLE_FUNCTION_PROPERTIES)
        list(APPEND _list ${KNX_SOURCES_FUNCTION_PROPERTIES})
    endif()
    if(CONFIG_KNX_ENABLE_REFERENCE_OBJECTS)
        list(APPEND _list ${KNX_SOURCES_REFERENCE_OBJECTS})
    endif()
    if(CONFIG_KNX_ENABLE_GO_DIAGNOSTICS)
        list(APPEND _list ${KNX_SOURCES_GO_DIAGNOSTICS})
    endif()
    set(${out} ${_list} PARENT_SCOPE)
endfunction()
