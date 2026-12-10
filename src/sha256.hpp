// SPDX-License-Identifier: GPL-3.0-only
// SHA-256 (FIPS 180-4) for identifying original files by hash (no SDL). Used to
// recognise the edition of a rally.exe (src/edition.hpp), and with HMAC (RFC 2104) for the
// network game's rejoin proof (src/rejoin.hpp, protocol 32).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace dtvr {

// Lower-case hexadecimal digest of `size` bytes at `data`.
std::string sha256Hex(const uint8_t* data, size_t size);
inline std::string sha256Hex(const std::vector<uint8_t>& data) { return sha256Hex(data.data(), data.size()); }
using Sha256Digest = std::array<uint8_t, 32>;
Sha256Digest sha256(const uint8_t* data, size_t size);
// HMAC-SHA256 (RFC 2104 / RFC 4231) of `data` under `key`.
Sha256Digest hmacSha256(const uint8_t* key, size_t keySize, const uint8_t* data, size_t size);
// Digest of a file, read in blocks. Throws std::runtime_error when it cannot be read.
std::string sha256FileHex(const std::filesystem::path& file);

} // namespace dtvr
