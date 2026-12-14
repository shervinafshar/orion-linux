#include "util/crx_util.h"

#include <glib.h>

#include <cstdint>
#include <fstream>

namespace orion {

namespace {

std::string
chrome_id_from_bytes(const uint8_t* bytes)
{
    std::string id;
    for (int i = 0; i < 16; ++i) {
        id += static_cast<char>('a' + (bytes[i] >> 4));
        id += static_cast<char>('a' + (bytes[i] & 0xf));
    }
    return id;
}

bool
read_varint(const std::string& data, size_t* pos, uint64_t* value)
{
    *value = 0;
    for (int shift = 0; shift < 64 && *pos < data.size(); shift += 7) {
        const uint8_t byte = static_cast<uint8_t>(data[(*pos)++]);
        *value |= static_cast<uint64_t>(byte & 0x7f) << shift;
        if (!(byte & 0x80)) return true;
    }
    return false;
}

// The first length-delimited field with number field_number in a protobuf
// message.
std::optional<std::string>
protobuf_bytes_field(const std::string& message, uint64_t field_number)
{
    size_t pos = 0;
    while (pos < message.size()) {
        uint64_t key = 0;
        if (!read_varint(message, &pos, &key)) return std::nullopt;
        const uint64_t wire = key & 7;
        uint64_t value = 0;
        switch (wire) {
        case 0: if (!read_varint(message, &pos, &value)) return std::nullopt; break;
        case 1: pos += 8; break;
        case 5: pos += 4; break;
        case 2:
            if (!read_varint(message, &pos, &value) || value > message.size() - pos) return std::nullopt;
            if ((key >> 3) == field_number) return message.substr(pos, value);
            pos += value;
            break;
        default: return std::nullopt;
        }
    }
    return std::nullopt;
}

} // namespace

// The id the Chrome Web Store knows the package by, or nullopt for a plain
// .zip (no CRX header, so no store identity).
std::optional<std::string>
crx_extension_id(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    char magic[4];
    uint32_t version = 0;
    if (!in.read(magic, 4) || std::string(magic, 4) != "Cr24" || !in.read(reinterpret_cast<char*>(&version), 4)) {
        return std::nullopt;
    }
    if (version == 3) {
        // CrxFileHeader.signed_header_data (10000) -> SignedData.crx_id (1).
        uint32_t header_size = 0;
        if (!in.read(reinterpret_cast<char*>(&header_size), 4) || header_size > (1u << 20)) return std::nullopt;
        std::string header(header_size, '\0');
        if (!in.read(header.data(), header_size)) return std::nullopt;
        auto signed_data = protobuf_bytes_field(header, 10000);
        if (!signed_data) return std::nullopt;
        auto crx_id = protobuf_bytes_field(*signed_data, 1);
        if (!crx_id || crx_id->size() < 16) return std::nullopt;
        return chrome_id_from_bytes(reinterpret_cast<const uint8_t*>(crx_id->data()));
    }
    if (version == 2) {
        // The id is the start of SHA-256 of the public key.
        uint32_t key_size = 0, signature_size = 0;
        if (!in.read(reinterpret_cast<char*>(&key_size), 4) || !in.read(reinterpret_cast<char*>(&signature_size), 4)
            || key_size > (1u << 16)) {
            return std::nullopt;
        }
        std::string key(key_size, '\0');
        if (!in.read(key.data(), key_size)) return std::nullopt;
        GChecksum* checksum = g_checksum_new(G_CHECKSUM_SHA256);
        g_checksum_update(checksum, reinterpret_cast<const guchar*>(key.data()), key.size());
        guint8 digest[32];
        gsize digest_size = sizeof(digest);
        g_checksum_get_digest(checksum, digest, &digest_size);
        g_checksum_free(checksum);
        return chrome_id_from_bytes(digest);
    }
    return std::nullopt;
}

} // namespace orion
