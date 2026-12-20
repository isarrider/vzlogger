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

#include <stdio.h>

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

// Name of an SML message by the tag of its body, e.g. 0x0701 -> "SML_GetList.Res".
// The body is element 4 of the message: a list of 2 (72) starting with the tag (63 hi lo).
std::string message_name(const unsigned char *frame, size_t end, const Message &m) {
	size_t pos = m.tid_data + m.tid_len; // after the transaction ID
	for (int i = 0; i < 2; i++)          // groupNo, abortOnError
		if (!skip_element(frame, end, &pos))
			return "unknown message";
	if (pos + 4 > end || frame[pos] != 0x72 || frame[pos + 1] != 0x63)
		return "unknown message";
	const unsigned tag = (frame[pos + 2] << 8) | frame[pos + 3];
	switch (tag) {
	case 0x0100:
		return "SML_PublicOpen.Req";
	case 0x0101:
		return "SML_PublicOpen.Res";
	case 0x0200:
		return "SML_PublicClose.Req";
	case 0x0201:
		return "SML_PublicClose.Res";
	case 0x0700:
		return "SML_GetList.Req";
	case 0x0701:
		return "SML_GetList.Res";
	default:
		char buf[32];
		snprintf(buf, sizeof(buf), "message with tag 0x%04x", tag);
		return buf;
	}
}

} // namespace

SmlRepairResult sml_repair_transaction_id(unsigned char *frame, size_t len, size_t *offset) {
	if (len < kStartLen + kEndLen)
		return SmlRepairResult::NotRepairable;
	if (transport_crc_ok(frame, len))
		return SmlRepairResult::NotNeeded;

	// collect the messages; give up on anything unexpected
	const size_t end = len - kEndLen;
	const int kMaxMessages = 16;
	Message messages[kMaxMessages];
	int count = 0, bad = -1, bad_count = 0;
	size_t pos = kStartLen;
	while (pos < end) {
		if (frame[pos] == 0x00) { // padding before the end sequence
			pos++;
			continue;
		}
		size_t next;
		if (count == kMaxMessages || !parse_message(frame, end, pos, &messages[count], &next))
			return SmlRepairResult::NotRepairable;
		if (!message_crc_ok(frame, messages[count])) {
			bad = count;
			bad_count++;
		}
		count++;
		pos = next;
	}
	// exactly one corrupted message, otherwise the error is somewhere else
	// (e.g. in the end sequence or the transport CRC itself)
	if (bad_count != 1)
		return SmlRepairResult::NotRepairable;

	// The transaction IDs of the messages in a frame count up by one (seen on
	// EasyMeter and EMH meters), so the correct ID of the bad message can be
	// predicted from its neighbours: previous + 1 and/or next - 1. If both
	// neighbours exist, they must agree.
	//
	// Searching for any byte value that makes the CRC match would NOT be safe:
	// a change that makes the message CRC valid also makes the transport CRC
	// valid (the transport CRC covers the message together with its CRC), so
	// that is effectively one 16-bit check. Among the 2550 possible single-byte
	// changes of a 10-byte ID, one matches by chance in about 4% of all frames
	// with a corrupted reading, which would make libsml accept that reading.
	// With a predicted ID, a frame whose ID was not corrupted is never changed.
	const Message &m = messages[bad];
	unsigned char predicted[32];
	bool have_prediction = false;
	if (m.tid_len > sizeof(predicted))
		return SmlRepairResult::NotRepairable;
	const int neighbours[2] = {bad - 1, bad + 1};
	for (int neighbour : neighbours) {
		if (neighbour < 0 || neighbour >= count)
			continue;
		const Message &n = messages[neighbour];
		if (n.tid_len != m.tid_len)
			return SmlRepairResult::NotRepairable;
		// neighbour's ID +1 (previous message) or -1 (next message), big-endian
		unsigned char id[32];
		for (size_t i = 0; i < n.tid_len; i++)
			id[i] = frame[n.tid_data + i];
		const bool add = neighbour < bad;
		for (size_t i = n.tid_len; i-- > 0;) {
			if (add ? ++id[i] != 0x00 : id[i]-- != 0x00)
				break; // no carry/borrow into the next byte
		}
		if (have_prediction) {
			for (size_t i = 0; i < m.tid_len; i++)
				if (predicted[i] != id[i])
					return SmlRepairResult::NotRepairable; // neighbours disagree
		} else {
			for (size_t i = 0; i < m.tid_len; i++)
				predicted[i] = id[i];
			have_prediction = true;
		}
	}
	if (!have_prediction)
		return SmlRepairResult::NotRepairable; // a single message, nothing to compare

	// apply the prediction; it must change something and make all CRCs valid
	unsigned char received[32];
	size_t first_changed = 0;
	int changed = 0;
	for (size_t i = 0; i < m.tid_len; i++) {
		received[i] = frame[m.tid_data + i];
		if (received[i] != predicted[i]) {
			if (changed++ == 0)
				first_changed = m.tid_data + i;
			frame[m.tid_data + i] = predicted[i];
		}
	}
	if (changed == 0 || !message_crc_ok(frame, m) || !transport_crc_ok(frame, len)) {
		for (size_t i = 0; i < m.tid_len; i++) // undo
			frame[m.tid_data + i] = received[i];
		return SmlRepairResult::NotRepairable;
	}
	if (offset)
		*offset = first_changed;
	return SmlRepairResult::Repaired;
}

std::string sml_describe_transaction_id_repair(const unsigned char *frame, size_t len,
											   size_t offset, unsigned char received) {
	if (len < kStartLen + kEndLen)
		return "transaction ID";
	// find the message whose transaction ID contains the offset
	const size_t end = len - kEndLen;
	size_t pos = kStartLen;
	while (pos < end) {
		if (frame[pos] == 0x00) {
			pos++;
			continue;
		}
		Message m;
		size_t next;
		if (!parse_message(frame, end, pos, &m, &next))
			break;
		if (offset >= m.tid_data && offset < m.tid_data + m.tid_len) {
			// how the received byte was wrong: "3 too low", "1 too high", ...
			const int diff = (signed char)(unsigned char)(frame[offset] - received);
			char how[32];
			if (diff > 0)
				snprintf(how, sizeof(how), "%d too low", diff);
			else
				snprintf(how, sizeof(how), "%d too high", -diff);
			const bool last = offset + 1 == m.tid_data + m.tid_len;
			char which[32];
			if (last)
				snprintf(which, sizeof(which), "last byte");
			else
				snprintf(which, sizeof(which), "byte %zu of %zu", offset - m.tid_data + 1,
						 m.tid_len);
			return "transaction ID of " + message_name(frame, end, m) + ", " + which + " " + how;
		}
		pos = next;
	}
	return "transaction ID";
}

std::string sml_describe_crc_error(const unsigned char *frame, size_t len) {
	if (len < kStartLen + kEndLen)
		return "frame too short";
	unsigned char *f = const_cast<unsigned char *>(frame); // the CRC functions are not const
	if (transport_crc_ok(f, len))
		return "no CRC error";

	const size_t end = len - kEndLen;
	size_t pos = kStartLen;
	int index = 0, bad = 0;
	std::string names;
	while (pos < end) {
		if (frame[pos] == 0x00) {
			pos++;
			continue;
		}
		index++;
		Message m;
		size_t next;
		if (!parse_message(frame, end, pos, &m, &next))
			return "frame structure not parseable (from message " + std::to_string(index) + ")";
		if (!message_crc_ok(f, m)) {
			if (bad++ > 0)
				names += " + ";
			names += message_name(frame, end, m);
		}
		pos = next;
	}
	if (bad == 0)
		return "transport CRC mismatch only, all messages intact";
	if (bad == 1)
		return "message CRC mismatch in " + names;
	return "message CRC mismatch in " + std::to_string(bad) + " messages (" + names + ")";
}

SmlCrcCheck sml_check_crc_error(const unsigned char *frame, size_t len) {
	SmlCrcCheck check;
	if (len < kStartLen + kEndLen) {
		check.description = "frame too short: readings may be lost";
		return check;
	}

	// The prediction is tried on a copy, so the frame itself is never changed.
	std::vector<unsigned char> copy(frame, frame + len);
	size_t offset = 0;
	if (sml_repair_transaction_id(copy.data(), len, &offset) != SmlRepairResult::Repaired) {
		// any other CRC error: tell whether the readings were affected
		check.description = sml_describe_crc_error(frame, len);
		if (check.description.find("not parseable") != std::string::npos ||
			check.description.find("too short") != std::string::npos)
			check.description += ": readings may be lost";
		else if (check.description.find("SML_GetList.Res") != std::string::npos)
			check.description += ": readings of these frames dropped by libsml";
		else {
			check.readings_intact = true;
			check.description += ": readings intact";
		}
		return check;
	}
	check.transaction_id = true;
	const std::string what =
		sml_describe_transaction_id_repair(copy.data(), len, offset, frame[offset]);

	// find the corrupted message, and whether it is the first or the last one
	const size_t end = len - kEndLen;
	size_t pos = kStartLen, start = 0, next_of_bad = 0;
	int index = 0, bad_index = -1, count = 0;
	std::string name;
	while (pos < end) {
		if (frame[pos] == 0x00) { // padding before the end sequence
			pos++;
			continue;
		}
		Message m;
		size_t next;
		if (!parse_message(copy.data(), end, pos, &m, &next))
			break;
		if (offset >= m.tid_data && offset < m.tid_data + m.tid_len) {
			bad_index = index;
			start = pos;
			next_of_bad = next;
			name = message_name(copy.data(), end, m);
		}
		index++;
		count++;
		pos = next;
	}

	// SML_PublicOpen.Res and SML_PublicClose.Res only carry session data that vzlogger
	// does not use. If one of them is the corrupted message and it is the first or the
	// last one, the caller can parse the frame without it: libsml then sees only valid
	// messages and has nothing to drop or to log.
	const bool first = bad_index == 0 && name == "SML_PublicOpen.Res";
	const bool last = bad_index == count - 1 && name == "SML_PublicClose.Res";
	if (first || last) {
		check.skip_start = start;
		check.skip_len = next_of_bad - start;
	}
	check.readings_intact = name != "SML_GetList.Res";
	if (!check.readings_intact)
		check.description = what + ": readings of these frames dropped by libsml";
	else
		check.description = what + ": readings intact, no data lost";
	return check;
}
