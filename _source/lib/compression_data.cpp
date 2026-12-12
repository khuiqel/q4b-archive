#include "compression_data.hpp"
#include <charconv> // std::from_chars
#include <climits> // INT_MAX
#include <iostream>

namespace q4b {
int CompressionSchemeFunctions::ConvertStringToLevel(const std::string& LEVEL, int* clevel) const {
	int val;
	std::from_chars_result res = std::from_chars(LEVEL.data(), LEVEL.data() + LEVEL.size(), val);
	if (res.ec != std::errc() || res.ptr != LEVEL.data() + LEVEL.size()) {
		return -1;
	}
	*clevel = val;
	return 0;
}
} // namespace q4b

#ifdef Q4B_ENABLE_LZ4
#include <lz4hc.h>
#include <lz4frame.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Lz4::GetMaxSize() const {
	//TODO
	return LZ4_MAX_INPUT_SIZE;
}

template <bool GenericExport>
static uint64_t CompressionFunction_Lz4(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) noexcept {
	uint64_t compressedSize;
	if (flags & q4b::Q4B_CompressionFileFlags::DoWriteMetadata) {
		// Setup
		LZ4F_preferences_t prefs = {}; // LZ4F_INIT_PREFERENCES will set to the defaults, but 0 is also interpreted as default
		prefs.compressionLevel = clevel;
		prefs.nbWorkers = 1; //TODO

		if constexpr (GenericExport) {
			prefs.frameInfo.contentSize = uncompressedSize; // This writes 8 extra bytes
			prefs.frameInfo.contentChecksumFlag = LZ4F_contentChecksumEnabled;
			prefs.frameInfo.blockChecksumFlag = LZ4F_blockChecksumEnabled;
		} else {
			prefs.frameInfo.contentChecksumFlag = LZ4F_noContentChecksum; // Default already 0
			prefs.frameInfo.blockChecksumFlag = LZ4F_noBlockChecksum; // Default already 0
		}

		// Compress
		uint64_t compressedBufSize = LZ4F_compressFrameBound(uncompressedSize, &prefs);
		*outputData = new char[compressedBufSize];
		compressedSize = LZ4F_compressFrame((void*)(*outputData), compressedBufSize, (const void*)inputData, uncompressedSize, &prefs);
		// HC compression function follows LZ4's old parameter order, but frame compression follows Zstd's...
	} else {
		// Compress (TODO)
		//TODO: loop LZ4_MAX_INPUT_SIZE at a time
		int compressedBufSize = LZ4_compressBound(uncompressedSize);
		*outputData = new char[compressedBufSize];
		compressedSize = LZ4_compress_HC((const char*)inputData, (char*)(*outputData), uncompressedSize, compressedBufSize, clevel);
	}

	return compressedSize;
}

uint64_t CompressionSchemeFunctions_Lz4::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Lz4<false>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Lz4::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Lz4<true>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Lz4::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	//TODO
	*outputData = new char[originalSize];
	int decompressedSize = LZ4_decompress_safe((const char*)inputData, (char*)(*outputData), compressedSize, originalSize);
	return decompressedSize;
}

uint64_t CompressionSchemeFunctions_Lz4::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	LZ4F_dctx* dctx;
	LZ4F_createDecompressionContext(&dctx, LZ4F_VERSION);
	const LZ4F_decompressOptions_t dOpt = { 0, 1, 0, 0 };

	LZ4F_frameInfo_t frameInfo;
	size_t frameInfoSize = compressedSize;
	size_t ret = LZ4F_getFrameInfo(dctx, &frameInfo, inputData, &frameInfoSize);
	uint64_t decompressedBufSize = frameInfo.contentSize;
	if (frameInfo.contentSize == 0) {
		//https://stackoverflow.com/questions/25740471/lz4-library-decompressed-data-upper-bound-size-estimation#25755758
		if (compressedSize < 10) {
			//invalid LZ4 stream
			// return -1ui64;
		}
		decompressedBufSize = 24 + 255 * (compressedSize - 10);
	}
	*outputData = new char[decompressedBufSize];

	size_t srcPos = frameInfoSize;
	size_t dstPos = 0;
	do {
		size_t srcSize = compressedSize - srcPos;
		size_t dstSize = decompressedBufSize - dstPos;
		ret = LZ4F_decompress(dctx, (char*)(*outputData) + dstPos, &dstSize, (const char*)inputData + srcPos, &srcSize, &dOpt);
		srcPos += srcSize;
		dstPos += dstSize;
		if (LZ4F_isError(ret)) [[unlikely]] {
			std::cerr << "Decompression error: " << LZ4F_getErrorName(ret) << std::endl;
			LZ4F_freeDecompressionContext(dctx);
			delete[] *outputData;
			return 0;
		}
	} while (srcPos < compressedSize);

	LZ4F_freeDecompressionContext(dctx);
	return dstPos;
}

CompressionSchemeFunctions_Lz4::~CompressionSchemeFunctions_Lz4() {
	//TODO: free cctx
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_ZSTD
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Zstd::GetMaxSize() const {
	return INT64_MAX;
}

int CompressionSchemeFunctions_Zstd::ConvertStringToLevel(const std::string& LEVEL, int* clevel) const {
	if (LEVEL == "max" || LEVEL == "MAX") {
		*clevel = INT_MAX;
		return 0;
	} else {
		return CompressionSchemeFunctions::ConvertStringToLevel(LEVEL, clevel);
	}
}

// Adapted from setMaxCompression(ZSTD_compressionParameters*) in programs/zstdcli.c
static inline void zstd_setMaxCompression(ZSTD_CCtx* cctx) {
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_windowLog,        ZSTD_cParam_getBounds(ZSTD_c_windowLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_chainLog,         ZSTD_cParam_getBounds(ZSTD_c_chainLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_hashLog,          ZSTD_cParam_getBounds(ZSTD_c_hashLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_searchLog,        ZSTD_cParam_getBounds(ZSTD_c_searchLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_minMatch,         ZSTD_cParam_getBounds(ZSTD_c_minMatch).lowerBound); // lowerBound
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_targetLength,     ZSTD_cParam_getBounds(ZSTD_c_targetLength).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_strategy,         ZSTD_cParam_getBounds(ZSTD_c_strategy).upperBound);

	ZSTD_CCtx_setParameter(cctx, ZSTD_c_overlapLog,       ZSTD_cParam_getBounds(ZSTD_c_overlapLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_ldmHashLog,       ZSTD_cParam_getBounds(ZSTD_c_ldmHashLog).upperBound);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_ldmHashRateLog,   0);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_ldmMinMatch,      16);
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_ldmBucketSizeLog, ZSTD_cParam_getBounds(ZSTD_c_ldmBucketSizeLog).upperBound);

	// Setting ZSTD_c_enableLongDistanceMatching is *sometimes* necessary, despite claiming to be auto-set by windowLog and strategy
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_enableLongDistanceMatching, 1);
	// Does not appear necessary to set the compression level
	// ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, ZSTD_maxCLevel());
}

template <bool GenericExport>
static uint64_t CompressionFunction_Zstd(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) noexcept {
	ZSTD_CCtx* cctx = ZSTD_createCCtx();
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_nbWorkers, 1); //TODO
	if (clevel == INT_MAX) [[unlikely]] {
		zstd_setMaxCompression(cctx);
	} else {
		ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, clevel);
		// Other parameters are automatically set given the compression level (that would've been a huge headache otherwise)
	}

	if constexpr (GenericExport) {
		ZSTD_CCtx_setParameter(cctx, ZSTD_c_contentSizeFlag, 1); // Default already 1
		ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
	} else {
		ZSTD_CCtx_setParameter(cctx, ZSTD_c_contentSizeFlag, 0);
		ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 0); // Default already 0
	}
	ZSTD_CCtx_setParameter(cctx, ZSTD_c_dictIDFlag, 0); // Not necessary
	(void) flags;

	uint64_t compressedBufSize = ZSTD_compressBound(uncompressedSize);
	*outputData = new char[compressedBufSize];
	uint64_t compressedSize = ZSTD_compress2((ZSTD_CCtx*)cctx, (void*)(*outputData), compressedBufSize, (const void*)inputData, uncompressedSize);
	ZSTD_freeCCtx(cctx);
	return compressedSize;
}

uint64_t CompressionSchemeFunctions_Zstd::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Zstd<false>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Zstd::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Zstd<true>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Zstd::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	*outputData = new char[originalSize];
	uint64_t decompressedSize = ZSTD_decompress((void*)(*outputData), originalSize, (const void*)inputData, compressedSize);
	return decompressedSize;
}

uint64_t CompressionSchemeFunctions_Zstd::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	uint64_t decompressedBufSize = ZSTD_getFrameContentSize(inputData, compressedSize);
	if (decompressedBufSize == ZSTD_CONTENTSIZE_UNKNOWN || decompressedBufSize == ZSTD_CONTENTSIZE_ERROR) {
		decompressedBufSize = ZSTD_decompressBound(inputData, compressedSize);
		if (decompressedBufSize == ZSTD_CONTENTSIZE_ERROR) {
			std::cout << "could not determine bound of data\n";
			decompressedBufSize = 1 << 30;
		}
	}
	*outputData = new char[decompressedBufSize];
	uint64_t decompressedSize = ZSTD_decompress((void*)(*outputData), decompressedBufSize, (const void*)inputData, compressedSize);
	return decompressedSize;
}

CompressionSchemeFunctions_Zstd::~CompressionSchemeFunctions_Zstd() {
	//TODO: free cctx
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_BROTLI
#include <brotli/encode.h>
#include <brotli/decode.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Brotli::GetMaxSize() const {
	return INT64_MAX;
}

uint64_t CompressionSchemeFunctions_Brotli::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	size_t compressedBufSize = BrotliEncoderMaxCompressedSize(uncompressedSize); //TODO: what to do when compression level not >=2?
	*outputData = new char[compressedBufSize];
	int ret = BrotliEncoderCompress(clevel, BROTLI_DEFAULT_WINDOW, BROTLI_DEFAULT_MODE, uncompressedSize, (const uint8_t*)inputData, &compressedBufSize, (uint8_t*)(*outputData));
	// CLI default lgwin is 24, encode.h default is 22; why do these compression formats always make their CLI different?
	return compressedBufSize; // Brotli takes the buffer size as an input and changes it to the compressed size
}

uint64_t CompressionSchemeFunctions_Brotli::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	// Brotli doesn't have a frame format
	return Compress(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Brotli::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	*outputData = new char[originalSize];
	size_t size = originalSize;
	BrotliDecoderResult ret = BrotliDecoderDecompress(compressedSize, (const uint8_t*)inputData, &size, (uint8_t*)(*outputData));
	return size;
}

uint64_t CompressionSchemeFunctions_Brotli::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	*outputData = new char[compressedSize * 10]; //TODO
	size_t size = compressedSize * 10;
	BrotliDecoderResult ret = BrotliDecoderDecompress(compressedSize, (const uint8_t*)inputData, &size, (uint8_t*)(*outputData));
	return size;
}

CompressionSchemeFunctions_Brotli::~CompressionSchemeFunctions_Brotli() {
	//TODO?
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_SNAPPY
#include <snappy.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Snappy::GetMaxSize() const {
	return UINT32_MAX;
}

uint64_t CompressionSchemeFunctions_Snappy::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	*outputData = new char[snappy::MaxCompressedLength(uncompressedSize)];
	size_t compressedSize;
	// No option for disabling the uncompressed size being stored, or really any other options
	snappy::RawCompress((const char*)inputData, uncompressedSize, (char*)(*outputData), &compressedSize, snappy::CompressionOptions(clevel));
	return compressedSize;
}

uint64_t CompressionSchemeFunctions_Snappy::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	// Snappy hasn't implemented its frame format (described in framing_format.txt)
	return Compress(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Snappy::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	*outputData = new char[originalSize];
	bool ret = snappy::RawUncompress((const char*)inputData, compressedSize, (char*)(*outputData));
	return originalSize;
}

uint64_t CompressionSchemeFunctions_Snappy::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	size_t decompressedSize;
	bool ret = snappy::GetUncompressedLength((const char*)inputData, compressedSize, &decompressedSize);
	*outputData = new char[decompressedSize];
	ret = snappy::RawUncompress((const char*)inputData, compressedSize, (char*)(*outputData));
	return decompressedSize;
}

CompressionSchemeFunctions_Snappy::~CompressionSchemeFunctions_Snappy() {
	//TODO?
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_ZLIB
#include <zlib-ng.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Zlib::GetMaxSize() const {
	//TODO
	return INT64_MAX;
}

uint64_t CompressionSchemeFunctions_Zlib::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	size_t compressedBufSize = zng_compressBound(uncompressedSize);
	*outputData = new char[compressedBufSize];
	int32_t ret = zng_compress2((uint8_t*)*outputData, &compressedBufSize, (const uint8_t*)inputData, uncompressedSize, clevel);
	if (ret != Z_OK) {
		//TODO
		delete[] *outputData;
		return 0;
	}
	return compressedBufSize;
}

uint64_t CompressionSchemeFunctions_Zlib::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return Compress(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Zlib::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	*outputData = new char[originalSize];
	size_t destLen = originalSize;
	int32_t ret = zng_uncompress((uint8_t*)*outputData, &destLen, (const uint8_t*)inputData, compressedSize);
	if (ret != Z_OK) {
		//TODO
		delete[] *outputData;
		return 0;
	}
	return destLen;
}

uint64_t CompressionSchemeFunctions_Zlib::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	*outputData = new char[compressedSize * 10]; // TODO
	size_t destLen = compressedSize * 10;
	int32_t ret = zng_uncompress((uint8_t*)*outputData, &destLen, (const uint8_t*)inputData, compressedSize);
	if (ret != Z_OK) {
		//TODO
		delete[] *outputData;
		return 0;
	}
	return destLen;
}

CompressionSchemeFunctions_Zlib::~CompressionSchemeFunctions_Zlib() {
	//TODO?
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_LZMA
#include <lzma.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Lzma::GetMaxSize() const {
	return INT64_MAX;
}

int CompressionSchemeFunctions_Lzma::ConvertStringToLevel(const std::string& LEVEL, int* clevel) const {
	int val;
	std::from_chars_result res = std::from_chars(LEVEL.data(), LEVEL.data() + LEVEL.size(), val);
	if (res.ec != std::errc()) {
		return -1;
	}
	if (res.ptr == LEVEL.data() + LEVEL.size() - 1) {
		if (*res.ptr == 'e') {
			val |= LZMA_PRESET_EXTREME;
		} else {
			return -1;
		}
	} else if (res.ptr != LEVEL.data() + LEVEL.size()) {
		return -1;
	}
	*clevel = val;
	return 0;
}

template <bool GenericExport>
static uint64_t CompressionFunction_Lzma(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) noexcept {
	size_t compressedBufSize = lzma_stream_buffer_bound(uncompressedSize);
	*outputData = new char[compressedBufSize];
	size_t out_pos = 0;
	lzma_ret ret = lzma_easy_buffer_encode(
		clevel, GenericExport ? LZMA_CHECK_CRC32 : LZMA_CHECK_NONE, NULL,
		(const uint8_t*)inputData, uncompressedSize,
		(uint8_t*)*outputData, &out_pos, compressedBufSize
	);
	if (ret != LZMA_OK) {
		//TODO
		delete[] *outputData;
		return 0;
	}
	return out_pos;
}

uint64_t CompressionSchemeFunctions_Lzma::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Lzma<false>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Lzma::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	return CompressionFunction_Lzma<true>(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Lzma::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	*outputData = new char[originalSize];
	uint64_t memlimit = INT64_MAX;
	size_t in_pos = 0, out_pos = 0;
	lzma_ret ret = lzma_stream_buffer_decode(&memlimit, LZMA_IGNORE_CHECK, NULL, (const uint8_t*)inputData, &in_pos, compressedSize, (uint8_t*)*outputData, &out_pos, originalSize);
	if (ret != LZMA_OK || out_pos != originalSize) {
		//TODO
		delete[] *outputData;
		return 0;
	}
	return out_pos;
}

uint64_t CompressionSchemeFunctions_Lzma::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	// This could be called on .xz, .lzma, or .lz files, so lzma_auto_decoder() must be used
	*outputData = new char[compressedSize * 10]; // TODO
	lzma_stream strm = LZMA_STREAM_INIT;
	lzma_ret ret = lzma_auto_decoder(&strm, UINT64_MAX, LZMA_CONCATENATED);
	if (ret != LZMA_OK) {
		// TODO
		return 0;
	}
	strm.next_in = (const uint8_t*)inputData;
	strm.avail_in = compressedSize;
	strm.next_out = (uint8_t*)*outputData;
	strm.avail_out = compressedSize * 10; //TODO

	uint64_t decompressedSize;
	while (true) {
		ret = lzma_code(&strm, LZMA_FINISH);

		if (ret == LZMA_STREAM_END) {
			decompressedSize = compressedSize * 10 - strm.avail_out; // TODO
			break;
		} else if (ret == LZMA_OK) {
			if (strm.avail_out == 0) {
				delete[] *outputData;
				return 0;
			}
			continue;
		}

		delete[] *outputData;
		return 0;
	}

	lzma_end(&strm);
	return decompressedSize;
}

CompressionSchemeFunctions_Lzma::~CompressionSchemeFunctions_Lzma() {
	//TODO?
}

} // namespace q4b
#endif

#ifdef Q4B_ENABLE_STB
#define STB_DEFINE
#include <deprecated/stb_compress.h>

namespace q4b {

uint64_t CompressionSchemeFunctions_Stb::GetMaxSize() const {
	// The format itself allows 64-bit sizes, but the reference implementation takes a 32-bit int
	return UINT32_MAX;
}

uint64_t CompressionSchemeFunctions_Stb::Compress(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	// Only outputs frames
	return Compress_GenericExport(clevel, flags, inputData, uncompressedSize, outputData);
}

uint64_t CompressionSchemeFunctions_Stb::Compress_GenericExport(int clevel, q4b::Q4B_CompressionFileFlags flags, const char* inputData, uint64_t uncompressedSize, char** outputData) const noexcept {
	// Size from binary_to_compressed_c() in Imgui misc/fonts/binary_to_compressed_c.cpp,
	// which is almost identical to stb_compress_tofile()/stb_compress_intofile(),
	// which is a "total guess". stb_compress is deprecated for a reason.
	uint64_t compressedBufSize = uncompressedSize + 512 + (uncompressedSize >> 2) + sizeof(int);
	*outputData = new char[compressedBufSize];
	stb_uint compressedSize = stb_compress((unsigned char*)(*outputData), (const unsigned char*)inputData, uncompressedSize);
	return compressedSize;
}

uint64_t CompressionSchemeFunctions_Stb::Decompress(const char* inputData, uint64_t compressedSize, char** outputData, uint64_t originalSize) const noexcept {
	if (compressedSize < 16) [[unlikely]] {
		// Too small for header
		return 0;
	}
	*outputData = new char[originalSize];
	stb_uint decompressedSize = stb_decompress((unsigned char*)(*outputData), (const unsigned char*)inputData, compressedSize);
	return decompressedSize;
}

uint64_t CompressionSchemeFunctions_Stb::Decompress_UnknownSize(const char* inputData, uint64_t compressedSize, char** outputData) const noexcept {
	if (compressedSize < 16) [[unlikely]] {
		// Too small for header
		return 0;
	}
	stb_uint decompressedBufSize = stb_decompress_length((const unsigned char*)inputData);
	*outputData = new char[decompressedBufSize];
	stb_uint decompressedSize = stb_decompress((unsigned char*)(*outputData), (const unsigned char*)inputData, compressedSize);
	return decompressedSize;
}

CompressionSchemeFunctions_Stb::~CompressionSchemeFunctions_Stb() {
	//TODO?
}

} // namespace q4b
#endif
