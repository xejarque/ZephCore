/*
 * SPDX-License-Identifier: MIT
 * Zephtacore: the companion's BBS modem, a second BLE GATT service that carries
 * @B1: direct messages for a BBS client (helpers/bbs/BbsModemFraming.h).
 */

#include "CompanionMesh.h"

#if IS_ENABLED(CONFIG_ZEPHCORE_COMPANION_BBS_BLE)

#include <adapters/ble/ZephyrBLE.h>
#include <helpers/bbs/BbsModemFraming.h>

#include <zephyr/logging/log.h>
LOG_MODULE_DECLARE(zephcore_companion, CONFIG_ZEPHCORE_MAIN_LOG_LEVEL);

bool CompanionMesh::bbsModemTakeMessage(const ContactInfo &contact, mesh::Packet *pkt,
					uint32_t sender_timestamp, const char *text)
{
	if (!bbs::isBbsClientFrame(text) || !zephcore_ble_bbs_is_active()) {
		return false;
	}
	uint8_t frame[MAX_FRAME_SIZE];
	int8_t snr_q4 = pkt ? (int8_t)(pkt->getSNR() * 4.0f) : 0;
	size_t n = bbs::encodeRxDm(frame, sizeof(frame), contact.id.pub_key,
				   sender_timestamp, snr_q4, text);
	return n > 0 && zephcore_ble_bbs_send(frame, n);
}

void CompanionMesh::handleBbsModemFrame(const uint8_t *data, size_t len)
{
	if (!data || len == 0) {
		return;
	}

	uint8_t op = data[0];
	if (op == bbs::MODEM_CMD_SELF_INFO) {
		uint8_t rsp[48];
		size_t n = bbs::encodeSelfInfo(rsp, sizeof(rsp), self_id.pub_key, prefs.node_name);
		if (n > 0) {
			zephcore_ble_bbs_send(rsp, n);
		}
		return;
	}

	if (op == bbs::MODEM_CMD_LIST_CONTACTS) {
		uint8_t chunk[200];
		size_t used = bbs::encodeContactsChunkHeader(chunk, sizeof(chunk), false);
		int total = getNumContacts();
		ContactInfo ci;
		for (int i = 0; i < total; i++) {
			if (!getContactByIdx(i, ci)) {
				continue;
			}
			if (chunk[2] >= 4 ||
			    !bbs::appendContactEntry(chunk, sizeof(chunk), used,
						     ci.id.pub_key, ci.type, ci.name)) {
				zephcore_ble_bbs_send(chunk, used);
				used = bbs::encodeContactsChunkHeader(chunk, sizeof(chunk), false);
				bbs::appendContactEntry(chunk, sizeof(chunk), used,
							ci.id.pub_key, ci.type, ci.name);
			}
		}
		chunk[1] = 1; /* done */
		zephcore_ble_bbs_send(chunk, used);
		return;
	}

	if (op == bbs::MODEM_CMD_SEND_DM) {
		uint8_t pk6[6];
		char text[MAX_FRAME_SIZE];
		uint8_t ack_rsp[16];

		if (!bbs::decodeSendDm(data, len, pk6, text, sizeof(text))) {
			size_t n = bbs::encodeSendAck(ack_rsp, sizeof(ack_rsp), 3, 0, 0);
			zephcore_ble_bbs_send(ack_rsp, n);
			return;
		}
		ContactInfo *contact = lookupContactByPubKey(pk6, 6);
		if (!contact) {
			size_t n = bbs::encodeSendAck(ack_rsp, sizeof(ack_rsp), 1, 0, 0);
			zephcore_ble_bbs_send(ack_rsp, n);
			return;
		}

		uint32_t ts = getRTCClock()->getCurrentTimeUnique();
		uint32_t expected_ack = 0, est_timeout = 0;
		int result = sendMessage(*contact, ts, 0, text, expected_ack, est_timeout);
		uint8_t st = (result != MSG_SEND_FAILED) ? 0 : 2;
		size_t n = bbs::encodeSendAck(ack_rsp, sizeof(ack_rsp), st, expected_ack, est_timeout);
		zephcore_ble_bbs_send(ack_rsp, n);
		return;
	}

	LOG_DBG("bbs_modem: unknown op 0x%02x len=%u", op, (unsigned)len);
}

#endif /* CONFIG_ZEPHCORE_COMPANION_BBS_BLE */
