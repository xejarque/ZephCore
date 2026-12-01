# ADR 0029 — Drop received LoRa frames whose header has the CRC flag off

Status: accepted (2026-11-22). The code has been on `dev` since 62d506f7.

## Context

In explicit-header mode the LoRa header carries a flag that says whether the payload has a CRC. The radio checks
the payload CRC only when the received header says it is there. A bit error in that flag switches the check off, and
the payload then reaches the mesh unchecked.

MeshCore always transmits with the CRC on, so a received header with the flag off cannot come from a correct MeshCore
frame. Upstream MeshCore `main` (75b04ef0) drops a frame in `recvRaw` (`src/helpers/radiolib/RadioLibWrappers.cpp`) only
when `readData` returns an error, so it delivers such frames. Upstream `dev` (c79500e6, 2026-10-30, "radiolib: drop
received packets whose LoRa header says no CRC") drops them in its RadioLib wrappers.

Frequency: not measured. This ADR states no rate because no measurement is attached.

[ADR 0018](0018-lora-headers-without-a-valid-crc.md) covers a header whose own CRC fails. This ADR covers a header that passes its check but says the payload has no CRC. On SX127x the check here is the payload-CRC flag in the loramac-node patch; ADR 0018 does not cover SX127x.

## Decision

- With `packet_crc_disable` false, a received frame whose header has the CRC flag off is a receive error. It is not
  delivered, it is counted in `_packets_recv_errors`, and RX restarts, as for a CRC error. This applies to:
  - SX126x: register 0x076B bit 4, `patches/zephyr/0003-lora-sx126x-native.patch`;
  - LR11xx: `lr11xx_radio_get_lora_rx_info()`;
  - LR20xx: `crc` of `lr20xx_radio_lora_get_packet_status()`;
  - SX127x: `CrcOnPayload` in loramac-node `SX1276OnDio0Irq` (module patch 0001). Not yet verified on hardware.
- GFSK and CRC-off configurations are unchanged.
- Transmit is unchanged: every frame goes out with CRC, as upstream does.
- The behaviour matches upstream `dev` (c79500e6). Upstream `main` (75b04ef0) did not have it when checked on 2026-11-22; if it gets it, nothing here changes.

## Consequences

- A ZephCore node drops frames that upstream `main` would deliver. For frames sent by MeshCore nodes, this happens
  only when the header flag was damaged, and such a payload would have gone up the stack unchecked.
- Cost per received frame: SX126x, one register read in the RX-done path, without the lock that the neighbouring
  `get_rx_buffer_status` read also lacks; LR11xx and LR20xx, one extra driver command.
- SX127x and STM32WL: the loramac-node patch depends on the Zephyr sx12xx driver surfacing the CRC flag as an error.
  The Zephyr tree was not checked against that.
- No hardware run yet covers this change.
