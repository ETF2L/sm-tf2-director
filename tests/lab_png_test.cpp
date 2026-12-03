// Copyright 2026 ETF2L Contributors, Dave
//
// The lab's PNG encoder, base64 and height map.
#include <cmath>
#include <string>
#include <vector>

#include "lab/height_map.h"
#include "lab/png.h"
#include "test.h"

namespace {

uint32_t BigEndianAt(const std::string &bytes, size_t offset) {
	return (static_cast<uint32_t>(static_cast<uint8_t>(bytes[offset])) << 24) |
	       (static_cast<uint32_t>(static_cast<uint8_t>(bytes[offset + 1])) << 16) |
	       (static_cast<uint32_t>(static_cast<uint8_t>(bytes[offset + 2])) << 8) |
	       static_cast<uint32_t>(static_cast<uint8_t>(bytes[offset + 3]));
}

// A floor at z 100 west of x 0, nothing east of it.
class HalfFloorWorld : public director::World {
public:
	director::Trace TraceRay(director::Vec3 start, director::Vec3 end, director::Mask) const override {
		director::Trace trace;
		trace.end = end;
		if (start.x >= 0.0f || start.z < 100.0f) {
			return trace;
		}
		trace.hit = true;
		trace.fraction = (start.z - 100.0f) / (start.z - end.z);
		trace.end = {start.x, start.y, 100.0f};
		trace.normal = {0.0f, 0.0f, 1.0f};
		return trace;
	}
	director::Trace TraceHull(director::Vec3 start, director::Vec3 end, director::Vec3, director::Vec3,
	                          director::Mask mask) const override {
		return TraceRay(start, end, mask);
	}
	bool PointOutsideWorld(director::Vec3) const override { return false; }
};

}  // namespace

TEST(LabChecksumsMatchTheirReferences) {
	const std::string iend = "IEND";
	CHECK(lab::Crc32(reinterpret_cast<const uint8_t *>(iend.data()), iend.size()) == 0xAE426082u);
	const std::string text = "Wikipedia";
	CHECK(lab::Adler32(reinterpret_cast<const uint8_t *>(text.data()), text.size()) == 0x11E60398u);
	CHECK(lab::Base64("foobar") == "Zm9vYmFy");
	CHECK(lab::Base64("fooba") == "Zm9vYmE=");
	CHECK(lab::Base64("foob") == "Zm9vYg==");
}

TEST(LabPngStoresRowsInBlocksOfAtMost65535Bytes) {
	const int width = 200, height = 200;  // 200 rows of 401 bytes: two stored blocks
	std::string png = lab::EncodeGrayAlphaPng(width, height, std::vector<uint8_t>(width * height * 2, 7));
	REQUIRE(png.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0);
	CHECK(BigEndianAt(png, 8) == 13);
	CHECK(png.compare(12, 4, "IHDR") == 0);
	CHECK(BigEndianAt(png, 16) == 200);
	CHECK(BigEndianAt(png, 20) == 200);
	size_t raw = static_cast<size_t>(height) * (1 + width * 2);
	size_t idat = 2 + 2 * 5 + raw + 4;
	CHECK(BigEndianAt(png, 33) == idat);
	CHECK(png.size() == 8 + 25 + 12 + idat + 12);
	CHECK(png.compare(png.size() - 8, 4, "IEND") == 0);
}

TEST(LabHeightMapFindsFloorsAndMarksTheRest) {
	lab::HeightMapArea area;
	area.minX = -64;
	area.maxX = 64;
	area.minY = 0;
	area.maxY = 32;
	area.topZ = 300;
	area.bottomZ = -300;
	area.cell = 16;
	lab::HeightMap map = lab::TraceHeightMap(HalfFloorWorld(), area);
	REQUIRE(map.width == 8);
	REQUIRE(map.height == 2);
	CHECK(map.HasFloor(0, 0));
	CHECK_NEAR(map.FloorAt(3, 1), 100.0, 0.001);
	CHECK(!map.HasFloor(4, 0));
	std::vector<uint8_t> pixels = lab::ShadeHeightMap(map);
	CHECK(pixels.size() == 8 * 2 * 2);
	CHECK(pixels[1] == 255);       // a floor is opaque
	CHECK(pixels[5 * 2 + 1] != 255);  // no floor: hatch or transparent
}
