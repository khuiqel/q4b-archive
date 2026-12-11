/* NOTICE:
 * The Q4B archive format was heavily inspired by the P3A format:
 * https://github.com/ph3at/p3a-format/blob/main/p3a.h
 * License: MIT
 *
 * There are only so many ways to make a good file format, so it looks very similar because
 * it is very similar.
 * The CompressionScheme enum was explicitly matched though, to make hypothetical future
 * compatibility easier (except as a u32 instead of u64).
 */

#pragma once
#include <cstdint>
#include <string>
#include <type_traits> // std::is_trivially_copyable
#include <xxhash.h>

namespace q4b {

inline constexpr uint32_t Q4B_VERSION_GEN(int major, int minor) {
	return major*1000 + minor;
}

constexpr uint32_t Q4B_ARCHIVE_VERSION = Q4B_VERSION_GEN(0, 2);
constexpr int Q4B_MAX_PATH = 256;
constexpr char MAGIC_NUM[8] = "Q4B_YAY";

enum class CompressionScheme : uint32_t {
	Uncompressed = 0,
	lz4,
	zstd,
	zstd_dict,
	CountNormal,

	CountExtraStart = 10'000, // Schemes after this are not used by P3A
	lz4_dict,
	brotli,
	snappy,
	zlib,
	lzma,
	bzip2,
	gzip,
	stb,
	//OpenZL, //https://github.com/meta/openzl
	CountExtraEnd,

	Invalid = 0xFFFFFFFF
};

constexpr CompressionScheme LIST_OF_ENABLED_SCHEMES[] = {
	CompressionScheme::Uncompressed,
	#ifdef Q4B_ENABLE_LZ4
	CompressionScheme::lz4,
	#endif
	#ifdef Q4B_ENABLE_ZSTD
	CompressionScheme::zstd,
	#endif
	#ifdef Q4B_ENABLE_BROTLI
	CompressionScheme::brotli,
	#endif
	#ifdef Q4B_ENABLE_SNAPPY
	CompressionScheme::snappy,
	#endif
	#ifdef Q4B_ENABLE_ZLIB
	CompressionScheme::zlib,
	#endif
	#ifdef Q4B_ENABLE_LZMA
	CompressionScheme::lzma,
	#endif
	#ifdef Q4B_ENABLE_STB
	CompressionScheme::stb,
	#endif
};
constexpr size_t ENABLED_SCHEMES_COUNT = std::size(LIST_OF_ENABLED_SCHEMES);

inline bool SchemeIsEnabled(CompressionScheme scheme) {
	// If you want an O(1) lookup instead of O(n), use a switch statement
	for (CompressionScheme s : LIST_OF_ENABLED_SCHEMES) {
		if (s == scheme) return true;
	}
	return false;
}

inline XXH64_hash_t ComputeHash(void* data, size_t size) {
	return XXH3_64bits(data, size);
}

#pragma pack(push, 1)

struct ArchiveHeader {
	char magic[8];
	uint32_t flags;
	uint32_t version;
	uint64_t num_files;
	XXH64_hash_t self_hash;

	ArchiveHeader();
	void computeHash(); // Call after creating!
	bool verifyHash() const;
};
static_assert(sizeof(ArchiveHeader) == (8+4+4+8+8));
static_assert(std::is_trivially_copyable<ArchiveHeader>::value);

enum class Q4B_ArchivedFileFlags : uint32_t {
	None                         = 0,
	MetadataEmbedded             = 1 << 0,
};

inline uint32_t operator&(Q4B_ArchivedFileFlags lhs, Q4B_ArchivedFileFlags rhs) { return static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs); }
inline uint32_t operator|(Q4B_ArchivedFileFlags lhs, Q4B_ArchivedFileFlags rhs) { return static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs); }

struct ArchivedFileHeader {
	char path[Q4B_MAX_PATH];
	uint32_t flags;
	CompressionScheme compression_type;
	uint64_t compressed_size;
	uint64_t uncompressed_size;
	uint64_t offset;
	XXH64_hash_t compressed_hash;
	XXH64_hash_t uncompressed_hash;
	//TODO: self_hash?

	inline void setFlag(Q4B_ArchivedFileFlags flag) { flags |= static_cast<uint32_t>(flag); }
	inline void unsetFlag(Q4B_ArchivedFileFlags flag) { flags &= ~static_cast<uint32_t>(flag); }
	inline bool getFlag(Q4B_ArchivedFileFlags flag) const { return flags & static_cast<uint32_t>(flag); }

	/* Returns true given the following conditions:
	 * 1. no backslashes
	 * 2. last byte in array is \0 (to be able to make it a string)
	 * 3. end of string to end of array is \0
	 * 4. no NTFS-invalid characters (:, *, ", ?, <, >, |)
	 * Assumes the path is UTF-8.
	 */
	bool pathIsValid() const;

	/* Writes the path, making the following conversions:
	 * 1. replaces backslashes with forward slashes
	 * 2. fills remainder of array with \0
	 * Does not do the following:
	 * 1. verify the string fits in the array
	 * 2. verify the path makes sense ("/////" technically works)
	 * 3. remove NTFS-invalid characters (:, *, ", ?, <, >, |)
	 * 4. convert the path to lowercase (different from P3A!)
	 * Assumes the path is UTF-8.
	 */
	void setPath(const std::string& path);
};
static_assert(sizeof(ArchivedFileHeader) == (Q4B_MAX_PATH+4+4+8+8+8+8+8));
static_assert(std::is_trivially_copyable<ArchivedFileHeader>::value);

#pragma pack(pop)

enum class Q4B_CompressionFileFlags : uint32_t {
	None                         = 0,
	DoWriteMetadata              = 1 << 0,
	TreatFileAsAlreadyCompressed = 1 << 1, // TODO: How to handle the uncompressed size? Add unknown size flag to the file header?
};

inline uint32_t operator&(Q4B_CompressionFileFlags lhs, Q4B_CompressionFileFlags rhs) { return static_cast<uint32_t>(lhs) & static_cast<uint32_t>(rhs); }
inline uint32_t operator|(Q4B_CompressionFileFlags lhs, Q4B_CompressionFileFlags rhs) { return static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs); }

} // namespace q4b
