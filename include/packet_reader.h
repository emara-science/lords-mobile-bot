#ifndef SEAL_PACKET_READER_H
#define SEAL_PACKET_READER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Bounds-checked, allocation-free reader for untrusted packet payloads. */
typedef struct {
    const uint8_t *data;
    size_t size;
    size_t offset;
    bool failed;
} PacketReader;

static inline void packet_reader_init(PacketReader *r, const uint8_t *data, size_t size)
{
    if (!r) return;
    r->data = data;
    r->size = size;
    r->offset = 0;
    r->failed = (data == NULL && size != 0);
}

static inline bool packet_reader_can_read(const PacketReader *r, size_t n)
{
    return r && !r->failed && r->offset <= r->size && n <= r->size - r->offset;
}

static inline bool packet_reader_read_bytes(PacketReader *r, void *dst, size_t n)
{
    if (!dst || !packet_reader_can_read(r, n)) {
        if (r) r->failed = true;
        return false;
    }
    if (n) memcpy(dst, r->data + r->offset, n);
    r->offset += n;
    return true;
}

static inline bool packet_reader_skip(PacketReader *r, size_t n)
{
    if (!packet_reader_can_read(r, n)) {
        if (r) r->failed = true;
        return false;
    }
    r->offset += n;
    return true;
}

static inline bool packet_reader_read_u8(PacketReader *r, uint8_t *v)
{
    return packet_reader_read_bytes(r, v, sizeof(*v));
}

static inline bool packet_reader_read_u16(PacketReader *r, uint16_t *v)
{
    uint8_t b[2];
    if (!v || !packet_reader_read_bytes(r, b, sizeof(b))) return false;
    *v = (uint16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
    return true;
}

static inline bool packet_reader_read_u32(PacketReader *r, uint32_t *v)
{
    uint8_t b[4];
    if (!v || !packet_reader_read_bytes(r, b, sizeof(b))) return false;
    *v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
         ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    return true;
}

static inline bool packet_reader_read_u64(PacketReader *r, uint64_t *v)
{
    uint8_t b[8];
    uint32_t lo, hi;

    if (!v || !packet_reader_read_bytes(r, b, sizeof(b)))
        return false;

    lo = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
         ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    hi = (uint32_t)b[4] | ((uint32_t)b[5] << 8) |
         ((uint32_t)b[6] << 16) | ((uint32_t)b[7] << 24);
    *v = (uint64_t)lo | ((uint64_t)hi << 32);
    return true;
}

static inline bool packet_reader_read_i64(PacketReader *r, int64_t *v)
{
    uint64_t raw;
    if (!v || !packet_reader_read_u64(r, &raw))
        return false;
    *v = (int64_t)raw;
    return true;
}

static inline size_t packet_reader_remaining(const PacketReader *r)
{
    if (!r || r->failed || r->offset > r->size) return 0;
    return r->size - r->offset;
}
#endif
