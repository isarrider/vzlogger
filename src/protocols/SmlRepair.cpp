/**
 * Repair of SML frames with a corrupted transaction ID, see SmlRepair.hpp
 *
 * Frame layout (SML transport version 1, as delivered by sml_transport_read()):
 *
 *   1b 1b 1b 1b 01 01 01 01      escape sequence + version 1 start
 *   <message> <message> ...      SML messages, each a list of 6 elements:
 *                                transactionId, groupNo, abortOnError,
 *                                messageBody, crc16, endOfSmlMsg (00)
 *   00 ...                       0-3 padding bytes
 *   1b 1b 1b 1b 1a NN CC CC      escape sequence, end, NN padding bytes,
 *                                transport CRC over everything before CC CC
 *
 * Every SML element starts with a type/length (TL) byte: high nibble = type,
 * low nibble = length including the TL byte (for lists: number of elements).
 * Bit 0x80 means the length continues in the low nibble of the next byte.
 */

#include "protocols/SmlRepair.hpp"

#include <sml/sml_crc16.h>

namespace {

const size_t kStartLen = 8; // 1b 1b 1b 1b 01 01 01 01
const size_t kEndLen = 8;   // 1b 1b 1b 1b 1a NN CC CC

// SML types (high nibble of the TL byte, without the 0x80 continuation bit)
const unsigned char kTypeOctetString = 0x0;
const unsigned char kTypeList = 0x7;

// position of one SML message in the frame
struct Message {
	size_t start;    // offset of the message's list TL byte
	size_t tid_data; // offset of the first byte of the transaction ID value
	size_t tid_len;  // number of bytes of the transaction ID value
	size_t crc_tl;   // offset of the crc16 element (TL byte 0x63)
	unsigned stored; // CRC stored in the message
};

// both CRC variants libsml accepts: X.25, and Kermit for the Holley DTZ541
bool crc_matches(unsigned char *data, size_t len, unsigned stored) {
	return stored == sml_crc16_calculate(data, len) ||
		   stored == sml_crc16kermit_calculate(data, len);
}

bool message_crc_ok(unsigned char *frame, const Message &m) {
	return crc_matches(frame + m.start, m.crc_tl - m.start, m.stored);
}

bool transport_crc_ok(unsigned char *frame, size_t len) {
	unsigned stored = (frame[len - 2] << 8) | frame[len - 1];
	return crc_matches(frame, len - 2, stored);
}

// Read the TL field at pos. Returns false if it runs past end.
bool read_tl(const unsigned char *frame, size_t end, size_t pos, unsigned char *type,
			 size_t *length, size_t *tl_len) {
	if (pos >= end)
		return false;
	*type = (frame[pos] >> 4) & 0x7;
	*length = frame[pos] & 0x0f;
	*tl_len = 1;
	while (frame[pos] & 0x80) {
		pos++;
		if (pos >= end || *tl_len > 4)
			return false;
		*length = (*length << 4) | (frame[pos] & 0x0f);
		(*tl_len)++;
	}
	return true;
}

// Skip one complete element (including nested lists) starting at *pos.
bool skip_element(const unsigned char *frame, size_t end, size_t *pos, int depth = 0) {
	if (depth > 16 || *pos >= end)
		return false;
	if (frame[*pos] == 0x00) { // end of message marker, used as an element
		(*pos)++;
		return true;
	}
	unsigned char type;
	size_t length, tl_len;
	if (!read_tl(frame, end, *pos, &type, &length, &tl_len))
		return false;
	if (type == kTypeList) {
		*pos += tl_len;
		for (size_t i = 0; i < length; i++)
			if (!skip_element(frame, end, pos, depth + 1))
				return false;
		return true;
	}
	// primitive: length includes the TL bytes
	if (length < tl_len || *pos + length > end)
		return false;
	*pos += length;
	return true;
}

// Parse one message starting at pos. On success *next is the offset after it.
bool parse_message(const unsigned char *frame, size_t end, size_t pos, Message *m, size_t *next) {
	unsigned char type;
	size_t length, tl_len;
	if (!read_tl(frame, end, pos, &type, &length, &tl_len) || type != kTypeList || length != 6)
		return false;
	m->start = pos;
	pos += tl_len;

	// element 1: transactionId, an octet string
	if (!read_tl(frame, end, pos, &type, &length, &tl_len) || type != kTypeOctetString ||
		length <= tl_len || pos + length > end)
		return false;
	m->tid_data = pos + tl_len;
	m->tid_len = length - tl_len;
	pos += length;

	// elements 2-4: groupNo, abortOnError, messageBody
	for (int i = 0; i < 3; i++)
		if (!skip_element(frame, end, &pos))
			return false;

	// element 5: crc16, encoded as unsigned16 (63 hi lo)
	if (pos + 3 > end || frame[pos] != 0x63)
		return false;
	m->crc_tl = pos;
	m->stored = (frame[pos + 1] << 8) | frame[pos + 2];
	pos += 3;

	// element 6: endOfSmlMsg
	if (pos >= end || frame[pos] != 0x00)
		return false;
	*next = pos + 1;
	return true;
}

} // namespace

SmlRepairResult sml_repair_transaction_id(unsigned char *frame, size_t len, size_t *offset) {
	if (len < kStartLen + kEndLen)
		return SmlRepairResult::NotRepairable;
	if (transport_crc_ok(frame, len))
		return SmlRepairResult::NotNeeded;

	// find the one message with a bad CRC; give up on anything unexpected
	const size_t end = len - kEndLen;
	size_t pos = kStartLen;
	Message bad{};
	int bad_count = 0;
	while (pos < end) {
		if (frame[pos] == 0x00) { // padding before the end sequence
			pos++;
			continue;
		}
		Message m;
		size_t next;
		if (!parse_message(frame, end, pos, &m, &next))
			return SmlRepairResult::NotRepairable;
		if (!message_crc_ok(frame, m)) {
			bad = m;
			bad_count++;
		}
		pos = next;
	}
	// exactly one corrupted message, otherwise the error is somewhere else
	// (e.g. in the end sequence or the transport CRC itself)
	if (bad_count != 1)
		return SmlRepairResult::NotRepairable;

	// Try every value for every byte of the transaction ID. A candidate must
	// make the message CRC AND the transport CRC valid. Accept only if exactly
	// one such candidate exists.
	size_t found_pos = 0;
	unsigned char found_value = 0;
	int candidates = 0;
	for (size_t i = bad.tid_data; i < bad.tid_data + bad.tid_len; i++) {
		const unsigned char original = frame[i];
		for (unsigned v = 0; v < 256; v++) {
			if (v == original)
				continue;
			frame[i] = (unsigned char)v;
			if (message_crc_ok(frame, bad) && transport_crc_ok(frame, len)) {
				found_pos = i;
				found_value = (unsigned char)v;
				candidates++;
			}
		}
		frame[i] = original;
	}
	if (candidates != 1)
		return SmlRepairResult::NotRepairable;

	frame[found_pos] = found_value;
	if (offset)
		*offset = found_pos;
	return SmlRepairResult::Repaired;
}
