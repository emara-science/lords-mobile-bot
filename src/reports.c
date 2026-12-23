#include "protocol.h"
#include "bank.h"
#include "packet_reader.h"

#include <stdio.h>
#include <string.h>

/* .NET BinaryReader.ReadString uses a 7-bit encoded UTF-8 byte length. */
static int read_dotnet_string(PacketReader *r, char *out, size_t capacity)
{
    uint32_t length = 0;
    unsigned shift = 0;
    uint8_t byte = 0;
    unsigned i;

    if (!r || !out || capacity == 0) return 0;
    out[0] = '\0';

    for (i = 0; i < 5; ++i) {
        if (!packet_reader_read_u8(r, &byte)) return 0;
        length |= (uint32_t)(byte & 0x7fu) << shift;
        if ((byte & 0x80u) == 0) break;
        shift += 7;
    }
    if (i == 5 || length >= capacity || length > packet_reader_remaining(r))
        return 0;
    if (!packet_reader_read_bytes(r, out, length)) return 0;
    out[length] = '\0';
    return 1;
}

static int read_report_header(PacketReader *r, uint32_t *serial, uint8_t *kind)
{
    uint8_t version, flags;
    uint64_t timestamp;

    return packet_reader_read_u8(r, &version) &&
           packet_reader_read_u32(r, serial) &&
           packet_reader_read_u8(r, &flags) &&
           packet_reader_read_u64(r, &timestamp) &&
           packet_reader_read_u8(r, kind);
}

void RecvResourceHelpReportInfo(Connection *c, const uint8_t *data, uint16_t size)
{
    PacketReader r;
    uint32_t serial, resources[5];
    uint8_t kind, result;
    char sender[64];
    size_t i;

    if (!c || !data) return;
    packet_reader_init(&r, data, size);

    if (!read_report_header(&r, &serial, &kind) || kind != 1 ||
        !packet_reader_read_u8(&r, &result) ||
        !read_dotnet_string(&r, sender, sizeof(sender))) {
        printf("[REPORT] Invalid resource-help report header/payload\n");
        return;
    }

    for (i = 0; i < 5; ++i) {
        if (!packet_reader_read_u32(&r, &resources[i])) {
            printf("[REPORT] Truncated resource-help report #%u\n", serial);
            return;
        }
    }

    printf("[REPORT] Resource transfer #%u, counterpart=%s, result=%u\n",
           serial, sender, result);
    BankHandleResourceReport(c, serial, sender, result, resources);
}

void RecvMonsterReportInfo(Connection *c, const uint8_t *data, uint16_t size)
{
    PacketReader r;
    uint32_t serial;\n    uint16_t monster_id;
    uint16_t kingdom, zone, ignored16;
    uint8_t kind, point, result, level, seq_damage, effective_damage;
    char monster[32];

    if (!c || !data) return;
    packet_reader_init(&r, data, size);

    if (!read_report_header(&r, &serial, &kind) || kind != 5 ||
        !packet_reader_read_u16(&r, &kingdom) ||
        !packet_reader_read_u16(&r, &zone) ||
        !packet_reader_read_u8(&r, &point) ||
        !packet_reader_read_u8(&r, &result)) {
        printf("[REPORT] Invalid monster report header/payload\n");
        return;
    }

    /* Results 2 and 3 are compact status reports without monster combat detail. */
    if (result >= 2 && result <= 3) {
        printf("[REPORT] Monster report #%u has no combat detail (result=%u)\n",
               serial, result);
        return;
    }

    if (!packet_reader_read_u16(&r, &ignored16) ||
        !packet_reader_read_u16(&r, &monster_id) ||
        !packet_reader_read_u8(&r, &level) ||
        !packet_reader_skip(&r, 16) ||       /* HP and experience values */
        !packet_reader_skip(&r, 10) ||       /* five hero IDs */
        !packet_reader_skip(&r, 20) ||       /* five hero experience values */
        !packet_reader_skip(&r, 40) ||       /* five packed hero records */
        !packet_reader_read_u8(&r, &seq_damage) ||
        !packet_reader_read_u8(&r, &effective_damage)) {
        printf("[REPORT] Truncated monster report #%u\n", serial);
        return;
    }

    (void)kingdom;
    (void)zone;
    (void)point;
    (void)seq_damage;
    snprintf(monster, sizeof(monster), "monster-%u", monster_id);
    printf("[REPORT] Monster #%u, level=%u, result=%u, effective hits=%u\n",
           monster_id, level, result, effective_damage);
    BankHandleMonsterReport(c, serial, monster_id, level, result, effective_damage);
}
