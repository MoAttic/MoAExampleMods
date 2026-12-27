#include "core/files.h"

#include <math.h>

#include "shimmy/payload.h"

static const struct {
    int component;
    size_t size;
    double most;
} FORMS[] = {[FORM_F32] = {5126, 4, 0}, [FORM_U32] = {5125, 4, 4294967295.0}, [FORM_U16] = {5123, 2, 65535}, [FORM_U8] = {5121, 1, 255}};

static size_t width_of(const char *name)
{
    static const struct {
        const char *name;
        size_t width;
    } widths[] = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}, {"MAT4", 16}};
    for (size_t i = 0; i < COUNT(widths); i++) {
        if (!strcmp(name, widths[i].name)) {
            return widths[i].width;
        }
    }
    fail("%s is no kind of accessor", name);
}

Glb glb_new(void) { return (Glb){.views = json_list(), .accessors = json_list()}; }

static void pad(Buffer *out) { put_zeros(out, -out->size % 4); }

static void put_number(Buffer *out, double value, Form form)
{
    if (form == FORM_F32) {
        NEED(isfinite(value), "a vertex number is not finite");
        put_f32(out, value);
        return;
    }
    NEED(value >= 0 && value <= FORMS[form].most && value == floor(value), "a number does not fit its form");
    uint32_t whole = (uint32_t)value;
    put(out, (uint8_t[]){(uint8_t)whole, (uint8_t)(whole >> 8U), (uint8_t)(whole >> 16U), (uint8_t)(whole >> 24U)},
        FORMS[form].size);
}

/* The lowest and highest x, y and z as the file stores them. */
static void set_bounds(Json *accessor, const Doubles *values)
{
    double low[3], high[3];
    for (size_t i = 0; i < values->count; i++) {
        double value = (double)(float)values->items[i];
        low[i % 3] = i < 3 || value < low[i % 3] ? value : low[i % 3];
        high[i % 3] = i < 3 || value > high[i % 3] ? value : high[i % 3];
    }
    json_set(accessor, "min", json_floats(low, 3));
    json_set(accessor, "max", json_floats(high, 3));
}

Json *glb_add(Glb *glb, const Doubles *values, const char *width, Form form, int target)
{
    size_t size = width_of(width);
    NEED(values->count && values->count % size == 0, "%zu numbers do not fill %s", values->count, width);
    pad(&glb->blob);
    size_t start = glb->blob.size;
    for (size_t i = 0; i < values->count; i++) {
        put_number(&glb->blob, values->items[i], form);
    }
    json_push(glb->views, JSON_NEW({"buffer", json_int(0)}, {"byteOffset", json_int((int64_t)start)},
                                   {"byteLength", json_int((int64_t)(glb->blob.size - start))}, {"target", json_int(target)}));
    Json *accessor = JSON_NEW({"bufferView", json_int((int64_t)glb->views->count - 1)},
                              {"componentType", json_int(FORMS[form].component)},
                              {"count", json_int((int64_t)(values->count / size))}, {"type", json_text(width)});
    if (form == FORM_F32 && size == 3) {
        set_bounds(accessor, values);
    }
    json_push(glb->accessors, accessor);
    return json_int((int64_t)glb->accessors->count - 1);
}

Bytes glb_finish(Glb *glb, Json *document)
{
    pad(&glb->blob);
    Json *buffers = json_list();
    json_push(buffers, JSON_NEW({"byteLength", json_int((int64_t)glb->blob.size)}));
    json_set(document, "asset", JSON_NEW({"version", json_text("2.0")}));
    json_set(document, "accessors", glb->accessors);
    json_set(document, "bufferViews", glb->views);
    json_set(document, "buffers", buffers);
    return glb_file(document, bytes_of(&glb->blob));
}

enum { GLB_MARK = 0x46546C67, JSON_CHUNK = 0x4E4F534A, BINARY_CHUNK = 0x004E4942, GLB_HEAD = 20 };

Bytes glb_file(const Json *document, Bytes blob)
{
    Bytes words = json_write(document, true);
    size_t gap = -words.size % 4;
    Buffer out = {0};
    put_le32(&out, GLB_MARK);
    put_le32(&out, 2);
    put_le32(&out, (uint32_t)(GLB_HEAD + words.size + gap + 8 + blob.size));
    put_le32(&out, (uint32_t)(words.size + gap));
    put_le32(&out, JSON_CHUNK);
    put_bytes(&out, words);
    put(&out, "   ", gap);
    put_le32(&out, (uint32_t)blob.size);
    put_le32(&out, BINARY_CHUNK);
    put_bytes(&out, blob);
    return bytes_of(&out);
}

Json *glb_parts(Bytes file, Bytes *blob)
{
    size_t size = le32(file, 12);
    *blob = cut(file, GLB_HEAD + size + 8, file.size);
    return json_read(cut(file, GLB_HEAD, GLB_HEAD + size), "a model file");
}

Doubles glb_numbers(const Json *document, Bytes blob, int64_t accessor, size_t *offset)
{
    const Json *accessors = json_get(document, "accessors");
    NEED(accessor >= 0 && (size_t)accessor < accessors->count, "a model names no accessor %lld", (long long)accessor);
    const Json *entry = accessors->items[accessor];
    const Json *view = json_get(document, "bufferViews")->items[json_get_int(entry, "bufferView")];
    size_t start = (size_t)json_get_int(view, "byteOffset"), size = (size_t)json_get_int(view, "byteLength");
    int64_t component = json_get_int(entry, "componentType");
    Bytes part = cut(blob, start, start + size);
    Doubles out = {0};
    size_t step = component == 5123 ? 2 : component == 5121 ? 1 : 4;
    for (size_t at = 0; at < size; at += step) {
        PUSH(&out, component == 5126   ? le_float(part, at)
                   : component == 5125 ? (double)le32(part, at)
                   : component == 5123 ? (double)le16(part, at)
                                       : (double)u8(part, at));
    }
    if (offset) {
        *offset = start;
    }
    return out;
}

static void put_chunk(Buffer *out, const char tag[static 4], Bytes data)
{
    put_be32(out, (uint32_t)data.size);
    size_t start = out->size;
    put(out, tag, 4);
    put_bytes(out, data);
    put_be32(out, shimmy_crc32(0, out->data + start, out->size - start));
}

static const uint8_t PNG_MARK[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
enum { BLOCK = 0xFFFF, ADLER = 65521, GZIP_HEAD = 10, GZIP_TAIL = 8, PNG_HEAD = 33, CHUNK = 12 };

/* The bytes of a deflate stream without compression. */
static Bytes stored_blocks(Bytes data)
{
    Buffer out = {0};
    for (size_t at = 0; at < data.size; at += BLOCK) {
        unsigned part = data.size - at < BLOCK ? (unsigned)(data.size - at) : BLOCK;
        put_u8(&out, at + BLOCK >= data.size);
        put_le16(&out, part);
        put_le16(&out, part ^ 0xFFFFU);
        put(&out, data.data + at, part);
    }
    return bytes_of(&out);
}

/* The bytes of a compressed deflate stream: what Shimmy packs without the head and the checksum of its frame. */
static Bytes small_blocks(Bytes data)
{
    uint8_t *packed;
    size_t size;
    ShimmyPayloadStatus status = shimmy_payload_compress(data.data, data.size, &packed, &size);
    NEED(status == SHIMMY_PAYLOAD_OK, "an image cannot be compressed: %s", shimmy_payload_status_string(status));
    Buffer out = {0};
    put(&out, packed + GZIP_HEAD, size - GZIP_HEAD - GZIP_TAIL);
    shimmy_payload_free(packed);
    return bytes_of(&out);
}

static Bytes write_image(size_t width, size_t height, const uint8_t *rgba, Bytes (*pack)(Bytes data))
{
    NEED(width && height && width <= 16384 && height <= 16384, "%zu by %zu is no size of an image", width, height);
    size_t line = 4 * width + 1, size = line * height;
    uint8_t *lines = mem(size, 1);
    uint32_t a = 1, b = 0;
    for (size_t y = 0; y < height; y++) {
        memcpy(lines + y * line + 1, rgba + y * 4 * width, 4 * width);
    }
    for (size_t i = 0; i < size; i++) {
        a = (a + lines[i]) % ADLER;
        b = (b + a) % ADLER;
    }
    Buffer stored = {0}, head = {0}, out = {0};
    put(&stored, "\x78\x01", 2);
    put_bytes(&stored, pack((Bytes){lines, size}));
    put_be32(&stored, b << 16U | a);
    put_be32(&head, (uint32_t)width);
    put_be32(&head, (uint32_t)height);
    put(&head, "\x08\x06\0\0\0", 5);
    put(&out, PNG_MARK, sizeof PNG_MARK);
    put_chunk(&out, "IHDR", bytes_of(&head));
    put_chunk(&out, "IDAT", bytes_of(&stored));
    put_chunk(&out, "IEND", (Bytes){0});
    return bytes_of(&out);
}

Bytes png_write(size_t width, size_t height, const uint8_t *rgba) { return write_image(width, height, rgba, stored_blocks); }
Bytes png_write_small(size_t width, size_t height, const uint8_t *rgba) { return write_image(width, height, rgba, small_blocks); }

/* The packed pixels, which may stand in several chunks. */
static Bytes image_data(Bytes file)
{
    Buffer out = {0};
    for (size_t at = PNG_HEAD; memcmp(cut(file, at + 4, at + 8).data, "IEND", 4) != 0;) {
        size_t size = be32(file, at);
        if (!memcmp(file.data + at + 4, "IDAT", 4)) {
            put_bytes(&out, cut(file, at + 8, at + 8 + size));
        }
        at += CHUNK + size;
    }
    return bytes_of(&out);
}

Picture png_read(Bytes file)
{
    NEED(file.size > 45 && !memcmp(file.data, PNG_MARK, 8) && !memcmp(file.data + 24, "\x08\x06\0\0\0", 5),
         "this is no 8 bit RGBA image");
    size_t width = be32(file, 16), height = be32(file, 20), line = 4 * width + 1, size = line * height;
    NEED(width && height && width <= 16384 && height <= 16384, "%zu by %zu is no size of an image", width, height);
    Bytes packed = image_data(file);
    uint8_t *lines = mem(size, 1), *out = mem(4 * width * height, 1);
    size_t made;
    NEED(packed.size > 6 && shimmy_inflate_raw(packed.data + 2, packed.size - 6, nullptr, lines, size, &made) && made == size,
         "the image is cut short");
    for (size_t y = 0; y < height; y++) {
        NEED(!lines[y * line], "the rows of the image are packed in a way that this program does not write");
        memcpy(out + y * 4 * width, lines + y * line + 1, 4 * width);
    }
    return (Picture){width, height, out};
}

Bytes wav_write(const int16_t *samples, size_t count, uint32_t rate)
{
    Buffer out = {0};
    put_text(&out, "RIFF");
    put_le32(&out, (uint32_t)(36 + 2 * count));
    put_text(&out, "WAVEfmt ");
    put_le32(&out, 16);
    put_le16(&out, 1); /* plain samples, one channel */
    put_le16(&out, 1);
    put_le32(&out, rate);
    put_le32(&out, 2 * rate);
    put_le16(&out, 2);
    put_le16(&out, 16);
    put_text(&out, "data");
    put_le32(&out, (uint32_t)(2 * count));
    for (size_t i = 0; i < count; i++) {
        put_le16(&out, (uint16_t)samples[i]);
    }
    return bytes_of(&out);
}
