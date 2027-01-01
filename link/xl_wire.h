/* XyraLink: how numbers are written into packets. Only for the library itself. */
#ifndef XL_WIRE_H
#define XL_WIRE_H

#include <string.h>

#include "xyralink.h"

/* Writes into a room of a fixed size. Once something did not fit, `is_full` stays 1. */
typedef struct xl_writer {
    uint8_t *at;
    uint8_t *end;
    int is_full;
} xl_writer;

/* Reads what came in. Once something was missing, `is_bad` stays 1 and all further numbers are 0. */
typedef struct xl_reader {
    const uint8_t *at;
    const uint8_t *end;
    int is_bad;
} xl_reader;

static inline xl_writer xl_write_to(uint8_t *bytes, size_t size) {
    xl_writer writer;
    writer.at = bytes;
    writer.end = bytes + size;
    writer.is_full = 0;
    return writer;
}

static inline xl_reader xl_read_from(const uint8_t *bytes, size_t size) {
    xl_reader reader;
    reader.at = bytes;
    reader.end = bytes + size;
    reader.is_bad = 0;
    return reader;
}

static inline size_t xl_room(const xl_writer *writer) {
    return (size_t)(writer->end - writer->at);
}

static inline size_t xl_rest(const xl_reader *reader) {
    return (size_t)(reader->end - reader->at);
}

static inline void xl_put(xl_writer *writer, const void *bytes, size_t size) {
    if (writer->is_full || xl_room(writer) < size) {
        writer->is_full = 1;
        return;
    }
    if (size > 0) {
        memcpy(writer->at, bytes, size);
        writer->at += size;
    }
}

static inline void xl_get(xl_reader *reader, void *out, size_t size) {
    if (size == 0) {
        return;
    }
    if (reader->is_bad || xl_rest(reader) < size) {
        reader->is_bad = 1;
        memset(out, 0, size);
        return;
    }
    memcpy(out, reader->at, size);
    reader->at += size;
}

static inline void xl_put_number(xl_writer *writer, uint64_t value, int bytes) {
    uint8_t out[8];
    for (int i = 0; i < bytes; i++) {
        out[i] = (uint8_t)(value >> (8 * i));
    }
    xl_put(writer, out, (size_t)bytes);
}

static inline uint64_t xl_get_number(xl_reader *reader, int bytes) {
    uint8_t in[8];
    uint64_t value = 0;
    xl_get(reader, in, (size_t)bytes);
    for (int i = 0; i < bytes; i++) {
        value |= (uint64_t)in[i] << (8 * i);
    }
    return value;
}

static inline void xl_put8(xl_writer *writer, uint32_t value) {
    xl_put_number(writer, value, 1);
}

static inline void xl_put16(xl_writer *writer, uint32_t value) {
    xl_put_number(writer, value, 2);
}

static inline void xl_put32(xl_writer *writer, uint32_t value) {
    xl_put_number(writer, value, 4);
}

static inline void xl_put64(xl_writer *writer, uint64_t value) {
    xl_put_number(writer, value, 8);
}

static inline uint8_t xl_get8(xl_reader *reader) {
    return (uint8_t)xl_get_number(reader, 1);
}

static inline uint16_t xl_get16(xl_reader *reader) {
    return (uint16_t)xl_get_number(reader, 2);
}

static inline uint32_t xl_get32(xl_reader *reader) {
    return (uint32_t)xl_get_number(reader, 4);
}

static inline uint64_t xl_get64(xl_reader *reader) {
    return xl_get_number(reader, 8);
}

static inline void xl_put_float(xl_writer *writer, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    xl_put32(writer, bits);
}

/* What is not a number, or larger than anything in the game, makes the packet bad. */
static inline float xl_get_float(xl_reader *reader) {
    const uint32_t bits = xl_get32(reader);
    float value;
    memcpy(&value, &bits, sizeof value);
    if (!(value > -1.0e6F && value < 1.0e6F)) {
        reader->is_bad = 1;
        return 0.0F;
    }
    return value;
}

/* A number between -most and most in 16 bits. */
static inline void xl_put_small(xl_writer *writer, float value, float most) {
    float share = value / most;
    if (!(share > -1.0F)) { /* also when it is not a number */
        share = -1.0F;
    }
    if (share > 1.0F) {
        share = 1.0F;
    }
    const int32_t whole = (int32_t)((share * 32767.0F) + (share < 0.0F ? -0.5F : 0.5F));
    xl_put16(writer, (uint32_t)(uint16_t)(int16_t)whole);
}

static inline float xl_get_small(xl_reader *reader, float most) {
    const int16_t whole = (int16_t)xl_get16(reader);
    return (float)whole / 32767.0F * most;
}

/* Text goes as one byte for its length and then its letters. */
static inline void xl_put_text(xl_writer *writer, const char *text, size_t room) {
    size_t length = 0;
    while (length + 1 < room && text[length] != '\0') {
        length++;
    }
    xl_put8(writer, (uint32_t)length);
    xl_put(writer, text, length);
}

/* What does not fit is cut off, and everything that is not a plain letter becomes a question mark. */
static inline void xl_get_text(xl_reader *reader, char *out, size_t room) {
    const size_t length = xl_get8(reader);
    size_t used = 0;
    for (size_t i = 0; i < length; i++) {
        const uint8_t letter = xl_get8(reader);
        if (used + 1 < room && !reader->is_bad) {
            out[used++] = letter >= 32 && letter < 127 ? (char)letter : '?';
        }
    }
    out[used] = '\0';
}

#endif
