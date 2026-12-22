#include "packet_reader.h"
#include <assert.h>
#include <stdint.h>

int main(void)
{
    const uint8_t payload[] = {0x34, 0x12, 0x78, 0x56, 0x34, 0x12};
    PacketReader r;
    uint16_t a = 0;
    uint32_t b = 0;
    uint64_t wide = 0;

    packet_reader_init(&r, payload, sizeof(payload));
    assert(packet_reader_read_u16(&r, &a) && a == 0x1234);
    assert(packet_reader_read_u32(&r, &b) && b == 0x12345678);
    assert(packet_reader_remaining(&r) == 0);

    packet_reader_init(&r, payload, 4);
    assert(!packet_reader_read_u64(&r, &wide));
    assert(r.failed && r.offset == 0);

    packet_reader_init(&r, payload, 1);
    assert(!packet_reader_read_u16(&r, &a));
    assert(r.failed && r.offset == 0);
    assert(packet_reader_remaining(&r) == 0);

    packet_reader_init(&r, NULL, 4);
    assert(r.failed);
    assert(!packet_reader_skip(&r, 1));
    return 0;
}
