#include "q4b_helpers.hpp"

#include <algorithm>
#include <charconv> // std::from_chars
#include <cstring> // memcpy
#include <fstream>
#include <iostream>
#include <sstream> // std::istringstream

namespace q4b {

CompressionSchemeInfo* SCHEME_INFO[] = {
	new CompressionSchemeInfo_Uncompressed(),
	#ifdef Q4B_ENABLE_LZ4
	new CompressionSchemeInfo_Lz4(),
	#endif
	#ifdef Q4B_ENABLE_ZSTD
	new CompressionSchemeInfo_Zstd(),
	#endif
	#ifdef Q4B_ENABLE_BROTLI
	new CompressionSchemeInfo_Brotli(),
	#endif
	#ifdef Q4B_ENABLE_SNAPPY
	new CompressionSchemeInfo_Snappy(),
	#endif
	#ifdef Q4B_ENABLE_ZLIB
	new CompressionSchemeInfo_Zlib(),
	#endif
	#ifdef Q4B_ENABLE_LZMA
	new CompressionSchemeInfo_Lzma(),
	#endif
	#ifdef Q4B_ENABLE_STB
	new CompressionSchemeInfo_Stb(),
	#endif
};
//TODO: verify there are exactly the right amount of schemes, C++ doesn't really support this

CompressionSchemeFunctions* SchemeToFunctions(CompressionScheme scheme) {
	switch (scheme) {
		case q4b::CompressionScheme::Uncompressed: [[fallthrough]];
		default:
			return nullptr;

		#ifdef Q4B_ENABLE_LZ4
		case q4b::CompressionScheme::lz4:
			return new CompressionSchemeFunctions_Lz4();
		#endif

		#ifdef Q4B_ENABLE_ZSTD
		case q4b::CompressionScheme::zstd:
			return new CompressionSchemeFunctions_Zstd();
		#endif

		#ifdef Q4B_ENABLE_BROTLI
		case q4b::CompressionScheme::brotli:
			return new CompressionSchemeFunctions_Brotli();
		#endif

		#ifdef Q4B_ENABLE_SNAPPY
		case q4b::CompressionScheme::snappy:
			return new CompressionSchemeFunctions_Snappy();
		#endif

		#ifdef Q4B_ENABLE_ZLIB
		case q4b::CompressionScheme::zlib:
			return new CompressionSchemeFunctions_Zlib();
		#endif

		#ifdef Q4B_ENABLE_LZMA
		case q4b::CompressionScheme::lzma:
			return new CompressionSchemeFunctions_Lzma();
		#endif

		#ifdef Q4B_ENABLE_STB
		case q4b::CompressionScheme::stb:
			return new CompressionSchemeFunctions_Stb();
		#endif
	}
}

void ExistencePrune(std::vector<CompressionFile>& file_list) noexcept {
	auto it = std::remove_if(file_list.begin(), file_list.end(),
		[](const auto& file) {
			std::error_code ec;
			return !std::filesystem::exists(file.data.path, ec);
		}
	);
	file_list.erase(it, file_list.end());
}

// Don't delete the return value!
static CompressionSchemeInfo* SchemeToInfo(CompressionScheme scheme) {
	for (CompressionSchemeInfo* info : SCHEME_INFO) {
		if (scheme == info->scheme) {
			return info;
		}
	}
	return nullptr;
}

template <bool extraFeatures, bool GenericExport>
std::vector<std::pair<ArchivedFileHeader, char*>> CompressFiles_internal(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept
{
	// Check for valid compression schemes and existence
	{
		bool allSchemesValid = true;
		for (int i = 0; i < file_list.size(); i++) {
			if (!SchemeIsEnabled(file_list[i].data.compression_type)) {
				messages->push_back({ ErrorSeverity::error, "Unavailable scheme: " + std::string(SchemeToDisplayStr(file_list[i].data.compression_type)) });
				allSchemesValid = false;
			}
		}
		if (!allSchemesValid) {
			return {};
		}

		bool allFilesExist = true;
		for (int i = 0; i < file_list.size(); i++) {
			if (!std::filesystem::exists(root_file_path / file_list[i].data.path)) {
				messages->push_back({ ErrorSeverity::error, std::string(file_list[i].data.path) + " doesn't exist" });
				allFilesExist = false;
				//TODO: maybe this function should copy file_list to prevent someone modifying the files
			}
		}
		if (!allFilesExist) {
			return {};
		}
	}

	// Compress files
	std::vector<std::pair<ArchivedFileHeader, char*>> compressed_files_data; compressed_files_data.reserve(file_list.size());

	for (int i = 0; i < file_list.size(); i++) {
		if constexpr (extraFeatures)
			if (exit_flag->load(std::memory_order_acquire)) [[unlikely]] {
				messages->push_back({ ErrorSeverity::info, "Quitting early" });
				return compressed_files_data;
			}

		const CompressionFile& file = file_list[i];
		char* file_data;
		const int64_t file_size = LoadFileIntoMemory(root_file_path / file.data.path, &file_data);
		if (file_size == -1) [[unlikely]] {
			messages->push_back({ ErrorSeverity::error, "Could not load file \"" + (root_file_path / file.data.path).string() + "\"" });
			compressed_files_data.push_back({ {}, nullptr });
			continue;
		}

		ArchivedFileHeader file_header;
		std::memcpy(file_header.path, file.data.path, Q4B_MAX_PATH);
		file_header.compression_type = file.data.compression_type;
		file_header.uncompressed_size = file_size;
		file_header.flags = 0;
		if constexpr (!GenericExport)
			file_header.offset = file.data.offset;

		if (file.data.compression_type == CompressionScheme::Uncompressed) {
			file_header.compressed_size = file_header.uncompressed_size;
			if constexpr (!GenericExport)
				file_header.compressed_hash = file_header.uncompressed_hash = ComputeHash(file_data, file_header.uncompressed_size);
			compressed_files_data.push_back({ file_header, file_data });
		} else {
			CompressionSchemeFunctions* functions = SchemeToFunctions(file.data.compression_type);
			if (functions == nullptr) [[unlikely]] {
				messages->push_back({ ErrorSeverity::error, "Unknown compression type for file \"" + (root_file_path / file.data.path).string() + "\"" });
				compressed_files_data.push_back({ {}, nullptr });
				delete[] file_data;
			} else {
				CompressionSchemeInfo* info = SchemeToInfo(file.data.compression_type);
				//TODO
				if (!info->usableForGenericExport && file.getFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata)) {
					messages->push_back({ ErrorSeverity::warn, std::string(info->displayName) + " doesn't support writing metadata" });
				}

				char* outputData;
				uint64_t compressedSize;
				if constexpr (GenericExport) {
					compressedSize = functions->Compress_GenericExport(file.compression_level, (q4b::Q4B_CompressionFileFlags)file.compression_flags, file_data, file_size, &outputData);
				} else {
					compressedSize = functions->Compress(              file.compression_level, (q4b::Q4B_CompressionFileFlags)file.compression_flags, file_data, file_size, &outputData);
				}
				//TODO: handle errors

				file_header.compressed_size = compressedSize;
				if constexpr (!GenericExport) {
					file_header.uncompressed_hash = ComputeHash(file_data, file_header.uncompressed_size);
					file_header.compressed_hash = ComputeHash(outputData, file_header.compressed_size);
				}
				compressed_files_data.push_back({ file_header, outputData });

				if (compressedSize > file_size) [[unlikely]] {
					messages->push_back({ ErrorSeverity::warn, "File \"" + (root_file_path / file.data.path).string() + "\" is larger than its original size" });
				}

				delete functions;
				delete[] file_data;
			}
		}

		// The main thread doesn't care about this value, *until it needs to be reset*,
		// so relaxed can't be used. (*Technically* this thread will end before the
		// main thread resets the value, so relaxed is fine...)
		// A RMW is always safe between threads, so std::memory_order_acq_rel isn't needed.
		if constexpr (extraFeatures) files_completed->fetch_add(1, std::memory_order_release);
	}

	return compressed_files_data;
}
template std::vector<std::pair<ArchivedFileHeader, char*>> CompressFiles_internal<false, false>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template std::vector<std::pair<ArchivedFileHeader, char*>> CompressFiles_internal<false, true>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template std::vector<std::pair<ArchivedFileHeader, char*>> CompressFiles_internal<true, false>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template std::vector<std::pair<ArchivedFileHeader, char*>> CompressFiles_internal<true, true>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;

template <bool extraFeatures>
void WriteCompressedFiles_internal(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output_dir,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept
{
	// Check for duplicate filenames
	// Valid schemes and existence are checked in CompressFiles_internal()
	{
		bool duplicatesExist = false;
		std::vector<std::string> sorted_list; sorted_list.reserve(file_list.size());
		std::transform(file_list.begin(), file_list.end(),
			std::back_inserter(sorted_list),
			[](const CompressionFile& file) { return std::filesystem::path(file.data.path).filename().string(); }
		);
		std::sort(sorted_list.begin(), sorted_list.end(), [](const auto& lhs, const auto& rhs) {
			return lhs < rhs;
		});
		for (int i = 1; i < file_list.size(); i++) {
			if (sorted_list[i-1] == sorted_list[i]) {
				messages->push_back({ ErrorSeverity::error, sorted_list[i] + " has a duplicate" });
				duplicatesExist = true;
			}
		}
		if (duplicatesExist) {
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}
	}

	// Compress files
	auto compressed_files_data = CompressFiles_internal<extraFeatures, true>(
		file_list, root_file_path,
		messages,
		exit_flag, files_completed);

	if (compressed_files_data.size() != file_list.size()) {
		//TODO
	}

	if constexpr (extraFeatures)
		if (exit_flag->load(std::memory_order_acquire)) [[unlikely]] {
			messages->push_back({ ErrorSeverity::info, "Quitting early" });
			for (auto& [header, f] : compressed_files_data) {
				if (f) delete[] f;
			}
			working_flag->store(false, std::memory_order_release);
			return;
		}

	// Do not proceed further if there was an error
	for (const auto& message : *messages) {
		if (message.severity == ErrorSeverity::error) {
			for (auto& [header, f] : compressed_files_data) {
				if (f) delete[] f;
			}
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}
	}

	// Write files
	for (auto& [header, f] : compressed_files_data) {
		CompressionSchemeInfo* info = SchemeToInfo(header.compression_type);
		const std::string output_path = (output_dir / std::filesystem::path(header.path).filename()).string() + info->fileExtensions[0];

		std::ofstream outfile(output_path, std::ios::binary);
		if (!outfile) {
			messages->push_back({ ErrorSeverity::error, "Couldn't create \"" + output_path + "\"" });
			continue;
		}

		outfile.write((const char*)f, header.compressed_size);
		if (!outfile) {
			messages->push_back({ ErrorSeverity::error, "Couldn't write to \"" + output_path + "\"" });
			continue;
		}
	}

	// Cleanup
	for (int i = 0; i < file_list.size(); i++) {
		// The pointer can only be nullptr if there was an error during compression
		delete[] compressed_files_data[i].second;
	}
	if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
}
template void WriteCompressedFiles_internal<true>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output_dir,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template void WriteCompressedFiles_internal<false>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output_dir,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;

template <bool extraFeatures>
void WriteArchive_internal(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output,
	int threadCount, std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept
{
	// Check for valid paths, duplicate paths, and large enough offsets
	// Valid schemes and existence are checked in CompressFiles_internal()
	{
		bool allFilesExist = true;
		for (int i = 0; i < file_list.size(); i++) {
			if (!file_list[i].data.pathIsValid()) {
				messages->push_back({ ErrorSeverity::error, "File idx " + std::to_string(i) + " is invalid" });
				allFilesExist = false;
			}
		}
		if (!allFilesExist) {
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}

		bool duplicatesExist = false;
		std::vector<std::string> sorted_list; sorted_list.reserve(file_list.size());
		std::transform(file_list.begin(), file_list.end(),
			std::back_inserter(sorted_list),
			[](const CompressionFile& file) { return file.data.path; }
		);
		std::sort(sorted_list.begin(), sorted_list.end(), [](const auto& lhs, const auto& rhs) {
			return lhs < rhs;
		});
		for (int i = 1; i < file_list.size(); i++) {
			if (sorted_list[i-1] == sorted_list[i]) {
				messages->push_back({ ErrorSeverity::error, sorted_list[i] + " has a duplicate" });
				duplicatesExist = true;
			}
		}
		if (duplicatesExist) {
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}

		bool offsetsAreLargeEnough = true;
		for (int i = 0; i < file_list.size(); i++) {
			const uint64_t offset = file_list[i].data.offset;
			if (offset != 0 && offset < sizeof(ArchiveHeader) + file_list.size() * sizeof(ArchivedFileHeader)) {
				messages->push_back({ ErrorSeverity::error, std::string(file_list[i].data.path) + " has an offset too small: " + std::to_string(offset) });
				offsetsAreLargeEnough = false;
			}
		}
		if (!offsetsAreLargeEnough) {
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}
	}

	// Open file
	const std::filesystem::path output_tmp = output.string() + ".tmp";
	std::ofstream outfile(output_tmp, std::ios::binary);
	if (!outfile) {
		// TODO: Is std::atomic_thread_fence needed for messages? Or is it fine because because the default memory order (memory_order_seq_cst) on working_flag forces a fence?
		messages->push_back({ ErrorSeverity::error, "Could not reserve temp file" });
		if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
		return;
	}

	// Compress files
	auto compressed_files_data = CompressFiles_internal<extraFeatures, false>(
		file_list, root_file_path,
		messages,
		exit_flag, files_completed);

	if (compressed_files_data.size() != file_list.size()) {
		//TODO
	}

	if constexpr (extraFeatures)
		if (exit_flag->load(std::memory_order_acquire)) [[unlikely]] {
			messages->push_back({ ErrorSeverity::info, "Quitting early" });
			for (auto& [header, f] : compressed_files_data) {
				if (f) delete[] f;
			}
			working_flag->store(false, std::memory_order_release);
			return;
		}

	// Do not proceed further if there was an error
	for (const auto& message : *messages) {
		if (message.severity == ErrorSeverity::error) {
			for (auto& [header, f] : compressed_files_data) {
				if (f) delete[] f;
			}
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}
	}

	// Determine if any files will overlap
	// (Technically, should check if the offsets were modified by CompressFiles_internal(), but it doesn't, so don't check again)
	struct RegionData { uint64_t start; uint64_t end; size_t index; };
	size_t index = 0;
	std::vector<RegionData> regions; regions.reserve(compressed_files_data.size());
	std::transform(compressed_files_data.begin(), compressed_files_data.end(),
		std::back_inserter(regions),
		[&index](const std::pair<ArchivedFileHeader, char*>& file) {
			return RegionData{ file.first.offset, file.first.offset + file.first.compressed_size, index++ };
		}
	);
	std::sort(regions.begin(), regions.end(), [](const auto& lhs, const auto& rhs) {
		return lhs.start < rhs.start;
	});
	if (compressed_files_data.size() > 0) {
		uint64_t currentEnd = regions[0].start == 0 ? 0 : regions[0].end;
		for (int i = 1; i < regions.size(); i++) {
			if (regions[i].start == 0) {
				continue;
			}
			if (regions[i].start < currentEnd) {
				messages->push_back({ ErrorSeverity::error, "Compressed files will overlap" });
				for (auto& [header, f] : compressed_files_data) {
					if (f) delete[] f;
				}
				if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
				return;
			}
			currentEnd = regions[i].end;
		}
	}

	// Calculate leftover offsets
	size_t file_offset = sizeof(ArchiveHeader) + regions.size() * sizeof(ArchivedFileHeader);
	file_offset = regions.size() == 0 ? file_offset : (regions[regions.size()-1].start == 0 ? file_offset : regions[regions.size()-1].end);
	for (RegionData& r : regions) {
		if (r.start == 0) {
			r.start = file_offset;
			r.end += file_offset;
			file_offset += r.end - r.start;
			compressed_files_data[r.index].first.offset = r.start;
		} else {
			break;
		}
	}
	std::sort(regions.begin(), regions.end(), [](const auto& lhs, const auto& rhs) {
		//TODO: could sort only the beginning then merge
		return lhs.start < rhs.start;
	});

	// Write archive
	static constexpr char ZEROS[4*1024] = {0};
	do {
		ArchiveHeader ah;
		ah.num_files = compressed_files_data.size();
		ah.computeHash();
		SwapEndiannessIfNeeded(ah);
		outfile.write((const char*)&ah, sizeof(ah));
		if (!outfile) {
			messages->push_back({ ErrorSeverity::error, "Could not write to file" });
			break;
		}

		bool exitNow = false;
		for (auto& [header, f] : compressed_files_data) {
			SwapEndiannessIfNeeded(header);
			outfile.write((const char*)&header, sizeof(header));
			if (!outfile) {
				messages->push_back({ ErrorSeverity::error, "Could not write to file" });
				exitNow = true;
				break;
			}
		}
		if (exitNow) { break; }

		// Loop through regions because it's sorted
		file_offset = sizeof(ArchiveHeader) + regions.size() * sizeof(ArchivedFileHeader);
		for (const RegionData& r : regions) {
			// Write filler zeros
			while (file_offset + std::size(ZEROS) < r.start) {
				outfile.write(ZEROS, std::size(ZEROS));
				if (!outfile) {
					messages->push_back({ ErrorSeverity::error, "Could not write to file" });
					exitNow = true;
					break;
				}
				file_offset += std::size(ZEROS);
			}
			if (exitNow) { break; }
			if (file_offset < r.start) {
				outfile.write(ZEROS, r.start - file_offset);
				if (!outfile) {
					messages->push_back({ ErrorSeverity::error, "Could not write to file" });
					exitNow = true;
					break;
				}
				file_offset = r.start;
			}
			if (exitNow) { break; }

			// Write data
			outfile.write((const char*)compressed_files_data[r.index].second, r.end - r.start);
			if (!outfile) {
				messages->push_back({ ErrorSeverity::error, "Could not write to file" });
				exitNow = true;
				break;
			}
			file_offset = r.end;
		}
		if (exitNow) { break; }

		outfile.close();
		std::error_code ec;
		std::filesystem::rename(output_tmp, output, ec);
		if (ec) {
			messages->push_back({ ErrorSeverity::error, "Could not convert the temp file to real file" });
			// std::filesystem::remove(output_tmp);
		}
	} while (false);

	// Cleanup
	for (int i = 0; i < compressed_files_data.size(); i++) {
		// The pointer can only be nullptr if there was an error during compression
		delete[] compressed_files_data[i].second;
	}
	if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
}
template void WriteArchive_internal<true>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output,
	int threadCount, std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template void WriteArchive_internal<false>(
	const std::vector<CompressionFile>& file_list, const std::filesystem::path& root_file_path, const std::filesystem::path& output,
	int threadCount, std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;

template <bool extraFeatures>
std::vector<std::pair<ArchivedFileHeader, char*>> DecompressArchive_internal(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept
{
	// Open file
	std::ifstream archive(input_archive, std::ios::binary | std::ios::ate);
	if (!archive) {
		messages->push_back({ ErrorSeverity::error, "Couldn't open archive" });
		return {};
	}
	const int64_t archiveSize = archive.tellg();
	if (archiveSize == -1) {
		messages->push_back({ ErrorSeverity::error, "Couldn't open archive" });
		return {};
	}
	archive.seekg(0, std::ios::beg);
	if (!archive) {
		messages->push_back({ ErrorSeverity::error, "Couldn't open archive" });
		return {};
	}

	// Read archive header
	if (archiveSize < sizeof(ArchiveHeader)) {
		messages->push_back({ ErrorSeverity::error, "Archive is too small" });
		return {};
	}

	ArchiveHeader ah;
	archive.read((char*)(&ah), sizeof(ArchiveHeader));
	int64_t bytesRead = archive.gcount();
	if (!archive || bytesRead != sizeof(ArchiveHeader)) {
		messages->push_back({ ErrorSeverity::error, "Failed to read archive" });
		return {};
	}
	SwapEndiannessIfNeeded(ah);

	if (!std::equal(ah.magic, ah.magic + sizeof(ah.magic), MAGIC_NUM)) {
		messages->push_back({ ErrorSeverity::error, "File isn't a Q4B archive" });
		return {};
	}
	if (ah.version < Q4B_ARCHIVE_VERSION) {
		messages->push_back({ ErrorSeverity::error, "Old archive version" });
		return {};
	} else if (ah.version >= Q4B_VERSION_GEN(1, 0)) {
		messages->push_back({ ErrorSeverity::error, "Unknown archive version" });
		return {};
	}
	if (!ah.verifyHash()) {
		messages->push_back({ ErrorSeverity::error, "Archive hash was incorrect" });
		return {};
	}
	if (ah.num_files == 0) [[unlikely]] {
		// Exit early
		return {};
	}

	// Read file headers
	if (archiveSize < sizeof(ArchiveHeader) + ah.num_files * sizeof(ArchivedFileHeader)) {
		messages->push_back({ ErrorSeverity::error, "Archive is too small for every file header" });
		return {};
	}

	std::vector<ArchivedFileHeader> headers(ah.num_files);
	for (int i = 0; i < ah.num_files; i++) {
		ArchivedFileHeader& file_header = headers[i];
		archive.read((char*)(&file_header), sizeof(ArchivedFileHeader));
		bytesRead = archive.gcount();
		if (!archive || bytesRead != sizeof(ArchivedFileHeader)) {
			messages->push_back({ ErrorSeverity::error, "Failed to read archive" });
			return {};
		}
		SwapEndiannessIfNeeded(file_header);
	}

	// Decompress files
	std::vector<std::pair<ArchivedFileHeader, char*>> decompressed_files_data; decompressed_files_data.reserve(input_list.size());
	for (int i = 0; i < ah.num_files; i++) {
		if constexpr (extraFeatures)
			if (exit_flag->load(std::memory_order_acquire)) [[unlikely]] {
				messages->push_back({ ErrorSeverity::info, "Quitting early" });
				return decompressed_files_data;
			}

		if (!headers[i].pathIsValid()) {
			//TODO: doesn't this also have to check for duplicate filepaths?
			messages->push_back({ ErrorSeverity::error, "Invalid path for file idx " + std::to_string(i) });
			continue;
		}

		if (headers[i].offset < sizeof(ArchiveHeader) + ah.num_files * sizeof(ArchivedFileHeader)) {
			messages->push_back({ ErrorSeverity::error, "Invalid offset for file idx " + std::to_string(i) });
			continue;
		}
		if (headers[i].offset + headers[i].compressed_size > archiveSize) {
			messages->push_back({ ErrorSeverity::error, "Archive too small for file idx " + std::to_string(i) });
			continue;
		}

		if (std::none_of(input_list.begin(), input_list.end(), [&headers, &i](const auto& file) {
			return std::equal(headers[i].path, headers[i].path + Q4B_MAX_PATH, file.path);
		})) {
			//TODO: need to push a message for files that aren't in the archive
			continue;
		}

		archive.seekg(headers[i].offset, std::ios::beg);
		// If seeking past the file's size, the read() will fail, but the seekg() won't
		if (!archive) {
			messages->push_back({ ErrorSeverity::error, "Failed to read archive" });
			return decompressed_files_data;
		}

		char* compressedFile = new char[headers[i].compressed_size];
		archive.read(compressedFile, headers[i].compressed_size);
		bytesRead = archive.gcount();
		if (!archive || bytesRead != headers[i].compressed_size) {
			messages->push_back({ ErrorSeverity::error, "Failed to read archive" });
			delete[] compressedFile;
			return decompressed_files_data;
		}

		ArchivedFileHeader file_header;
		std::memcpy(file_header.path, headers[i].path, Q4B_MAX_PATH);
		file_header.compression_type = headers[i].compression_type;
		file_header.compressed_size = headers[i].compressed_size;
		file_header.flags = 0;
		file_header.offset = 0; // Not needed

		if (headers[i].compression_type == CompressionScheme::Uncompressed) {
			file_header.uncompressed_size = file_header.compressed_size;
			file_header.uncompressed_hash = file_header.compressed_hash = ComputeHash(compressedFile, file_header.uncompressed_size);
			decompressed_files_data.push_back({ file_header, compressedFile });
		} else {
			CompressionSchemeFunctions* functions = SchemeToFunctions(headers[i].compression_type);
			if (functions == nullptr) [[unlikely]] {
				messages->push_back({ ErrorSeverity::error, "Unknown compression type for file \"" + std::string(headers[i].path) + "\"" });
				decompressed_files_data.push_back({ {}, nullptr });
				delete[] compressedFile;
			} else {
				char* outputData;
				uint64_t decompressedSize;
				decompressedSize = functions->Decompress(compressedFile, headers[i].compressed_size, &outputData, headers[i].uncompressed_size);
				file_header.uncompressed_size = decompressedSize;

				if (file_header.uncompressed_size != headers[i].uncompressed_size) {
					messages->push_back({ ErrorSeverity::error, "Decompressed size doesn't match for \"" + std::string(headers[i].path) + "\"" });
				} else {
					file_header.uncompressed_hash = ComputeHash(outputData, file_header.uncompressed_size);
					file_header.compressed_hash = ComputeHash(compressedFile, file_header.compressed_size);

					if (file_header.compressed_hash != headers[i].compressed_hash) {
						messages->push_back({ ErrorSeverity::error, "Compressed hash doesn't match for \"" + std::string(headers[i].path) + "\"" });
					}
					if (file_header.uncompressed_hash != headers[i].uncompressed_hash) {
						messages->push_back({ ErrorSeverity::error, "Uncompressed hash doesn't match for \"" + std::string(headers[i].path) + "\"" });
					}
				}

				decompressed_files_data.push_back({ file_header, outputData });

				delete functions;
				delete[] compressedFile;
			}
		}

		if constexpr (extraFeatures) files_completed->fetch_add(1, std::memory_order_release);
	}

	return decompressed_files_data;
}
template std::vector<std::pair<ArchivedFileHeader, char*>> DecompressArchive_internal<true>(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template std::vector<std::pair<ArchivedFileHeader, char*>> DecompressArchive_internal<false>(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list,
	std::vector<ErrorMessage>* messages,
	const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;

template <bool extraFeatures>
void UnpackArchive_internal(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list, const std::filesystem::path& output,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept
{
	// Create output directory
	std::error_code ec;
	if (std::filesystem::exists(output, ec)) {
		if (!std::filesystem::is_directory(output, ec)) {
			messages->push_back({ ErrorSeverity::error, "Output directory is not a directory" });
			return;
		}
	} else if (ec) [[unlikely]] {
		messages->push_back({ ErrorSeverity::error, "Filesystem error" });
		return;
	} else {
		if (!std::filesystem::create_directory(output, ec)) {
			messages->push_back({ ErrorSeverity::error, "Could not create output directory" });
			return;
		}
	}

	// Unpack
	//TODO: should it return the expected number of files determined from the header?
	auto decompressed_files_data = DecompressArchive_internal<extraFeatures>(input_archive, input_list, messages, exit_flag, files_completed);

	if constexpr (extraFeatures)
		if (exit_flag->load(std::memory_order_acquire)) [[unlikely]] {
			messages->push_back({ ErrorSeverity::info, "Quitting early" });
			for (auto& [header, f] : decompressed_files_data) {
				if (f) delete[] f;
			}
			working_flag->store(false, std::memory_order_release);
			return;
		}

	// Do not proceed further if there was an error
	for (const auto& message : *messages) {
		if (message.severity == ErrorSeverity::error) {
			for (auto& [header, f] : decompressed_files_data) {
				if (f) delete[] f;
			}
			if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
			return;
		}
	}

	// Write files
	std::vector<std::string> filenames; filenames.reserve(decompressed_files_data.size());
	for (auto& [header, f] : decompressed_files_data) {
		if (f == nullptr) { continue; }

		const std::string filename = std::filesystem::path(header.path).filename().string();
		if (std::find(filenames.begin(), filenames.end(), filename) == filenames.end()) {
			filenames.push_back(filename);
		} else {
			messages->push_back({ ErrorSeverity::error, "Filename \"" + filename + "\" was already created" });
			delete[] f;
			continue;
		}

		const std::string output_path = (output / filename).string();
		std::ofstream outfile(output_path, std::ios::binary);
		if (!outfile) {
			messages->push_back({ ErrorSeverity::error, "Couldn't create \"" + output_path + "\"" });
			delete[] f;
			continue;
		}

		outfile.write((const char*)f, header.uncompressed_size);
		if (!outfile) {
			messages->push_back({ ErrorSeverity::error, "Couldn't write to \"" + output_path + "\"" });
			delete[] f;
			continue;
		}

		outfile.close();
		delete[] f;
	}
	if constexpr (extraFeatures) working_flag->store(false, std::memory_order_release);
}
template void UnpackArchive_internal<true>(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list, const std::filesystem::path& output,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;
template void UnpackArchive_internal<false>(
	const std::filesystem::path& input_archive, const std::vector<ArchivedFileHeader>& input_list, const std::filesystem::path& output,
	std::vector<ErrorMessage>* messages,
	std::atomic_bool* working_flag, const std::atomic_bool* exit_flag, std::atomic_int* files_completed) noexcept;

bool ReadArchiveHeader(const std::filesystem::path& input, ArchiveHeader& header, std::vector<ArchivedFileHeader>& list) noexcept {
	// Open file
	std::ifstream archive(input, std::ios::binary | std::ios::ate);
	if (!archive) {
		return false;
	}
	const int64_t archiveSize = archive.tellg();
	if (archiveSize == -1) {
		return false;
	}
	archive.seekg(0, std::ios::beg);
	if (!archive) {
		return false;
	}

	// Read archive header
	if (archiveSize < sizeof(ArchiveHeader)) {
		return false;
	}

	archive.read((char*)(&header), sizeof(ArchiveHeader));
	int64_t bytesRead = archive.gcount();
	if (!archive || bytesRead != sizeof(ArchiveHeader)) {
		return false;
	}
	SwapEndiannessIfNeeded(header);

	if (header.version < Q4B_ARCHIVE_VERSION) {
		return false;
	} else if (header.version >= Q4B_VERSION_GEN(1, 0)) {
		return false;
	}
	if (!header.verifyHash()) {
		return false;
	}

	// Read file headers
	if (archiveSize < sizeof(ArchiveHeader) + header.num_files * sizeof(ArchivedFileHeader)) {
		return false;
	}

	list.reserve(header.num_files);
	for (int i = 0; i < header.num_files; i++) {
		ArchivedFileHeader file_header;
		archive.read((char*)(&file_header), sizeof(ArchivedFileHeader));
		bytesRead = archive.gcount();
		if (!archive || bytesRead != sizeof(ArchivedFileHeader)) {
			return false;
		}
		SwapEndiannessIfNeeded(file_header);
		list.push_back(file_header);
	}

	return true;
}

int64_t LoadFileIntoMemory(const std::filesystem::path& filepath, char** dest) noexcept {
	// Open file (at the end)
	std::ifstream file(filepath, std::ios::binary | std::ios::ate);
	if (!file) {
		return -1;
	}

	// Get file size: don't use std::filesystem::file_size because the size *could* change
	//file.seekg(0, std::ios::end); // Not needed because the file was opened at the end
	const int64_t fileSize = file.tellg();
	if (fileSize == -1) {
		return -1;
	}
	file.seekg(0, std::ios::beg);
	if (!file) {
		return -1;
	}

	// Read
	char* buffer = new char[fileSize];
	file.read(buffer, fileSize);
	if (!file) {
		delete[] buffer;
		return -1;
	}

	// Return
	int64_t bytesRead = file.gcount();
	if (bytesRead != fileSize) {
		delete[] buffer;
		return -1;
	}
	*dest = buffer;
	return bytesRead;

	// No need to call file.close() because fstream destructors close automatically
}

int ExtToScheme(const std::string& FILE_EXT, CompressionScheme* scheme) {
	for (const CompressionSchemeInfo* info : SCHEME_INFO) {
		for (const auto& ext : info->fileExtensions) {
			if (FILE_EXT == ext) {
				*scheme = info->scheme;
				return 0;
			}
		}
	}
	return 1;
}

int StrToScheme(const std::string& SCHEME, CompressionScheme* scheme) {
	for (const CompressionSchemeInfo* info : SCHEME_INFO) {
		for (const auto& name : info->searchNames) {
			if (SCHEME == name) {
				*scheme = info->scheme;
				return 0;
			}
		}
	}
	return 1;
}

std::string SchemeToFileExt(CompressionScheme scheme) {
	for (const CompressionSchemeInfo* info : SCHEME_INFO) {
		if (scheme == info->scheme) {
			return info->fileExtensions[0];
		}
	}
	return "";
}

const char* SchemeToDisplayStr(CompressionScheme scheme) {
	for (const CompressionSchemeInfo* info : SCHEME_INFO) {
		if (scheme == info->scheme) {
			return info->displayName;
		}
	}
	return "Unknown";
}

void ReadArchiveInputFile(const std::filesystem::path& input, std::vector<CompressionFile>& file_list) noexcept {
	std::ifstream f(input);
	std::string line;
	while (std::getline(f, line)) {
		if (line.empty()) [[unlikely]] {
			continue;
		}
		if (line[0] == ';' || line[0] == '#') {
			continue;
		}

		std::istringstream iss(line);
		std::string filename, scheme, level;
		if (line[0] == '\"') {
			// Don't handle escaping
			size_t pos = line.find('\"', 1);
			if (pos == std::string::npos) {
				file_list.push_back({ line, CompressionScheme::Invalid, -1 });
				continue;
			}
			filename = line.substr(1, pos-1);
			iss.seekg(pos+1);
		} else {
			iss >> filename;
		}

		if (filename.empty()) [[unlikely]] {
			continue;
		}

		iss >> scheme >> level;
		ReadArchiveInputOneLine(filename, scheme, level, file_list);
	}
}

void ReadArchiveInputOneLine(const std::string& filename, const std::string& scheme, const std::string& level, std::vector<CompressionFile>& file_list) noexcept {
	CompressionScheme s;
	if (StrToScheme(scheme, &s)) {
		s = CompressionScheme::Invalid;
	}

	int l;
	if (level == "max" || level == "--max" || level == "MAX") {
		l = INT_MAX;
	} else {
		std::from_chars_result res = std::from_chars(level.data(), level.data() + level.size(), l);
		if (res.ec != std::errc() || res.ptr != level.data() + level.size()) {
			l = -1;
		}
	}

	file_list.push_back({ filename, s, l });
}

} // namespace q4b
