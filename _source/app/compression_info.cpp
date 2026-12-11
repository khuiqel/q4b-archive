#include "compression_info.hpp"
#include <climits> // INT_MAX

namespace q4b {
void CompressionSchemeInfo_Uncompressed::Initialize_Gui() {
	char* str = new char[2];
	str[0] = '0'; str[1] = '\0';
	clevel_str.push_back(str);
	clevel_val.push_back(0);
	clevel_default_idx = 0;
}
} // namespace q4b

#ifdef Q4B_ENABLE_LZ4
#include <lz4frame.h>
namespace q4b {
void CompressionSchemeInfo_Lz4::Initialize_Gui() {
	clevel_str.reserve(LZ4F_compressionLevel_max());
	clevel_val.reserve(LZ4F_compressionLevel_max());

	for (int i = 1; i <= LZ4F_compressionLevel_max(); i++) {
		std::string level = std::to_string(i);
		if (i == 1) { // LZ4_CLEVEL_DEFAULT
			level += " (CLI default)";
			clevel_default_idx = clevel_val.size();
			// Note: level 1 and 2 are identical, see k_clTable in lz4hc.c
		} else if (i == 9) { // LZ4HC_CLEVEL_DEFAULT
			level += " (HC default)";
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_ZSTD
#include <zstd.h>
namespace q4b {
void CompressionSchemeInfo_Zstd::Initialize_Gui() {
	clevel_str.reserve(ZSTD_maxCLevel()+1);
	clevel_val.reserve(ZSTD_maxCLevel()+1);

	for (int i = 1; i <= ZSTD_maxCLevel(); i++) {
		std::string level = std::to_string(i);
		if (i > 19) { // ZSTDCLI_CLEVEL_MAX
			level += " --ultra";
			// CLI disables values >19, but the zstd lib doesn't care
			// Values needing --ultra tend to disable/reduce multi-threading though
		}
		if (i == ZSTD_defaultCLevel()) {
			level += " (default)";
			clevel_default_idx = clevel_val.size();
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}

	const char* level = "--max (NOT RECOMMENDED)";
	char* level_str = new char[sizeof("--max (NOT RECOMMENDED)")+1];
	std::copy(level, level+sizeof("--max (NOT RECOMMENDED)"), level_str);
	clevel_str.push_back(level_str);
	clevel_val.push_back(INT_MAX);
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_BROTLI
#include <brotli/encode.h>
namespace q4b {
void CompressionSchemeInfo_Brotli::Initialize_Gui() {
	clevel_str.reserve((BROTLI_MAX_QUALITY - BROTLI_MIN_QUALITY) + 1);
	clevel_val.reserve((BROTLI_MAX_QUALITY - BROTLI_MIN_QUALITY) + 1);

	for (int i = BROTLI_MIN_QUALITY; i <= BROTLI_MAX_QUALITY; i++) {
		std::string level = std::to_string(i);
		if (i == BROTLI_MAX_QUALITY) {
			level += " --best";
		}
		if (i == BROTLI_DEFAULT_QUALITY) {
			// Default quality is highest quality, so no need to split these conditionals
			level += " (default)";
			clevel_default_idx = clevel_val.size();
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_SNAPPY
#include <snappy.h>
namespace q4b {
void CompressionSchemeInfo_Snappy::Initialize_Gui() {
	constexpr int SnappyMinLevel = snappy::CompressionOptions::MinCompressionLevel();
	constexpr int SnappyMaxLevel = snappy::CompressionOptions::MaxCompressionLevel();
	constexpr int SnappyDefaultLevel = snappy::CompressionOptions::DefaultCompressionLevel();

	clevel_str.reserve((SnappyMaxLevel - SnappyMinLevel) + 1);
	clevel_val.reserve((SnappyMaxLevel - SnappyMinLevel) + 1);

	for (int i = SnappyMinLevel; i <= SnappyMaxLevel; i++) {
		std::string level = std::to_string(i);
		if (i == SnappyDefaultLevel) {
			level += " (default)";
			clevel_default_idx = clevel_val.size();
		}
		if (i == 2) {
			level += " (experimental)";
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_ZLIB
#include <zlib-ng.h>
namespace q4b {
void CompressionSchemeInfo_Zlib::Initialize_Gui() {
	clevel_str.reserve((Z_BEST_COMPRESSION - Z_BEST_SPEED) + 2);
	clevel_val.reserve((Z_BEST_COMPRESSION - Z_BEST_SPEED) + 2);

	const char* level = "0 (uncompressed)";
	char* level_str = new char[sizeof("0 (uncompressed)")+1];
	std::copy(level, level+sizeof("0 (uncompressed)"), level_str);
	clevel_str.push_back(level_str);
	clevel_val.push_back(Z_NO_COMPRESSION);

	for (int i = Z_BEST_SPEED; i <= Z_BEST_COMPRESSION; i++) {
		std::string level = std::to_string(i);
		if (i == 6) { // Z_DEFAULT_COMPRESSION from deflateParams() and zng_deflateInit()
			level += " (default)";
			clevel_default_idx = clevel_val.size();
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_LZMA
#include <lzma.h>
namespace q4b {
void CompressionSchemeInfo_Lzma::Initialize_Gui() {
	constexpr int LzmaMinLevel = 0;
	constexpr int LzmaMaxLevel = 9;
	constexpr int LzmaDefaultLevel = LZMA_PRESET_DEFAULT;

	clevel_str.reserve((LzmaMaxLevel - LzmaMinLevel + 1) * 2);
	clevel_val.reserve((LzmaMaxLevel - LzmaMinLevel + 1) * 2);

	for (int i = LzmaMinLevel; i <= LzmaMaxLevel; i++) {
		std::string level = std::to_string(i);
		if (i == LzmaDefaultLevel) {
			level += " (default)";
			clevel_default_idx = clevel_val.size();
		}
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i);
	}

	for (int i = LzmaMinLevel; i <= LzmaMaxLevel; i++) {
		std::string level = std::to_string(i);
		level += "e";
		char* level_str = new char[level.size()+1];
		std::copy(level.begin(), level.end(), level_str);
		level_str[level.size()] = '\0';
		clevel_str.push_back(level_str);
		clevel_val.push_back(i | LZMA_PRESET_EXTREME);
	}
}
} // namespace q4b
#endif

#ifdef Q4B_ENABLE_STB
namespace q4b {
void CompressionSchemeInfo_Stb::Initialize_Gui() {
	char* str = new char[2];
	str[0] = '0'; str[1] = '\0';
	clevel_str.push_back(str);
	clevel_val.push_back(0);
	clevel_default_idx = 0;
}
} // namespace q4b
#endif
