/**
 * @file pdf_parser.cpp
 * @brief Low-level PDF parser, xref table indexing, deflate decompressor, CMap parser, and content stream interpreter.
 */

#include "pdf_parser.hpp"
#include <fstream>
#include <sstream>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <functional>

namespace MiniZlib {
    struct BitStream {
        const uint8_t* in;
        size_t in_len;
        size_t in_pos;
        uint32_t bit_buf;
        int bit_cnt;
        bool hasOverrun = false;

        BitStream(const uint8_t* data, size_t len)
            : in(data), in_len(len), in_pos(0), bit_buf(0), bit_cnt(0), hasOverrun(false) {}

        inline void fill_bits(int n) {
            while (bit_cnt < n) {
                if (in_pos >= in_len) {
                    hasOverrun = true;
                    break;
                }
                bit_buf |= ((uint32_t)in[in_pos++]) << bit_cnt;
                bit_cnt += 8;
            }
        }

        inline uint32_t peek_bits(int n) {
            fill_bits(n);
            if (bit_cnt < n) {
                hasOverrun = true;
            }
            return bit_buf & ((1U << n) - 1);
        }

        inline void consume_bits(int n) {
            bit_buf >>= n;
            bit_cnt -= n;
            if (bit_cnt < 0) {
                hasOverrun = true;
                bit_cnt = 0;
            }
        }

        inline uint32_t get_bits(int n) {
            fill_bits(n);
            if (bit_cnt < n) {
                hasOverrun = true;
                return 0;
            }
            uint32_t val = bit_buf & ((1U << n) - 1);
            bit_buf >>= n;
            bit_cnt -= n;
            return val;
        }
    };

    struct Huffman {
        static constexpr int FAST_BITS = 9;
        static constexpr size_t FAST_SIZE = 1U << FAST_BITS;
        uint16_t count[16];
        uint16_t symbol[288];
        uint16_t fast_lut[FAST_SIZE];

        bool build(const uint8_t* lengths, int num) {
            memset(count, 0, sizeof(count));
            for (int i = 0; i < num; ++i) count[lengths[i]]++;
            count[0] = 0;

            uint16_t offs[16];
            offs[1] = 0;
            for (int i = 1; i < 15; ++i) offs[i + 1] = offs[i] + count[i];

            for (int i = 0; i < num; ++i) {
                if (lengths[i]) {
                    symbol[offs[lengths[i]]++] = (uint16_t)i;
                }
            }

            // Populate 9-bit fast lookup table
            // entry = (symbol << 4) | length, or 0xFFFF if length > FAST_BITS
            memset(fast_lut, 0xFF, sizeof(fast_lut));

            uint16_t code = 0;
            uint16_t sym_index = 0;
            for (int len = 1; len <= 15; ++len) {
                uint16_t cnt = count[len];
                if (len <= FAST_BITS) {
                    for (uint16_t s = 0; s < cnt; ++s) {
                        uint16_t sym = symbol[sym_index + s];
                        uint16_t curCode = code + s;
                        // Reverse curCode bits because bitstream delivers LSB first
                        uint16_t rev = 0;
                        for (int b = 0; b < len; ++b) {
                            if ((curCode >> (len - 1 - b)) & 1) {
                                rev |= (1U << b);
                            }
                        }
                        uint16_t entry = (uint16_t)((sym << 4) | len);
                        int step = 1 << len;
                        for (size_t idx = rev; idx < FAST_SIZE; idx += step) {
                            fast_lut[idx] = entry;
                        }
                    }
                }
                sym_index += cnt;
                code = (code + cnt) << 1;
            }

            return true;
        }

        inline int decode(BitStream& bs) {
            uint32_t peek = bs.peek_bits(FAST_BITS);
            if (bs.hasOverrun) return -1;
            uint16_t entry = fast_lut[peek];
            if (entry != 0xFFFF) {
                int len = entry & 0x0F;
                bs.consume_bits(len);
                return entry >> 4;
            }

            // Fallback for codes > 9 bits (rare in DEFLATE)
            uint16_t code = 0;
            uint16_t first = 0;
            uint16_t index = 0;
            for (int len = 1; len <= 15; ++len) {
                code |= (uint16_t)bs.get_bits(1);
                if (bs.hasOverrun) return -1;
                uint16_t count_len = count[len];
                if (code < first + count_len) {
                    return symbol[index + (code - first)];
                }
                index += count_len;
                first += count_len;
                first <<= 1;
                code <<= 1;
            }
            return -1;
        }
    };

    static const uint8_t fixed_lit_lengths[288] = {
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
        9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,
        9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,
        9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,
        9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,
        7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
        8,8,8,8,8,8,8,8
    };
    static const uint8_t fixed_dist_lengths[32] = {
        5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5
    };
    static const uint16_t len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t len_extra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dist_extra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

    constexpr size_t kMaxDecompressedStreamBytes = 64u * 1024u * 1024u; // 64 MB per stream cap (SEC-01)

    bool Decompress(const uint8_t* in_data, size_t in_size, std::vector<uint8_t>& out) {
        if (!in_data || in_size < 2) return false;

        size_t start = 0;
        if ((in_data[0] & 0x0F) == 8 && ((in_data[0] >> 4) <= 7) && ((in_data[0] * 256 + in_data[1]) % 31 == 0)) {
            start = 2; // Skip 2-byte zlib header
            if (in_data[1] & 0x20) { // Preset dictionary (FDICT) present
                start += 4;
            }
        }
        if (start > in_size) return false;

        BitStream bs(in_data + start, in_size - start);
        bool bfinal = false;

        while (!bfinal) {
            if (bs.hasOverrun) return false;
            bfinal = bs.get_bits(1) != 0;
            int btype = bs.get_bits(2);
            if (bs.hasOverrun) return false;

            if (btype == 0) { // Uncompressed block
                bs.bit_buf = 0;
                bs.bit_cnt = 0;
                if (bs.in_pos + 4 > bs.in_len) return false;
                uint16_t len = (uint16_t)(bs.in[bs.in_pos] | (bs.in[bs.in_pos + 1] << 8));
                uint16_t nlen = (uint16_t)(bs.in[bs.in_pos + 2] | (bs.in[bs.in_pos + 3] << 8));
                bs.in_pos += 4;
                if ((uint16_t)len != (uint16_t)(~nlen)) return false;
                if (bs.in_pos + len > bs.in_len) return false;
                if (out.size() + len > kMaxDecompressedStreamBytes) return false;
                out.insert(out.end(), bs.in + bs.in_pos, bs.in + bs.in_pos + len);
                bs.in_pos += len;
            } else if (btype == 1 || btype == 2) {
                Huffman lit_huff, dist_huff;
                if (btype == 1) {
                    lit_huff.build(fixed_lit_lengths, 288);
                    dist_huff.build(fixed_dist_lengths, 32);
                } else {
                    int hlit = bs.get_bits(5) + 257;
                    int hdist = bs.get_bits(5) + 1;
                    int hclen = bs.get_bits(4) + 4;
                    if (bs.hasOverrun) return false;

                    uint8_t code_lengths[19] = { 0 };
                    for (int i = 0; i < hclen; ++i) code_lengths[order[i]] = (uint8_t)bs.get_bits(3);
                    if (bs.hasOverrun) return false;

                    Huffman code_huff;
                    code_huff.build(code_lengths, 19);

                    uint8_t lengths[288 + 32] = { 0 };
                    int total = hlit + hdist;
                    int idx = 0;
                    while (idx < total) {
                        if (bs.hasOverrun) return false;
                        int sym = code_huff.decode(bs);
                        if (sym < 16) {
                            lengths[idx++] = (uint8_t)sym;
                        } else if (sym == 16) {
                            if (idx == 0) return false;
                            int rep = bs.get_bits(2) + 3;
                            uint8_t val = lengths[idx - 1];
                            while (rep-- > 0 && idx < total) lengths[idx++] = val;
                        } else if (sym == 17) {
                            int rep = bs.get_bits(3) + 3;
                            while (rep-- > 0 && idx < total) lengths[idx++] = 0;
                        } else if (sym == 18) {
                            int rep = bs.get_bits(7) + 11;
                            while (rep-- > 0 && idx < total) lengths[idx++] = 0;
                        } else {
                            return false;
                        }
                    }
                    if (bs.hasOverrun) return false;
                    lit_huff.build(lengths, hlit);
                    dist_huff.build(lengths + hlit, hdist);
                }

                while (true) {
                    if (bs.hasOverrun) return false;
                    int sym = lit_huff.decode(bs);
                    if (sym < 0 || sym > 285 || bs.hasOverrun) return false;
                    if (sym < 256) {
                        if (out.size() >= kMaxDecompressedStreamBytes) return false;
                        out.push_back((uint8_t)sym);
                    } else if (sym == 256) {
                        break;
                    } else {
                        int len_idx = sym - 257;
                        int length = len_base[len_idx] + bs.get_bits(len_extra[len_idx]);
                        int dist_sym = dist_huff.decode(bs);
                        if (dist_sym < 0 || dist_sym >= 30 || bs.hasOverrun) return false;
                        int distance = dist_base[dist_sym] + bs.get_bits(dist_extra[dist_sym]);
                        if (bs.hasOverrun) return false;

                        if ((size_t)distance > out.size() || distance <= 0) return false;
                        if (out.size() + length > kMaxDecompressedStreamBytes) return false;
                        size_t src_offset = out.size() - distance;
                        size_t old_size = out.size();
                        out.resize(old_size + length);
                        for (int k = 0; k < length; ++k) {
                            out[old_size + k] = out[src_offset + k];
                        }
                    }
                }
            } else {
                return false;
            }
        }
        return true;
    }
}

bool PdfParser::DecodeASCII85(const uint8_t* inData, size_t inSize, std::vector<uint8_t>& outData) {
    outData.clear();
    outData.reserve(inSize);

    size_t i = 0;
    uint32_t tuple = 0;
    int count = 0;

    while (i < inSize) {
        uint8_t ch = inData[i++];
        if (ch == '~') {
            if (i < inSize && inData[i] == '>') {
                break; // EOD ~>
            }
        }
        // Whitespace is ignored in ASCII85
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\0' || ch == '\f') {
            continue;
        }

        if (ch == 'z' && count == 0) {
            outData.push_back(0);
            outData.push_back(0);
            outData.push_back(0);
            outData.push_back(0);
            continue;
        }

        if (ch < '!' || ch > 'u') {
            continue;
        }

        tuple = tuple * 85 + (ch - '!');
        count++;

        if (count == 5) {
            outData.push_back((uint8_t)((tuple >> 24) & 0xFF));
            outData.push_back((uint8_t)((tuple >> 16) & 0xFF));
            outData.push_back((uint8_t)((tuple >> 8) & 0xFF));
            outData.push_back((uint8_t)(tuple & 0xFF));
            tuple = 0;
            count = 0;
        }
    }

    if (count > 1) {
        // In PDF ASCII85: remaining 2..4 characters are padded with 'u' (value 84)
        for (int p = count; p < 5; ++p) {
            tuple = tuple * 85 + 84;
        }
        for (int p = 0; p < count - 1; ++p) {
            outData.push_back((uint8_t)((tuple >> (24 - 8 * p)) & 0xFF));
        }
    }

    return true;
}

bool PdfParser::InflateStream(const uint8_t* inData, size_t inSize, std::vector<uint8_t>& outData) {
    return MiniZlib::Decompress(inData, inSize, outData);
}

static uint8_t PaethPredictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a);
    int pb = std::abs(p - b);
    int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

bool PdfParser::DecodePredictor(const std::vector<uint8_t>& inData, int predictor, int columns, int colors, int bpc, std::vector<uint8_t>& outData) {
    if (predictor < 10) {
        outData = inData;
        return true;
    }

    // Strict parameter sanity checks to prevent integer overflow & DoS
    if (columns <= 0 || columns > 65536 || colors <= 0 || colors > 64 || bpc <= 0 || bpc > 32) {
        return false;
    }

    uint64_t totalBitsPerPixel = (uint64_t)colors * (uint64_t)bpc;
    size_t bpp = (size_t)((totalBitsPerPixel + 7) / 8);
    if (bpp == 0) bpp = 1;

    uint64_t totalBitsPerRow = (uint64_t)columns * (uint64_t)colors * (uint64_t)bpc;
    uint64_t calcRowBytes = (totalBitsPerRow + 7) / 8;
    if (calcRowBytes == 0 || calcRowBytes > 0x10000000ULL /* 256 MB max row */) {
        return false;
    }
    size_t rowBytes = (size_t)calcRowBytes;
    size_t stride = 1 + rowBytes;

    if (stride > inData.size()) return false;
    size_t numRows = inData.size() / stride;
    if (numRows == 0) return false;

    // Guard against total allocation overflow (max 512 MB decompressed)
    if ((uint64_t)numRows * (uint64_t)rowBytes > 0x20000000ULL) {
        return false;
    }

    outData.clear();
    outData.resize(numRows * rowBytes);

    for (size_t r = 0; r < numRows; ++r) {
        size_t srcRow = r * stride;
        uint8_t filter = inData[srcRow];
        size_t dstRow = r * rowBytes;

        for (size_t c = 0; c < rowBytes; ++c) {
            uint8_t raw = inData[srcRow + 1 + c];
            uint8_t left = (c >= bpp) ? outData[dstRow + c - bpp] : 0;
            uint8_t up = (r > 0) ? outData[(r - 1) * rowBytes + c] : 0;
            uint8_t upLeft = (r > 0 && c >= bpp) ? outData[(r - 1) * rowBytes + c - bpp] : 0;

            uint8_t val = 0;
            switch (filter) {
            case 0: // None
                val = raw;
                break;
            case 1: // Sub
                val = (uint8_t)(raw + left);
                break;
            case 2: // Up
                val = (uint8_t)(raw + up);
                break;
            case 3: // Average
                val = (uint8_t)(raw + ((int)left + (int)up) / 2);
                break;
            case 4: // Paeth
                val = (uint8_t)(raw + PaethPredictor(left, up, upLeft));
                break;
            default:
                val = raw;
                break;
            }
            outData[dstRow + c] = val;
        }
    }
    return true;
}

static const uint16_t HELVETICA_WIDTHS[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 260, 0, 0, 0, 260, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278,
    556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
    667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,
    333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556,
    556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    278, 333, 556, 556, 556, 556, 260, 556, 333, 737, 370, 556, 584, 333, 737, 333,
    400, 584, 333, 333, 333, 556, 537, 278, 333, 333, 365, 556, 834, 834, 834, 611,
    667, 667, 667, 667, 667, 667, 1000, 722, 667, 667, 667, 667, 278, 278, 278, 278,
    722, 722, 778, 778, 778, 778, 778, 584, 778, 722, 722, 722, 722, 667, 667, 611,
    556, 556, 556, 556, 556, 556, 889, 500, 556, 556, 556, 556, 278, 278, 278, 278,
    556, 556, 556, 556, 556, 556, 556, 584, 611, 556, 556, 556, 556, 500, 556, 500
};

static const uint16_t TIMES_WIDTHS[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 260, 0, 0, 0, 260, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    250, 333, 408, 500, 500, 833, 778, 180, 333, 333, 500, 564, 250, 333, 250, 278,
    500, 500, 500, 500, 500, 500, 500, 500, 500, 500, 278, 278, 564, 564, 564, 444,
    921, 722, 667, 667, 722, 611, 556, 722, 722, 333, 389, 722, 611, 889, 722, 722,
    556, 722, 667, 556, 611, 722, 722, 944, 722, 722, 611, 333, 278, 333, 469, 500,
    333, 444, 500, 444, 500, 444, 333, 500, 500, 278, 278, 500, 278, 778, 500, 500,
    500, 500, 333, 389, 278, 500, 500, 722, 500, 500, 444, 480, 200, 480, 541, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    250, 333, 500, 500, 500, 500, 200, 500, 333, 760, 276, 500, 564, 333, 760, 333,
    400, 564, 300, 300, 333, 500, 453, 250, 333, 300, 310, 500, 750, 750, 750, 444,
    722, 722, 722, 722, 722, 722, 889, 667, 611, 611, 611, 611, 333, 333, 333, 333,
    722, 722, 722, 722, 722, 722, 722, 564, 722, 722, 722, 722, 722, 722, 556, 500,
    444, 444, 444, 444, 444, 444, 667, 444, 444, 444, 444, 444, 278, 278, 278, 278,
    500, 500, 500, 500, 500, 500, 500, 564, 500, 500, 500, 500, 500, 500, 500, 500
};

float PdfFontInfo::GetCharWidth(uint32_t charCode) const {
    if (is2Byte || subtype == "Type0" || subtype.find("CID") != std::string::npos) {
        if (!cidWidths.empty()) {
            auto it = cidWidths.find(charCode);
            if (it != cidWidths.end()) {
                return (it->second >= 0.0f) ? it->second : 0.0f;
            }
        }
        return defaultWidth;
    }

    if (!cidWidths.empty()) {
        auto it = cidWidths.find(charCode);
        if (it != cidWidths.end()) {
            return (it->second >= 0.0f) ? it->second : 0.0f;
        }
        return defaultWidth;
    }

    if (!widths.empty() && charCode >= (uint32_t)firstChar && charCode <= (uint32_t)lastChar) {
        size_t idx = charCode - firstChar;
        if (idx < widths.size()) {
            return (widths[idx] >= 0.0f) ? widths[idx] : 0.0f;
        }
    }

    if (baseFont.find("Courier") != std::string::npos) {
        return 600.0f;
    }
    if (baseFont.find("Times") != std::string::npos) {
        if (charCode < 256) return (float)TIMES_WIDTHS[charCode];
        return 500.0f;
    }

    if (charCode < 256) {
        uint16_t w = HELVETICA_WIDTHS[charCode];
        if (w > 0) return (float)w;
    }

    return defaultWidth;
}

std::wstring PdfFontInfo::DecodeString(uint32_t charCode) const {
    if (!toUnicode.empty()) {
        auto it = toUnicode.find(charCode);
        if (it != toUnicode.end()) {
            return it->second;
        }
    }
    return std::wstring(1, (wchar_t)charCode);
}

wchar_t PdfFontInfo::DecodeChar(uint32_t charCode) const {
    if (!toUnicode.empty()) {
        auto it = toUnicode.find(charCode);
        if (it != toUnicode.end() && !it->second.empty()) {
            return it->second[0];
        }
    }
    return (wchar_t)charCode;
}

void PdfParser::DecodeObjStream(uint32_t stmObjNum) const {
    if (m_objStmCache.find(stmObjNum) != m_objStmCache.end()) return;

    std::vector<uint8_t> stmData;
    if (!GetObjectStreamData(stmObjNum, stmData) || stmData.empty()) {
        m_objStmCache[stmObjNum] = {};
        return;
    }

    auto it = m_xref.find(stmObjNum);
    if (it == m_xref.end() || it->second.type != 1) {
        m_objStmCache[stmObjNum] = {};
        return;
    }

    size_t start = it->second.offsetOrStm;
    size_t stStart = m_bufferView.find("stream", start);
    if (stStart == std::string_view::npos) {
        m_objStmCache[stmObjNum] = {};
        return;
    }

    std::string_view dictStr = m_bufferView.substr(start, stStart - start);

    size_t firstPos = dictStr.find("/First");
    size_t nPos = dictStr.find("/N");
    if (firstPos == std::string_view::npos || nPos == std::string_view::npos) {
        m_objStmCache[stmObjNum] = {};
        return;
    }

    size_t firstOffset = (size_t)strtoull(dictStr.data() + firstPos + 6, nullptr, 10);
    uint32_t nObjs = (uint32_t)strtoul(dictStr.data() + nPos + 2, nullptr, 10);
    if (firstOffset >= stmData.size() || nObjs == 0) {
        m_objStmCache[stmObjNum] = {};
        return;
    }

    std::string headerStr((const char*)stmData.data(), firstOffset);
    std::stringstream ss(headerStr);
    std::vector<std::pair<uint32_t, size_t>> objOffsets;
    objOffsets.reserve(nObjs);
    for (uint32_t i = 0; i < nObjs; ++i) {
        uint32_t oNum = 0;
        size_t oOff = 0;
        if (ss >> oNum >> oOff) {
            objOffsets.push_back({ oNum, oOff });
        } else {
            break;
        }
    }

    const char* pBody = (const char*)stmData.data() + firstOffset;
    size_t bodyLen = stmData.size() - firstOffset;

    std::map<uint32_t, std::string> objs;
    for (size_t i = 0; i < objOffsets.size(); ++i) {
        uint32_t oNum = objOffsets[i].first;
        size_t oStart = objOffsets[i].second;
        if (oStart >= bodyLen) continue;
        size_t oEnd = (i + 1 < objOffsets.size()) ? objOffsets[i + 1].second : bodyLen;
        if (oEnd > bodyLen) oEnd = bodyLen;
        if (oEnd >= oStart) {
            objs[oNum] = std::string(pBody + oStart, oEnd - oStart);
        }
    }

    m_objStmCache[stmObjNum] = std::move(objs);
}

std::string_view PdfParser::GetObjectView(uint32_t objNum) const {
    auto it = m_xref.find(objNum);
    if (it == m_xref.end() || m_bufferView.empty()) return {};

    if (it->second.type == 1) {
        size_t start = it->second.offsetOrStm;
        if (start >= m_bufferView.size()) return {};
        size_t end = m_bufferView.find("endobj", start);
        if (end == std::string_view::npos) end = m_bufferView.size();
        return m_bufferView.substr(start, end - start);
    } else if (it->second.type == 2) {
        uint32_t stmObjNum = it->second.offsetOrStm;
        DecodeObjStream(stmObjNum);
        auto sIt = m_objStmCache.find(stmObjNum);
        if (sIt != m_objStmCache.end()) {
            auto oIt = sIt->second.find(objNum);
            if (oIt != sIt->second.end()) {
                return oIt->second;
            }
        }
    }
    return {};
}

std::string PdfParser::GetObjectString(uint32_t objNum) const {
    std::string_view v = GetObjectView(objNum);
    return std::string(v);
}

bool PdfParser::GetObjectStreamData(uint32_t objNum, std::vector<uint8_t>& outData) const {
    auto it = m_xref.find(objNum);
    if (it == m_xref.end() || it->second.type != 1) return false;
    size_t start = it->second.offsetOrStm;
    if (start >= m_bufferView.size()) return false;
    size_t stStart = m_bufferView.find("stream", start);
    if (stStart == std::string_view::npos) return false;

    size_t dStart = stStart + 6;
    if (dStart < m_bufferView.size() && m_bufferView[dStart] == '\r') dStart++;
    if (dStart < m_bufferView.size() && m_bufferView[dStart] == '\n') dStart++;
    size_t dEnd = m_bufferView.find("endstream", dStart);
    if (dEnd == std::string_view::npos) return false;

    while (dEnd > dStart && (m_bufferView[dEnd - 1] == '\r' || m_bufferView[dEnd - 1] == '\n')) dEnd--;

    std::string_view header = m_bufferView.substr(start, stStart - start);
    bool hasA85 = (header.find("ASCII85Decode") != std::string_view::npos || header.find("/A85") != std::string_view::npos);
    bool hasFlate = (header.find("FlateDecode") != std::string_view::npos || header.find("/Fl") != std::string_view::npos);

    std::vector<uint8_t> curData;
    const uint8_t* pRawBuf = reinterpret_cast<const uint8_t*>(m_bufferView.data());
    if (hasA85) {
        if (!DecodeASCII85(pRawBuf + dStart, dEnd - dStart, curData)) {
            return false;
        }
    } else {
        curData.assign(pRawBuf + dStart, pRawBuf + dEnd);
    }

    if (hasFlate) {
        std::vector<uint8_t> rawDecomp;
        if (!InflateStream(curData.data(), curData.size(), rawDecomp)) {
            return false;
        }

        size_t dpPos = header.find("/DecodeParms");
        if (dpPos != std::string::npos) {
            int predictor = 1, columns = 1, colors = 1, bpc = 8;
            size_t prPos = header.find("/Predictor", dpPos);
            if (prPos != std::string_view::npos) {
                long val = strtol(header.data() + prPos + 10, nullptr, 10);
                if (val >= 1 && val <= 15) predictor = (int)val;
            }
            size_t colPos = header.find("/Columns", dpPos);
            if (colPos != std::string_view::npos) {
                long val = strtol(header.data() + colPos + 8, nullptr, 10);
                if (val > 0 && val <= 65536) columns = (int)val;
            }
            size_t clrPos = header.find("/Colors", dpPos);
            if (clrPos != std::string_view::npos) {
                long val = strtol(header.data() + clrPos + 7, nullptr, 10);
                if (val > 0 && val <= 64) colors = (int)val;
            }
            size_t bpcPos = header.find("/BitsPerComponent", dpPos);
            if (bpcPos != std::string_view::npos) {
                long val = strtol(header.data() + bpcPos + 17, nullptr, 10);
                if (val > 0 && val <= 32) bpc = (int)val;
            }

            if (predictor >= 10 && columns > 0) {
                if (DecodePredictor(rawDecomp, predictor, columns, colors, bpc, outData)) {
                    return true;
                }
            }
        }

        outData = std::move(rawDecomp);
        return true;
    } else {
        outData = std::move(curData);
        return true;
    }
}

bool PdfParser::FindIndirectRef(const std::string& dictStr, const std::string& key, uint32_t& outObjNum) const {
    size_t searchPos = 0;
    while ((searchPos = dictStr.find(key, searchPos)) != std::string::npos) {
        size_t pos = searchPos + key.size();
        while (pos < dictStr.size() && (dictStr[pos] == ' ' || dictStr[pos] == '\t' || dictStr[pos] == '\r' || dictStr[pos] == '\n')) pos++;
        if (pos < dictStr.size() && dictStr[pos] >= '0' && dictStr[pos] <= '9') {
            char* endPtr = nullptr;
            uint32_t num = (uint32_t)strtoul(dictStr.c_str() + pos, &endPtr, 10);
            if (num > 0 && endPtr) {
                while (*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n') endPtr++;
                if (*endPtr >= '0' && *endPtr <= '9') {
                    while (*endPtr >= '0' && *endPtr <= '9') endPtr++;
                    while (*endPtr == ' ' || *endPtr == '\t' || *endPtr == '\r' || *endPtr == '\n') endPtr++;
                    if (*endPtr == 'R') {
                        outObjNum = num;
                        return true;
                    }
                }
            }
        }
        searchPos = pos;
    }
    return false;
}

std::string PdfParser::ResolveDict(const std::string& parentDict, const std::string& key) const {
    size_t searchPos = 0;
    while ((searchPos = parentDict.find(key, searchPos)) != std::string::npos) {
        size_t pos = searchPos + key.size();
        while (pos < parentDict.size() && (parentDict[pos] == ' ' || parentDict[pos] == '\t' || parentDict[pos] == '\r' || parentDict[pos] == '\n')) pos++;
        if (pos >= parentDict.size()) break;

        if (parentDict.compare(pos, 2, "<<") == 0) {
            int depth = 0;
            size_t i = pos;
            while (i < parentDict.size()) {
                if (parentDict.compare(i, 2, "<<") == 0) {
                    depth++;
                    i += 2;
                } else if (parentDict.compare(i, 2, ">>") == 0) {
                    depth--;
                    i += 2;
                    if (depth == 0) {
                        return parentDict.substr(pos, i - pos);
                    }
                } else {
                    i++;
                }
            }
        } else if (parentDict[pos] >= '0' && parentDict[pos] <= '9') {
            uint32_t objNum = 0;
            if (FindIndirectRef(parentDict.substr(searchPos), key, objNum)) {
                return GetObjectString(objNum);
            }
        }
        searchPos = pos;
    }
    return {};
}

bool PdfParser::ParseXRefStream(size_t offset, std::string& outTrailerDict) {
    if (offset >= m_bufferView.size()) return false;

    size_t curOffset = offset;
    std::vector<size_t> visitedOffsets;

    while (curOffset < m_bufferView.size()) {
        if (std::find(visitedOffsets.begin(), visitedOffsets.end(), curOffset) != visitedOffsets.end()) break;
        visitedOffsets.push_back(curOffset);

        size_t p = curOffset;
        while (p < m_bufferView.size() && (m_bufferView[p] == ' ' || m_bufferView[p] == '\t' || m_bufferView[p] == '\r' || m_bufferView[p] == '\n')) p++;
        if (p + 4 <= m_bufferView.size() && m_bufferView.compare(p, 4, "xref") == 0) {
            return ParseClassicXRef(p, outTrailerDict);
        }

        size_t stStart = m_bufferView.find("stream", curOffset);
        if (stStart == std::string_view::npos) break;

        std::string dictStr = std::string(m_bufferView.substr(curOffset, stStart - curOffset));
        if (outTrailerDict.empty()) {
            outTrailerDict = dictStr;
        } else {
            outTrailerDict += "\n" + dictStr;
        }

        // Parse objNum of this xref stream so we can index it in m_xref
        size_t objKw = m_bufferView.find("obj", curOffset);
        if (objKw != std::string_view::npos && objKw < stStart) {
            uint32_t myObjNum = (uint32_t)strtoul(m_bufferView.data() + curOffset, nullptr, 10);
            if (myObjNum > 0 && m_xref.find(myObjNum) == m_xref.end()) {
                m_xref[myObjNum] = { 1, (uint32_t)curOffset, 0 };
            }
        }

        // Parse /Size
        size_t sizePos = dictStr.find("/Size");
        uint32_t sizeVal = 0;
        if (sizePos != std::string::npos) {
            sizeVal = (uint32_t)strtoul(dictStr.c_str() + sizePos + 5, nullptr, 10);
        }

        // Parse /W [w1 w2 w3]
        size_t wPos = dictStr.find("/W");
        if (wPos == std::string::npos) break;
        size_t wb1 = dictStr.find('[', wPos);
        size_t wb2 = dictStr.find(']', wb1);
        if (wb1 == std::string::npos || wb2 == std::string::npos) break;

        std::stringstream wss(dictStr.substr(wb1 + 1, wb2 - wb1 - 1));
        int w1 = 0, w2 = 0, w3 = 0;
        if (!(wss >> w1 >> w2 >> w3)) break;
        int entryLen = w1 + w2 + w3;
        if (entryLen <= 0) break;

        // Parse /Index [first1 count1 first2 count2 ...]
        std::vector<std::pair<uint32_t, uint32_t>> subsections;
        size_t idxPos = dictStr.find("/Index");
        if (idxPos != std::string::npos) {
            size_t ib1 = dictStr.find('[', idxPos);
            size_t ib2 = dictStr.find(']', ib1);
            if (ib1 != std::string::npos && ib2 != std::string::npos) {
                std::stringstream iss(dictStr.substr(ib1 + 1, ib2 - ib1 - 1));
                uint32_t f = 0, c = 0;
                while (iss >> f >> c) {
                    subsections.push_back({ f, c });
                }
            }
        }
        if (subsections.empty()) {
            subsections.push_back({ 0, sizeVal });
        }

        // Stream data extraction
        size_t dStart = stStart + 6;
        if (dStart < m_bufferView.size() && m_bufferView[dStart] == '\r') dStart++;
        if (dStart < m_bufferView.size() && m_bufferView[dStart] == '\n') dStart++;
        size_t dEnd = m_bufferView.find("endstream", dStart);
        if (dEnd == std::string_view::npos) break;
        while (dEnd > dStart && (m_bufferView[dEnd - 1] == '\r' || m_bufferView[dEnd - 1] == '\n')) dEnd--;

        // Bound stream slice using exact /Length token when present (important for uncompressed binary XRef streams)
        size_t streamByteLen = dEnd - dStart;
        {
            size_t searchPos = 0;
            while ((searchPos = dictStr.find("/Length", searchPos)) != std::string::npos) {
                size_t afterKey = searchPos + 7;
                if (afterKey < dictStr.size()) {
                    char nextCh = dictStr[afterKey];
                    if (nextCh == ' ' || nextCh == '\t' || nextCh == '\r' || nextCh == '\n') {
                        char* lenEnd = nullptr;
                        unsigned long long lenVal = strtoull(dictStr.c_str() + afterKey, &lenEnd, 10);
                        if (lenEnd != dictStr.c_str() + afterKey && lenVal > 0 && dStart + (size_t)lenVal <= dEnd) {
                            streamByteLen = (size_t)lenVal;
                        }
                        break;
                    }
                }
                searchPos = afterKey;
            }
        }

        std::vector<uint8_t> decomp;
        const uint8_t* pRawBuf = reinterpret_cast<const uint8_t*>(m_bufferView.data());
        bool isFlate = (dictStr.find("/FlateDecode") != std::string::npos);
        if (isFlate) {
            if (!InflateStream(pRawBuf + dStart, streamByteLen, decomp)) {
                break;
            }
        } else {
            decomp.assign(pRawBuf + dStart, pRawBuf + dStart + streamByteLen);
        }

        // Decode predictor if present
        size_t dpPos = dictStr.find("/DecodeParms");
        if (dpPos != std::string::npos) {
            int predictor = 1, columns = 1, colors = 1, bpc = 8;
            size_t prPos = dictStr.find("/Predictor", dpPos);
            if (prPos != std::string::npos) predictor = (int)strtol(dictStr.c_str() + prPos + 10, nullptr, 10);
            size_t colPos = dictStr.find("/Columns", dpPos);
            if (colPos != std::string::npos) columns = (int)strtol(dictStr.c_str() + colPos + 8, nullptr, 10);
            size_t clrPos = dictStr.find("/Colors", dpPos);
            if (clrPos != std::string::npos) colors = (int)strtol(dictStr.c_str() + clrPos + 7, nullptr, 10);
            size_t bpcPos = dictStr.find("/BitsPerComponent", dpPos);
            if (bpcPos != std::string::npos) bpc = (int)strtol(dictStr.c_str() + bpcPos + 17, nullptr, 10);

            if (predictor >= 10) {
                std::vector<uint8_t> predOut;
                if (DecodePredictor(decomp, predictor, columns > 0 ? columns : entryLen, colors, bpc, predOut)) {
                    decomp = std::move(predOut);
                }
            }
        }

        // Parse entries
        size_t curByte = 0;
        for (const auto& sub : subsections) {
            uint32_t startNum = sub.first;
            uint32_t count = sub.second;
            for (uint32_t i = 0; i < count; ++i) {
                if (curByte + entryLen > decomp.size()) break;
                const uint8_t* pEntry = decomp.data() + curByte;

                int t = 1;
                if (w1 > 0) {
                    uint32_t v = 0;
                    for (int k = 0; k < w1; ++k) v = (v << 8) | pEntry[k];
                    t = (int)v;
                }
                uint32_t f2 = 0;
                if (w2 > 0) {
                    for (int k = 0; k < w2; ++k) f2 = (f2 << 8) | pEntry[w1 + k];
                }
                uint32_t f3 = 0;
                if (w3 > 0) {
                    for (int k = 0; k < w3; ++k) f3 = (f3 << 8) | pEntry[w1 + w2 + k];
                }

                uint32_t objNum = startNum + i;
                if (m_xref.find(objNum) == m_xref.end()) {
                    m_xref[objNum] = { t, f2, f3 };
                }

                curByte += entryLen;
            }
        }

        // Check for /Prev
        size_t prevPos = dictStr.find("/Prev");
        if (prevPos != std::string::npos) {
            curOffset = (size_t)strtoull(dictStr.c_str() + prevPos + 5, nullptr, 10);
        } else {
            break;
        }
    }

    return !m_xref.empty();
}

bool PdfParser::ParseClassicXRef(size_t offset, std::string& outTrailerDict) {
    if (offset >= m_bufferView.size()) return false;

    size_t curOffset = offset;
    std::vector<size_t> visitedOffsets;
    const char* pBufStart = m_bufferView.data();
    const char* pBufEnd = pBufStart + m_bufferView.size();

    while (curOffset < m_bufferView.size()) {
        if (std::find(visitedOffsets.begin(), visitedOffsets.end(), curOffset) != visitedOffsets.end()) break;
        visitedOffsets.push_back(curOffset);

        const char* p = pBufStart + curOffset;
        while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
        if (p >= pBufEnd) break;

        if (pBufEnd - p < 4 || strncmp(p, "xref", 4) != 0) {
            if (*p >= '0' && *p <= '9') {
                return ParseXRefStream(curOffset, outTrailerDict);
            }
            break;
        }
        p += 4;

        while (p < pBufEnd) {
            while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
            if (p >= pBufEnd || *p < '0' || *p > '9') break;

            char* nextPtr = nullptr;
            uint32_t firstObj = (uint32_t)strtoul(p, &nextPtr, 10);
            if (!nextPtr || nextPtr == p || nextPtr > pBufEnd) break;
            p = nextPtr;

            while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
            if (p >= pBufEnd) break;
            uint32_t count = (uint32_t)strtoul(p, &nextPtr, 10);
            if (!nextPtr || nextPtr == p || nextPtr > pBufEnd) break;
            p = nextPtr;

            for (uint32_t i = 0; i < count; ++i) {
                while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                if (p >= pBufEnd) break;
                uint32_t oOffset = (uint32_t)strtoul(p, &nextPtr, 10);
                if (!nextPtr || nextPtr == p || nextPtr > pBufEnd) break;
                p = nextPtr;

                while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                if (p >= pBufEnd) break;
                uint32_t gen = (uint32_t)strtoul(p, &nextPtr, 10);
                if (!nextPtr || nextPtr == p || nextPtr > pBufEnd) break;
                p = nextPtr;

                while (p < pBufEnd && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
                if (p >= pBufEnd) break;
                char typeChar = *p;
                p++;

                uint32_t objNum = firstObj + i;
                if (typeChar == 'n' || typeChar == 'N') {
                    if (m_xref.find(objNum) == m_xref.end()) {
                        m_xref[objNum] = { 1, oOffset, gen };
                    }
                }
            }
        }

        if (p > pBufEnd) p = pBufEnd;
        size_t pOffset = (size_t)(p - pBufStart);
        size_t trPos = m_bufferView.find("trailer", pOffset);
        if (trPos == std::string_view::npos) break;

        size_t dictStart = m_bufferView.find("<<", trPos);
        if (dictStart == std::string_view::npos) break;

        size_t dictEnd = dictStart + 2;
        int depth = 1;
        while (dictEnd < m_bufferView.size() && depth > 0) {
            if (m_bufferView.compare(dictEnd, 2, "<<") == 0) {
                depth++;
                dictEnd += 2;
            } else if (m_bufferView.compare(dictEnd, 2, ">>") == 0) {
                depth--;
                dictEnd += 2;
            } else {
                dictEnd++;
            }
        }
        std::string trDict = std::string(m_bufferView.substr(dictStart, dictEnd - dictStart));
        if (outTrailerDict.empty()) {
            outTrailerDict = trDict;
        } else {
            outTrailerDict += "\n" + trDict;
        }

        // Follow /XRefStm if present (hybrid cross-reference streams)
        size_t xrsPos = trDict.find("/XRefStm");
        if (xrsPos != std::string::npos) {
            size_t xrsOffset = (size_t)strtoull(trDict.c_str() + xrsPos + 8, nullptr, 10);
            if (xrsOffset < m_bufferView.size()) {
                ParseXRefStream(xrsOffset, outTrailerDict);
            }
        }

        size_t prevPos = trDict.find("/Prev");
        if (prevPos != std::string::npos) {
            curOffset = (size_t)strtoull(trDict.c_str() + prevPos + 5, nullptr, 10);
        } else {
            break;
        }
    }

    return !m_xref.empty();
}

bool PdfParser::Load(const std::wstring& filePath) {
    Close();

    m_hFile = CreateFileW(
        filePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (m_hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER liSize;
    if (!GetFileSizeEx(m_hFile, &liSize) || liSize.QuadPart < 32) {
        Close();
        return false;
    }
    m_fileSize = (size_t)liSize.QuadPart;

    m_hMapping = CreateFileMappingW(m_hFile, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!m_hMapping) {
        Close();
        return false;
    }

    m_mappedData = (const char*)MapViewOfFile(m_hMapping, FILE_MAP_READ, 0, 0, 0);
    if (!m_mappedData) {
        Close();
        return false;
    }

    m_bufferView = std::string_view(m_mappedData, m_fileSize);
    size_t fileSize = m_fileSize;

    // 0. Extract PDF version from header (e.g. "%PDF-1.5")
    m_pdfVersion = "1.4";
    if (m_bufferView.size() >= 8 && m_bufferView.compare(0, 5, "%PDF-") == 0) {
        size_t eol = m_bufferView.find_first_of("\r\n", 5);
        if (eol != std::string_view::npos && eol > 5) {
            m_pdfVersion = std::string(m_bufferView.substr(5, eol - 5));
            while (!m_pdfVersion.empty() && (m_pdfVersion.back() == ' ' || m_pdfVersion.back() == '\t')) {
                m_pdfVersion.pop_back();
            }
        }
    }

    // 1. Locate startxref from EOF
    size_t sxPos = m_bufferView.rfind("startxref");
    std::string trailerDict;

    if (sxPos != std::string_view::npos) {
        size_t numPos = sxPos + 9;
        while (numPos < fileSize && (m_bufferView[numPos] == ' ' || m_bufferView[numPos] == '\t' || m_bufferView[numPos] == '\r' || m_bufferView[numPos] == '\n')) numPos++;
        if (numPos < fileSize && m_bufferView[numPos] >= '0' && m_bufferView[numPos] <= '9') {
            size_t xrefOffset = (size_t)strtoull(m_bufferView.data() + numPos, nullptr, 10);
            if (xrefOffset < fileSize) {
                m_startXrefOffset = xrefOffset;
                size_t p = xrefOffset;
                while (p < fileSize && (m_bufferView[p] == ' ' || m_bufferView[p] == '\t' || m_bufferView[p] == '\r' || m_bufferView[p] == '\n')) p++;
                if (p + 4 <= fileSize && m_bufferView.compare(p, 4, "xref") == 0) {
                    ParseClassicXRef(p, trailerDict);
                } else if (p < fileSize && m_bufferView[p] >= '0' && m_bufferView[p] <= '9') {
                    m_usesXRefStream = true;
                    ParseXRefStream(p, trailerDict);
                }
            }
        }
    }

    // 2. Fallback: linear scanner for "N 0 obj" if xref parsing failed or found no entries
    if (m_xref.empty()) {
        const char* pData = m_bufferView.data();
        size_t pos = 0;
        while (pos < fileSize) {
            const char* pObj = (const char*)memchr(pData + pos, 'o', fileSize - pos);
            if (!pObj) break;

            pos = pObj - pData;
            if (pos + 3 <= fileSize && pObj[1] == 'b' && pObj[2] == 'j') {
                size_t back = pos;
                while (back > 0 && (pData[back - 1] == ' ' || pData[back - 1] == '\t')) back--;
                if (back > 0 && pData[back - 1] == '0') {
                    back--;
                    while (back > 0 && (pData[back - 1] == ' ' || pData[back - 1] == '\t')) back--;
                    size_t numEnd = back;
                    while (back > 0 && pData[back - 1] >= '0' && pData[back - 1] <= '9') back--;
                    if (numEnd > back) {
                        uint32_t objNum = (uint32_t)strtoul(pData + back, nullptr, 10);
                        if (objNum > 0 && m_xref.find(objNum) == m_xref.end()) {
                            m_xref[objNum] = { 1, (uint32_t)back, 0 };
                        }
                    }
                }
            }
            pos += 3;
        }
    }

    // 3. Find /Root catalog object and /Info dictionary
    uint32_t rootObj = 0;
    m_infoObjNum = 0;
    if (!trailerDict.empty()) {
        FindIndirectRef(trailerDict, "/Root", rootObj);
        FindIndirectRef(trailerDict, "/Info", m_infoObjNum);

        size_t idPos = trailerDict.find("/ID");
        if (idPos != std::string::npos) {
            size_t b1 = trailerDict.find('[', idPos);
            size_t b2 = trailerDict.find(']', b1);
            if (b1 != std::string::npos && b2 != std::string::npos) {
                m_idString = trailerDict.substr(b1, b2 - b1 + 1);
            }
        }

        size_t encPos = trailerDict.find("/Encrypt");
        if (encPos != std::string::npos) {
            size_t afterEnc = encPos + 8;
            if (afterEnc >= trailerDict.size() || !std::isalpha((unsigned char)trailerDict[afterEnc])) {
                m_isEncrypted = true;
            }
        }
    }

    if (!m_isEncrypted && !m_bufferView.empty()) {
        size_t scanStart = m_bufferView.size() > 16384 ? m_bufferView.size() - 16384 : 0;
        size_t pos = m_bufferView.find("/Encrypt", scanStart);
        while (pos != std::string_view::npos) {
            size_t afterEnc = pos + 8;
            if (afterEnc >= m_bufferView.size() || !std::isalpha((unsigned char)m_bufferView[afterEnc])) {
                m_isEncrypted = true;
                break;
            }
            pos = m_bufferView.find("/Encrypt", pos + 8);
        }
    }
    if (rootObj == 0) {
        size_t rootPos = m_bufferView.find("/Root");
        if (rootPos != std::string_view::npos) {
            size_t afterRoot = rootPos + 5;
            while (afterRoot < m_bufferView.size() && (m_bufferView[afterRoot] == ' ' || m_bufferView[afterRoot] == '\t' || m_bufferView[afterRoot] == '\r' || m_bufferView[afterRoot] == '\n')) afterRoot++;
            rootObj = (uint32_t)strtoul(m_bufferView.data() + afterRoot, nullptr, 10);
        }
    }
    m_rootObjNum = rootObj;
    if (m_infoObjNum == 0) {
        size_t infoPos = m_bufferView.rfind("/Info");
        if (infoPos != std::string_view::npos) {
            size_t afterInfo = infoPos + 5;
            while (afterInfo < m_bufferView.size() && (m_bufferView[afterInfo] == ' ' || m_bufferView[afterInfo] == '\t' || m_bufferView[afterInfo] == '\r' || m_bufferView[afterInfo] == '\n')) afterInfo++;
            m_infoObjNum = (uint32_t)strtoul(m_bufferView.data() + afterInfo, nullptr, 10);
        }
    }

    // 4. Discover page objects in canonical tree order from /Root
    if (rootObj > 0) {
        std::string rootStr = GetObjectString(rootObj);
        uint32_t pagesObj = 0;
        if (FindIndirectRef(rootStr, "/Pages", pagesObj)) {
            std::vector<uint32_t> visited;
            std::function<void(uint32_t)> traversePages = [&](uint32_t objNum) {
                if (std::find(visited.begin(), visited.end(), objNum) != visited.end()) return;
                visited.push_back(objNum);

                std::string objText = GetObjectString(objNum);
                if (objText.find("/Pages") != std::string::npos && objText.find("/Kids") != std::string::npos) {
                    size_t kPos = objText.find("/Kids");
                    size_t b1 = objText.find('[', kPos);
                    size_t b2 = objText.find(']', b1);
                    if (b1 != std::string::npos && b2 != std::string::npos) {
                        std::string kStr = objText.substr(b1 + 1, b2 - b1 - 1);
                        std::stringstream ss(kStr);
                        uint32_t childObj = 0;
                        std::string rTok;
                        while (ss >> childObj >> rTok) {
                            if (rTok == "0" || rTok == "R") {
                                if (rTok == "0") ss >> rTok;
                                traversePages(childObj);
                            }
                        }
                    }
                } else if (objText.find("/Page") != std::string::npos) {
                    m_pageObjectNums.push_back(objNum);
                }
            };
            traversePages(pagesObj);
        }
    }

    // Fallback: direct page scanning if tree traversal produced no pages
    if (m_pageObjectNums.empty()) {
        for (const auto& entry : m_xref) {
            std::string objText = GetObjectString(entry.first);
            size_t tPos = objText.find("/Type");
            if (tPos != std::string::npos) {
                size_t pPos = objText.find("/Page", tPos);
                if (pPos != std::string::npos && (pPos + 5 >= objText.size() || objText[pPos + 5] != 's')) {
                    m_pageObjectNums.push_back(entry.first);
                }
            }
        }
        std::sort(m_pageObjectNums.begin(), m_pageObjectNums.end());
        m_pageObjectNums.erase(std::unique(m_pageObjectNums.begin(), m_pageObjectNums.end()), m_pageObjectNums.end());
    }

    return !m_pageObjectNums.empty();
}

void PdfParser::Close() {
    if (m_mappedData) {
        UnmapViewOfFile(m_mappedData);
        m_mappedData = nullptr;
    }
    if (m_hMapping) {
        CloseHandle(m_hMapping);
        m_hMapping = nullptr;
    }
    if (m_hFile != INVALID_HANDLE_VALUE) {
        CloseHandle(m_hFile);
        m_hFile = INVALID_HANDLE_VALUE;
    }
    m_fileSize = 0;
    m_bufferView = {};
    m_pdfVersion = "1.4";
    m_isEncrypted = false;
    m_usesXRefStream = false;
    m_rootObjNum = 0;
    m_infoObjNum = 0;
    m_startXrefOffset = 0;
    m_idString.clear();
    m_pageObjectNums.clear();
    m_xref.clear();
    m_objStmCache.clear();
    m_pageHasType3Cache.clear();
}

static std::wstring DecodePdfMetadataString(const std::string& raw) {
    if (raw.empty()) return L"—";

    // Check if hex string <...>
    if (raw.front() == '<' && raw.back() == '>') {
        std::vector<uint8_t> bytes;
        for (size_t i = 1; i + 1 < raw.size(); i += 2) {
            char hexByte[3] = { raw[i], raw[i + 1], 0 };
            bytes.push_back((uint8_t)strtoul(hexByte, nullptr, 16));
        }
        if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
            std::wstring res;
            for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
                res.push_back((wchar_t)((bytes[i] << 8) | bytes[i + 1]));
            }
            return res.empty() ? L"—" : res;
        }
        std::string s((const char*)bytes.data(), bytes.size());
        int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
        if (wlen > 0) {
            std::wstring res(wlen, 0);
            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &res[0], wlen);
            return res;
        }
        std::wstring res;
        for (uint8_t b : bytes) res.push_back((wchar_t)b);
        return res.empty() ? L"—" : res;
    }

    // Literal string (...)
    std::string s = raw;
    if (s.front() == '(' && s.back() == ')') {
        s = s.substr(1, s.size() - 2);
    }

    // Unescape \n, \r, \t, \(, \), \\, \ddd
    std::vector<uint8_t> unescaped;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char c = s[++i];
            if (c == 'n') unescaped.push_back('\n');
            else if (c == 'r') unescaped.push_back('\r');
            else if (c == 't') unescaped.push_back('\t');
            else if (c == 'b') unescaped.push_back('\b');
            else if (c == 'f') unescaped.push_back('\f');
            else if (c == '(' || c == ')' || c == '\\') unescaped.push_back(c);
            else if (c >= '0' && c <= '7') {
                int oct = c - '0';
                if (i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7') {
                    oct = (oct << 3) + (s[++i] - '0');
                    if (i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '7') {
                        oct = (oct << 3) + (s[++i] - '0');
                    }
                }
                unescaped.push_back((uint8_t)oct);
            } else {
                unescaped.push_back(c);
            }
        } else {
            unescaped.push_back((uint8_t)s[i]);
        }
    }

    // Check UTF-16BE BOM
    if (unescaped.size() >= 2 && unescaped[0] == 0xFE && unescaped[1] == 0xFF) {
        std::wstring res;
        for (size_t i = 2; i + 1 < unescaped.size(); i += 2) {
            res.push_back((wchar_t)((unescaped[i] << 8) | unescaped[i + 1]));
        }
        return res.empty() ? L"—" : res;
    }

    // Try UTF-8
    std::string strData((const char*)unescaped.data(), unescaped.size());
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strData.c_str(), (int)strData.size(), nullptr, 0);
    if (wlen > 0) {
        std::wstring res(wlen, 0);
        MultiByteToWideChar(CP_UTF8, 0, strData.c_str(), (int)strData.size(), &res[0], wlen);
        return res;
    }

    // Fallback: Windows-1252 / PDFDocEncoding
    wlen = MultiByteToWideChar(1252, 0, strData.c_str(), (int)strData.size(), nullptr, 0);
    if (wlen > 0) {
        std::wstring res(wlen, 0);
        MultiByteToWideChar(1252, 0, strData.c_str(), (int)strData.size(), &res[0], wlen);
        return res;
    }

    std::wstring res;
    for (uint8_t b : unescaped) res.push_back((wchar_t)b);
    return res.empty() ? L"—" : res;
}

static std::string ExtractDictRawValue(const std::string& dict, const std::string& key) {
    size_t pos = 0;
    while ((pos = dict.find(key, pos)) != std::string::npos) {
        if (!key.empty() && key[0] != '/' && pos > 0 && isalnum((unsigned char)dict[pos - 1])) {
            pos += key.size();
            continue;
        }
        size_t afterKey = pos + key.size();
        if (afterKey < dict.size() && isalnum((unsigned char)dict[afterKey])) {
            pos += key.size();
            continue;
        }

        while (afterKey < dict.size() && (dict[afterKey] == ' ' || dict[afterKey] == '\t' || dict[afterKey] == '\r' || dict[afterKey] == '\n')) {
            afterKey++;
        }
        if (afterKey >= dict.size()) return "";

        if (dict[afterKey] == '(') {
            size_t endPos = afterKey + 1;
            int depth = 1;
            bool escape = false;
            while (endPos < dict.size() && depth > 0) {
                if (escape) {
                    escape = false;
                } else if (dict[endPos] == '\\') {
                    escape = true;
                } else if (dict[endPos] == '(') {
                    depth++;
                } else if (dict[endPos] == ')') {
                    depth--;
                }
                endPos++;
            }
            return dict.substr(afterKey, endPos - afterKey);
        } else if (dict[afterKey] == '<' && afterKey + 1 < dict.size() && dict[afterKey + 1] != '<') {
            size_t endPos = dict.find('>', afterKey);
            if (endPos != std::string::npos) {
                return dict.substr(afterKey, endPos - afterKey + 1);
            }
        }
        pos += key.size();
    }
    return "";
}

static std::wstring FormatPdfDateWithSystemSettings(const std::wstring& pdfDate) {
    if (pdfDate.empty() || pdfDate == L"—") return L"—";

    std::wstring s = pdfDate;
    if (s.rfind(L"D:", 0) == 0) {
        s = s.substr(2);
    }

    if (s.size() < 4) return pdfDate;

    SYSTEMTIME st = { 0 };
    try {
        st.wYear = (WORD)std::stoi(s.substr(0, 4));
        if (s.size() >= 6) st.wMonth = (WORD)std::stoi(s.substr(4, 2));
        else st.wMonth = 1;

        if (s.size() >= 8) st.wDay = (WORD)std::stoi(s.substr(6, 2));
        else st.wDay = 1;

        if (s.size() >= 10) st.wHour = (WORD)std::stoi(s.substr(8, 2));
        if (s.size() >= 12) st.wMinute = (WORD)std::stoi(s.substr(10, 2));
        if (s.size() >= 14) st.wSecond = (WORD)std::stoi(s.substr(12, 2));
    } catch (...) {
        return pdfDate;
    }

    wchar_t dateBuf[128] = { 0 };
    wchar_t timeBuf[128] = { 0 };

    int dLen = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, dateBuf, 128, nullptr);
    int tLen = GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, nullptr, timeBuf, 128);

    if (dLen > 0 && tLen > 0) {
        return std::wstring(dateBuf) + L" " + std::wstring(timeBuf);
    } else if (dLen > 0) {
        return std::wstring(dateBuf);
    }
    return pdfDate;
}

D2D1_RECT_F PdfParser::PdfRectToPageDip(
    float rx0, float ry0, float rx1, float ry1,
    float cropX0, float cropY0, float cropW, float cropH,
    int rotate
) {
    float minX = (std::min)(rx0, rx1);
    float maxX = (std::max)(rx0, rx1);
    float minY = (std::min)(ry0, ry1);
    float maxY = (std::max)(ry0, ry1);

    float left   = (minX - cropX0) * PDF_POINT_TO_DIP;
    float right  = (maxX - cropX0) * PDF_POINT_TO_DIP;
    float top    = (cropH - (maxY - cropY0)) * PDF_POINT_TO_DIP;
    float bottom = (cropH - (minY - cropY0)) * PDF_POINT_TO_DIP;

    float unrotW = cropW * PDF_POINT_TO_DIP;
    float unrotH = cropH * PDF_POINT_TO_DIP;

    if (rotate == 90) {
        return D2D1::RectF(unrotH - bottom, left, unrotH - top, right);
    } else if (rotate == 180) {
        return D2D1::RectF(unrotW - right, unrotH - bottom, unrotW - left, unrotH - top);
    } else if (rotate == 270) {
        return D2D1::RectF(top, unrotW - right, bottom, unrotW - left);
    }
    return D2D1::RectF(left, top, right, bottom);
}

static bool FindDictKeyPos(const std::string& dict, const std::string& key, size_t& outValPos) {
    size_t pos = 0;
    while ((pos = dict.find(key, pos)) != std::string::npos) {
        if (pos > 0 && dict[pos - 1] == '/') {
            pos += key.size();
            continue;
        }
        size_t after = pos + key.size();
        if (after < dict.size()) {
            unsigned char c = (unsigned char)dict[after];
            if (isalnum(c) || c == '_' || c == '-' || c == '.') {
                pos += key.size();
                continue;
            }
        }
        while (after < dict.size() && (dict[after] == ' ' || dict[after] == '\t' || dict[after] == '\r' || dict[after] == '\n')) {
            after++;
        }
        if (after < dict.size()) {
            outValPos = after;
            return true;
        }
        return false;
    }
    return false;
}

static std::string DecodePdfNameString(const std::string& rawName) {
    std::string out;
    size_t i = 0;
    if (!rawName.empty() && rawName[0] == '/') i = 1;
    out.reserve(rawName.size() - i);
    while (i < rawName.size()) {
        if (rawName[i] == '#' && i + 2 < rawName.size()) {
            auto hexVal = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            int h1 = hexVal(rawName[i + 1]);
            int h2 = hexVal(rawName[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                out.push_back((char)((h1 << 4) | h2));
                i += 3;
                continue;
            }
        }
        out.push_back(rawName[i++]);
    }
    return out;
}

static std::string UnescapePdfLiteralString(const std::string& raw) {
    if (raw.size() >= 2 && raw.front() == '(' && raw.back() == ')') {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 1; i + 1 < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size() - 1) {
                char next = raw[++i];
                switch (next) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case '(': out.push_back('('); break;
                case ')': out.push_back(')'); break;
                case '\\': out.push_back('\\'); break;
                case '\r':
                    if (i + 1 < raw.size() - 1 && raw[i + 1] == '\n') i++;
                    break;
                case '\n':
                    break;
                default:
                    if (next >= '0' && next <= '7') {
                        int val = next - '0';
                        for (int k = 0; k < 2 && i + 1 < raw.size() - 1 && raw[i + 1] >= '0' && raw[i + 1] <= '7'; ++k) {
                            val = val * 8 + (raw[++i] - '0');
                        }
                        out.push_back((char)(val & 0xFF));
                    } else {
                        out.push_back(next);
                    }
                    break;
                }
            } else {
                out.push_back(raw[i]);
            }
        }
        return out;
    } else if (raw.size() >= 2 && raw.front() == '<' && raw.back() == '>') {
        std::string hex;
        for (size_t i = 1; i + 1 < raw.size(); ++i) {
            char c = raw[i];
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')) {
                hex.push_back(c);
            }
        }
        if (hex.size() % 2 == 1) hex.push_back('0');
        std::string out;
        out.reserve(hex.size() / 2);
        auto hv = [](char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            return 0;
        };
        for (size_t i = 0; i + 1 < hex.size(); i += 2) {
            out.push_back((char)((hv(hex[i]) << 4) | hv(hex[i + 1])));
        }
        return out;
    }
    return DecodePdfNameString(raw);
}

static bool ReadBalancedPdfStringOrName(const std::string& src, size_t startPos, std::string& outRaw, size_t& outEndPos) {
    if (startPos >= src.size()) return false;
    char ch = src[startPos];
    if (ch == '(') {
        size_t p = startPos + 1;
        int depth = 1;
        bool escape = false;
        while (p < src.size() && depth > 0) {
            if (escape) {
                escape = false;
            } else if (src[p] == '\\') {
                escape = true;
            } else if (src[p] == '(') {
                depth++;
            } else if (src[p] == ')') {
                depth--;
            }
            p++;
        }
        if (depth != 0) return false;
        outRaw = src.substr(startPos, p - startPos);
        outEndPos = p;
        return true;
    } else if (ch == '<' && startPos + 1 < src.size() && src[startPos + 1] != '<') {
        size_t endPos = src.find('>', startPos + 1);
        if (endPos == std::string::npos) return false;
        outRaw = src.substr(startPos, endPos - startPos + 1);
        outEndPos = endPos + 1;
        return true;
    } else if (ch == '/') {
        size_t p = startPos + 1;
        while (p < src.size()) {
            char c = src[p];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
                c == '/' || c == '[' || c == ']' || c == '<' || c == '>' ||
                c == '(' || c == ')' || c == '{' || c == '}' || c == '%') {
                break;
            }
            p++;
        }
        outRaw = src.substr(startPos, p - startPos);
        outEndPos = p;
        return true;
    }
    return false;
}

static std::string_view StripPdfObjHeader(std::string_view objStr) {
    size_t p = 0;
    auto skipWs = [&]() {
        while (p < objStr.size() && (objStr[p] == ' ' || objStr[p] == '\t' || objStr[p] == '\r' || objStr[p] == '\n')) {
            p++;
        }
    };
    skipWs();
    size_t startObj = p;
    if (p < objStr.size() && isdigit((unsigned char)objStr[p])) {
        while (p < objStr.size() && isdigit((unsigned char)objStr[p])) p++;
        skipWs();
        if (p < objStr.size() && isdigit((unsigned char)objStr[p])) {
            while (p < objStr.size() && isdigit((unsigned char)objStr[p])) p++;
            skipWs();
            if (p + 3 <= objStr.size() && objStr.compare(p, 3, "obj") == 0) {
                size_t afterObj = p + 3;
                if (afterObj == objStr.size() || objStr[afterObj] == ' ' || objStr[afterObj] == '\t' ||
                    objStr[afterObj] == '\r' || objStr[afterObj] == '\n' ||
                    objStr[afterObj] == '<' || objStr[afterObj] == '[' ||
                    objStr[afterObj] == '(' || objStr[afterObj] == '/') {
                    p = afterObj;
                    skipWs();
                    return objStr.substr(p);
                }
            }
        }
    }
    return objStr.substr(startObj);
}

float PdfParser::GetPageHeightPoints(uint32_t pageIndex) const {
    if (pageIndex >= m_pageObjectNums.size()) return 792.0f;
    std::string pageDict = GetObjectString(m_pageObjectNums[pageIndex]);
    if (pageDict.empty()) return 792.0f;

    float x0 = 0.0f, y0 = 0.0f, x1 = 612.0f, y1 = 792.0f;
    auto parseBox = [](const std::string& dict, const std::string& key, float& rx0, float& ry0, float& rx1, float& ry1) -> bool {
        size_t valPos = 0;
        if (FindDictKeyPos(dict, key, valPos) && dict[valPos] == '[') {
            size_t b2 = dict.find(']', valPos);
            if (b2 != std::string::npos) {
                std::string mbStr = dict.substr(valPos + 1, b2 - valPos - 1);
                std::stringstream ss(mbStr);
                float a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;
                if (ss >> a >> b >> c >> d) {
                    rx0 = (std::min)(a, c);
                    ry0 = (std::min)(b, d);
                    rx1 = (std::max)(a, c);
                    ry1 = (std::max)(b, d);
                    return true;
                }
            }
        }
        return false;
    };

    WalkPageHierarchy(pageDict, [&](const std::string& dict) {
        return parseBox(dict, "/CropBox", x0, y0, x1, y1) || parseBox(dict, "/MediaBox", x0, y0, x1, y1);
    });

    float boxW = (std::max)(1.0f, x1 - x0);
    float boxH = (std::max)(1.0f, y1 - y0);

    int rotate = 0;
    WalkPageHierarchy(pageDict, [&](const std::string& dict) {
        size_t valPos = 0;
        if (FindDictKeyPos(dict, "/Rotate", valPos)) {
            char* endPtr = nullptr;
            long r = strtol(dict.c_str() + valPos, &endPtr, 10);
            if (endPtr != dict.c_str() + valPos) {
                rotate = ((int)r % 360 + 360) % 360;
                return true;
            }
        }
        return false;
    });

    return (rotate == 90 || rotate == 270) ? boxW : boxH;
}

bool PdfParser::ParseDestArray(
    const std::string& destStr,
    uint32_t& outPageIndex,
    float& outTopDip
) const {
    outPageIndex = 0;
    outTopDip = -1.0f;
    size_t start = destStr.find('[');
    if (start == std::string::npos) return false;
    size_t end = destStr.find(']', start);
    if (end == std::string::npos) return false;

    std::string rawInner = destStr.substr(start + 1, end - start - 1);
    // Normalize token boundaries around '/' so compact forms like "3 0 R/XYZ 0 540 0" split cleanly
    std::string inner;
    inner.reserve(rawInner.size() + 8);
    for (char c : rawInner) {
        if (c == '/') inner.push_back(' ');
        inner.push_back(c);
    }

    auto isAllDigits = [](const std::string& s) -> bool {
        if (s.empty()) return false;
        for (unsigned char ch : s) {
            if (!isdigit(ch)) return false;
        }
        return true;
    };

    std::stringstream ss(inner);
    std::string firstTok;
    if (!(ss >> firstTok) || !isAllDigits(firstTok)) return false;
    uint32_t pageVal = (uint32_t)strtoul(firstTok.c_str(), nullptr, 10);

    std::string fitType;
    std::string tok2;
    if (ss >> tok2) {
        if (isAllDigits(tok2)) {
            std::string tok3;
            if (ss >> tok3 && tok3 == "R") {
                auto it = std::find(m_pageObjectNums.begin(), m_pageObjectNums.end(), pageVal);
                if (it == m_pageObjectNums.end()) return false;
                outPageIndex = static_cast<uint32_t>(std::distance(m_pageObjectNums.begin(), it));
                ss >> fitType;
            } else {
                return false;
            }
        } else if (tok2 == "R") {
            auto it = std::find(m_pageObjectNums.begin(), m_pageObjectNums.end(), pageVal);
            if (it == m_pageObjectNums.end()) return false;
            outPageIndex = static_cast<uint32_t>(std::distance(m_pageObjectNums.begin(), it));
            ss >> fitType;
        } else {
            if (pageVal >= m_pageObjectNums.size()) return false;
            outPageIndex = pageVal;
            fitType = tok2;
        }
    } else {
        if (pageVal >= m_pageObjectNums.size()) return false;
        outPageIndex = pageVal;
    }

    auto convertTopPtToDip = [&](const std::string& yStr) {
        if (yStr.empty() || yStr == "null") return;
        char* endPtr = nullptr;
        float topPt = (float)strtod(yStr.c_str(), &endPtr);
        if (endPtr != yStr.c_str()) {
            float pageH = GetPageHeightPoints(outPageIndex);
            outTopDip = (pageH > 0.0f) ? (std::max)(0.0f, (pageH - topPt) * PDF_POINT_TO_DIP) : -1.0f;
        }
    };

    if (fitType == "/XYZ") {
        std::string xStr, yStr;
        if (ss >> xStr >> yStr) {
            convertTopPtToDip(yStr);
        }
    } else if (fitType == "/FitH" || fitType == "/FitBH") {
        std::string yStr;
        if (ss >> yStr) {
            convertTopPtToDip(yStr);
        }
    }
    return true;
}

bool PdfParser::ResolveNamedDest(
    const std::string& destName,
    uint32_t& outPageIndex,
    float& outTopDip
) const {
    if (!IsLoaded() || m_isEncrypted || m_rootObjNum == 0 || destName.empty()) return false;
    std::string rootDict = GetObjectString(m_rootObjNum);
    if (rootDict.empty()) return false;

    auto resolveDestObject = [&](const std::string& rawObjStr) -> bool {
        std::string_view body = StripPdfObjHeader(rawObjStr);
        if (body.empty()) return false;
        if (body[0] == '[') {
            return ParseDestArray(std::string(body), outPageIndex, outTopDip);
        }
        if (body.find("<<") != std::string_view::npos) {
            return ResolveDestValue(std::string(body), "/D", outPageIndex, outTopDip);
        }
        return false;
    };

    // 1. PDF 1.1 /Root -> /Dests dictionary
    std::string destsDict = ResolveDict(rootDict, "/Dests");
    if (!destsDict.empty()) {
        std::string lookupKey = "/" + destName;
        size_t valPos = 0;
        if (FindDictKeyPos(destsDict, lookupKey, valPos)) {
            if (destsDict[valPos] == '[') {
                if (ParseDestArray(destsDict.substr(valPos), outPageIndex, outTopDip)) return true;
            } else if (destsDict[valPos] == '<' && valPos + 1 < destsDict.size() && destsDict[valPos + 1] == '<') {
                if (ResolveDestValue(destsDict.substr(valPos), "/D", outPageIndex, outTopDip)) return true;
            } else {
                uint32_t refObj = 0;
                if (FindIndirectRef(destsDict, lookupKey, refObj) && refObj > 0) {
                    if (resolveDestObject(GetObjectString(refObj))) return true;
                }
            }
        }
    }

    // 2. PDF 1.2+ /Root -> /Names -> /Dests name tree
    std::string namesDict = ResolveDict(rootDict, "/Names");
    if (namesDict.empty()) return false;
    std::string destTreeDict = ResolveDict(namesDict, "/Dests");
    if (destTreeDict.empty()) return false;

    std::vector<uint32_t> visitedNodes;
    auto insertUnique = [](std::vector<uint32_t>& vec, uint32_t val) -> bool {
        auto it = std::lower_bound(vec.begin(), vec.end(), val);
        if (it != vec.end() && *it == val) return false;
        vec.insert(it, val);
        return true;
    };
    auto searchNameTree = [&](auto& self, const std::string& nodeDict, int depth) -> bool {
        if (depth > 16 || nodeDict.empty()) return false;

        // Check /Limits optimization when present
        size_t limPos = 0;
        if (FindDictKeyPos(nodeDict, "/Limits", limPos) && nodeDict[limPos] == '[') {
            size_t p = limPos + 1;
            std::string minRaw, maxRaw;
            size_t nextP = p;
            while (p < nodeDict.size() && (nodeDict[p] == ' ' || nodeDict[p] == '\t' || nodeDict[p] == '\r' || nodeDict[p] == '\n')) p++;
            if (ReadBalancedPdfStringOrName(nodeDict, p, minRaw, nextP)) {
                p = nextP;
                while (p < nodeDict.size() && (nodeDict[p] == ' ' || nodeDict[p] == '\t' || nodeDict[p] == '\r' || nodeDict[p] == '\n')) p++;
                if (ReadBalancedPdfStringOrName(nodeDict, p, maxRaw, nextP)) {
                    std::string minKey = UnescapePdfLiteralString(minRaw);
                    std::string maxKey = UnescapePdfLiteralString(maxRaw);
                    if (destName < minKey || destName > maxKey) {
                        return false;
                    }
                }
            }
        }

        // Leaf node: /Names [ (key1) val1 (key2) val2 ... ]
        size_t arrPos = 0;
        if (FindDictKeyPos(nodeDict, "/Names", arrPos)) {
            std::string arrContainer;
            size_t startIdx = 0;
            if (nodeDict[arrPos] == '[') {
                arrContainer = nodeDict;
                startIdx = arrPos + 1;
            } else {
                uint32_t arrObj = 0;
                if (FindIndirectRef(nodeDict, "/Names", arrObj) && arrObj > 0) {
                    arrContainer = GetObjectString(arrObj);
                    size_t b = arrContainer.find('[');
                    if (b != std::string::npos) startIdx = b + 1;
                    else arrContainer.clear();
                }
            }

            if (!arrContainer.empty()) {
                size_t p = startIdx;
                while (p < arrContainer.size()) {
                    while (p < arrContainer.size() && (arrContainer[p] == ' ' || arrContainer[p] == '\t' || arrContainer[p] == '\r' || arrContainer[p] == '\n')) p++;
                    if (p >= arrContainer.size() || arrContainer[p] == ']') break;

                    std::string keyRaw;
                    size_t afterKey = p;
                    if (!ReadBalancedPdfStringOrName(arrContainer, p, keyRaw, afterKey)) break;
                    std::string keyDecoded = UnescapePdfLiteralString(keyRaw);

                    p = afterKey;
                    while (p < arrContainer.size() && (arrContainer[p] == ' ' || arrContainer[p] == '\t' || arrContainer[p] == '\r' || arrContainer[p] == '\n')) p++;
                    if (p >= arrContainer.size() || arrContainer[p] == ']') break;

                    bool match = (keyDecoded == destName);
                    if (arrContainer[p] == '[') {
                        size_t bEnd = arrContainer.find(']', p);
                        if (bEnd == std::string::npos) break;
                        if (match && ParseDestArray(arrContainer.substr(p, bEnd - p + 1), outPageIndex, outTopDip)) {
                            return true;
                        }
                        p = bEnd + 1;
                    } else if (arrContainer.compare(p, 2, "<<") == 0) {
                        size_t j = p + 2;
                        int dDepth = 1;
                        while (j + 1 < arrContainer.size() && dDepth > 0) {
                            if (arrContainer.compare(j, 2, "<<") == 0) { dDepth++; j += 2; }
                            else if (arrContainer.compare(j, 2, ">>") == 0) { dDepth--; j += 2; }
                            else j++;
                        }
                        if (dDepth != 0) break;
                        if (match && ResolveDestValue(arrContainer.substr(p, j - p), "/D", outPageIndex, outTopDip)) {
                            return true;
                        }
                        p = j;
                    } else {
                        std::stringstream rss(arrContainer.substr(p));
                        uint32_t refNum = 0, genNum = 0;
                        std::string rTok;
                        if (rss >> refNum >> genNum >> rTok && rTok == "R") {
                            std::streamoff consumed = rss.tellg();
                            p = (consumed > 0) ? (p + (size_t)consumed) : arrContainer.size();
                            if (match && resolveDestObject(GetObjectString(refNum))) {
                                return true;
                            }
                        } else {
                            break;
                        }
                    }
                }
            }
        }

        // Intermediate node: /Kids [ obj1 0 R obj2 0 R ... ]
        size_t kidsPos = 0;
        if (FindDictKeyPos(nodeDict, "/Kids", kidsPos)) {
            std::string kidsStr;
            if (nodeDict[kidsPos] == '[') {
                size_t kEnd = nodeDict.find(']', kidsPos);
                if (kEnd != std::string::npos) kidsStr = nodeDict.substr(kidsPos + 1, kEnd - kidsPos - 1);
            } else {
                uint32_t kidsObj = 0;
                if (FindIndirectRef(nodeDict, "/Kids", kidsObj) && kidsObj > 0) {
                    std::string ko = GetObjectString(kidsObj);
                    size_t b1 = ko.find('[');
                    size_t b2 = ko.rfind(']');
                    if (b1 != std::string::npos && b2 != std::string::npos && b2 > b1) {
                        kidsStr = ko.substr(b1 + 1, b2 - b1 - 1);
                    }
                }
            }
            if (!kidsStr.empty()) {
                std::stringstream kss(kidsStr);
                uint32_t kNum = 0, kGen = 0;
                std::string rTok;
                while (kss >> kNum >> kGen >> rTok) {
                    if (rTok == "R" && kNum > 0 && insertUnique(visitedNodes, kNum)) {
                        if (self(self, GetObjectString(kNum), depth + 1)) return true;
                    }
                }
            }
        }
        return false;
    };

    return searchNameTree(searchNameTree, destTreeDict, 0);
}

bool PdfParser::ResolveDestValue(
    const std::string& dictStr,
    const std::string& key,
    uint32_t& outPageIndex,
    float& outTopDip
) const {
    outPageIndex = 0;
    outTopDip = -1.0f;
    size_t valPos = 0;
    if (!FindDictKeyPos(dictStr, key, valPos)) return false;

    char ch = dictStr[valPos];
    if (ch == '[') {
        return ParseDestArray(dictStr.substr(valPos), outPageIndex, outTopDip);
    }
    if (ch == '(' || (ch == '<' && valPos + 1 < dictStr.size() && dictStr[valPos + 1] != '<') || ch == '/') {
        std::string rawDest;
        size_t endPos = valPos;
        if (ReadBalancedPdfStringOrName(dictStr, valPos, rawDest, endPos)) {
            std::string decodedName = UnescapePdfLiteralString(rawDest);
            return ResolveNamedDest(decodedName, outPageIndex, outTopDip);
        }
        return false;
    }

    uint32_t destObj = 0;
    if (FindIndirectRef(dictStr, key, destObj) && destObj > 0) {
        std::string rawObj = GetObjectString(destObj);
        std::string_view bodyView = StripPdfObjHeader(rawObj);
        if (bodyView.empty()) return false;
        std::string objStr(bodyView);
        if (objStr[0] == '[') {
            return ParseDestArray(objStr, outPageIndex, outTopDip);
        }
        if (objStr.compare(0, 2, "<<") == 0) {
            return ResolveDestValue(objStr, "/D", outPageIndex, outTopDip);
        }
        std::string rawDest;
        size_t endPos = 0;
        if (ReadBalancedPdfStringOrName(objStr, 0, rawDest, endPos)) {
            return ResolveNamedDest(UnescapePdfLiteralString(rawDest), outPageIndex, outTopDip);
        }
    }
    return false;
}

void PdfParser::ExtractPageLinks(
    const std::string& pageDict,
    float cropX0,
    float cropY0,
    float cropW,
    float cropH,
    int rotate,
    std::vector<PdfLink>& outLinks
) const {
    size_t annotsPos = pageDict.find("/Annots");
    if (annotsPos == std::string::npos) return;

    size_t p = annotsPos + 7;
    while (p < pageDict.size() && (pageDict[p] == ' ' || pageDict[p] == '\t' || pageDict[p] == '\r' || pageDict[p] == '\n')) p++;
    if (p >= pageDict.size()) return;

    std::vector<std::string> annotDicts;

    if (pageDict[p] == '[') {
        size_t bStart = p;
        size_t bEnd = bStart + 1;
        int depth = 1;
        while (bEnd < pageDict.size() && depth > 0) {
            if (pageDict[bEnd] == '[') depth++;
            else if (pageDict[bEnd] == ']') depth--;
            bEnd++;
        }
        std::string arrContent = pageDict.substr(bStart + 1, (bEnd > bStart + 1 ? bEnd - bStart - 2 : 0));

        std::stringstream ss(arrContent);
        uint32_t objNum = 0;
        std::string rTok;
        while (ss >> objNum >> rTok) {
            if (rTok == "0" || rTok == "R") {
                if (rTok == "0") ss >> rTok;
                std::string aStr = GetObjectString(objNum);
                if (!aStr.empty()) {
                    annotDicts.push_back(std::move(aStr));
                }
            }
        }

        size_t i = 0;
        while ((i = arrContent.find("<<", i)) != std::string::npos) {
            size_t j = i + 2;
            int dictDepth = 1;
            while (j + 1 < arrContent.size() && dictDepth > 0) {
                if (arrContent.compare(j, 2, "<<") == 0) { dictDepth++; j += 2; }
                else if (arrContent.compare(j, 2, ">>") == 0) { dictDepth--; j += 2; }
                else j++;
            }
            if (dictDepth == 0) {
                annotDicts.push_back(arrContent.substr(i, j - i));
                i = j;
            } else {
                break;
            }
        }
    } else if (pageDict[p] >= '0' && pageDict[p] <= '9') {
        uint32_t annotsObj = 0;
        if (FindIndirectRef(pageDict.substr(annotsPos), "/Annots", annotsObj) && annotsObj > 0) {
            std::string arrObj = GetObjectString(annotsObj);
            size_t bStart = arrObj.find('[');
            size_t bEnd = arrObj.rfind(']');
            if (bStart != std::string::npos && bEnd != std::string::npos && bEnd > bStart) {
                std::string arrContent = arrObj.substr(bStart + 1, bEnd - bStart - 1);
                std::stringstream ss(arrContent);
                uint32_t objNum = 0;
                std::string rTok;
                while (ss >> objNum >> rTok) {
                    if (rTok == "0" || rTok == "R") {
                        if (rTok == "0") ss >> rTok;
                        std::string aStr = GetObjectString(objNum);
                        if (!aStr.empty()) {
                            annotDicts.push_back(std::move(aStr));
                        }
                    }
                }
            }
        }
    }

    for (const auto& aDict : annotDicts) {
        if (aDict.find("/Link") == std::string::npos) continue;

        size_t rPos = aDict.find("/Rect");
        if (rPos == std::string::npos) continue;
        size_t b1 = aDict.find('[', rPos);
        size_t b2 = aDict.find(']', b1);
        if (b1 == std::string::npos || b2 == std::string::npos) continue;

        std::string rStr = aDict.substr(b1 + 1, b2 - b1 - 1);
        std::stringstream rss(rStr);
        float rx0 = 0, ry0 = 0, rx1 = 0, ry1 = 0;
        if (!(rss >> rx0 >> ry0 >> rx1 >> ry1)) continue;
        if (std::abs(rx1 - rx0) < 0.5f || std::abs(ry1 - ry0) < 0.5f) continue;

        D2D1_RECT_F dipRect = PdfRectToPageDip(rx0, ry0, rx1, ry1, cropX0, cropY0, cropW, cropH, rotate);

        std::string aAction = ResolveDict(aDict, "/A");
        if (!aAction.empty()) {
            if (aAction.find("/URI") != std::string::npos) {
                std::string rawUri = ExtractDictRawValue(aAction, "/URI");
                if (rawUri.empty()) {
                    uint32_t uriObj = 0;
                    if (FindIndirectRef(aAction, "/URI", uriObj)) {
                        rawUri = GetObjectString(uriObj);
                    }
                }
                std::wstring uri = DecodePdfMetadataString(rawUri);
                if (uri != L"\u2014" && !uri.empty()) {
                    if (IsSafeExternalUri(uri)) {
                        outLinks.push_back({ PdfLinkType::ExternalUri, dipRect, uri, 0, -1.0f, false });
                        continue;
                    } else if (uri.rfind(L"www.", 0) == 0) {
                        uri = L"https://" + uri;
                        if (IsSafeExternalUri(uri)) {
                            outLinks.push_back({ PdfLinkType::ExternalUri, dipRect, uri, 0, -1.0f, false });
                            continue;
                        }
                    }
                }
            } else if (aAction.find("/GoTo") != std::string::npos) {
                uint32_t destPage = 0;
                float destTop = -1.0f;
                if (ResolveDestValue(aAction, "/D", destPage, destTop)) {
                    outLinks.push_back({ PdfLinkType::InternalPage, dipRect, L"", destPage, destTop, false });
                    continue;
                }
            }
        }

        uint32_t destPage = 0;
        float destTop = -1.0f;
        if (ResolveDestValue(aDict, "/Dest", destPage, destTop)) {
            outLinks.push_back({ PdfLinkType::InternalPage, dipRect, L"", destPage, destTop, false });
            continue;
        }
    }
}

bool PdfParser::IsSafeExternalUri(std::wstring_view uri) {
    if (uri.size() < 5 || uri.size() > 2048) return false;
    for (wchar_t ch : uri) {
        if (ch < 32 || ch == 127) return false;
    }
    auto startsWithCI = [](std::wstring_view str, std::wstring_view prefix) {
        if (str.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i) {
            if (towlower(str[i]) != towlower(prefix[i])) return false;
        }
        return true;
    };
    if (startsWithCI(uri, L"https://") || startsWithCI(uri, L"http://")) {
        return true;
    }
    if (startsWithCI(uri, L"mailto:")) {
        // Block dangerous mailto parameters (attach=, attachment=) per SEC-15
        std::wstring lower;
        lower.reserve(uri.size());
        for (wchar_t c : uri) {
            lower.push_back(towlower(c));
        }
        if (lower.find(L"attach=") != std::wstring::npos ||
            lower.find(L"attachment=") != std::wstring::npos) {
            return false;
        }
        return true;
    }
    return false;
}

void PdfParser::DetectPlaintextLinks(PdfPageText& pageText) {
    if (pageText.fullText.empty() || pageText.chars.empty() || pageText.fullText.size() != pageText.chars.size()) {
        return;
    }

    const std::wstring& text = pageText.fullText;
    size_t n = text.size();
    size_t i = 0;

    auto isUrlChar = [](wchar_t c) {
        if (c <= 32 || c >= 127) return false;
        return c != L'<' && c != L'>' && c != L'"' && c != L'\'' && c != L'`' &&
               c != L'[' && c != L']' && c != L'{' && c != L'}';
    };

    auto isWordBoundary = [](wchar_t c) {
        return c <= 32 || c == L'(' || c == L'[' || c == L'"' || c == L'\'' || c == L'<';
    };

    auto startsWithCIAt = [&](size_t pos, std::wstring_view prefix) {
        if (pos + prefix.size() > n) return false;
        for (size_t k = 0; k < prefix.size(); ++k) {
            if (towlower(text[pos + k]) != towlower(prefix[k])) return false;
        }
        return true;
    };

    while (i < n) {
        if (i > 0 && !isWordBoundary(text[i - 1])) {
            i++;
            continue;
        }

        size_t matchStart = i;
        bool isHttp = startsWithCIAt(i, L"https://") || startsWithCIAt(i, L"http://");
        bool isWww = startsWithCIAt(i, L"www.");
        bool isMailto = startsWithCIAt(i, L"mailto:");
        bool isCandidate = isHttp || isWww || isMailto;

        if (!isCandidate) {
            size_t atPos = text.find(L'@', i);
            if (atPos != std::string::npos && atPos > i && atPos - i < 64) {
                bool validLocal = true;
                for (size_t k = i; k < atPos; ++k) {
                    wchar_t c = text[k];
                    if (!(iswalnum(c) || c == L'.' || c == L'_' || c == L'-' || c == L'+')) {
                        validLocal = false;
                        break;
                    }
                }
                if (validLocal && atPos + 4 < n) {
                    size_t dotPos = text.find(L'.', atPos);
                    if (dotPos != std::string::npos && dotPos > atPos + 1 && dotPos + 2 < n) {
                        isCandidate = true;
                    }
                }
            }
        }

        if (!isCandidate) {
            i++;
            continue;
        }

        size_t matchEnd = matchStart;
        while (matchEnd < n && isUrlChar(text[matchEnd])) {
            matchEnd++;
        }

        while (matchEnd > matchStart) {
            wchar_t last = text[matchEnd - 1];
            if (last == L'.' || last == L',' || last == L';' || last == L':' || last == L'!' || last == L'?' || last == L'\'' || last == L'"') {
                matchEnd--;
            } else if (last == L')') {
                size_t openCount = 0, closeCount = 0;
                for (size_t k = matchStart; k < matchEnd; ++k) {
                    if (text[k] == L'(') openCount++;
                    else if (text[k] == L')') closeCount++;
                }
                if (closeCount > openCount) {
                    matchEnd--;
                } else {
                    break;
                }
            } else {
                break;
            }
        }

        if (matchEnd > matchStart + 3) {
            std::wstring rawToken = text.substr(matchStart, matchEnd - matchStart);
            std::wstring normUri;
            if (isHttp || isMailto) {
                normUri = rawToken;
            } else if (isWww) {
                normUri = L"https://" + rawToken;
            } else if (rawToken.find(L'@') != std::wstring::npos) {
                normUri = L"mailto:" + rawToken;
            }

            if (IsSafeExternalUri(normUri)) {
                size_t segStart = matchStart;
                while (segStart < matchEnd) {
                    while (segStart < matchEnd && (pageText.chars[segStart].rect.right <= pageText.chars[segStart].rect.left || text[segStart] <= 32)) {
                        segStart++;
                    }
                    if (segStart >= matchEnd) break;

                    float lineTop = pageText.chars[segStart].rect.top;
                    float lineBot = pageText.chars[segStart].rect.bottom;
                    float lineLeft = pageText.chars[segStart].rect.left;
                    float lineRight = pageText.chars[segStart].rect.right;
                    size_t segEnd = segStart + 1;

                    while (segEnd < matchEnd) {
                        const auto& cr = pageText.chars[segEnd].rect;
                        if (cr.right > cr.left && text[segEnd] > 32) {
                            float charMidY = (cr.top + cr.bottom) * 0.5f;
                            float lineMidY = (lineTop + lineBot) * 0.5f;
                            if (std::abs(charMidY - lineMidY) > 8.0f) {
                                break;
                            }
                            lineLeft = (std::min)(lineLeft, cr.left);
                            lineRight = (std::max)(lineRight, cr.right);
                            lineTop = (std::min)(lineTop, cr.top);
                            lineBot = (std::max)(lineBot, cr.bottom);
                        }
                        segEnd++;
                    }

                    D2D1_RECT_F segRect = D2D1::RectF(lineLeft, lineTop, lineRight, lineBot);

                    bool alreadyCovered = false;
                    for (const auto& existing : pageText.links) {
                        float ix0 = (std::max)(segRect.left, existing.rect.left);
                        float iy0 = (std::max)(segRect.top, existing.rect.top);
                        float ix1 = (std::min)(segRect.right, existing.rect.right);
                        float iy1 = (std::min)(segRect.bottom, existing.rect.bottom);
                        if (ix1 > ix0 && iy1 > iy0) {
                            float interArea = (ix1 - ix0) * (iy1 - iy0);
                            float segArea = (segRect.right - segRect.left) * (segRect.bottom - segRect.top);
                            if (segArea > 0.0f && (interArea / segArea) > 0.4f) {
                                alreadyCovered = true;
                                break;
                            }
                        }
                    }

                    if (!alreadyCovered && (segRect.right - segRect.left > 4.0f) && (segRect.bottom - segRect.top > 4.0f)) {
                        pageText.links.push_back({ PdfLinkType::ExternalUri, segRect, normUri, 0, -1.0f, true });
                    }
                    segStart = segEnd;
                }
            }
            i = matchEnd;
            continue;
        }
        i++;
    }
}

bool PdfParser::QuickCheckFileEncrypted(const std::wstring& filePath) {
    HANDLE hFile = CreateFileW(
        filePath.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER liSize;
    if (!GetFileSizeEx(hFile, &liSize) || liSize.QuadPart < 32) {
        CloseHandle(hFile);
        return false;
    }

    constexpr DWORD BUF_SIZE = 16384;
    char buffer[BUF_SIZE];
    DWORD bytesRead = 0;

    DWORD toRead = (liSize.QuadPart < (LONGLONG)BUF_SIZE) ? (DWORD)liSize.QuadPart : BUF_SIZE;
    LARGE_INTEGER offset;
    offset.QuadPart = liSize.QuadPart - (LONGLONG)toRead;
    SetFilePointerEx(hFile, offset, nullptr, FILE_BEGIN);

    if (ReadFile(hFile, buffer, toRead, &bytesRead, nullptr) && bytesRead > 0) {
        std::string_view tail(buffer, bytesRead);
        size_t pos = tail.find("/Encrypt");
        while (pos != std::string_view::npos) {
            size_t afterEnc = pos + 8;
            if (afterEnc >= tail.size() || !std::isalpha((unsigned char)tail[afterEnc])) {
                CloseHandle(hFile);
                return true;
            }
            pos = tail.find("/Encrypt", pos + 8);
        }
    }

    offset.QuadPart = 0;
    SetFilePointerEx(hFile, offset, nullptr, FILE_BEGIN);
    DWORD headRead = (liSize.QuadPart < 4096) ? (DWORD)liSize.QuadPart : 4096;
    if (ReadFile(hFile, buffer, headRead, &bytesRead, nullptr) && bytesRead > 0) {
        std::string_view head(buffer, bytesRead);
        size_t pos = head.find("/Encrypt");
        while (pos != std::string_view::npos) {
            size_t afterEnc = pos + 8;
            if (afterEnc >= head.size() || !std::isalpha((unsigned char)head[afterEnc])) {
                CloseHandle(hFile);
                return true;
            }
            pos = head.find("/Encrypt", pos + 8);
        }
    }

    CloseHandle(hFile);
    return false;
}

bool PdfParser::ExtractMetadata(PdfMetadata& outMetadata) const {
    outMetadata.isEncrypted = m_isEncrypted;
    outMetadata.pdfFormat = L"PDF " + std::wstring(m_pdfVersion.begin(), m_pdfVersion.end());
    if (m_isEncrypted) {
        return true;
    }

    std::string infoDict;
    if (m_infoObjNum > 0) {
        infoDict = GetObjectString(m_infoObjNum);
    }

    if (infoDict.empty()) {
        size_t pos = m_bufferView.rfind("/Info");
        if (pos != std::string_view::npos) {
            size_t b1 = m_bufferView.find("<<", pos);
            size_t b2 = m_bufferView.find(">>", b1);
            if (b1 != std::string_view::npos && b2 != std::string_view::npos && b2 > b1 && (b2 - b1) < 4096) {
                infoDict = std::string(m_bufferView.substr(b1, b2 - b1 + 2));
            }
        }
    }

    if (!infoDict.empty()) {
        std::string rawTitle = ExtractDictRawValue(infoDict, "/Title");
        std::string rawAuthor = ExtractDictRawValue(infoDict, "/Author");
        std::string rawSubject = ExtractDictRawValue(infoDict, "/Subject");
        std::string rawKeywords = ExtractDictRawValue(infoDict, "/Keywords");
        std::string rawCreator = ExtractDictRawValue(infoDict, "/Creator");
        std::string rawProducer = ExtractDictRawValue(infoDict, "/Producer");
        std::string rawCreationDate = ExtractDictRawValue(infoDict, "/CreationDate");
        std::string rawModDate = ExtractDictRawValue(infoDict, "/ModDate");

        if (!rawTitle.empty()) outMetadata.title = DecodePdfMetadataString(rawTitle);
        if (!rawAuthor.empty()) outMetadata.author = DecodePdfMetadataString(rawAuthor);
        if (!rawSubject.empty()) outMetadata.subject = DecodePdfMetadataString(rawSubject);
        if (!rawKeywords.empty()) outMetadata.keywords = DecodePdfMetadataString(rawKeywords);
        if (!rawCreator.empty()) outMetadata.creator = DecodePdfMetadataString(rawCreator);
        if (!rawProducer.empty()) outMetadata.producer = DecodePdfMetadataString(rawProducer);

        if (!rawCreationDate.empty()) {
            std::wstring decDate = DecodePdfMetadataString(rawCreationDate);
            outMetadata.creationDate = FormatPdfDateWithSystemSettings(decDate);
        }
        if (!rawModDate.empty()) {
            std::wstring decDate = DecodePdfMetadataString(rawModDate);
            outMetadata.modDate = FormatPdfDateWithSystemSettings(decDate);
        }
    }

    return true;
}

bool PdfParser::ExtractBookmarks(std::vector<PdfOutlineItem>& outItems) const {
    outItems.clear();
    if (!IsLoaded() || m_isEncrypted || m_rootObjNum == 0) return false;

    std::string rootDict = GetObjectString(m_rootObjNum);
    if (rootDict.empty()) return false;

    uint32_t outlinesObj = 0;
    std::string outlinesDict;
    if (FindIndirectRef(rootDict, "/Outlines", outlinesObj) && outlinesObj > 0) {
        outlinesDict = GetObjectString(outlinesObj);
    } else {
        outlinesDict = ResolveDict(rootDict, "/Outlines");
    }
    if (outlinesDict.empty()) return false;

    uint32_t firstObj = 0;
    if (!FindIndirectRef(outlinesDict, "/First", firstObj) || firstObj == 0) {
        return true; // /Outlines dictionary exists, just empty
    }

    constexpr int kMaxDepth = 16;
    constexpr size_t kMaxNodes = 4096;
    std::vector<uint32_t> visitedObjs;
    auto insertUnique = [](std::vector<uint32_t>& vec, uint32_t val) -> bool {
        auto it = std::lower_bound(vec.begin(), vec.end(), val);
        if (it != vec.end() && *it == val) return false;
        vec.insert(it, val);
        return true;
    };

    auto sanitizeTitle = [](std::wstring& s) {
        for (wchar_t& ch : s) {
            if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
        }
        size_t first = s.find_first_not_of(L" ");
        if (first == std::wstring::npos) {
            s.clear();
            return;
        }
        size_t last = s.find_last_not_of(L" ");
        s = s.substr(first, last - first + 1);
    };

    auto walkSiblings = [&](auto& self, uint32_t curObj, int depth, int parentIndex) -> void {
        while (curObj > 0 && outItems.size() < kMaxNodes && depth <= kMaxDepth) {
            if (!insertUnique(visitedObjs, curObj)) break; // Cycle guard (SEC-11)

            std::string nodeDict = GetObjectString(curObj);
            if (nodeDict.empty()) break;

            PdfOutlineItem item;
            item.depth = depth;
            item.parentIndex = parentIndex;

            // 1. Extract and decode /Title (direct or indirect)
            std::string rawTitle = ExtractDictRawValue(nodeDict, "/Title");
            if (rawTitle.empty()) {
                uint32_t titleObj = 0;
                if (FindIndirectRef(nodeDict, "/Title", titleObj) && titleObj > 0) {
                    std::string tObjRaw = GetObjectString(titleObj);
                    std::string tObjStr(StripPdfObjHeader(tObjRaw));
                    size_t endP = 0;
                    ReadBalancedPdfStringOrName(tObjStr, 0, rawTitle, endP);
                }
            }
            if (!rawTitle.empty()) {
                item.title = DecodePdfMetadataString(rawTitle);
                if (item.title == L"\u2014") item.title.clear();
                sanitizeTitle(item.title);
            }

            // 2. Check /Count sign for initial collapsed state (ISO 32000-1 §12.3.3)
            size_t countPos = 0;
            if (FindDictKeyPos(nodeDict, "/Count", countPos)) {
                char* endPtr = nullptr;
                long cnt = strtol(nodeDict.c_str() + countPos, &endPtr, 10);
                if (endPtr != nodeDict.c_str() + countPos && cnt < 0) {
                    item.expanded = false;
                }
            }

            // 3. Resolve destination from /Dest or /A (/S /GoTo -> /D)
            uint32_t destPage = 0;
            float destTop = -1.0f;
            if (ResolveDestValue(nodeDict, "/Dest", destPage, destTop)) {
                item.targetPage = destPage;
                item.targetTopDip = destTop;
                item.hasValidTarget = true;
            } else {
                std::string aDict = ResolveDict(nodeDict, "/A");
                if (!aDict.empty() && aDict.find("/GoTo") != std::string::npos) {
                    if (ResolveDestValue(aDict, "/D", destPage, destTop)) {
                        item.targetPage = destPage;
                        item.targetTopDip = destTop;
                        item.hasValidTarget = true;
                    }
                }
            }

            // 4. Check children & emit node if meaningful
            uint32_t childObj = 0;
            bool hasChildRef = FindIndirectRef(nodeDict, "/First", childObj) && childObj > 0;
            if (!item.title.empty() || item.hasValidTarget || hasChildRef) {
                if (item.title.empty()) item.title = L"Untitled";
                int itemIndex = (int)outItems.size();
                outItems.push_back(std::move(item));

                if (hasChildRef && depth + 1 <= kMaxDepth && outItems.size() < kMaxNodes) {
                    size_t beforeChildren = outItems.size();
                    self(self, childObj, depth + 1, itemIndex);
                    if (outItems.size() > beforeChildren) {
                        outItems[itemIndex].hasChildren = true;
                    }
                }
            }

            uint32_t nextObj = 0;
            if (!FindIndirectRef(nodeDict, "/Next", nextObj) || nextObj == 0) break;
            curObj = nextObj;
        }
    };

    walkSiblings(walkSiblings, firstObj, 0, -1);
    return true;
}

std::map<uint32_t, std::wstring> PdfParser::ParseToUnicodeCMap(const std::vector<uint8_t>& streamData) const {
    std::map<uint32_t, std::wstring> cmap;
    if (streamData.empty()) return cmap;

    std::string s((const char*)streamData.data(), streamData.size());

    auto parseHexToWString = [](const std::string& hex) -> std::wstring {
        std::wstring res;
        for (size_t i = 0; i + 3 < hex.size(); i += 4) {
            uint32_t val = (uint32_t)strtoul(hex.substr(i, 4).c_str(), nullptr, 16);
            res.push_back((wchar_t)val);
        }
        if (res.empty() && !hex.empty()) {
            uint32_t val = (uint32_t)strtoul(hex.c_str(), nullptr, 16);
            res.push_back((wchar_t)val);
        }
        return res;
    };

    // 1. Parse beginbfchar ... endbfchar
    size_t pos = 0;
    while ((pos = s.find("beginbfchar", pos)) != std::string::npos) {
        size_t endPos = s.find("endbfchar", pos);
        if (endPos == std::string::npos) break;

        size_t cur = pos + 11;
        while (cur < endPos) {
            size_t k1 = s.find('<', cur);
            if (k1 == std::string::npos || k1 >= endPos) break;
            size_t k2 = s.find('>', k1);
            if (k2 == std::string::npos || k2 >= endPos) break;

            size_t v1 = s.find('<', k2);
            if (v1 == std::string::npos || v1 >= endPos) break;
            size_t v2 = s.find('>', v1);
            if (v2 == std::string::npos || v2 >= endPos) break;

            uint32_t srcCode = (uint32_t)strtoul(s.substr(k1 + 1, k2 - k1 - 1).c_str(), nullptr, 16);
            std::string hexDst = s.substr(v1 + 1, v2 - v1 - 1);
            cmap[srcCode] = parseHexToWString(hexDst);

            cur = v2 + 1;
        }
        pos = endPos + 9;
    }

    // 2. Parse beginbfrange ... endbfrange
    pos = 0;
    while ((pos = s.find("beginbfrange", pos)) != std::string::npos) {
        size_t endPos = s.find("endbfrange", pos);
        if (endPos == std::string::npos) break;

        size_t cur = pos + 12;
        while (cur < endPos) {
            size_t k1 = s.find('<', cur);
            if (k1 == std::string::npos || k1 >= endPos) break;
            size_t k2 = s.find('>', k1);
            if (k2 == std::string::npos || k2 >= endPos) break;

            size_t k3 = s.find('<', k2);
            if (k3 == std::string::npos || k3 >= endPos) break;
            size_t k4 = s.find('>', k3);
            if (k4 == std::string::npos || k4 >= endPos) break;

            uint32_t startCode = (uint32_t)strtoul(s.substr(k1 + 1, k2 - k1 - 1).c_str(), nullptr, 16);
            uint32_t endCode = (uint32_t)strtoul(s.substr(k3 + 1, k4 - k3 - 1).c_str(), nullptr, 16);

            size_t afterK4 = s.find_first_not_of(" \t\r\n", k4 + 1);
            if (afterK4 != std::string::npos && afterK4 < endPos) {
                if (s[afterK4] == '<') {
                    size_t v2 = s.find('>', afterK4);
                    if (v2 != std::string::npos && v2 < endPos) {
                        std::string hexDst = s.substr(afterK4 + 1, v2 - afterK4 - 1);
                        uint32_t dstCode = (uint32_t)strtoul(hexDst.c_str(), nullptr, 16);
                        for (uint32_t code = startCode; code <= endCode && code <= startCode + 10000; ++code) {
                            cmap[code] = std::wstring(1, (wchar_t)(dstCode + (code - startCode)));
                        }
                        cur = v2 + 1;
                        continue;
                    }
                } else if (s[afterK4] == '[') {
                    size_t bEnd = s.find(']', afterK4);
                    if (bEnd != std::string::npos && bEnd < endPos) {
                        size_t bCur = afterK4 + 1;
                        uint32_t code = startCode;
                        while (bCur < bEnd && code <= endCode) {
                            size_t h1 = s.find('<', bCur);
                            if (h1 == std::string::npos || h1 >= bEnd) break;
                            size_t h2 = s.find('>', h1);
                            if (h2 == std::string::npos || h2 >= bEnd) break;
                            std::string hexDst = s.substr(h1 + 1, h2 - h1 - 1);
                            cmap[code++] = parseHexToWString(hexDst);
                            bCur = h2 + 1;
                        }
                        cur = bEnd + 1;
                        continue;
                    }
                }
            }

            cur = k4 + 1;
        }
        pos = endPos + 10;
    }

    return cmap;
}

std::string PdfParser::ResolvePageResources(const std::string& pageDict) const {
    std::string resDict;
    WalkPageHierarchy(pageDict, [this, &resDict](const std::string& dict) {
        uint32_t resObj = 0;
        if (FindIndirectRef(dict, "/Resources", resObj)) {
            resDict = GetObjectString(resObj);
            return true;
        }
        resDict = ResolveDict(dict, "/Resources");
        return !resDict.empty();
    });
    return resDict;
}

std::map<std::string, PdfFontInfo> PdfParser::ExtractPageFonts(const std::string& pageDict) const {
    std::map<std::string, PdfFontInfo> fonts;

    std::string resDict = ResolvePageResources(pageDict);
    if (resDict.empty()) return fonts;

    std::string fontDict;
    uint32_t fontDictObj = 0;
    if (FindIndirectRef(resDict, "/Font", fontDictObj)) {
        fontDict = GetObjectString(fontDictObj);
    } else {
        fontDict = ResolveDict(resDict, "/Font");
    }

    if (fontDict.empty()) return fonts;

    size_t pos = 0;
    while (pos < fontDict.size()) {
        size_t slash = fontDict.find('/', pos);
        if (slash == std::string::npos) break;

        size_t nameEnd = fontDict.find_first_of(" \t\r\n/<>[", slash + 1);
        if (nameEnd == std::string::npos) nameEnd = fontDict.size();

        std::string fKey = fontDict.substr(slash + 1, nameEnd - slash - 1);
        if (fKey.empty()) { pos = slash + 1; continue; }

        size_t valStart = fontDict.find_first_not_of(" \t\r\n", nameEnd);
        if (valStart == std::string::npos) break;

        std::string fontDef;
        if (fontDict[valStart] >= '0' && fontDict[valStart] <= '9') {
            char* endPtr = nullptr;
            uint32_t fObj = (uint32_t)strtoul(fontDict.c_str() + valStart, &endPtr, 10);
            if (fObj > 0) {
                fontDef = GetObjectString(fObj);
            }
            pos = (endPtr ? (endPtr - fontDict.c_str()) : valStart + 1);
        } else if (fontDict.compare(valStart, 2, "<<") == 0) {
            int depth = 0;
            size_t endDict = valStart;
            while (endDict < fontDict.size()) {
                if (fontDict.compare(endDict, 2, "<<") == 0) {
                    depth++;
                    endDict += 2;
                } else if (fontDict.compare(endDict, 2, ">>") == 0) {
                    depth--;
                    endDict += 2;
                    if (depth == 0) break;
                } else {
                    endDict++;
                }
            }
            if (depth == 0) {
                fontDef = fontDict.substr(valStart, endDict - valStart);
                pos = endDict;
            } else {
                pos = valStart + 2;
            }
        } else {
            pos = valStart + 1;
        }

        if (fontDef.empty()) continue;

        PdfFontInfo fontInfo;
        fontInfo.fontName = fKey;

        // /Subtype
        size_t stPos = fontDef.find("/Subtype");
        if (stPos != std::string::npos) {
            size_t stSlash = fontDef.find('/', stPos + 8);
            if (stSlash != std::string::npos) {
                size_t stEnd = fontDef.find_first_of(" \t\r\n/>", stSlash + 1);
                if (stEnd != std::string::npos) {
                    fontInfo.subtype = fontDef.substr(stSlash + 1, stEnd - stSlash - 1);
                }
            }
        }

        // /BaseFont
        size_t bfPos = fontDef.find("/BaseFont");
        if (bfPos != std::string::npos) {
            size_t bfSlash = fontDef.find('/', bfPos + 9);
            if (bfSlash != std::string::npos) {
                size_t bfEnd = fontDef.find_first_of(" \t\r\n/>", bfSlash + 1);
                if (bfEnd != std::string::npos) {
                    fontInfo.baseFont = fontDef.substr(bfSlash + 1, bfEnd - bfSlash - 1);
                }
            }
        }

        // /FirstChar
        size_t fcPos = fontDef.find("/FirstChar");
        if (fcPos != std::string::npos) {
            fontInfo.firstChar = (int)strtol(fontDef.c_str() + fcPos + 10, nullptr, 10);
        }

        // /LastChar
        size_t lcPos = fontDef.find("/LastChar");
        if (lcPos != std::string::npos) {
            fontInfo.lastChar = (int)strtol(fontDef.c_str() + lcPos + 9, nullptr, 10);
        }

        // /FontDescriptor -> /MissingWidth (if present)
        {
            std::string fdDict = ResolveDict(fontDef, "/FontDescriptor");
            if (!fdDict.empty()) {
                size_t mwPos = 0;
                if (FindDictKeyPos(fdDict, "/MissingWidth", mwPos)) {
                    float mw = (float)strtod(fdDict.c_str() + mwPos, nullptr);
                    if (mw > 0.0f) fontInfo.defaultWidth = mw;
                }
            }
        }

        // /Widths (use boundary-aware key lookup so /Widths never matches substrings)
        uint32_t wObj = 0;
        std::string wStr;
        if (FindIndirectRef(fontDef, "/Widths", wObj)) {
            wStr = GetObjectString(wObj);
        } else {
            size_t wValPos = 0;
            if (FindDictKeyPos(fontDef, "/Widths", wValPos) && fontDef[wValPos] == '[') {
                size_t b2 = fontDef.find(']', wValPos);
                if (b2 != std::string::npos) {
                    wStr = fontDef.substr(wValPos, b2 - wValPos + 1);
                }
            }
        }
        if (!wStr.empty()) {
            size_t b1 = wStr.find('[');
            size_t b2 = wStr.find(']', b1);
            if (b1 != std::string::npos && b2 != std::string::npos) {
                std::stringstream wss(wStr.substr(b1 + 1, b2 - b1 - 1));
                float wVal = 0.0f;
                while (wss >> wVal) {
                    fontInfo.widths.push_back(wVal);
                }
            }
        }

        // /ToUnicode
        uint32_t tuObj = 0;
        if (FindIndirectRef(fontDef, "/ToUnicode", tuObj)) {
            std::vector<uint8_t> tuBytes;
            if (GetObjectStreamData(tuObj, tuBytes)) {
                fontInfo.toUnicode = ParseToUnicodeCMap(tuBytes);
            }
        }

        // If Type0, parse /DescendantFonts
        if (fontInfo.subtype == "Type0" || fontDef.find("/DescendantFonts") != std::string::npos) {
            uint32_t descArrayObj = 0;
            std::string descArrayStr;
            if (FindIndirectRef(fontDef, "/DescendantFonts", descArrayObj)) {
                descArrayStr = GetObjectString(descArrayObj);
            } else {
                size_t dfPos = fontDef.find("/DescendantFonts");
                if (dfPos != std::string::npos) {
                    size_t b1 = fontDef.find('[', dfPos);
                    if (b1 != std::string::npos) {
                        int dDepth = 0;
                        size_t b2 = std::string::npos;
                        for (size_t idx = b1; idx < fontDef.size(); ++idx) {
                            if (fontDef[idx] == '[') dDepth++;
                            else if (fontDef[idx] == ']') {
                                dDepth--;
                                if (dDepth == 0) { b2 = idx; break; }
                            }
                        }
                        if (b2 != std::string::npos) {
                            descArrayStr = fontDef.substr(b1, b2 - b1 + 1);
                        }
                    }
                }
            }

            uint32_t descObj = 0;
            std::string descDef;
            if (!descArrayStr.empty()) {
                size_t b1 = descArrayStr.find('[');
                size_t b2 = descArrayStr.rfind(']');
                if (b1 != std::string::npos && b2 != std::string::npos && b2 > b1) {
                    std::string descInner = descArrayStr.substr(b1 + 1, b2 - b1 - 1);
                    size_t firstNonWs = descInner.find_first_not_of(" \t\r\n");
                    if (firstNonWs != std::string::npos && descInner.compare(firstNonWs, 2, "<<") == 0) {
                        int dictDepth = 0;
                        size_t endDict = firstNonWs;
                        while (endDict + 1 < descInner.size()) {
                            if (descInner.compare(endDict, 2, "<<") == 0) { dictDepth++; endDict += 2; }
                            else if (descInner.compare(endDict, 2, ">>") == 0) {
                                dictDepth--;
                                endDict += 2;
                                if (dictDepth == 0) break;
                            } else {
                                endDict++;
                            }
                        }
                        if (dictDepth == 0) {
                            descDef = descInner.substr(firstNonWs, endDict - firstNonWs);
                        }
                    } else {
                        std::stringstream dss(descInner);
                        if (dss >> descObj) {
                            descDef = GetObjectString(descObj);
                        }
                    }
                } else if (descArrayStr.find("/CIDFont") != std::string::npos || descArrayStr.find("/DW") != std::string::npos) {
                    descDef = descArrayStr;
                }
            }

            if (!descDef.empty()) {
                fontInfo.defaultWidth = 1000.0f;
                size_t dwValPos = 0;
                if (FindDictKeyPos(descDef, "/DW", dwValPos)) {
                    float dw = (float)strtod(descDef.c_str() + dwValPos, nullptr);
                    if (dw > 0.0f) fontInfo.defaultWidth = dw;
                }
                uint32_t cidWObj = 0;
                std::string cidWStr;
                size_t wValPos = 0;
                if (FindDictKeyPos(descDef, "/W", wValPos)) {
                    if (descDef[wValPos] == '[') {
                        int depth = 0;
                        size_t wb2 = std::string::npos;
                        for (size_t idx = wValPos; idx < descDef.size(); ++idx) {
                            if (descDef[idx] == '[') depth++;
                            else if (descDef[idx] == ']') {
                                depth--;
                                if (depth == 0) {
                                    wb2 = idx;
                                    break;
                                }
                            }
                        }
                        if (wb2 != std::string::npos) {
                            cidWStr = descDef.substr(wValPos, wb2 - wValPos + 1);
                        }
                    } else if (FindIndirectRef(descDef.substr(wValPos > 2 ? wValPos - 2 : 0), "/W", cidWObj) ||
                               FindIndirectRef(descDef, "/W", cidWObj)) {
                        cidWStr = GetObjectString(cidWObj);
                    }
                }
                if (!cidWStr.empty()) {
                    size_t k = cidWStr.find('[');
                    size_t kEnd = cidWStr.rfind(']');
                    if (k != std::string::npos && kEnd != std::string::npos) {
                        k++;
                        while (k < kEnd) {
                            while (k < kEnd && (cidWStr[k] == ' ' || cidWStr[k] == '\t' || cidWStr[k] == '\r' || cidWStr[k] == '\n')) k++;
                            if (k >= kEnd) break;
                            if (cidWStr[k] == '[' || cidWStr[k] == ']') { k++; continue; }

                            char* pEnd = nullptr;
                            long c1 = strtol(cidWStr.c_str() + k, &pEnd, 10);
                            if (pEnd == cidWStr.c_str() + k) { k++; continue; }
                            k = pEnd - cidWStr.c_str();

                            while (k < kEnd && (cidWStr[k] == ' ' || cidWStr[k] == '\t' || cidWStr[k] == '\r' || cidWStr[k] == '\n')) k++;
                            if (k >= kEnd) break;

                            if (cidWStr[k] == '[') {
                                k++;
                                uint32_t curCid = (uint32_t)c1;
                                while (k < kEnd && cidWStr[k] != ']') {
                                    while (k < kEnd && (cidWStr[k] == ' ' || cidWStr[k] == '\t' || cidWStr[k] == '\r' || cidWStr[k] == '\n')) k++;
                                    if (k >= kEnd || cidWStr[k] == ']') break;
                                    float w = (float)strtod(cidWStr.c_str() + k, &pEnd);
                                    if (pEnd == cidWStr.c_str() + k) { k++; break; }
                                    fontInfo.cidWidths[curCid++] = w;
                                    k = pEnd - cidWStr.c_str();
                                }
                                if (k < kEnd && cidWStr[k] == ']') k++;
                            } else {
                                long c2 = strtol(cidWStr.c_str() + k, &pEnd, 10);
                                if (pEnd != cidWStr.c_str() + k) {
                                    k = pEnd - cidWStr.c_str();
                                    while (k < kEnd && (cidWStr[k] == ' ' || cidWStr[k] == '\t' || cidWStr[k] == '\r' || cidWStr[k] == '\n')) k++;
                                    float w = (float)strtod(cidWStr.c_str() + k, &pEnd);
                                    if (pEnd != cidWStr.c_str() + k) {
                                        k = pEnd - cidWStr.c_str();
                                        for (uint32_t c = (uint32_t)c1; c <= (uint32_t)c2 && c <= (uint32_t)c1 + 10000; ++c) {
                                            fontInfo.cidWidths[c] = w;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        if (fontInfo.subtype == "Type0" ||
            fontInfo.subtype.find("CID") != std::string::npos ||
            fontInfo.baseFont.find("CID") != std::string::npos ||
            fontInfo.baseFont.find("Identity") != std::string::npos ||
            !fontInfo.cidWidths.empty()) {
            fontInfo.is2Byte = true;
        } else {
            for (const auto& entry : fontInfo.toUnicode) {
                if (entry.first > 255) {
                    fontInfo.is2Byte = true;
                    break;
                }
            }
        }

        fonts[fKey] = std::move(fontInfo);
    }

    return fonts;
}

std::map<std::string, uint32_t> PdfParser::ExtractPageXObjects(const std::string& pageDict) const {
    std::map<std::string, uint32_t> xobjects;

    std::string resDict = ResolvePageResources(pageDict);
    if (resDict.empty()) return xobjects;

    std::string xobjDict;
    uint32_t xobjDictObj = 0;
    if (FindIndirectRef(resDict, "/XObject", xobjDictObj)) {
        xobjDict = GetObjectString(xobjDictObj);
    } else {
        xobjDict = ResolveDict(resDict, "/XObject");
    }

    if (xobjDict.empty()) return xobjects;

    size_t pos = 0;
    while (pos < xobjDict.size()) {
        size_t slash = xobjDict.find('/', pos);
        if (slash == std::string::npos) break;

        size_t nameEnd = xobjDict.find_first_of(" \t\r\n/<>[", slash + 1);
        if (nameEnd == std::string::npos) break;

        std::string xName = xobjDict.substr(slash + 1, nameEnd - slash - 1);
        uint32_t targetObj = 0;
        if (FindIndirectRef(xobjDict.substr(slash), "/" + xName, targetObj)) {
            xobjects[xName] = targetObj;
        }
        pos = nameEnd;
    }

    return xobjects;
}

bool PdfParser::PageHasType3Fonts(uint32_t pageIndex) const {
    if (pageIndex >= m_pageObjectNums.size()) return false;

    auto it = m_pageHasType3Cache.find(pageIndex);
    if (it != m_pageHasType3Cache.end()) {
        return it->second;
    }

    uint32_t pageObjNum = m_pageObjectNums[pageIndex];
    std::string pageDict = GetObjectString(pageObjNum);
    if (pageDict.empty()) {
        m_pageHasType3Cache[pageIndex] = false;
        return false;
    }

    auto fonts = ExtractPageFonts(pageDict);
    for (const auto& pair : fonts) {
        if (pair.second.subtype == "Type3") {
            m_pageHasType3Cache[pageIndex] = true;
            return true;
        }
    }

    // Also check child Form XObjects for nested Type 3 fonts
    auto xobjects = ExtractPageXObjects(pageDict);
    for (const auto& pair : xobjects) {
        std::string xDict = GetObjectString(pair.second);
        auto childFonts = ExtractPageFonts(xDict);
        for (const auto& cf : childFonts) {
            if (cf.second.subtype == "Type3") {
                m_pageHasType3Cache[pageIndex] = true;
                return true;
            }
        }
    }

    m_pageHasType3Cache[pageIndex] = false;
    return false;
}

static bool IsArabicAlphabetLetter(wchar_t ch) {
    return (ch >= 0x0621 && ch <= 0x064A) ||
           (ch >= 0x066E && ch <= 0x06D3) ||
           (ch >= 0xFB50 && ch <= 0xFDFF) ||
           (ch >= 0xFE70 && ch <= 0xFEFF);
}

static bool IsArabicWordChar(wchar_t ch) {
    return IsArabicAlphabetLetter(ch) ||
           (ch >= 0x064B && ch <= 0x065F) ||
           ch == 0x0640 || ch == 0x0670;
}

static void NormalizeVisualArabic(PdfPageText& outPage) {
    if (outPage.chars.empty()) return;

    // Step 1: Detect and reverse contiguous visual LTR Arabic words (including diacritics/tatweel)
    size_t i = 0;
    while (i < outPage.chars.size()) {
        if (!IsArabicWordChar(outPage.chars[i].ch)) {
            i++;
            continue;
        }

        size_t start = i;
        bool hasLetter = false;
        while (i < outPage.chars.size() && IsArabicWordChar(outPage.chars[i].ch)) {
            if (IsArabicAlphabetLetter(outPage.chars[i].ch)) hasLetter = true;
            i++;
        }
        size_t end = i;

        if (hasLetter && end - start >= 2) {
            size_t firstVis = start;
            while (firstVis < end && outPage.chars[firstVis].rect.right <= outPage.chars[firstVis].rect.left) firstVis++;
            size_t lastVis = end;
            while (lastVis > firstVis && outPage.chars[lastVis - 1].rect.right <= outPage.chars[lastVis - 1].rect.left) lastVis--;
            if (lastVis > firstVis + 1) {
                float xFirst = outPage.chars[firstVis].rect.left;
                float xLast = outPage.chars[lastVis - 1].rect.left;
                float yFirst = outPage.chars[firstVis].rect.top;
                float yLast = outPage.chars[lastVis - 1].rect.top;

                // In natural Arabic (RTL), physical X decreases as the stream progresses.
                // If X increases on the same line, the generator stored this word in visual LTR order.
                if (std::abs(yFirst - yLast) < 6.0f && xFirst < xLast) {
                    std::reverse(outPage.chars.begin() + start, outPage.chars.begin() + end);
                }
            }
        }
    }

    // Step 2: Reorder sequences of visual Arabic words on the same line into logical reading order
    i = 0;
    while (i < outPage.chars.size()) {
        if (!IsArabicAlphabetLetter(outPage.chars[i].ch)) {
            i++;
            continue;
        }

        struct WordRange {
            size_t start;
            size_t end;
            float minX;
            float maxX;
        };
        std::vector<WordRange> words;
        float lineY = outPage.chars[i].rect.top;
        float lineH = (std::max)(8.0f, outPage.chars[i].rect.bottom - outPage.chars[i].rect.top);
        size_t phraseStart = i;

        while (i < outPage.chars.size()) {
            const auto& curR = outPage.chars[i].rect;
            if (curR.bottom > curR.top && std::abs(curR.top - lineY) > 6.0f) break;

            if (IsArabicWordChar(outPage.chars[i].ch)) {
                size_t wStart = i;
                float minX = 1e9f;
                float maxX = -1e9f;
                bool hasLetter = false;
                while (i < outPage.chars.size() && IsArabicWordChar(outPage.chars[i].ch) &&
                       (outPage.chars[i].rect.bottom <= outPage.chars[i].rect.top ||
                        std::abs(outPage.chars[i].rect.top - lineY) <= 6.0f)) {
                    if (IsArabicAlphabetLetter(outPage.chars[i].ch)) hasLetter = true;
                    const auto& gr = outPage.chars[i].rect;
                    if (gr.right > gr.left) {
                        minX = (std::min)(minX, gr.left);
                        maxX = (std::max)(maxX, gr.right);
                        if (gr.bottom > gr.top) {
                            lineH = (std::max)(lineH, gr.bottom - gr.top);
                        }
                    }
                    i++;
                }
                if (hasLetter && minX < 1e8f) {
                    words.push_back({ wStart, i, minX, maxX });
                }
            } else if (outPage.chars[i].ch == L' ' || outPage.chars[i].ch == L'.') {
                size_t peek = i;
                while (peek < outPage.chars.size() &&
                       (outPage.chars[peek].ch == L' ' || outPage.chars[peek].ch == L'.')) {
                    const auto& spR = outPage.chars[peek].rect;
                    if (spR.bottom > spR.top && std::abs(spR.top - lineY) > 6.0f) break;
                    peek++;
                }
                if (peek >= outPage.chars.size() || !IsArabicWordChar(outPage.chars[peek].ch)) {
                    break;
                }

                float nextMinX = 1e9f;
                float nextMaxX = -1e9f;
                bool nextHasLetter = false;
                size_t wPeek = peek;
                while (wPeek < outPage.chars.size() && IsArabicWordChar(outPage.chars[wPeek].ch) &&
                       (outPage.chars[wPeek].rect.bottom <= outPage.chars[wPeek].rect.top ||
                        std::abs(outPage.chars[wPeek].rect.top - lineY) <= 6.0f)) {
                    if (IsArabicAlphabetLetter(outPage.chars[wPeek].ch)) nextHasLetter = true;
                    const auto& nr = outPage.chars[wPeek].rect;
                    if (nr.right > nr.left) {
                        nextMinX = (std::min)(nextMinX, nr.left);
                        nextMaxX = (std::max)(nextMaxX, nr.right);
                    }
                    wPeek++;
                }
                if (!nextHasLetter || nextMinX >= 1e8f || words.empty()) {
                    break;
                }

                float prevMinX = words.back().minX;
                float prevMaxX = words.back().maxX;
                float trueGap = 0.0f;
                if (nextMinX > prevMaxX) trueGap = nextMinX - prevMaxX;
                else if (prevMinX > nextMaxX) trueGap = prevMinX - nextMaxX;

                float maxWordGap = (std::max)(24.0f, lineH * 2.5f);
                if (trueGap > maxWordGap) {
                    i = peek;
                    break;
                }
                i = peek;
            } else {
                break;
            }
        }
        size_t phraseEnd = words.empty() ? i : words.back().end;

        if (words.size() >= 2 && words.front().minX < words.back().minX) {
            std::reverse(outPage.chars.begin() + phraseStart, outPage.chars.begin() + phraseEnd);
            size_t k = phraseStart;
            while (k < phraseEnd) {
                if (IsArabicWordChar(outPage.chars[k].ch)) {
                    size_t ws = k;
                    while (k < phraseEnd && IsArabicWordChar(outPage.chars[k].ch)) k++;
                    std::reverse(outPage.chars.begin() + ws, outPage.chars.begin() + k);
                } else {
                    k++;
                }
            }
        }
    }

    // Rebuild fullText
    outPage.fullText.clear();
    outPage.fullText.reserve(outPage.chars.size());
    for (const auto& c : outPage.chars) {
        outPage.fullText.push_back(c.ch);
    }
}

bool PdfParser::ExtractPageText(uint32_t pageIndex, PdfPageText& outPage) {
    if (pageIndex >= m_pageObjectNums.size() || m_bufferView.empty()) return false;

    outPage.pageIndex = pageIndex;
    outPage.fullText.clear();
    outPage.chars.clear();
    outPage.hasDigitalText = false;

    if (m_isEncrypted) {
        return false;
    }

    uint32_t pageObj = m_pageObjectNums[pageIndex];
    std::string pageDict = GetObjectString(pageObj);

    // 1. Extract CropBox or MediaBox dimensions and origin
    float x0 = 0.0f, y0 = 0.0f, x1 = 595.28f, y1 = 841.89f;

    auto parseBox = [](const std::string& dict, const std::string& key, float& rx0, float& ry0, float& rx1, float& ry1) -> bool {
        size_t pos = dict.find(key);
        if (pos != std::string::npos) {
            size_t b1 = dict.find('[', pos);
            size_t b2 = dict.find(']', b1);
            if (b1 != std::string::npos && b2 != std::string::npos) {
                std::string mbStr = dict.substr(b1 + 1, b2 - b1 - 1);
                std::stringstream ss(mbStr);
                float a = 0, b = 0, c = 0, d = 0;
                if (ss >> a >> b >> c >> d) {
                    rx0 = std::min(a, c);
                    ry0 = std::min(b, d);
                    rx1 = std::max(a, c);
                    ry1 = std::max(b, d);
                    return true;
                }
            }
        }
        return false;
    };

    WalkPageHierarchy(pageDict, [&](const std::string& dict) {
        return parseBox(dict, "/CropBox", x0, y0, x1, y1) || parseBox(dict, "/MediaBox", x0, y0, x1, y1);
    });

    float cropW = std::max(1.0f, x1 - x0);
    float cropH = std::max(1.0f, y1 - y0);

    // Check Rotate attribute
    int rotate = 0;
    auto parseRotate = [](const std::string& dict, int& rotOut) -> bool {
        size_t pos = dict.find("/Rotate");
        if (pos != std::string::npos) {
            size_t valPos = pos + 7;
            while (valPos < dict.size() && (dict[valPos] == ' ' || dict[valPos] == '\t' || dict[valPos] == '\r' || dict[valPos] == '\n')) valPos++;
            if (valPos < dict.size()) {
                rotOut = (int)strtol(dict.c_str() + valPos, nullptr, 10);
                rotOut = ((rotOut % 360) + 360) % 360;
                return true;
            }
        }
        return false;
    };

    WalkPageHierarchy(pageDict, [&](const std::string& dict) {
        return parseRotate(dict, rotate);
    });

    outPage.rotation = rotate;
    float dispW = cropW * PDF_POINT_TO_DIP;
    float dispH = cropH * PDF_POINT_TO_DIP;
    if (rotate == 90 || rotate == 270) {
        std::swap(dispW, dispH);
    }
    outPage.pageWidth = dispW;
    outPage.pageHeight = dispH;

    // 1b. Extract interactive /Annots links (External URIs and Internal GoTo destinations)
    ExtractPageLinks(pageDict, x0, y0, cropW, cropH, rotate, outPage.links);

    // 2. Discover Font Resources & Metrics
    auto fonts = ExtractPageFonts(pageDict);
    auto xobjects = ExtractPageXObjects(pageDict);

    // 3. Extract /Contents objects
    std::vector<uint32_t> contentObjs;
    size_t cPos = pageDict.find("/Contents");
    if (cPos != std::string::npos) {
        size_t afterC = cPos + 9;
        while (afterC < pageDict.size() && (pageDict[afterC] == ' ' || pageDict[afterC] == '\t' || pageDict[afterC] == '\r' || pageDict[afterC] == '\n')) afterC++;

        if (afterC < pageDict.size() && pageDict[afterC] == '[') {
            size_t closeB = pageDict.find(']', afterC);
            if (closeB != std::string::npos) {
                std::string arrStr = pageDict.substr(afterC + 1, closeB - afterC - 1);
                std::stringstream css(arrStr);
                uint32_t cId = 0;
                std::string rTok;
                while (css >> cId >> rTok) {
                    if (rTok == "0" || rTok == "R") {
                        if (rTok == "0") css >> rTok;
                        contentObjs.push_back(cId);
                    }
                }
            }
        } else {
            uint32_t cId = (uint32_t)strtoul(pageDict.c_str() + afterC, nullptr, 10);
            if (cId > 0) contentObjs.push_back(cId);
        }
    }

    // 4. Concatenate /Contents streams into one logical stream per ISO 32000-1 §7.7.3.3
    try {
        constexpr size_t kMaxCombinedStreamBytes = 64u * 1024u * 1024u;
        if (contentObjs.size() == 1) {
            std::vector<uint8_t> streamBytes;
            if (GetObjectStreamData(contentObjs[0], streamBytes) && !streamBytes.empty()) {
                ParseContentStream(streamBytes, x0, y0, cropW, cropH, rotate, fonts, outPage, xobjects);
            }
        } else if (contentObjs.size() > 1) {
            std::vector<uint8_t> combined;
            for (uint32_t cId : contentObjs) {
                std::vector<uint8_t> part;
                if (GetObjectStreamData(cId, part) && !part.empty()) {
                    if (combined.size() + part.size() + 1 > kMaxCombinedStreamBytes) break;
                    if (!combined.empty()) combined.push_back('\n');
                    combined.insert(combined.end(), part.begin(), part.end());
                }
            }
            if (!combined.empty()) {
                ParseContentStream(combined, x0, y0, cropW, cropH, rotate, fonts, outPage, xobjects);
            }
        }
    } catch (const std::bad_alloc&) {
        outPage.chars.clear();
        outPage.fullText.clear();
        outPage.hasDigitalText = false;
        return false;
    }

    NormalizeVisualArabic(outPage);

    // 5. Auto-detect plaintext URLs and emails
    DetectPlaintextLinks(outPage);

    outPage.hasDigitalText = !outPage.chars.empty();
    return true;
}

// Helper to extract up to maxCount numeric operands immediately preceding an operator at opIndex.
// Operands in PDF precede the operator (e.g. "1 0 0 1 72 720 cm" or "-23.036 40.751 Td").
static NumericTokens GetPrecedingNumericTokens(const char* pStream, size_t opIndex, size_t maxCount) {
    NumericTokens result;
    if (maxCount > 6) maxCount = 6;
    size_t pos = opIndex;
    std::pair<size_t, size_t> tokenRanges[6];
    size_t numRanges = 0;

    while (pos > 0 && numRanges < maxCount) {
        // 1. Skip trailing whitespace backwards
        while (pos > 0 && (pStream[pos - 1] == ' ' || pStream[pos - 1] == '\t' || 
                           pStream[pos - 1] == '\r' || pStream[pos - 1] == '\n')) {
            pos--;
        }
        if (pos == 0) break;

        // 2. Stop if delimiter belonging to previous syntactic construct is encountered
        char prevCh = pStream[pos - 1];
        if (prevCh == ']' || prevCh == '>' || prevCh == ')' || prevCh == '/') {
            break;
        }

        // 3. Scan backward over token characters
        size_t tokEnd = pos;
        while (pos > 0 && pStream[pos - 1] != ' ' && pStream[pos - 1] != '\t' && 
               pStream[pos - 1] != '\r' && pStream[pos - 1] != '\n' &&
               pStream[pos - 1] != '/' && pStream[pos - 1] != '[' && pStream[pos - 1] != ']' &&
               pStream[pos - 1] != '<' && pStream[pos - 1] != '>' && pStream[pos - 1] != '(' && pStream[pos - 1] != ')') {
            pos--;
        }
        size_t tokStart = pos;

        // 4. Validate that this token is numeric (sign, digits, decimal point, optional exponent)
        bool isNumeric = (tokStart < tokEnd);
        for (size_t k = tokStart; k < tokEnd; ++k) {
            char c = pStream[k];
            if (!((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == 'e' || c == 'E')) {
                isNumeric = false;
                break;
            }
        }
        if (!isNumeric) {
            // Encountered another operator (e.g. BT, ET, q) -> stop scanning
            break;
        }

        tokenRanges[numRanges++] = { tokStart, tokEnd };
    }

    // Tokens were collected right-to-left; reverse to restore left-to-right operand order
    std::reverse(tokenRanges, tokenRanges + numRanges);
    for (size_t i = 0; i < numRanges; ++i) {
        char buf[64];
        size_t tLen = tokenRanges[i].second - tokenRanges[i].first;
        if (tLen < sizeof(buf)) {
            memcpy(buf, pStream + tokenRanges[i].first, tLen);
            buf[tLen] = '\0';
            char* endPtr = nullptr;
            float val = (float)strtod(buf, &endPtr);
            result.values[result.count++] = val;
        }
    }
    return result;
}

void PdfParser::ParseContentStream(
    const std::vector<uint8_t>& streamBytes,
    float cropX0,
    float cropY0,
    float cropW,
    float cropH,
    int rotate,
    const std::map<std::string, PdfFontInfo>& fonts,
    PdfPageText& outPage,
    const std::map<std::string, uint32_t>& xobjects,
    Matrix2D initialCtm,
    int recursionDepth,
    D2D1_RECT_F localClip,
    std::vector<uint32_t>* pActiveForms,
    uint32_t* pDoCount
) {
    if (streamBytes.empty()) return;

    std::vector<uint32_t> localActiveForms;
    if (!pActiveForms) {
        pActiveForms = &localActiveForms;
    }
    uint32_t localDoCount = 0;
    if (!pDoCount) {
        pDoCount = &localDoCount;
    }

    struct GraphicsState {
        Matrix2D ctm = Matrix2D::Identity();
        const PdfFontInfo* font = nullptr;
        bool fontIs2Byte = false;
        float fontSize = 12.0f;
        float charSpace = 0.0f;
        float wordSpace = 0.0f;
        float hScale = 100.0f;
        float leading = 12.0f;
        float textRise = 0.0f;
    };

    const char* pStream = (const char*)streamBytes.data();
    size_t len = streamBytes.size();
    size_t i = 0;

    bool inText = false;
    std::string curFontName;
    GraphicsState gs;
    gs.ctm = initialCtm;
    std::vector<GraphicsState> gsStack;

    Matrix2D tm = Matrix2D::Identity();
    Matrix2D tlm = Matrix2D::Identity();
    float curX = 0.0f, curY = 0.0f;

    auto isDelim = [](char c) -> bool {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0' || c == '\f' ||
               c == '/' || c == '[' || c == ']' || c == '<' || c == '>' ||
               c == '(' || c == ')' || c == '{' || c == '}' || c == '%';
    };

    auto matchOp = [&](size_t pos, const char* op, size_t opLen) -> bool {
        if (pos + opLen > len) return false;
        if (pos > 0 && !isDelim(pStream[pos - 1])) return false;
        if (memcmp(pStream + pos, op, opLen) != 0) return false;
        return (pos + opLen == len || isDelim(pStream[pos + opLen]));
    };

    auto skipWs = [&](size_t& p) {
        while (p < len && (pStream[p] == ' ' || pStream[p] == '\t' || pStream[p] == '\r' || pStream[p] == '\n' || pStream[p] == '\f' || pStream[p] == '\0')) {
            p++;
        }
    };

    auto unescapeLiteralBytes = [&](size_t strStart, size_t strEnd, std::vector<uint8_t>& rawBytes) {
        rawBytes.clear();
        for (size_t k = strStart; k + 1 < strEnd; ++k) {
            if (pStream[k] == '\\' && k + 1 < strEnd - 1) {
                k++;
                char ec = pStream[k];
                if (ec == 'n') rawBytes.push_back('\n');
                else if (ec == 'r') rawBytes.push_back('\r');
                else if (ec == 't') rawBytes.push_back('\t');
                else if (ec == 'b') rawBytes.push_back('\b');
                else if (ec == 'f') rawBytes.push_back('\f');
                else if (ec == '(' || ec == ')' || ec == '\\') rawBytes.push_back((uint8_t)ec);
                else if (ec >= '0' && ec <= '7') {
                    int oct = ec - '0';
                    if (k + 1 < strEnd - 1 && pStream[k + 1] >= '0' && pStream[k + 1] <= '7') {
                        oct = oct * 8 + (pStream[++k] - '0');
                        if (k + 1 < strEnd - 1 && pStream[k + 1] >= '0' && pStream[k + 1] <= '7') {
                            oct = oct * 8 + (pStream[++k] - '0');
                        }
                    }
                    rawBytes.push_back((uint8_t)oct);
                } else {
                    rawBytes.push_back((uint8_t)ec);
                }
            } else {
                rawBytes.push_back((uint8_t)pStream[k]);
            }
        }
    };

    auto decodeHexBytes = [&](size_t hexStart, size_t hexEnd, std::vector<uint8_t>& rawBytes) {
        rawBytes.clear();
        std::string hexStr;
        hexStr.reserve(hexEnd - hexStart);
        for (size_t h = hexStart; h < hexEnd; ++h) {
            if (!isspace((unsigned char)pStream[h])) hexStr.push_back(pStream[h]);
        }
        if (hexStr.size() % 2 != 0) hexStr.push_back('0');
        for (size_t h = 0; h + 1 < hexStr.size(); h += 2) {
            char hbuf[3] = { hexStr[h], hexStr[h + 1], 0 };
            rawBytes.push_back((uint8_t)strtoul(hbuf, nullptr, 16));
        }
    };

    auto moveToNextLine = [&]() {
        float newE = (-gs.leading) * tlm.c + tlm.e;
        float newF = (-gs.leading) * tlm.d + tlm.f;
        tlm.e = newE;
        tlm.f = newF;
        tm = tlm;
        curX = tlm.e;
        curY = tlm.f;
    };

    auto emitSyntheticSpace = [&]() {
        if (outPage.fullText.empty() || outPage.fullText.back() == L' ') return;
        D2D1_RECT_F spRect = { 0.0f, 0.0f, 0.0f, 0.0f };
        for (auto it = outPage.chars.rbegin(); it != outPage.chars.rend(); ++it) {
            if (it->rect.bottom > it->rect.top) {
                spRect = D2D1::RectF(it->rect.right, it->rect.top, it->rect.right, it->rect.bottom);
                break;
            }
        }
        outPage.fullText.push_back(L' ');
        outPage.chars.push_back({ L' ', spRect });
    };

    auto isArabicChar = [](wchar_t ch) -> bool {
        return (ch >= 0x0600 && ch <= 0x06FF) ||
               (ch >= 0xFB50 && ch <= 0xFDFF) ||
               (ch >= 0xFE70 && ch <= 0xFEFF);
    };

    auto EmitBytes = [&](const std::vector<uint8_t>& rawBytes, [[maybe_unused]] bool isHex) {
        if (rawBytes.empty()) return;

        const PdfFontInfo* pFont = gs.font;
        bool is2Byte = gs.fontIs2Byte || (pFont && pFont->is2Byte);
        if (!is2Byte && isHex && rawBytes.size() >= 2 && (rawBytes.size() % 2 == 0) && rawBytes[0] == 0) {
            if (pFont && pFont->toUnicode.count(((uint32_t)rawBytes[0] << 8) | rawBytes[1])) {
                is2Byte = true;
            }
        }

        const float hScaleFactor = gs.hScale / 100.0f;
        const float fontScaleY = gs.fontSize * std::hypot(tm.d, tm.c) * std::hypot(gs.ctm.d, gs.ctm.c);
        const float glyphH = (fontScaleY > 0.0f) ? fontScaleY : gs.fontSize;
        const float unrotW = cropW * PDF_POINT_TO_DIP;
        const float unrotH = cropH * PDF_POINT_TO_DIP;

        size_t bIdx = 0;
        while (bIdx < rawBytes.size()) {
            uint32_t charCode = 0;
            if (is2Byte) {
                if (bIdx + 1 < rawBytes.size()) {
                    charCode = ((uint32_t)rawBytes[bIdx] << 8) | (uint32_t)rawBytes[bIdx + 1];
                    bIdx += 2;
                } else {
                    charCode = rawBytes[bIdx++];
                }
            } else {
                charCode = rawBytes[bIdx++];
            }

            std::wstring decodedStr;
            if (pFont) {
                decodedStr = pFont->DecodeString(charCode);
            } else if (charCode >= 32 && charCode <= 126) {
                decodedStr = std::wstring(1, (wchar_t)charCode);
            } else {
                decodedStr = L"?";
            }

            float charWidthUnits = pFont ? pFont->GetCharWidth(charCode) : 500.0f;
            if (charWidthUnits < 0.0f) charWidthUnits = 0.0f;

            // ISO 32000-1 §9.4.4 glyph span & text advance in text space
            float glyphSpan = (charWidthUnits / 1000.0f) * gs.fontSize * hScaleFactor;
            float charAdv = glyphSpan + gs.charSpace * hScaleFactor;
            if (!is2Byte && charCode == 32) {
                charAdv += gs.wordSpace * hScaleFactor;
            }

            float advX = charAdv * tm.a;
            float advY = charAdv * tm.b;

            float riseX = gs.textRise * tm.c;
            float riseY = gs.textRise * tm.d;
            const float asc = gs.fontSize * 0.88f;
            const float desc = gs.fontSize * 0.22f;

            const float tx0 = curX + riseX;
            const float ty0 = curY + riseY;
            const float spanX = glyphSpan * tm.a;
            const float spanY = glyphSpan * tm.b;
            const float ascX = asc * tm.c;
            const float ascY = asc * tm.d;
            const float descX = -desc * tm.c;
            const float descY = -desc * tm.d;

            float ux[4] = { 0.0f }, uy[4] = { 0.0f };
            gs.ctm.Transform(tx0 + descX, ty0 + descY, ux[0], uy[0]);
            gs.ctm.Transform(tx0 + spanX + descX, ty0 + spanY + descY, ux[1], uy[1]);
            gs.ctm.Transform(tx0 + ascX, ty0 + ascY, ux[2], uy[2]);
            gs.ctm.Transform(tx0 + spanX + ascX, ty0 + spanY + ascY, ux[3], uy[3]);

            float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
            for (int cIdx = 0; cIdx < 4; ++cIdx) {
                float dx = (ux[cIdx] - cropX0) * PDF_POINT_TO_DIP;
                float dy = (cropH - (uy[cIdx] - cropY0)) * PDF_POINT_TO_DIP;
                left = (std::min)(left, dx);
                right = (std::max)(right, dx);
                top = (std::min)(top, dy);
                bottom = (std::max)(bottom, dy);
            }

            // Handle PDF /Rotate page orientation
            D2D1_RECT_F charRect;
            if (rotate == 90) {
                charRect = D2D1::RectF(unrotH - bottom, left, unrotH - top, right);
            } else if (rotate == 180) {
                charRect = D2D1::RectF(unrotW - right, unrotH - bottom, unrotW - left, unrotH - top);
            } else if (rotate == 270) {
                charRect = D2D1::RectF(top, unrotW - right, bottom, unrotW - left);
            } else {
                charRect = D2D1::RectF(left, top, right, bottom);
            }

            // Skip characters clipped out by Form XObject BBox or microscopic (< 2 pts); keep zero-width marks!
            if (curX < localClip.left || curX > localClip.right || curY < localClip.top || curY > localClip.bottom || glyphH < 2.0f) {
                curX += advX;
                curY += advY;
                continue;
            }

            // Filter out control characters while preserving printable glyphs
            std::wstring emitChars;
            emitChars.reserve(decodedStr.size());
            for (wchar_t wch : decodedStr) {
                if (wch == L'\0') continue;
                if (wch < 32 && wch != L'\t' && wch != L'\n' && wch != L'\r') {
                    if (charAdv > 0.1f) emitChars.push_back(L' ');
                    continue;
                }
                emitChars.push_back(wch);
            }

            if (emitChars.size() > 1 && (charRect.right > charRect.left)) {
                bool isRtlLig = false;
                for (wchar_t c : emitChars) {
                    if (isArabicChar(c)) { isRtlLig = true; break; }
                }
                float sliceW = (charRect.right - charRect.left) / (float)emitChars.size();
                for (size_t dIdx = 0; dIdx < emitChars.size(); ++dIdx) {
                    float sLeft = isRtlLig
                        ? (charRect.right - (float)(dIdx + 1) * sliceW)
                        : (charRect.left + (float)dIdx * sliceW);
                    PdfTextChar tc;
                    tc.ch = emitChars[dIdx];
                    tc.rect = D2D1::RectF(sLeft, charRect.top, sLeft + sliceW, charRect.bottom);
                    outPage.fullText.push_back(tc.ch);
                    outPage.chars.push_back(tc);
                }
            } else {
                for (wchar_t wch : emitChars) {
                    PdfTextChar tc;
                    tc.ch = wch;
                    tc.rect = charRect;
                    outPage.fullText.push_back(wch);
                    outPage.chars.push_back(tc);
                }
            }

            curX += advX;
            curY += advY;
        }
    };

    while (i < len) {
        skipWs(i);
        if (i >= len) break;

        // Skip PDF comments ('%' to end of line)
        if (pStream[i] == '%') {
            while (i < len && pStream[i] != '\r' && pStream[i] != '\n') i++;
            continue;
        }

        // Skip inline dictionaries (e.g. marked-content /Span << /MCID 0 /Lang (ar-SA) >> BDC)
        if (i + 1 < len && pStream[i] == '<' && pStream[i + 1] == '<') {
            int dDepth = 1;
            i += 2;
            while (i < len && dDepth > 0) {
                if (pStream[i] == '(') {
                    i++;
                    int pDepth = 1;
                    while (i < len && pDepth > 0) {
                        if (pStream[i] == '\\' && i + 1 < len) { i += 2; continue; }
                        if (pStream[i] == '(') pDepth++;
                        else if (pStream[i] == ')') pDepth--;
                        i++;
                    }
                    continue;
                }
                if (i + 1 < len && pStream[i] == '<' && pStream[i + 1] == '<') { dDepth++; i += 2; }
                else if (i + 1 < len && pStream[i] == '>' && pStream[i + 1] == '>') { dDepth--; i += 2; }
                else i++;
            }
            continue;
        }

        // Save full graphics + text state 'q' (capped at 32 depth per ISO 32000-1 Annex C / SEC-07)
        constexpr size_t kMaxGraphicsStateDepth = 32;
        if (matchOp(i, "q", 1)) {
            if (gsStack.size() < kMaxGraphicsStateDepth) {
                gsStack.push_back(gs);
            }
            i++;
            continue;
        }

        // Restore full graphics + text state 'Q'
        if (matchOp(i, "Q", 1)) {
            if (!gsStack.empty()) {
                gs = gsStack.back();
                gsStack.pop_back();
            }
            i++;
            continue;
        }

        // Matrix concatenation 'cm'
        if (matchOp(i, "cm", 2)) {
            auto vals = GetPrecedingNumericTokens(pStream, i, 6);
            if (vals.count >= 6) {
                Matrix2D m{
                    vals.values[vals.count - 6],
                    vals.values[vals.count - 5],
                    vals.values[vals.count - 4],
                    vals.values[vals.count - 3],
                    vals.values[vals.count - 2],
                    vals.values[vals.count - 1]
                };
                gs.ctm = m.Multiply(gs.ctm);
            }
            i += 2;
            continue;
        }

        // Begin text object 'BT'
        if (matchOp(i, "BT", 2)) {
            inText = true;
            tm = Matrix2D::Identity();
            tlm = Matrix2D::Identity();
            curX = 0.0f;
            curY = 0.0f;
            i += 2;
            continue;
        }

        // End text object 'ET'
        if (matchOp(i, "ET", 2)) {
            inText = false;
            emitSyntheticSpace();
            i += 2;
            continue;
        }

        // XObject invocation: "/Name Do" (SEC-11)
        constexpr uint32_t kMaxFormXObjectInvocations = 1024;
        if (!inText && pStream[i] == '/') {
            size_t nStart = i + 1;
            size_t nEnd = nStart;
            while (nEnd < len && !isDelim(pStream[nEnd])) nEnd++;
            std::string xName(pStream + nStart, nEnd - nStart);
            size_t opPos = nEnd;
            skipWs(opPos);
            if (recursionDepth < 4 && *pDoCount < kMaxFormXObjectInvocations && matchOp(opPos, "Do", 2)) {
                auto itX = xobjects.find(xName);
                if (itX != xobjects.end()) {
                    uint32_t xObjId = itX->second;
                    if (std::find(pActiveForms->begin(), pActiveForms->end(), xObjId) == pActiveForms->end()) {
                        std::string xDict = GetObjectString(xObjId);
                        if (xDict.find("/Subtype /Form") != std::string::npos || xDict.find("/Subtype/Form") != std::string::npos) {
                            Matrix2D formMat = Matrix2D::Identity();
                            size_t matPos = xDict.find("/Matrix");
                            if (matPos != std::string::npos) {
                                size_t b1 = xDict.find('[', matPos);
                                size_t b2 = xDict.find(']', b1);
                                if (b1 != std::string::npos && b2 != std::string::npos) {
                                    std::string mStr = xDict.substr(b1 + 1, b2 - b1 - 1);
                                    std::stringstream mss(mStr);
                                    float ma = 1, mb = 0, mc = 0, md = 1, me = 0, mf = 0;
                                    if (mss >> ma >> mb >> mc >> md >> me >> mf) {
                                        formMat = Matrix2D{ ma, mb, mc, md, me, mf };
                                    }
                                }
                            }
                            Matrix2D formCtm = formMat.Multiply(gs.ctm);

                            D2D1_RECT_F formBBox = { -1e9f, -1e9f, 1e9f, 1e9f };
                            size_t bbPos = xDict.find("/BBox");
                            if (bbPos != std::string::npos) {
                                size_t b1 = xDict.find('[', bbPos);
                                size_t b2 = xDict.find(']', b1);
                                if (b1 != std::string::npos && b2 != std::string::npos) {
                                    std::string bbStr = xDict.substr(b1 + 1, b2 - b1 - 1);
                                    std::stringstream bss(bbStr);
                                    float bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
                                    if (bss >> bx0 >> by0 >> bx1 >> by1) {
                                        formBBox = D2D1::RectF(
                                            (std::min)(bx0, bx1) - 1.0f,
                                            (std::min)(by0, by1) - 1.0f,
                                            (std::max)(bx0, bx1) + 1.0f,
                                            (std::max)(by0, by1) + 1.0f
                                        );
                                    }
                                }
                            }

                            auto formFonts = fonts;
                            auto childFonts = ExtractPageFonts(xDict);
                            for (auto& cf : childFonts) {
                                formFonts[cf.first] = std::move(cf.second);
                            }
                            auto childXObjects = ExtractPageXObjects(xDict);

                            std::vector<uint8_t> formStream;
                            if (GetObjectStreamData(xObjId, formStream) && !formStream.empty()) {
                                (*pDoCount)++;
                                pActiveForms->push_back(xObjId);
                                ParseContentStream(formStream, cropX0, cropY0, cropW, cropH, rotate, formFonts, outPage, childXObjects, formCtm, recursionDepth + 1, formBBox, pActiveForms, pDoCount);
                                pActiveForms->pop_back();
                            }
                        }
                    }
                }
                i = opPos + 2;
                continue;
            }
            // Advance past the entire /Name token so names like /Tc1 never match operators
            i = nEnd;
            continue;
        }

        if (inText) {
            // Font operator: "/FontName Size Tf"
            if (pStream[i] == '/') {
                size_t fnStart = i + 1;
                size_t fnEnd = fnStart;
                while (fnEnd < len && !isDelim(pStream[fnEnd])) fnEnd++;
                std::string fName(pStream + fnStart, fnEnd - fnStart);
                size_t szStart = fnEnd;
                skipWs(szStart);
                char* pEnd = nullptr;
                float fSize = (float)strtod(pStream + szStart, &pEnd);
                if (pEnd && pEnd != pStream + szStart) {
                    size_t opPos = pEnd - pStream;
                    skipWs(opPos);
                    if (matchOp(opPos, "Tf", 2)) {
                        curFontName = fName;
                        auto itF = fonts.find(curFontName);
                        gs.font = (itF != fonts.end()) ? &itF->second : nullptr;
                        gs.fontIs2Byte = gs.font && (
                            gs.font->is2Byte ||
                            gs.font->subtype == "Type0" ||
                            gs.font->subtype.find("CID") != std::string::npos ||
                            gs.font->baseFont.find("CID") != std::string::npos ||
                            gs.font->baseFont.find("Identity") != std::string::npos ||
                            !gs.font->cidWidths.empty()
                        );
                        if (fSize > 0.1f) gs.fontSize = fSize;
                        i = opPos + 2;
                        continue;
                    }
                }
                // Advance past entire /Name token so /Tc1, /Tc3 never trigger fake 'Tc'
                i = fnEnd;
                continue;
            }

            // Text matrix: "a b c d e f Tm"
            if (matchOp(i, "Tm", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 6);
                if (vals.count >= 6) {
                    tm.a = vals.values[vals.count - 6];
                    tm.b = vals.values[vals.count - 5];
                    tm.c = vals.values[vals.count - 4];
                    tm.d = vals.values[vals.count - 3];
                    tm.e = vals.values[vals.count - 2];
                    tm.f = vals.values[vals.count - 1];
                    tlm = tm;
                    curX = tm.e;
                    curY = tm.f;
                }
                i += 2;
                continue;
            }

            // Translation operator: "tx ty Td" or "tx ty TD"
            if (matchOp(i, "Td", 2) || matchOp(i, "TD", 2)) {
                bool isTD = (pStream[i + 1] == 'D');
                auto vals = GetPrecedingNumericTokens(pStream, i, 2);
                if (vals.count >= 2) {
                    float tx = vals.values[vals.count - 2];
                    float ty = vals.values[vals.count - 1];
                    if (isTD) gs.leading = -ty;

                    float newE = tx * tlm.a + ty * tlm.c + tlm.e;
                    float newF = tx * tlm.b + ty * tlm.d + tlm.f;
                    tlm.e = newE;
                    tlm.f = newF;
                    tm = tlm;
                    curX = tlm.e;
                    curY = tlm.f;
                }
                i += 2;
                continue;
            }

            // Move to start of next line: "T*"
            if (matchOp(i, "T*", 2)) {
                moveToNextLine();
                i += 2;
                continue;
            }

            // Character spacing: "charSpace Tc"
            if (matchOp(i, "Tc", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 1);
                if (vals.count > 0) gs.charSpace = vals.values[vals.count - 1];
                i += 2;
                continue;
            }

            // Word spacing: "wordSpace Tw"
            if (matchOp(i, "Tw", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 1);
                if (vals.count > 0) gs.wordSpace = vals.values[vals.count - 1];
                i += 2;
                continue;
            }

            // Horizontal scaling: "scale Tz"
            if (matchOp(i, "Tz", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 1);
                if (vals.count > 0) gs.hScale = vals.values[vals.count - 1];
                i += 2;
                continue;
            }

            // Text leading: "leading TL"
            if (matchOp(i, "TL", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 1);
                if (vals.count > 0) gs.leading = vals.values[vals.count - 1];
                i += 2;
                continue;
            }

            // Text rise: "rise Ts"
            if (matchOp(i, "Ts", 2)) {
                auto vals = GetPrecedingNumericTokens(pStream, i, 1);
                if (vals.count > 0) gs.textRise = vals.values[vals.count - 1];
                i += 2;
                continue;
            }

            // Literal string: "(text) Tj", "(text) '", "aw ac (text) \""
            if (pStream[i] == '(') {
                size_t strStart = i + 1;
                size_t strEnd = strStart;
                int parenDepth = 1;
                while (strEnd < len && parenDepth > 0) {
                    if (pStream[strEnd] == '\\' && strEnd + 1 < len) {
                        strEnd += 2;
                        continue;
                    }
                    if (pStream[strEnd] == '(') parenDepth++;
                    else if (pStream[strEnd] == ')') parenDepth--;
                    strEnd++;
                }

                size_t opPos = strEnd;
                skipWs(opPos);
                if (matchOp(opPos, "Tj", 2)) {
                    std::vector<uint8_t> rawBytes;
                    unescapeLiteralBytes(strStart, strEnd, rawBytes);
                    EmitBytes(rawBytes, false);
                    i = opPos + 2;
                    continue;
                } else if (opPos < len && pStream[opPos] == '\'' && (opPos + 1 == len || isDelim(pStream[opPos + 1]))) {
                    moveToNextLine();
                    std::vector<uint8_t> rawBytes;
                    unescapeLiteralBytes(strStart, strEnd, rawBytes);
                    EmitBytes(rawBytes, false);
                    i = opPos + 1;
                    continue;
                } else if (opPos < len && pStream[opPos] == '"' && (opPos + 1 == len || isDelim(pStream[opPos + 1]))) {
                    auto vals = GetPrecedingNumericTokens(pStream, i, 2);
                    if (vals.count >= 2) {
                        gs.wordSpace = vals.values[vals.count - 2];
                        gs.charSpace = vals.values[vals.count - 1];
                    }
                    moveToNextLine();
                    std::vector<uint8_t> rawBytes;
                    unescapeLiteralBytes(strStart, strEnd, rawBytes);
                    EmitBytes(rawBytes, false);
                    i = opPos + 1;
                    continue;
                }
                // Always skip past literal string so embedded text never triggers operators
                i = strEnd;
                continue;
            }

            // Hex string: "<hex> Tj", "<hex> '", "aw ac <hex> \""
            if (pStream[i] == '<' && i + 1 < len && pStream[i + 1] != '<') {
                size_t hexStart = i + 1;
                size_t hexEnd = hexStart;
                while (hexEnd < len && pStream[hexEnd] != '>') hexEnd++;
                if (hexEnd < len) {
                    size_t opPos = hexEnd + 1;
                    skipWs(opPos);
                    if (matchOp(opPos, "Tj", 2)) {
                        std::vector<uint8_t> rawBytes;
                        decodeHexBytes(hexStart, hexEnd, rawBytes);
                        EmitBytes(rawBytes, true);
                        i = opPos + 2;
                        continue;
                    } else if (opPos < len && pStream[opPos] == '\'' && (opPos + 1 == len || isDelim(pStream[opPos + 1]))) {
                        moveToNextLine();
                        std::vector<uint8_t> rawBytes;
                        decodeHexBytes(hexStart, hexEnd, rawBytes);
                        EmitBytes(rawBytes, true);
                        i = opPos + 1;
                        continue;
                    } else if (opPos < len && pStream[opPos] == '"' && (opPos + 1 == len || isDelim(pStream[opPos + 1]))) {
                        auto vals = GetPrecedingNumericTokens(pStream, i, 2);
                        if (vals.count >= 2) {
                            gs.wordSpace = vals.values[vals.count - 2];
                            gs.charSpace = vals.values[vals.count - 1];
                        }
                        moveToNextLine();
                        std::vector<uint8_t> rawBytes;
                        decodeHexBytes(hexStart, hexEnd, rawBytes);
                        EmitBytes(rawBytes, true);
                        i = opPos + 1;
                        continue;
                    }
                    i = hexEnd + 1;
                    continue;
                }
            }

            // Array string TJ: "[ ... ] TJ"
            if (pStream[i] == '[') {
                size_t arrStart = i + 1;
                size_t arrEnd = arrStart;
                int bDepth = 1;
                while (arrEnd < len && bDepth > 0) {
                    if (pStream[arrEnd] == '[') bDepth++;
                    else if (pStream[arrEnd] == ']') bDepth--;
                    else if (pStream[arrEnd] == '(') {
                        arrEnd++;
                        int pDepth = 1;
                        while (arrEnd < len && pDepth > 0) {
                            if (pStream[arrEnd] == '\\' && arrEnd + 1 < len) { arrEnd += 2; continue; }
                            if (pStream[arrEnd] == '(') pDepth++;
                            else if (pStream[arrEnd] == ')') pDepth--;
                            arrEnd++;
                        }
                        continue;
                    }
                    arrEnd++;
                }

                size_t opPos = arrEnd;
                skipWs(opPos);
                if (matchOp(opPos, "TJ", 2)) {
                    size_t k = arrStart;
                    std::vector<uint8_t> rawBytes;
                    while (k < arrEnd - 1) {
                        skipWs(k);
                        if (k >= arrEnd - 1) break;

                        if (pStream[k] == '(') {
                            size_t pStart = k + 1;
                            size_t pEnd = pStart;
                            int pDepth = 1;
                            while (pEnd < arrEnd - 1 && pDepth > 0) {
                                if (pStream[pEnd] == '\\' && pEnd + 1 < arrEnd - 1) { pEnd += 2; continue; }
                                if (pStream[pEnd] == '(') pDepth++;
                                else if (pStream[pEnd] == ')') pDepth--;
                                pEnd++;
                            }
                            unescapeLiteralBytes(pStart, pEnd, rawBytes);
                            EmitBytes(rawBytes, false);
                            k = pEnd;
                        } else if (pStream[k] == '<' && k + 1 < arrEnd - 1 && pStream[k + 1] != '<') {
                            size_t hStart = k + 1;
                            size_t hEnd = hStart;
                            while (hEnd < arrEnd - 1 && pStream[hEnd] != '>') hEnd++;
                            decodeHexBytes(hStart, hEnd, rawBytes);
                            EmitBytes(rawBytes, true);
                            k = hEnd + 1;
                        } else {
                            char* pEnd = nullptr;
                            float kern = (float)strtod(pStream + k, &pEnd);
                            if (pEnd && pEnd != pStream + k) {
                                float kAdv = -(kern / 1000.0f) * gs.fontSize * (gs.hScale / 100.0f);
                                curX += kAdv * tm.a;
                                curY += kAdv * tm.b;
                                if (kern < -250.0f) {
                                    emitSyntheticSpace();
                                }
                                k = pEnd - pStream;
                            } else {
                                k++;
                            }
                        }
                    }
                    i = opPos + 2;
                    continue;
                }
                i = arrEnd;
                continue;
            }
        } else {
            // Outside BT..ET: also skip literal strings and hex strings cleanly
            if (pStream[i] == '(') {
                i++;
                int pDepth = 1;
                while (i < len && pDepth > 0) {
                    if (pStream[i] == '\\' && i + 1 < len) { i += 2; continue; }
                    if (pStream[i] == '(') pDepth++;
                    else if (pStream[i] == ')') pDepth--;
                    i++;
                }
                continue;
            }
            if (pStream[i] == '<' && i + 1 < len && pStream[i + 1] != '<') {
                i++;
                while (i < len && pStream[i] != '>') i++;
                if (i < len) i++;
                continue;
            }
        }

        i++;
    }
}

