#include "xls_reader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace sc::table {
namespace {

// ---------------------------------------------------------------------------
// Little-endian cursor over a byte range.
// ---------------------------------------------------------------------------

class Cursor {
 public:
  Cursor(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
  explicit Cursor(std::string_view view)
      : data_(reinterpret_cast<const std::uint8_t*>(view.data())), size_(view.size()) {}

  bool ok() const { return pos_ <= size_; }
  std::size_t remaining() const { return pos_ <= size_ ? size_ - pos_ : 0; }

  std::uint8_t u8() {
    if (pos_ + 1 > size_) {
      pos_ = size_ + 1;
      return 0;
    }
    return data_[pos_++];
  }
  std::uint16_t u16() {
    if (pos_ + 2 > size_) {
      pos_ = size_ + 1;
      return 0;
    }
    const std::uint16_t value = static_cast<std::uint16_t>(data_[pos_]) |
                                static_cast<std::uint16_t>(data_[pos_ + 1] << 8);
    pos_ += 2;
    return value;
  }
  std::uint32_t u32() {
    if (pos_ + 4 > size_) {
      pos_ = size_ + 1;
      return 0;
    }
    const std::uint32_t value = static_cast<std::uint32_t>(data_[pos_]) |
                                (static_cast<std::uint32_t>(data_[pos_ + 1]) << 8) |
                                (static_cast<std::uint32_t>(data_[pos_ + 2]) << 16) |
                                (static_cast<std::uint32_t>(data_[pos_ + 3]) << 24);
    pos_ += 4;
    return value;
  }
  double f64() {
    if (pos_ + 8 > size_) {
      pos_ = size_ + 1;
      return 0.0;
    }
    double value = 0.0;
    std::memcpy(&value, data_ + pos_, 8);
    pos_ += 8;
    return value;
  }
  std::string_view bytes(std::size_t count) {
    if (pos_ + count > size_) {
      pos_ = size_ + 1;
      return {};
    }
    const std::string_view view(reinterpret_cast<const char*>(data_ + pos_), count);
    pos_ += count;
    return view;
  }
  void skip(std::size_t count) {
    if (pos_ + count > size_) {
      pos_ = size_ + 1;
      return;
    }
    pos_ += count;
  }

 private:
  const std::uint8_t* data_;
  std::size_t size_;
  std::size_t pos_{0};
};

std::string utf16le_to_utf8(std::string_view bytes, bool single_byte) {
  auto append = [](std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  };

  std::string out;
  out.reserve(bytes.size());
  if (single_byte) {
    for (char c : bytes) {
      append(out, static_cast<unsigned char>(c));
    }
    return out;
  }
  for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
    std::uint32_t unit = static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[i])) |
                         (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[i + 1])) << 8);
    if (unit >= 0xD800 && unit <= 0xDBFF && i + 3 < bytes.size()) {
      const std::uint32_t low =
          static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[i + 2])) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[i + 3])) << 8);
      if (low >= 0xDC00 && low <= 0xDFFF) {
        unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
        i += 2;
      }
    }
    append(out, unit);
  }
  return out;
}

// ---------------------------------------------------------------------------
// Compound File Binary container
// ---------------------------------------------------------------------------

struct DirEntry {
  std::string name;
  std::uint8_t type{0};  // 2 = stream
  std::uint32_t start{0};
  std::uint64_t size{0};
};

class CompoundFile {
 public:
  bool open(std::vector<std::uint8_t> raw);
  bool read_stream(const std::string& name, std::vector<std::uint8_t>& out) const;
  const std::vector<DirEntry>& dirs() const { return dirs_; }

 private:
  std::uint32_t next(std::uint32_t sector) const;
  std::uint32_t next_mini(std::uint32_t sector) const;

  std::vector<std::uint8_t> raw_;
  std::uint32_t sector_size_{512};
  std::uint32_t mini_sector_size_{64};
  std::uint32_t mini_cutoff_{4096};
  std::uint32_t mini_fat_start_{0};
  std::uint32_t mini_fat_count_{0};
  std::vector<std::uint32_t> fat_;
  std::vector<std::uint32_t> mini_fat_;
  std::vector<DirEntry> dirs_;
  std::vector<std::uint8_t> mini_stream_;
};

std::uint32_t CompoundFile::next(std::uint32_t sector) const {
  return sector < fat_.size() ? fat_[sector] : 0xFFFFFFFEu;
}

std::uint32_t CompoundFile::next_mini(std::uint32_t sector) const {
  return sector < mini_fat_.size() ? mini_fat_[sector] : 0xFFFFFFFEu;
}

bool CompoundFile::open(std::vector<std::uint8_t> raw) {
  raw_ = std::move(raw);
  static constexpr std::uint8_t kSignature[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
  if (raw_.size() < 512 || std::memcmp(raw_.data(), kSignature, 8) != 0) {
    return false;
  }

  Cursor header(raw_.data(), raw_.size());
  header.skip(0x1E);
  const std::uint16_t sector_shift = header.u16();
  const std::uint16_t mini_shift = header.u16();
  // 0x22 reserved (6) + 0x28 number of directory sectors (4); the FAT sector
  // count lives at 0x2C, so ten bytes must be skipped after the mini shift.
  header.skip(10);
  const std::uint32_t fat_count = header.u32();
  const std::uint32_t dir_start = header.u32();
  header.u32();
  mini_cutoff_ = header.u32();
  mini_fat_start_ = header.u32();
  mini_fat_count_ = header.u32();
  const std::uint32_t difat_start = header.u32();
  const std::uint32_t difat_count = header.u32();
  if (!header.ok() || sector_shift < 7 || sector_shift > 16) {
    return false;
  }
  sector_size_ = 1u << sector_shift;
  mini_sector_size_ = 1u << (mini_shift == 0 ? 6 : mini_shift);
  if (mini_cutoff_ == 0) {
    mini_cutoff_ = 4096;
  }

  std::vector<std::uint32_t> difat;
  Cursor difat_cursor(raw_.data() + 0x4C, 109 * 4);
  for (int i = 0; i < 109; ++i) {
    const std::uint32_t sector = difat_cursor.u32();
    if (sector < 0xFFFFFFF0u) {
      difat.push_back(sector);
    }
  }

  std::uint32_t difat_sector = difat_start;
  for (std::uint32_t i = 0; i < difat_count && difat_sector < 0xFFFFFFF0u; ++i) {
    const std::size_t offset = (static_cast<std::size_t>(difat_sector) + 1) * sector_size_;
    if (offset + sector_size_ > raw_.size()) {
      break;
    }
    Cursor cursor(raw_.data() + offset, sector_size_);
    const std::uint32_t per_sector = sector_size_ / 4 - 1;
    for (std::uint32_t k = 0; k < per_sector; ++k) {
      const std::uint32_t sector = cursor.u32();
      if (sector < 0xFFFFFFF0u) {
        difat.push_back(sector);
      }
    }
    difat_sector = cursor.u32();
  }

  fat_.reserve(static_cast<std::size_t>(fat_count) * (sector_size_ / 4));
  for (const std::uint32_t sector : difat) {
    const std::size_t offset = (static_cast<std::size_t>(sector) + 1) * sector_size_;
    if (offset + sector_size_ > raw_.size()) {
      continue;
    }
    Cursor cursor(raw_.data() + offset, sector_size_);
    for (std::uint32_t k = 0; k < sector_size_ / 4; ++k) {
      fat_.push_back(cursor.u32());
    }
  }
  if (fat_.empty()) {
    return false;
  }

  std::vector<std::uint8_t> dir_bytes;
  for (std::uint32_t sector = dir_start, guard = 0;
       sector < 0xFFFFFFF0u && guard < fat_.size() + 16; sector = next(sector), ++guard) {
    const std::size_t offset = (static_cast<std::size_t>(sector) + 1) * sector_size_;
    if (offset + sector_size_ > raw_.size()) {
      break;
    }
    dir_bytes.insert(dir_bytes.end(), raw_.begin() + static_cast<std::ptrdiff_t>(offset),
                     raw_.begin() + static_cast<std::ptrdiff_t>(offset + sector_size_));
  }
  if (dir_bytes.size() < 128) {
    return false;
  }

  for (std::size_t base = 0; base + 128 <= dir_bytes.size(); base += 128) {
    Cursor entry(dir_bytes.data() + base, 128);
    const std::string_view name_bytes = entry.bytes(64);  // name + its length follow
    const std::uint16_t name_chars = entry.u16();  // 0x40
    const std::uint8_t type = entry.u8();          // 0x42
    // 0x43 flags, 0x44 siblings + child (12), 0x50 CLSID (16), 0x60 state (4),
    // 0x64 timestamps (16) -> the stream descriptor starts at 0x74.
    entry.skip(1 + 12 + 16 + 4 + 16);
    const std::uint32_t start = entry.u32();
    const std::uint32_t size_low = entry.u32();
    const std::uint32_t size_high = entry.u32();
    const std::uint64_t size = (static_cast<std::uint64_t>(size_high) << 32) | size_low;
    if (type != 1 && type != 2 && type != 5) {
      continue;
    }

    DirEntry parsed;
    parsed.type = type;
    parsed.start = start;
    parsed.size = size;
    std::string name;
    for (std::uint16_t i = 0; i + 1 < name_chars && i + 2 <= 64; i += 2) {
      const std::uint16_t unit =
          static_cast<std::uint16_t>(static_cast<std::uint8_t>(name_bytes[i])) |
          static_cast<std::uint16_t>(static_cast<std::uint8_t>(name_bytes[i + 1]) << 8);
      if (unit == 0) {
        break;
      }
      name.push_back(static_cast<char>(unit & 0xFF));
      if ((unit >> 8) != 0) {
        // Non-ASCII stream names do not occur in .xls; keep the low byte.
      }
    }
    parsed.name = name;
    dirs_.push_back(parsed);
  }

  for (const DirEntry& entry : dirs_) {
    if (entry.type != 5) {
      continue;
    }
    for (std::uint32_t sector = entry.start, guard = 0;
         sector < 0xFFFFFFF0u && guard < fat_.size() + 16; sector = next(sector), ++guard) {
      const std::size_t offset = (static_cast<std::size_t>(sector) + 1) * sector_size_;
      if (offset + sector_size_ > raw_.size()) {
        break;
      }
      mini_stream_.insert(mini_stream_.end(), raw_.begin() + static_cast<std::ptrdiff_t>(offset),
                          raw_.begin() + static_cast<std::ptrdiff_t>(offset + sector_size_));
    }
    break;
  }

  for (std::uint32_t sector = mini_fat_start_, guard = 0;
       sector < 0xFFFFFFF0u && guard < mini_fat_count_ + 16; sector = next(sector), ++guard) {
    const std::size_t offset = (static_cast<std::size_t>(sector) + 1) * sector_size_;
    if (offset + sector_size_ > raw_.size()) {
      break;
    }
    Cursor cursor(raw_.data() + offset, sector_size_);
    for (std::uint32_t k = 0; k < sector_size_ / 4; ++k) {
      mini_fat_.push_back(cursor.u32());
    }
  }

  return !dirs_.empty();
}

bool CompoundFile::read_stream(const std::string& name, std::vector<std::uint8_t>& out) const {
  const DirEntry* target = nullptr;
  for (const DirEntry& entry : dirs_) {
    if (entry.type == 2 && entry.name == name) {
      target = &entry;
      break;
    }
  }
  if (target == nullptr) {
    return false;
  }

  out.clear();
  const bool small = target->size < mini_cutoff_;
  for (std::uint32_t sector = target->start, guard = 0;
       sector < 0xFFFFFFF0u && out.size() < target->size && guard < fat_.size() + mini_fat_.size() + 16;
       guard++) {
    const std::uint32_t unit = small ? mini_sector_size_ : sector_size_;
    const std::vector<std::uint8_t>& container = small ? mini_stream_ : raw_;
    const std::size_t offset = small ? static_cast<std::size_t>(sector) * unit
                                     : (static_cast<std::size_t>(sector) + 1) * unit;
    if (offset + unit > container.size()) {
      break;
    }
    const std::size_t take =
        static_cast<std::size_t>(std::min<std::uint64_t>(unit, target->size - out.size()));
    out.insert(out.end(), container.begin() + static_cast<std::ptrdiff_t>(offset),
               container.begin() + static_cast<std::ptrdiff_t>(offset + take));
    sector = small ? next_mini(sector) : next(sector);
  }
  return !out.empty();
}

// ---------------------------------------------------------------------------
// BIFF8 records
// ---------------------------------------------------------------------------

struct Record {
  std::uint16_t id{0};
  std::string_view payload;
};

class BiffReader {
 public:
  BiffReader(const std::vector<std::uint8_t>& data, std::size_t offset)
      : data_(data), pos_(offset) {}

  bool next(Record& record) {
    if (pos_ + 4 > data_.size()) {
      return false;
    }
    Cursor cursor(data_.data() + pos_, data_.size() - pos_);
    record.id = cursor.u16();
    const std::uint16_t length = cursor.u16();
    record.payload = cursor.bytes(length);
    if (!cursor.ok()) {
      return false;
    }
    pos_ += 4 + length;
    return true;
  }

  std::size_t position() const { return pos_; }
  void seek(std::size_t position) { pos_ = position; }

 private:
  const std::vector<std::uint8_t>& data_;
  std::size_t pos_;
};

/// BIFF8 XLUnicodeString inside a single record.
std::string read_unicode_string(Cursor& cursor) {
  const std::uint16_t chars = cursor.u16();
  const std::uint8_t flags = cursor.u8();
  const bool single_byte = (flags & 0x01) == 0;
  const bool rich = (flags & 0x08) != 0;
  const bool extended = (flags & 0x04) != 0;
  std::uint16_t runs = 0;
  std::uint32_t ext_size = 0;
  if (rich) {
    runs = cursor.u16();
  }
  if (extended) {
    ext_size = cursor.u32();
  }
  const std::string_view bytes = cursor.bytes(single_byte ? chars : chars * 2);
  std::string text = utf16le_to_utf8(bytes, single_byte);
  cursor.skip(static_cast<std::size_t>(runs) * 4 + ext_size);
  return text;
}

/// Shared-string table, which may be split over CONTINUE records. Each
/// continuation restarts with a fresh option-flags byte for the string that was
/// interrupted, which is what makes this awkward.
class SstReader {
 public:
  explicit SstReader(std::vector<std::string_view> segments) : segments_(std::move(segments)) {}

  std::uint32_t u32() {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      value |= static_cast<std::uint32_t>(u8()) << (8 * i);
    }
    return value;
  }

  std::uint16_t u16() {
    const std::uint16_t low = u8();
    return static_cast<std::uint16_t>(low | (static_cast<std::uint16_t>(u8()) << 8));
  }

  std::uint8_t u8() {
    if (segment_ >= segments_.size()) {
      return 0;
    }
    std::string_view& current = segments_[segment_];
    if (offset_ >= current.size()) {
      return 0;
    }
    return static_cast<std::uint8_t>(current[offset_++]);
  }

  std::string read_string() {
    const std::uint16_t chars = u16();
    std::uint8_t flags = u8();
    bool single_byte = (flags & 0x01) == 0;
    const bool rich = (flags & 0x08) != 0;
    const bool extended = (flags & 0x04) != 0;
    std::uint16_t runs = 0;
    std::uint32_t ext_size = 0;
    if (rich) {
      runs = u16();
    }
    if (extended) {
      ext_size = u32();
    }

    std::string text;
    text.reserve(chars);
    std::uint32_t remaining = chars;
    while (remaining > 0 && segment_ < segments_.size()) {
      std::string_view& current = segments_[segment_];
      const std::size_t available = current.size() - offset_;
      const std::size_t units = single_byte ? available : available / 2;
      const std::size_t take = std::min<std::size_t>(units, remaining);
      const std::size_t bytes = single_byte ? take : take * 2;
      text += utf16le_to_utf8(current.substr(offset_, bytes), single_byte);
      offset_ += bytes;
      remaining -= static_cast<std::uint32_t>(take);

      if (remaining > 0) {
        ++segment_;
        offset_ = 0;
        if (segment_ < segments_.size()) {
          flags = u8();
          single_byte = (flags & 0x01) == 0;
        }
      }
    }

    for (std::uint32_t i = 0; i < runs; ++i) {
      u16();
      u16();
    }
    for (std::uint32_t i = 0; i < ext_size; ++i) {
      u8();
    }
    return text;
  }

 private:
  std::vector<std::string_view> segments_;
  std::size_t segment_{0};
  std::size_t offset_{0};
};

double decode_rk(std::uint32_t rk) {
  const bool div100 = (rk & 0x01) != 0;
  const bool integer = (rk & 0x02) != 0;
  double value = 0.0;
  if (integer) {
    value = static_cast<double>(static_cast<std::int32_t>(rk) >> 2);
  } else {
    const std::uint64_t bits = static_cast<std::uint64_t>(rk & 0xFFFFFFFCu) << 32;
    std::memcpy(&value, &bits, 8);
  }
  return div100 ? value / 100.0 : value;
}

bool is_builtin_date_format(std::uint16_t id) {
  return (id >= 14 && id <= 22) || (id >= 27 && id <= 36) || (id >= 45 && id <= 47) ||
         (id >= 50 && id <= 58);
}

bool format_looks_like_date(const std::string& format) {
  // A format code is a date format when it contains a y/m/d/h/s token outside
  // quoted literals and [colour] blocks. "General" contains none of them.
  bool quoted = false;
  bool bracketed = false;
  for (char c : format) {
    if (c == '"') {
      quoted = !quoted;
      continue;
    }
    if (quoted) {
      continue;
    }
    if (c == '[') {
      bracketed = true;
      continue;
    }
    if (c == ']') {
      bracketed = false;
      continue;
    }
    if (bracketed) {
      continue;
    }
    const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower == 'y' || lower == 'm' || lower == 'd' || lower == 'h' || lower == 's') {
      return true;
    }
  }
  return false;
}

struct SheetRef {
  std::uint32_t offset{0};
  std::string name;
};

}  // namespace

Workbook load_xls(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("xls: cannot open " + path);
  }
  std::vector<std::uint8_t> raw((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());
  if (raw.empty()) {
    throw std::runtime_error("xls: file is empty: " + path);
  }

  CompoundFile container;
  if (!container.open(std::move(raw))) {
    throw std::runtime_error("xls: not a Compound File container: " + path);
  }

  std::vector<std::uint8_t> workbook_stream;
  if (!container.read_stream("Workbook", workbook_stream) &&
      !container.read_stream("Book", workbook_stream)) {
    std::string names;
    for (const DirEntry& entry : container.dirs()) names += "[" + std::to_string(int(entry.type)) + ":" + entry.name + "]";
    throw std::runtime_error("xls: no Workbook stream: " + names + " " + path);
  }

  // ---- workbook globals ---------------------------------------------------
  std::vector<SheetRef> sheets;
  std::vector<std::string> shared_strings;
  std::vector<std::uint16_t> xf_formats;
  std::map<std::uint16_t, std::string> custom_formats;
  bool biff5 = false;
  bool date_1904 = false;

  BiffReader reader(workbook_stream, 0);
  Record record;
  bool saw_sst = false;

  while (reader.next(record)) {
    if (record.id == 0x0809) {  // BOF
      Cursor cursor(record.payload);
      const std::uint16_t version = cursor.u16();
      if (version == 0x0500) {
        biff5 = true;
      }
      continue;
    }
    if (record.id == 0x000A) {  // EOF of globals
      break;
    }
    if (record.id == 0x0085) {  // BOUNDSHEET
      Cursor cursor(record.payload);
      const std::uint32_t offset = cursor.u32();
      cursor.skip(2);
      const std::uint8_t chars = cursor.u8();
      const std::uint8_t flags = cursor.u8();
      const bool single_byte = (flags & 0x01) == 0;
      const std::string_view bytes = cursor.bytes(single_byte ? chars : chars * 2);
      SheetRef ref;
      ref.offset = offset;
      ref.name = utf16le_to_utf8(bytes, single_byte);
      sheets.push_back(std::move(ref));
      continue;
    }
    if (record.id == 0x00E0) {  // XF
      Cursor cursor(record.payload);
      cursor.skip(2);
      xf_formats.push_back(cursor.u16());
      continue;
    }
    if (record.id == 0x0022) {  // DATEMODE
      Cursor cursor(record.payload);
      date_1904 = cursor.u16() != 0;
      continue;
    }
    if (record.id == 0x041E) {  // FORMAT
      Cursor cursor(record.payload);
      const std::uint16_t id = cursor.u16();
      custom_formats[id] = read_unicode_string(cursor);
      continue;
    }
    if (record.id == 0x00FC) {  // SST
      if (record.payload.size() < 8) {
        continue;
      }
      std::vector<std::string_view> segments;
      Cursor cursor(record.payload);
      cursor.u32();  // total
      const std::uint32_t unique = cursor.u32();
      segments.push_back(record.payload.substr(8));
      // CONTINUE records extend the same table; peek and rewind so the globals
      // loop still sees the record that ends the run.
      while (true) {
        const std::size_t saved = reader.position();
        Record following;
        if (!reader.next(following) || following.id != 0x003C) {
          reader.seek(saved);
          break;
        }
        segments.push_back(following.payload);
      }
      SstReader sst(std::move(segments));
      shared_strings.reserve(unique);
      for (std::uint32_t i = 0; i < unique; ++i) {
        shared_strings.push_back(sst.read_string());
      }
      saw_sst = true;
      continue;
    }
  }

  if (biff5) {
    throw std::runtime_error(
        "xls: Excel 5.0/95 workbooks are not supported; save as .xlsx and compare that");
  }
  (void)saw_sst;

  if (sheets.empty()) {
    throw std::runtime_error("xls: workbook contains no worksheets: " + path);
  }

  // ---- worksheets ---------------------------------------------------------
  Workbook workbook;
  for (const SheetRef& ref : sheets) {
    if (ref.offset >= workbook_stream.size()) {
      continue;
    }
    Sheet sheet;
    sheet.name = ref.name;

    std::map<std::uint32_t, std::map<std::uint32_t, Cell>> cells;
    std::uint32_t max_row = 0;
    std::uint32_t max_col = 0;

    auto style_is_date = [&](std::uint16_t xf) {
      if (xf >= xf_formats.size()) {
        return false;
      }
      const std::uint16_t format = xf_formats[xf];
      if (is_builtin_date_format(format)) {
        return true;
      }
      const auto it = custom_formats.find(format);
      return it != custom_formats.end() && format_looks_like_date(it->second);
    };

    const std::int64_t date_bias = date_1904 ? 1462 : 0;
    auto numeric_cell = [&](double value, std::uint16_t xf) {
      Cell cell;
      if (style_is_date(xf)) {
        cell.kind = CellKind::Date;
        cell.dateSerial = static_cast<std::int64_t>(value) + date_bias;
      } else {
        cell.kind = CellKind::Number;
        cell.number = value;
      }
      return cell;
    };

    auto put = [&](std::uint32_t row, std::uint32_t col, Cell cell) {
      cells[row][col] = std::move(cell);
      max_row = std::max(max_row, row);
      max_col = std::max(max_col, col);
    };

    BiffReader sheet_reader(workbook_stream, ref.offset);
    Record cell_record;
    bool first = true;
    std::uint16_t pending_formula_row = 0;
    std::uint16_t pending_formula_col = 0;
    bool has_pending_formula = false;

    while (sheet_reader.next(cell_record)) {
      if (cell_record.id == 0x0809 && first) {
        first = false;
        continue;
      }
      if (cell_record.id == 0x000A) {  // EOF
        break;
      }
      switch (cell_record.id) {
        case 0x0200: {  // DIMENSIONS
          Cursor cursor(cell_record.payload);
          cursor.u32();
          const std::uint32_t last_row = cursor.u32();
          cursor.u16();
          const std::uint16_t last_col = cursor.u16();
          max_row = std::max(max_row, last_row);
          max_col = std::max(max_col, static_cast<std::uint32_t>(last_col));
          break;
        }
        case 0x00FD: {  // LABELSST
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          cursor.u16();
          const std::uint32_t index = cursor.u32();
          if (index < shared_strings.size()) {
            Cell cell;
            cell.kind = CellKind::Text;
            cell.text = shared_strings[index];
            put(row, col, std::move(cell));
          }
          break;
        }
        case 0x0204: {  // LABEL
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          cursor.u16();
          Cell cell;
          cell.kind = CellKind::Text;
          cell.text = read_unicode_string(cursor);
          put(row, col, std::move(cell));
          break;
        }
        case 0x0203: {  // NUMBER
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          const std::uint16_t xf = cursor.u16();
          put(row, col, numeric_cell(cursor.f64(), static_cast<std::uint16_t>(xf)));
          break;
        }
        case 0x027E: {  // RK
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          const std::uint16_t xf = cursor.u16();
          put(row, col, numeric_cell(decode_rk(cursor.u32()), static_cast<std::uint16_t>(xf)));
          break;
        }
        case 0x00BD: {  // MULRK
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t first_col = cursor.u16();
          std::uint16_t col = first_col;
          while (cursor.remaining() >= 6) {
            const std::uint16_t xf = cursor.u16();
            put(row, col++, numeric_cell(decode_rk(cursor.u32()), xf));
          }
          break;
        }
        case 0x0205: {  // BOOLERR
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          cursor.u16();
          const std::uint8_t value = cursor.u8();
          const std::uint8_t is_error = cursor.u8();
          Cell cell;
          if (is_error) {
            cell.kind = CellKind::Error;
            cell.text = value == 0x00 ? "#NULL!"
                        : value == 0x07 ? "#DIV/0!"
                        : value == 0x0F ? "#VALUE!"
                        : value == 0x17 ? "#REF!"
                        : value == 0x1D ? "#NAME?"
                        : value == 0x24 ? "#NUM!"
                        : value == 0x2A ? "#N/A"
                                        : "#ERR";
          } else {
            cell.kind = CellKind::Bool;
            cell.text = value ? "true" : "false";
          }
          put(row, col, std::move(cell));
          break;
        }
        case 0x0006: {  // FORMULA
          Cursor cursor(cell_record.payload);
          const std::uint16_t row = cursor.u16();
          const std::uint16_t col = cursor.u16();
          const std::uint16_t xf = cursor.u16();
          const std::string_view result = cursor.bytes(8);
          const bool special = result.size() == 8 &&
                               static_cast<std::uint8_t>(result[6]) == 0xFF &&
                               static_cast<std::uint8_t>(result[7]) == 0xFF;
          Cell cell;
          if (special) {
            const auto kind = static_cast<std::uint8_t>(result[0]);
            if (kind == 1) {
              cell.kind = CellKind::Bool;
              cell.text = static_cast<std::uint8_t>(result[2]) ? "true" : "false";
            } else if (kind == 2) {
              cell.kind = CellKind::Error;
              cell.text = "#ERR";
            } else if (kind == 0) {
              cell.kind = CellKind::Text;  // value arrives in a STRING record
              has_pending_formula = true;
              pending_formula_row = row;
              pending_formula_col = col;
            }
          } else if (result.size() == 8) {
            double value = 0.0;
            std::memcpy(&value, result.data(), 8);
            cell = numeric_cell(value, xf);

          }
          if (!(special && static_cast<std::uint8_t>(result[0]) == 0)) {
            put(row, col, std::move(cell));
          }
          break;
        }
        case 0x0207: {  // STRING (result of the preceding formula)
          if (has_pending_formula) {
            Cursor cursor(cell_record.payload);
            Cell cell;
            cell.kind = CellKind::Text;
            cell.text = read_unicode_string(cursor);
            put(pending_formula_row, pending_formula_col, std::move(cell));
            has_pending_formula = false;
          }
          break;
        }
        default:
          break;
      }
    }

    if (cells.empty()) {
      sheet.rows.clear();
    } else {
      sheet.rows.resize(static_cast<std::size_t>(max_row) + 1);
      for (auto& [row, columns] : cells) {
        std::vector<Cell>& target = sheet.rows[row];
        target.resize(static_cast<std::size_t>(max_col) + 1);
        for (auto& [col, cell] : columns) {
          target[col] = std::move(cell);
        }
      }
    }
    // Writers disagree on whether DIMENSIONS stores the last index or the
    // count, and xlwt leaves the used range padded. Trim trailing empty rows
    // and columns so the table matches what a user sees in Excel.
    while (!sheet.rows.empty()) {
      const auto& last = sheet.rows.back();
      const bool empty = std::all_of(last.begin(), last.end(),
                                     [](const Cell& cell) { return cell.empty(); });
      if (!empty) {
        break;
      }
      sheet.rows.pop_back();
    }
    std::size_t used_columns = 0;
    for (const auto& row : sheet.rows) {
      for (std::size_t c = row.size(); c > 0; --c) {
        if (!row[c - 1].empty()) {
          used_columns = std::max(used_columns, c);
          break;
        }
      }
    }
    for (auto& row : sheet.rows) {
      if (row.size() > used_columns) {
        row.resize(used_columns);
      }
    }

    workbook.sheets.push_back(std::move(sheet));
  }

  if (workbook.sheets.empty()) {
    throw std::runtime_error("xls: no readable worksheet: " + path);
  }
  return workbook;
}

}  // namespace sc::table
