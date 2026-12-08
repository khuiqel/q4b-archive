#include <charconv> // std::from_chars
#include <chrono>
#include <climits> // INT_MAX
#include <filesystem>
#include <fstream>
#include <iostream>

#include <CLI/CLI.hpp>

#include "app/compression_info.hpp"
#include "lib/compression_data.hpp"
#include "q4b_helpers.hpp"

static bool WriteFile(const std::filesystem::path& output, const char* data, size_t size) {
	std::ofstream o(output, std::ios::binary);
	if (!o) [[unlikely]] { return false; }
	o.write(data, size);
	if (!o) [[unlikely]] { return false; }
	return true;
}

int main(int argc, char** argv) {

	std::string DESCRIPTION_STR = "Enabled schemes: Uncompressed";
	for (int i = 1; i < std::size(q4b::SCHEME_INFO); i++) {
		DESCRIPTION_STR += ", ";
		DESCRIPTION_STR += q4b::SCHEME_INFO[i]->displayName;
	}

	CLI::App app(DESCRIPTION_STR);
	app.allow_subcommand_prefix_matching();
	// app.set_help_flag();
	// app.set_help_all_flag("-h,--help", "Print this help message and exit");
	CLI::App* subcom_archive    = app.add_subcommand("archive",    "Create Q4B Archives");
	CLI::App* subcom_unpack     = app.add_subcommand("unpack",     "Unpack Q4B Archives");
	// CLI::App* subcom_patch      = app.add_subcommand("patch",      "Patch Q4B Archives (partial overwrite)");
	CLI::App* subcom_inspect    = app.add_subcommand("inspect",    "Inspect Q4B Archives");
	CLI::App* subcom_compress   = app.add_subcommand("compress",   "Single file compression");
	CLI::App* subcom_decompress = app.add_subcommand("decompress", "Single file decompression");
	app.require_subcommand(1, 1);
	std::vector<std::string> input_list;

	subcom_archive->add_option("output_archive", "Output Q4B archive")->required();
	subcom_archive->add_option("root_dir", "Directory to which the files are relative to")->required();

	CLI::Option_group* subcom_archive_files = subcom_archive->add_option_group("File Input");
	subcom_archive_files->add_option("-i", "Input file list")->type_name("file.txt");
	subcom_archive_files->add_option("-l", input_list, "List of files right here")->type_name("FILE SCHEME LEVEL")->type_size(3); // allow_extra_args(true)?
	subcom_archive_files->require_option(1);

	subcom_unpack->add_option("input_archive", "Input Q4B archive")->required();
	subcom_unpack->add_option("-o", "Output folder");

	CLI::Option_group* subcom_unpack_files = subcom_unpack->add_option_group("File Input");
	subcom_unpack_files->add_option("-i", "Input file list")->type_name("file.txt");
	subcom_unpack_files->add_option("-l", input_list, "List of files right here")->type_name("FILE");
	subcom_unpack_files->require_option(1);

	subcom_inspect->add_option("input_archive", "Input Q4B archive")->required();
	subcom_inspect->add_flag("-c", "Calculate and verify metadata"); //TODO

	subcom_compress->add_option("input_file", "Input file")->required();
	subcom_compress->add_option("scheme", "Compression scheme")->required();
	subcom_compress->add_option("level", "Compression level (scheme-specific)")->required(); //TODO: not required?
	subcom_compress->add_option("-o", "Output folder");
	subcom_compress->add_flag("-m", "Do NOT write metadata (frame header)");
	subcom_compress->add_flag("-y", "Overwrite without asking"); //TODO
	subcom_compress->add_option_group("")->add_flag("--bench", "Benchmark mode");

	subcom_decompress->add_option("input_file", "Input file")->required();
	subcom_decompress->add_option("scheme", "Compression scheme (optional override)");
	subcom_decompress->add_option("-r", "Compression ratio to use if decompressed size can't be determined");
	subcom_decompress->add_option("-o", "Output folder");
	subcom_decompress->add_flag("-y", "Overwrite without asking"); //TODO
	subcom_decompress->add_option_group("")->add_flag("--bench", "Benchmark mode");

	CLI11_PARSE(app, argc, argv);

	CLI::App* subcom = app.get_subcommands()[0];
	if (subcom == subcom_archive) {

		const std::string ARCHIVE    = subcom_archive->get_option_no_throw("output_archive")->as<std::string>();
		const std::string ROOT_DIR   = subcom_archive->get_option_no_throw("root_dir")->as<std::string>();

		std::vector<q4b::CompressionFile> file_list;
		if (subcom_archive_files->get_option_no_throw("-i")->empty()) {
			for (int i = 0; i < input_list.size() / 3; i++) {
				q4b::ReadArchiveInputOneLine(input_list[i*3], input_list[i*3+1], input_list[i*3+2], file_list);
			}
		} else {
			q4b::ReadArchiveInputFile(subcom_archive_files->get_option_no_throw("-i")->as<std::string>(), file_list);
		}

		std::vector<q4b::ErrorMessage> messages;
		auto timeStart = std::chrono::steady_clock::now();
		q4b::WriteArchive(file_list, ROOT_DIR, ARCHIVE, 4, &messages);
		auto timeEnd = std::chrono::steady_clock::now();
		auto timeDiff = std::chrono::duration_cast<std::chrono::milliseconds>(timeEnd - timeStart);

		if (messages.empty()) {
			std::cout << "Created archive in " << timeDiff << std::endl;
		} else {
			std::cout << "Error while creating archive" << std::endl;
			for (const q4b::ErrorMessage& e : messages) {
				std::cout << e.msg << std::endl;
			}
		}

	} else if (subcom == subcom_unpack) {

		const std::string ARCHIVE    = subcom_unpack->get_option_no_throw("input_archive")->as<std::string>();
		const std::string OUTPUT_DIR = subcom_unpack->get_option_no_throw("-o")->empty() ?
		                               "." : subcom_unpack->get_option_no_throw("-o")->as<std::string>();

		std::vector<q4b::CompressionFile> file_list;
		if (subcom_unpack_files->get_option_no_throw("-i")->empty()) {
			for (int i = 0; i < input_list.size(); i++) {
				q4b::ReadArchiveInputOneLine(input_list[i], "", "", file_list);
			}
		} else {
			q4b::ReadArchiveInputFile(subcom_unpack_files->get_option_no_throw("-i")->as<std::string>(), file_list);
		}

		std::vector<q4b::ArchivedFileHeader> unpack_list;
		std::transform(file_list.begin(), file_list.end(),
			std::back_inserter(unpack_list),
			[](const q4b::CompressionFile& file) { return file.data; }
		);

		std::vector<q4b::ErrorMessage> messages;
		auto timeStart = std::chrono::steady_clock::now();
		q4b::UnpackArchive(ARCHIVE, unpack_list, OUTPUT_DIR, &messages);
		auto timeEnd = std::chrono::steady_clock::now();
		auto timeDiff = std::chrono::duration_cast<std::chrono::milliseconds>(timeEnd - timeStart);

		if (messages.empty()) {
			std::cout << "Unpacked archive in " << timeDiff << std::endl;
		} else {
			std::cout << "Error while unpacking archive" << std::endl;
			for (const q4b::ErrorMessage& e : messages) {
				std::cout << e.msg << std::endl;
			}
		}

	} else if (subcom == subcom_inspect) {

		const std::string ARCHIVE = subcom_inspect->get_option_no_throw("input_archive")->as<std::string>();

		q4b::ArchiveHeader archiveHeader;
		std::vector<q4b::ArchivedFileHeader> fileList;
		q4b::ReadArchiveHeader(ARCHIVE, archiveHeader, fileList);

		std::cout << archiveHeader.magic << " "
		          << archiveHeader.flags << " "
		          << archiveHeader.version << " "
		          << archiveHeader.num_files << " "
		          << archiveHeader.self_hash << std::endl;
		for (const q4b::ArchivedFileHeader& file_header : fileList) {
			std::cout << file_header.path << "\t"
			          << q4b::SchemeToDisplayStr(file_header.compression_type) << "\t"
			          << file_header.compressed_size << "\t"
			          << file_header.uncompressed_size << "\t"
			          << file_header.compressed_hash << "\t"
			          << file_header.uncompressed_hash << std::endl;
		}

	} else if (subcom == subcom_compress) {

		const std::string INPUT      = subcom_compress->get_option_no_throw("input_file")->as<std::string>();
		const std::string SCHEME     = subcom_compress->get_option_no_throw("scheme")->as<std::string>();
		const std::string LEVEL      = subcom_compress->get_option_no_throw("level")->as<std::string>();
		const std::string OUTPUT_DIR = subcom_compress->get_option_no_throw("-o")->empty() ?
		                               "." : subcom_compress->get_option_no_throw("-o")->as<std::string>();
		const bool WRITE_METADATA = subcom_compress->get_option_no_throw("-m")->empty();
		const bool BENCHMARK_MODE = subcom_compress->get_option_no_throw("--bench")->as<bool>();

		// if (std::filesystem::exists(INPUT) && std::filesystem::is_directory(OUTPUT_DIR)) {
		char* file_data;
		const int64_t file_size = q4b::LoadFileIntoMemory(INPUT, &file_data);
		if (file_size == -1) {
			std::cerr << "ERROR: file not found\n";
			return 1;
		}

		q4b::CompressionScheme scheme;
		int ret;
		ret = q4b::StrToScheme(SCHEME, &scheme);
		if (ret) {
			std::cerr << "ERROR: unknown scheme\n";
			return 1;
		}

		if (scheme == q4b::CompressionScheme::Uncompressed) {
			std::cerr << "ERROR: scheme is uncompressed, nothing to do\n";
			return 1;
		}

		q4b::CompressionSchemeFunctions* functions = q4b::SchemeToFunctions(scheme);
		if (functions == nullptr) [[unlikely]] {
			// If the info and function arrays are synchronized, this shouldn't happen
			std::cerr << "ERROR: unsupported scheme\n";
			return 1;
		}

		int level;
		if (scheme == q4b::CompressionScheme::zstd && (LEVEL == "max" || LEVEL == "--max" || LEVEL == "MAX")) {
			level = INT_MAX;
		} else {
			std::from_chars_result res = std::from_chars(LEVEL.data(), LEVEL.data() + LEVEL.size(), level);
			if (res.ec != std::errc()) {
				std::cerr << "ERROR: could not parse compression level\n";
				level = -1;
			}
		}

		char* compressed_file_data;
		const q4b::Q4B_CompressionFileFlags flags = WRITE_METADATA ? q4b::Q4B_CompressionFileFlags::DoWriteMetadata : q4b::Q4B_CompressionFileFlags::None;
		auto timeStart = std::chrono::steady_clock::now();
		uint64_t compressedSize = functions->Compress_GenericExport(level, flags, file_data, file_size, &compressed_file_data);
		auto timeEnd = std::chrono::steady_clock::now();
		auto timeDiff = std::chrono::duration_cast<std::chrono::milliseconds>(timeEnd - timeStart); //TODO: microseconds?

		if (BENCHMARK_MODE) {
			std::cout << timeDiff << '\n'
			          << file_size << '\n' // Only outputting this to be ultra-robust
			          << compressedSize << '\n';
			if (!subcom_compress->get_option_no_throw("-o")->empty()) {
				// If -o was specified, it's to decompress in a later benchmark run
				std::string output = (OUTPUT_DIR / std::filesystem::path(INPUT).filename()).string() + SchemeToFileExt(scheme);
				WriteFile(output, (const char*)compressed_file_data, compressedSize);
				std::cout << output;
			}
			// Don't bother cleaning up
		} else {
			delete functions;
			bool success = WriteFile((OUTPUT_DIR / std::filesystem::path(INPUT).filename()).string() + SchemeToFileExt(scheme), (const char*)compressed_file_data, compressedSize);
			if (success) {
				std::cout << "Compressed in " << timeDiff << std::endl;
			} else {
				std::cerr << "ERROR: Couldn't write file\n";
			}
			delete[] file_data;
		}

	} else if (subcom == subcom_decompress) {

		const std::string INPUT      = subcom_decompress->get_option_no_throw("input_file")->as<std::string>();
		const std::string SCHEME     = subcom_decompress->get_option_no_throw("scheme")->empty() ?
		                               "" : subcom_decompress->get_option_no_throw("scheme")->as<std::string>();
		const std::string RATIO      = subcom_decompress->get_option_no_throw("-r")->empty() ?
		                               "" : subcom_decompress->get_option_no_throw("-r")->as<std::string>();
		const std::string OUTPUT_DIR = subcom_decompress->get_option_no_throw("-o")->empty() ?
		                               "." : subcom_decompress->get_option_no_throw("-o")->as<std::string>();
		const bool BENCHMARK_MODE = subcom_decompress->get_option_no_throw("--bench")->as<bool>();

		char* file_data;
		const int64_t file_size = q4b::LoadFileIntoMemory(INPUT, &file_data);
		if (file_size == -1) {
			std::cerr << "ERROR: file not found\n";
			return 1;
		}

		q4b::CompressionScheme scheme;
		int ret;
		if (SCHEME == "") {
			ret = q4b::ExtToScheme(std::filesystem::path(INPUT).extension().string(), &scheme);
			if (ret) {
				std::cerr << "ERROR: could not determine scheme\n";
				return 1;
			}
		} else {
			ret = q4b::StrToScheme(SCHEME, &scheme);
			if (ret) {
				std::cerr << "ERROR: unknown scheme\n";
				return 1;
			}
		}

		if (scheme == q4b::CompressionScheme::Uncompressed) {
			std::cerr << "ERROR: file is uncompressed, nothing to do\n";
			return 1;
		}

		q4b::CompressionSchemeFunctions* functions = q4b::SchemeToFunctions(scheme);
		if (functions == nullptr) [[unlikely]] {
			std::cerr << "ERROR: unsupported scheme\n";
			return 1;
		}

		// float cratio;
		// if (RATIO == "") {
		// 	cratio = 0;
		// } else {
		// 	cratio = std::stof(RATIO);
		// }

		char* decompressed_file;
		auto timeStart = std::chrono::steady_clock::now();
		uint64_t decompressedSize = functions->Decompress_UnknownSize(file_data, file_size, &decompressed_file);
		auto timeEnd = std::chrono::steady_clock::now();
		auto timeDiff = std::chrono::duration_cast<std::chrono::milliseconds>(timeEnd - timeStart); //TODO: microseconds?

		if (BENCHMARK_MODE) {
			std::cout << timeDiff << '\n'
			          << file_size << '\n' // Only outputting this to be ultra-robust
			          << decompressedSize << '\n'
			          << q4b::SchemeToDisplayStr(scheme);
			// Don't bother cleaning up
		} else {
			delete functions;
			bool success = WriteFile(OUTPUT_DIR / std::filesystem::path(INPUT).stem(), (const char*)decompressed_file, decompressedSize);
			if (success) {
				std::cout << "Decompressed in " << timeDiff << std::endl;
			} else {
				std::cerr << "ERROR: Couldn't write file\n";
			}
			delete[] file_data;
		}

	} else {
		//oh no
	}

	return 0;
}
