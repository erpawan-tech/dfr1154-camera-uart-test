#pragma once
// Wire format between the camera board and the main board. Header-only; both programs
// keep an identical copy of this file.
//
//   [0] 0xCA  [1] 0xFE  [2] type  [3..4] seq (LE)  [5..8] len (LE)  [9..9+len) payload  [..+4] CRC32 of payload (LE)
//
// type 1 = JPEG image, type 2 = text status line from the camera board.
// The receiver resynchronises on the magic bytes, so ROM boot noise on the shared UART is harmless.

#include <cstddef>
#include <cstdint>

namespace camlink {

constexpr uint8_t kMagic0 = 0xCA;
constexpr uint8_t kMagic1 = 0xFE;
constexpr uint8_t kTypeJpeg = 1;
constexpr uint8_t kTypeText = 2;
constexpr size_t kHeaderSize = 9;
constexpr size_t kMaxPayload = 60000;
constexpr uint8_t kCmdCapture = 'C';  // main -> camera: take a picture now

inline uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc = 0) {
  crc = ~crc;
  for (size_t i = 0; i < n; i++) {
    crc ^= d[i];
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

inline void put_header(uint8_t* h, uint8_t type, uint16_t seq, uint32_t len) {
  h[0] = kMagic0; h[1] = kMagic1; h[2] = type;
  h[3] = seq & 0xFF; h[4] = seq >> 8;
  h[5] = len & 0xFF; h[6] = (len >> 8) & 0xFF; h[7] = (len >> 16) & 0xFF; h[8] = (len >> 24) & 0xFF;
}

struct Frame {
  uint8_t type = 0;
  uint16_t seq = 0;
  uint32_t len = 0;
  bool crc_ok = false;
};

// Byte-at-a-time receiver. `buf` must hold kMaxPayload bytes.
class Decoder {
 public:
  explicit Decoder(uint8_t* buf) : buf_(buf) {}

  // Returns true when a complete frame (good CRC or not) has just finished; fill `out`.
  bool feed(uint8_t b, Frame& out) {
    switch (st_) {
      case Magic0: if (b == kMagic0) st_ = Magic1; return false;
      case Magic1:
        if (b == kMagic1) { st_ = Head; hn_ = 0; } else if (b != kMagic0) { st_ = Magic0; ++resyncs_; }
        return false;
      case Head:
        head_[hn_++] = b;
        if (hn_ == kHeaderSize - 2) {
          type_ = head_[0]; seq_ = head_[1] | (head_[2] << 8);
          len_ = head_[3] | (head_[4] << 8) | (head_[5] << 16) | ((uint32_t)head_[6] << 24);
          if (len_ == 0 || len_ > kMaxPayload) { st_ = Magic0; ++bad_len_; return false; }
          pn_ = 0; st_ = Payload;
        }
        return false;
      case Payload:
        buf_[pn_++] = b;
        if (pn_ == len_) { st_ = Crc; cn_ = 0; rx_crc_ = 0; }
        return false;
      case Crc:
        rx_crc_ |= (uint32_t)b << (8 * cn_);
        if (++cn_ == 4) {
          out.type = type_; out.seq = seq_; out.len = len_;
          out.crc_ok = (rx_crc_ == crc32(buf_, len_));
          st_ = Magic0;
          return true;
        }
        return false;
    }
    return false;
  }

  uint32_t resyncs() const { return resyncs_; }
  uint32_t bad_len() const { return bad_len_; }

 private:
  enum State : uint8_t { Magic0, Magic1, Head, Payload, Crc } st_ = Magic0;
  uint8_t* buf_;
  uint8_t head_[kHeaderSize - 2];
  uint8_t hn_ = 0, cn_ = 0, type_ = 0;
  uint16_t seq_ = 0;
  uint32_t len_ = 0, pn_ = 0, rx_crc_ = 0, resyncs_ = 0, bad_len_ = 0;
};

}  // namespace camlink
