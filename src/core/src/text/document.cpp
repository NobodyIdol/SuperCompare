#include "supercompare/text/document.hpp"

#include <algorithm>
#include <fstream>
#include <string>
#include <system_error>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sc::text {
namespace {

bool valid_utf8(std::string_view text) {
  std::size_t i = 0;
  const std::size_t size = text.size();
  while (i < size) {
    const auto byte = static_cast<unsigned char>(text[i]);
    int extra = 0;
    if (byte < 0x80) {
      ++i;
      continue;
    }
    if ((byte & 0xE0) == 0xC0) {
      extra = 1;
    } else if ((byte & 0xF0) == 0xE0) {
      extra = 2;
    } else if ((byte & 0xF8) == 0xF0) {
      extra = 3;
    } else {
      return false;
    }
    if (i + static_cast<std::size_t>(extra) >= size) {
      return false;
    }
    for (int k = 1; k <= extra; ++k) {
      if ((static_cast<unsigned char>(text[i + static_cast<std::size_t>(k)]) & 0xC0) != 0x80) {
        return false;
      }
    }
    i += static_cast<std::size_t>(extra) + 1;
  }
  return true;
}

/// Returns false when the platform cannot convert, so the caller keeps the raw
/// bytes instead of showing mojibake.
bool gb18030_to_utf8(std::string_view input, std::string& output) {
#ifdef _WIN32
  if (input.empty()) {
    output.clear();
    return true;
  }
  const int wide_length =
      ::MultiByteToWideChar(936, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
  if (wide_length <= 0) {
    return false;
  }
  std::wstring wide(static_cast<std::size_t>(wide_length), L'\0');
  if (::MultiByteToWideChar(936, 0, input.data(), static_cast<int>(input.size()), wide.data(),
                            wide_length) <= 0) {
    return false;
  }
  const int utf8_length = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, nullptr, 0,
                                                nullptr, nullptr);
  if (utf8_length <= 0) {
    return false;
  }
  output.assign(static_cast<std::size_t>(utf8_length), '\0');
  if (::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wide_length, output.data(), utf8_length, nullptr,
                            nullptr) <= 0) {
    return false;
  }
  return true;
#else
  (void)input;
  (void)output;
  return false;
#endif
}

}  // namespace

TextDocument TextDocument::from_text(std::string_view utf8) {
  TextDocument document;
  document.buffer_.assign(utf8.data(), utf8.size());

  // Strip a UTF-8 BOM so it never shows up as part of the first line.
  if (document.buffer_.size() >= 3 &&
      static_cast<unsigned char>(document.buffer_[0]) == 0xEF &&
      static_cast<unsigned char>(document.buffer_[1]) == 0xBB &&
      static_cast<unsigned char>(document.buffer_[2]) == 0xBF) {
    document.buffer_.erase(0, 3);
  }

  const std::string& buffer = document.buffer_;
  const std::size_t size = buffer.size();

  // Binary sniffing looks only at the head, so a text file that happens to
  // contain NUL later is still treated as text.
  const std::size_t sniff = std::min<std::size_t>(size, 8192);
  if (buffer.find('\0') != std::string::npos && buffer.find('\0') < sniff) {
    document.binary_ = true;
  }

  std::size_t start = 0;
  std::size_t i = 0;
  while (i < size) {
    const char c = buffer[i];
    if (c == '\n') {
      document.lines_.push_back({static_cast<std::uint32_t>(start),
                                 static_cast<std::uint32_t>(i - start)});
      start = i + 1;
      ++i;
    } else if (c == '\r') {
      document.lines_.push_back({static_cast<std::uint32_t>(start),
                                 static_cast<std::uint32_t>(i - start)});
      if (i + 1 < size && buffer[i + 1] == '\n') {
        ++i;
      }
      start = i + 1;
      ++i;
    } else {
      ++i;
    }
  }
  if (start < size) {
    document.lines_.push_back(
        {static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(size - start)});
  }
  return document;
}

DecodedFile read_text_file(const std::filesystem::path& path, std::uint64_t max_bytes) {
  std::error_code ec;
  const std::uint64_t size = std::filesystem::file_size(path, ec);
  if (ec) {
    throw std::filesystem::filesystem_error("cannot stat file", path, ec);
  }

  const std::uint64_t to_read = std::min(size, max_bytes);
  std::string raw(static_cast<std::size_t>(to_read), '\0');

  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::filesystem::filesystem_error("cannot open file", path,
                                            std::make_error_code(std::errc::io_error));
  }
  if (to_read > 0) {
    in.read(raw.data(), static_cast<std::streamsize>(to_read));
    raw.resize(static_cast<std::size_t>(in.gcount()));
  }

  DecodedFile out;
  out.truncated = size > max_bytes;

  const std::size_t sniff = std::min<std::size_t>(raw.size(), 8192);
  out.binary = raw.find('\0') != std::string::npos && raw.find('\0') < sniff;

  if (valid_utf8(raw)) {
    out.text = std::move(raw);
  } else {
    out.converted_gb18030 = gb18030_to_utf8(raw, out.text);
    if (!out.converted_gb18030) {
      out.text = std::move(raw);
    }
  }

  // Strip a UTF-8 BOM here rather than only in TextDocument, because callers
  // such as the CSV reader consume this buffer directly: an Excel export with a
  // BOM would otherwise carry it into the first header cell and break column
  // matching.
  if (out.text.size() >= 3 && static_cast<unsigned char>(out.text[0]) == 0xEF &&
      static_cast<unsigned char>(out.text[1]) == 0xBB &&
      static_cast<unsigned char>(out.text[2]) == 0xBF) {
    out.text.erase(0, 3);
  }
  return out;
}

TextDocument TextDocument::load(const std::filesystem::path& path, std::uint64_t max_bytes) {
  DecodedFile decoded = read_text_file(path, max_bytes);
  TextDocument document = from_text(decoded.text);
  document.converted_ = decoded.converted_gb18030;
  document.truncated_ = decoded.truncated;
  document.original_size_ = decoded.text.size();
  return document;
}

std::string_view TextDocument::line(std::uint32_t index) const {
  if (index >= lines_.size()) {
    return {};
  }
  const Line& l = lines_[index];
  return std::string_view(buffer_.data() + l.offset, l.length);
}

}  // namespace sc::text
