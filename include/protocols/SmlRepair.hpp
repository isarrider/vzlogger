/**
 * Check of SML frames with a CRC error, e.g. a corrupted transaction ID
 *
 * Some meters send a wrong byte in the transaction ID of an SML message while
 * the message CRC and the transport CRC were calculated over the correct ID.
 * Example: an EasyMeter Q3A sends the last byte of the SML_PublicOpen.Res
 * transaction ID 3 too low about every 10 minutes. The readings in the
 * SML_GetList.Res of the same frame are intact.
 *
 * libsml drops such a message and logs "crc mismatch, dropping message". The
 * readings are not affected, but the log fills up. sml_check_crc_error() finds
 * out whether only the transaction ID is wrong; MeterSML then parses the frame
 * without that message if vzlogger does not need it (open or close message),
 * so libsml stays quiet. The received frame is never changed: the restored ID
 * from sml_repair_transaction_id() is only used on a copy, to prove with both
 * CRCs that the transaction ID was the only corrupted part.
 *
 * In the copy, only the transaction ID is ever changed. The transaction IDs of the messages
 * in a frame count up by one, so the correct ID is predicted from the
 * neighbouring messages (previous + 1, next - 1). A repair is accepted only if
 * exactly one message has a bad CRC, its neighbours agree on the prediction, and
 * the predicted ID makes both the message CRC and the transport CRC valid.
 *
 * Searching for any ID that makes the CRC match would not be safe: the two CRCs
 * are not independent (the transport CRC covers each message together with its
 * own CRC), and a chance match would make libsml accept a corrupted reading in
 * the same message. A predicted ID cannot do that: if the ID was not corrupted,
 * the prediction equals the received ID and nothing is changed.
 */

#ifndef _SmlRepair_hpp_
#define _SmlRepair_hpp_

#include <stddef.h>
#include <string>
#include <vector>

enum class SmlRepairResult {
	NotNeeded,    // transport CRC is valid, nothing to do
	Repaired,     // one transaction ID byte was restored, all CRCs are valid now
	NotRepairable // CRC error that is not a single wrong transaction ID byte
};

/**
 * Check an SML frame and repair a corrupted transaction ID byte in place.
 *
 * @param frame  complete frame as returned by sml_transport_read(), from the
 *               escape sequence at the start up to and including the
 *               transport CRC
 * @param len    length of the frame in bytes
 * @param offset if not NULL and the result is Repaired: offset of the
 *               repaired byte in the frame
 * @return       see SmlRepairResult; on NotRepairable the frame is unchanged
 */
SmlRepairResult sml_repair_transaction_id(unsigned char *frame, size_t len,
										  size_t *offset = nullptr);

/**
 * Describe a repair done by sml_repair_transaction_id(), for logging and for
 * counting repairs of the same kind, e.g.
 * "transaction ID of SML_PublicOpen.Res, last byte 3 too low".
 * The byte values themselves are not part of the text, so all repairs of the
 * same meter bug get the same description.
 *
 * @param frame    the repaired frame
 * @param len      length of the frame in bytes
 * @param offset   offset of the repaired byte, as returned by the repair
 * @param received the byte at that offset as received, before the repair
 */
std::string sml_describe_transaction_id_repair(const unsigned char *frame, size_t len,
											   size_t offset, unsigned char received);

/**
 * Describe a CRC error that could not be repaired, for logging and counting,
 * e.g. "message CRC mismatch in SML_GetList.Res" or
 * "transport CRC mismatch only, all messages intact".
 */
std::string sml_describe_crc_error(const unsigned char *frame, size_t len);

/**
 * Result of sml_check_crc_error(), for a frame whose transport CRC does not match.
 */
struct SmlCrcCheck {
	// The error is a corrupted transaction ID (verified with the predicted ID as in
	// sml_repair_transaction_id(), on a copy of the frame).
	bool transaction_id = false;
	// Byte range of the corrupted message if vzlogger does not need it
	// (SML_PublicOpen.Res as first or SML_PublicClose.Res as last message), so the
	// caller can leave it out when parsing; skip_len == 0 otherwise.
	size_t skip_start = 0;
	size_t skip_len = 0;
	// The readings in SML_GetList.Res are unaffected.
	bool readings_intact = false;
	// For the monthly report, e.g. "transaction ID of SML_PublicOpen.Res,
	// last byte 3 too low: readings intact, no data lost"
	std::string description;
};

/**
 * Find out what is wrong with a frame whose transport CRC does not match.
 * The frame is not changed.
 */
SmlCrcCheck sml_check_crc_error(const unsigned char *frame, size_t len);

#endif /* _SmlRepair_hpp_ */
