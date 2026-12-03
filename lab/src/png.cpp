// Copyright 2026 ETF2L Contributors, Dave
#include "lab/png.h"

#include <algorithm>
#include <array>

#include "lab/error.h"

namespace lab {

namespace {

constexpr size_t kStoredBlockLimit = 65535;

std::array<uint32_t, 256> CrcTable() {
	std::array<uint32_t, 256> table{};
	for (uint32_t index = 0; index < 256; index++) {
		uint32_t value = index;
		for (int bit = 0; bit < 8; bit++) {
			value = (value & 1) ? 0xEDB88320u ^ (value >> 1) : value >> 1;
		}
		table[index] = value;
	}
	return table;
}

void AppendBigEndian(std::string &out, uint32_t value) {
	out += static_cast<char>(value >> 24);
	out += static_cast<char>(value >> 16);
	out += static_cast<char>(value >> 8);
	out += static_cast<char>(value);
}

void AppendChunk(std::string &png, const char *type, const std::string &data) {
	AppendBigEndian(png, static_cast<uint32_t>(data.size()));
	std::string body = std::string(type, 4) + data;
	png += body;
	AppendBigEndian(png, Crc32(reinterpret_cast<const uint8_t *>(body.data()), body.size()));
}

// A zlib stream of stored deflate blocks.
std::string StoredZlib(const std::string &raw) {
	std::string stream = "\x78\x01";
	size_t offset = 0;
	do {
		size_t length = std::min(kStoredBlockLimit, raw.size() - offset);
		bool isLast = offset + length == raw.size();
		stream += static_cast<char>(isLast ? 1 : 0);
		stream += static_cast<char>(length & 0xFF);
		stream += static_cast<char>(length >> 8);
		stream += static_cast<char>(~length & 0xFF);
		stream += static_cast<char>((~length >> 8) & 0xFF);
		stream.append(raw, offset, length);
		offset += length;
	} while (offset < raw.size());
	AppendBigEndian(stream, Adler32(reinterpret_cast<const uint8_t *>(raw.data()), raw.size()));
	return stream;
}

}  // namespace

uint32_t Crc32(const uint8_t *data, size_t length, uint32_t crc) {
	static const std::array<uint32_t, 256> table = CrcTable();
	crc = ~crc;
	for (size_t index = 0; index < length; index++) {
		crc = table[(crc ^ data[index]) & 0xFF] ^ (crc >> 8);
	}
	return ~crc;
}

uint32_t Adler32(const uint8_t *data, size_t length) {
	uint32_t a = 1, b = 0;
	for (size_t index = 0; index < length; index++) {
		a = (a + data[index]) % 65521;
		b = (b + a) % 65521;
	}
	return (b << 16) | a;
}

std::string EncodeGrayAlphaPng(int width, int height, const std::vector<uint8_t> &pixels) {
	if (width <= 0 || height <= 0 || pixels.size() != static_cast<size_t>(width) * height * 2) {
		throw LabError("PNG: the pixels do not fit " + std::to_string(width) + "x" + std::to_string(height));
	}
	const size_t rowBytes = static_cast<size_t>(width) * 2;
	std::string raw;
	raw.reserve((rowBytes + 1) * height);
	for (int row = 0; row < height; row++) {
		raw += '\0';  // filter type 0
		raw.append(reinterpret_cast<const char *>(pixels.data()) + row * rowBytes, rowBytes);
	}
	std::string header;
	AppendBigEndian(header, static_cast<uint32_t>(width));
	AppendBigEndian(header, static_cast<uint32_t>(height));
	header += std::string("\x08\x04\x00\x00\x00", 5);  // 8 bits, gray and alpha, deflate, filter 0, no interlace

	std::string png = "\x89PNG\r\n\x1a\n";
	AppendChunk(png, "IHDR", header);
	AppendChunk(png, "IDAT", StoredZlib(raw));
	AppendChunk(png, "IEND", "");
	return png;
}

std::string Base64(const std::string &bytes) {
	static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string encoded;
	encoded.reserve((bytes.size() + 2) / 3 * 4);
	for (size_t index = 0; index < bytes.size(); index += 3) {
		uint32_t group = static_cast<uint8_t>(bytes[index]) << 16;
		size_t available = std::min<size_t>(3, bytes.size() - index);
		if (available > 1) {
			group |= static_cast<uint8_t>(bytes[index + 1]) << 8;
		}
		if (available > 2) {
			group |= static_cast<uint8_t>(bytes[index + 2]);
		}
		encoded += kAlphabet[(group >> 18) & 63];
		encoded += kAlphabet[(group >> 12) & 63];
		encoded += available > 1 ? kAlphabet[(group >> 6) & 63] : '=';
		encoded += available > 2 ? kAlphabet[group & 63] : '=';
	}
	return encoded;
}

}  // namespace lab
