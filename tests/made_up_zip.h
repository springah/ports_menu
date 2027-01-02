// A zip file made in memory, its files stored as they are (not compressed), for the tests of the files part.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

inline uint32_t ZipCrc(const std::string& data) {
  uint32_t crc = 0xFFFFFFFFu;
  for (const char ch : data) {
    crc ^= static_cast<unsigned char>(ch);
    for (int k = 0; k < 8; ++k) {
      crc = (crc & 1) ? 0xEDB88320u ^ (crc >> 1) : crc >> 1;
    }
  }
  return ~crc;
}

// Name and content of each file; a name that ends in a slash is a folder.
inline std::string MakeZip(const std::vector<std::pair<std::string, std::string>>& files) {
  const auto u16 = [](std::string& out, uint32_t v) {
    out += static_cast<char>(v & 0xFF);
    out += static_cast<char>((v >> 8) & 0xFF);
  };
  const auto u32 = [&u16](std::string& out, uint32_t v) {
    u16(out, v & 0xFFFF);
    u16(out, v >> 16);
  };
  std::string zip, list;
  for (const auto& [name, data] : files) {
    const uint32_t at = static_cast<uint32_t>(zip.size());
    std::string common;  // what both headers have: version, flags, method, time, date, CRC, the two sizes, the name's length
    u16(common, 20);
    u16(common, 0);
    u16(common, 0);
    u16(common, 0);
    u16(common, 0x5A21);  // 2025-01-01
    u32(common, ZipCrc(data));
    u32(common, static_cast<uint32_t>(data.size()));
    u32(common, static_cast<uint32_t>(data.size()));
    u16(common, static_cast<uint32_t>(name.size()));
    u16(common, 0);  // no extra field
    u32(zip, 0x04034b50u);
    zip += common + name + data;
    u32(list, 0x02014b50u);
    u16(list, 20);
    list += common;
    u16(list, 0);  // no comment
    u16(list, 0);
    u16(list, 0);
    u32(list, 0);
    u32(list, at);
    list += name;
  }
  const uint32_t at = static_cast<uint32_t>(zip.size());
  zip += list;
  u32(zip, 0x06054b50u);
  u16(zip, 0);
  u16(zip, 0);
  u16(zip, static_cast<uint32_t>(files.size()));
  u16(zip, static_cast<uint32_t>(files.size()));
  u32(zip, static_cast<uint32_t>(list.size()));
  u32(zip, at);
  u16(zip, 0);
  return zip;
}
