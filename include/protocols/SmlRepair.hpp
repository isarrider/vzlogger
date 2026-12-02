/**
 * Repair of SML frames with a corrupted transaction ID
 *
 * Some meters send a wrong byte in the transaction ID of an SML message while
 * the message CRC and the transport CRC were calculated over the correct ID.
 * Example: an EasyMeter Q3A sends the last byte of the SML_PublicOpen.Res
 * transaction ID 3 too low about every 10 minutes. The readings in the
 * SML_GetList.Res of the same frame are intact.
 *
 * libsml drops such a message and logs "crc mismatch, dropping message". The
 * readings are not affected, but the log fills up. sml_repair_transaction_id()
 * restores the original byte, so libsml parses the frame without errors.
 *
 * Only the transaction ID is ever changed. A repair is accepted only if one
 * single-byte change makes both the message CRC and the transport CRC valid,
 * and no other single-byte change in that transaction ID does. Readings are
 * never touched, so a wrong repair cannot change a value.
 */

#ifndef _SmlRepair_hpp_
#define _SmlRepair_hpp_

#include <stddef.h>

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

#endif /* _SmlRepair_hpp_ */
