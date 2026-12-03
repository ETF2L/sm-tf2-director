// Copyright 2026 ETF2L Contributors, Dave
//
// A plain LZMA1 decoder after the reference decoder of the LZMA SDK
// (LzmaSpec.cpp by Igor Pavlov, public domain), reduced to what Valve's lumps
// need: the whole output stays in memory, so the output is the dictionary.
#include "director/bsp/lzma.h"

#include <array>
#include <cstring>

namespace director::bsp {

namespace {

constexpr size_t kHeaderSize = 17;

constexpr int kNumBitModelTotalBits = 11;
constexpr uint32_t kBitModelTotal = 1u << kNumBitModelTotalBits;
constexpr int kNumMoveBits = 5;
constexpr uint32_t kTopValue = 1u << 24;
using Prob = uint16_t;
constexpr Prob kProbInit = kBitModelTotal / 2;

constexpr int kNumPosBitsMax = 4;
constexpr int kNumStates = 12;
constexpr int kNumLenToPosStates = 4;
constexpr int kNumAlignBits = 4;
constexpr int kStartPosModelIndex = 4;
constexpr int kEndPosModelIndex = 14;
constexpr int kNumFullDistances = 1 << (kEndPosModelIndex >> 1);
constexpr uint32_t kMatchMinLen = 2;

struct DecodeError {
	const char *what;
};

class RangeDecoder {
public:
	RangeDecoder(const uint8_t *data, size_t size) : data_(data), size_(size) {
		if (NextByte() != 0) {
			throw DecodeError{"the range coder does not start with a zero byte"};
		}
		for (int i = 0; i < 4; i++) {
			code_ = (code_ << 8) | NextByte();
		}
		if (code_ == range_) {
			throw DecodeError{"the range coder starts corrupted"};
		}
	}

	uint32_t DecodeDirectBits(int numBits) {
		uint32_t result = 0;
		do {
			range_ >>= 1;
			code_ -= range_;
			uint32_t mask = 0u - (code_ >> 31);
			code_ += range_ & mask;
			if (code_ == range_) {
				throw DecodeError{"corrupted direct bits"};
			}
			Normalize();
			result <<= 1;
			result += mask + 1;
		} while (--numBits);
		return result;
	}

	uint32_t DecodeBit(Prob &prob) {
		uint32_t value = prob;
		uint32_t bound = (range_ >> kNumBitModelTotalBits) * value;
		uint32_t symbol;
		if (code_ < bound) {
			value += (kBitModelTotal - value) >> kNumMoveBits;
			range_ = bound;
			symbol = 0;
		} else {
			value -= value >> kNumMoveBits;
			code_ -= bound;
			range_ -= bound;
			symbol = 1;
		}
		prob = static_cast<Prob>(value);
		Normalize();
		return symbol;
	}

private:
	uint8_t NextByte() {
		if (position_ >= size_) {
			throw DecodeError{"the compressed data ends early"};
		}
		return data_[position_++];
	}

	void Normalize() {
		if (range_ < kTopValue) {
			range_ <<= 8;
			code_ = (code_ << 8) | NextByte();
		}
	}

	const uint8_t *data_;
	size_t size_;
	size_t position_ = 0;
	uint32_t range_ = 0xFFFFFFFFu;
	uint32_t code_ = 0;
};

template <int NumBits>
struct BitTree {
	std::array<Prob, 1u << NumBits> probs;

	BitTree() { probs.fill(kProbInit); }

	uint32_t Decode(RangeDecoder &rc) {
		uint32_t m = 1;
		for (int i = 0; i < NumBits; i++) {
			m = (m << 1) + rc.DecodeBit(probs[m]);
		}
		return m - (1u << NumBits);
	}

	uint32_t ReverseDecode(RangeDecoder &rc) { return ReverseDecodeProbs(probs.data(), NumBits, rc); }

	static uint32_t ReverseDecodeProbs(Prob *probs, int numBits, RangeDecoder &rc) {
		uint32_t m = 1, symbol = 0;
		for (int i = 0; i < numBits; i++) {
			uint32_t bit = rc.DecodeBit(probs[m]);
			m = (m << 1) + bit;
			symbol |= bit << i;
		}
		return symbol;
	}
};

struct LenDecoder {
	Prob choice = kProbInit;
	Prob choice2 = kProbInit;
	BitTree<3> low[1 << kNumPosBitsMax];
	BitTree<3> mid[1 << kNumPosBitsMax];
	BitTree<8> high;

	uint32_t Decode(RangeDecoder &rc, uint32_t posState) {
		if (rc.DecodeBit(choice) == 0) {
			return low[posState].Decode(rc);
		}
		if (rc.DecodeBit(choice2) == 0) {
			return 8 + mid[posState].Decode(rc);
		}
		return 16 + high.Decode(rc);
	}
};

class Decoder {
public:
	Decoder(const uint8_t *properties, std::vector<uint8_t> &output) : output_(output) {
		uint32_t d = properties[0];
		if (d >= 9 * 5 * 5) {
			throw DecodeError{"invalid LZMA properties"};
		}
		lc_ = d % 9;
		d /= 9;
		lp_ = d % 5;
		pb_ = d / 5;
		literalProbs_.assign(size_t{0x300} << (lc_ + lp_), kProbInit);
		posDecoders_.fill(kProbInit);
		isMatch_.fill(kProbInit);
		isRep_.fill(kProbInit);
		isRepG0_.fill(kProbInit);
		isRepG1_.fill(kProbInit);
		isRepG2_.fill(kProbInit);
		isRep0Long_.fill(kProbInit);
	}

	void Decode(RangeDecoder &rc, uint32_t unpackSize) {
		uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
		uint32_t state = 0;
		while (unpackSize > 0) {
			uint32_t posState = static_cast<uint32_t>(output_.size()) & ((1u << pb_) - 1);
			uint32_t stateIndex = (state << kNumPosBitsMax) + posState;
			if (rc.DecodeBit(isMatch_[stateIndex]) == 0) {
				DecodeLiteral(rc, state, rep0);
				state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
				unpackSize--;
				continue;
			}
			uint32_t length;
			if (rc.DecodeBit(isRep_[state]) != 0) {
				if (output_.empty()) {
					throw DecodeError{"a repeated match before any output"};
				}
				if (rc.DecodeBit(isRepG0_[state]) == 0) {
					if (rc.DecodeBit(isRep0Long_[stateIndex]) == 0) {
						state = state < 7 ? 9 : 11;
						output_.push_back(ByteAt(rep0 + 1));
						unpackSize--;
						continue;
					}
				} else {
					uint32_t distance;
					if (rc.DecodeBit(isRepG1_[state]) == 0) {
						distance = rep1;
					} else {
						if (rc.DecodeBit(isRepG2_[state]) == 0) {
							distance = rep2;
						} else {
							distance = rep3;
							rep3 = rep2;
						}
						rep2 = rep1;
					}
					rep1 = rep0;
					rep0 = distance;
				}
				length = repLenDecoder_.Decode(rc, posState);
				state = state < 7 ? 8 : 11;
			} else {
				rep3 = rep2;
				rep2 = rep1;
				rep1 = rep0;
				length = lenDecoder_.Decode(rc, posState);
				state = state < 7 ? 7 : 10;
				rep0 = DecodeDistance(rc, length);
				if (rep0 == 0xFFFFFFFFu) {
					throw DecodeError{"an end marker before the expected size"};
				}
				if (rep0 >= output_.size()) {
					throw DecodeError{"a match reaches before the start of the output"};
				}
			}
			length += kMatchMinLen;
			if (length > unpackSize) {
				throw DecodeError{"a match runs past the expected size"};
			}
			CopyMatch(rep0 + 1, length);
			unpackSize -= length;
		}
	}

private:
	uint8_t ByteAt(uint32_t distance) const {
		if (distance > output_.size()) {
			throw DecodeError{"a match reaches before the start of the output"};
		}
		return output_[output_.size() - distance];
	}

	void CopyMatch(uint32_t distance, uint32_t length) {
		for (uint32_t i = 0; i < length; i++) {
			output_.push_back(ByteAt(distance));
		}
	}

	void DecodeLiteral(RangeDecoder &rc, uint32_t state, uint32_t rep0) {
		uint32_t previousByte = output_.empty() ? 0 : output_.back();
		uint32_t totalPos = static_cast<uint32_t>(output_.size());
		uint32_t literalState = ((totalPos & ((1u << lp_) - 1)) << lc_) + (previousByte >> (8 - lc_));
		Prob *probs = &literalProbs_[size_t{0x300} * literalState];
		uint32_t symbol = 1;
		if (state >= 7) {
			uint32_t matchByte = ByteAt(rep0 + 1);
			do {
				uint32_t matchBit = (matchByte >> 7) & 1;
				matchByte <<= 1;
				uint32_t bit = rc.DecodeBit(probs[((1 + matchBit) << 8) + symbol]);
				symbol = (symbol << 1) | bit;
				if (matchBit != bit) {
					break;
				}
			} while (symbol < 0x100);
		}
		while (symbol < 0x100) {
			symbol = (symbol << 1) | rc.DecodeBit(probs[symbol]);
		}
		output_.push_back(static_cast<uint8_t>(symbol - 0x100));
	}

	uint32_t DecodeDistance(RangeDecoder &rc, uint32_t length) {
		uint32_t lenState = length < kNumLenToPosStates - 1 ? length : kNumLenToPosStates - 1;
		uint32_t posSlot = posSlotDecoders_[lenState].Decode(rc);
		if (posSlot < kStartPosModelIndex) {
			return posSlot;
		}
		int numDirectBits = static_cast<int>((posSlot >> 1) - 1);
		uint32_t distance = (2 | (posSlot & 1)) << numDirectBits;
		if (posSlot < kEndPosModelIndex) {
			return distance + BitTree<1>::ReverseDecodeProbs(posDecoders_.data() + distance - posSlot, numDirectBits, rc);
		}
		distance += rc.DecodeDirectBits(numDirectBits - kNumAlignBits) << kNumAlignBits;
		return distance + alignDecoder_.ReverseDecode(rc);
	}

	std::vector<uint8_t> &output_;
	uint32_t lc_ = 0, lp_ = 0, pb_ = 0;
	std::vector<Prob> literalProbs_;
	BitTree<6> posSlotDecoders_[kNumLenToPosStates];
	BitTree<kNumAlignBits> alignDecoder_;
	std::array<Prob, 1 + kNumFullDistances - kEndPosModelIndex> posDecoders_;
	std::array<Prob, kNumStates << kNumPosBitsMax> isMatch_;
	std::array<Prob, kNumStates> isRep_, isRepG0_, isRepG1_, isRepG2_;
	std::array<Prob, kNumStates << kNumPosBitsMax> isRep0Long_;
	LenDecoder lenDecoder_, repLenDecoder_;
};

uint32_t ReadU32(const uint8_t *data) {
	return uint32_t{data[0]} | (uint32_t{data[1]} << 8) | (uint32_t{data[2]} << 16) | (uint32_t{data[3]} << 24);
}

}  // namespace

bool IsValveLzma(const uint8_t *data, size_t size) {
	return size >= kHeaderSize && std::memcmp(data, "LZMA", 4) == 0;
}

std::string DecompressValveLzma(const uint8_t *data, size_t size, size_t maxSize, std::vector<uint8_t> &output) {
	if (!IsValveLzma(data, size)) {
		return "no LZMA header";
	}
	uint32_t actualSize = ReadU32(data + 4);
	uint32_t compressedSize = ReadU32(data + 8);
	if (actualSize > maxSize) {
		return "claims " + std::to_string(actualSize) + " decompressed bytes, more than the " +
		       std::to_string(maxSize) + " it may hold";
	}
	if (compressedSize > size - kHeaderSize) {
		return "claims " + std::to_string(compressedSize) + " compressed bytes, has " +
		       std::to_string(size - kHeaderSize);
	}
	output.clear();
	output.reserve(actualSize);
	try {
		RangeDecoder rc(data + kHeaderSize, compressedSize);
		Decoder decoder(data + 12, output);
		decoder.Decode(rc, actualSize);
	} catch (const DecodeError &error) {
		return std::string("LZMA: ") + error.what;
	}
	return "";
}

}  // namespace director::bsp
