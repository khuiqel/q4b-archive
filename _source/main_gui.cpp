// Dear ImGui: standalone example application for SDL3 + SDL_Renderer
// (SDL is a cross-platform general purpose library for handling windows, inputs, OpenGL/Vulkan/Metal graphics context creation, etc.)

// Learn about Dear ImGui:
// - FAQ                  https://dearimgui.com/faq
// - Getting Started      https://dearimgui.com/getting-started
// - Documentation        https://dearimgui.com/docs (same as your local docs/ folder).
// - Introduction, links and more at the top of imgui.cpp

// Important to understand: SDL_Renderer is an _optional_ component of SDL3.
// For a multi-platform app consider using e.g. SDL+DirectX on Windows and SDL+OpenGL on Linux/OSX.

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <stdio.h>
#include <SDL3/SDL.h>

#include "q4b_helpers.hpp"
#include "gui/gui_data.hpp"
#include "gui/imgui_helpers.hpp"
#include <algorithm>
#include <iostream>

std::vector<q4b::CompressionFile> FILE_LIST;

auto filepathCleaningFunc = [] (ImGuiInputTextCallbackData* data) -> int {
	if (data->EventChar == '\\') {
		data->EventChar = '/';
	}
	else if (data->EventChar == '*'  ||
	         data->EventChar == '\"' ||
	         data->EventChar == '?'  ||
	         data->EventChar == '<'  ||
	         data->EventChar == '>'  ||
	         data->EventChar == '|')
		{ return 1; }
	return 0;
};

char root_file_path[1024];
char archive_file_path[1024] = "archive.q4b";
char output_file_path[1024] = "output";

#include <thread>
#include <atomic>
std::atomic_bool thread_func_working = false;
std::atomic_bool thread_func_exit_early = false;
std::atomic_int thread_files_completed = 0;

// Main code
int main(int argc, char** argv)
{
    // Setup SDL
    // [If using SDL_MAIN_USE_CALLBACKS: all code below until the main loop starts would likely be your SDL_AppInit() function]
	#if SDL_JOYSTICK
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
	#else
	if (!SDL_Init(SDL_INIT_VIDEO))
	#endif
    {
        printf("Error: SDL_Init(): %s\n", SDL_GetError());
        return 1;
    }

    // Create window with SDL_Renderer graphics context
    float main_scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    SDL_WindowFlags window_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window* window = SDL_CreateWindow("Q4B Archiver | Version v0.0.0-alpha | CURRENTLY IN DEVELOPMENT, NOT SUITABLE FOR GENERAL USE", (int)(1600 * main_scale), (int)(1000 * main_scale), window_flags);
    if (window == nullptr)
    {
        printf("Error: SDL_CreateWindow(): %s\n", SDL_GetError());
        return 1;
    }
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    SDL_SetRenderVSync(renderer, 1);
    if (renderer == nullptr)
    {
        SDL_Log("Error: SDL_CreateRenderer(): %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_ShowWindow(window);

    // Setup Dear ImGui context
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;     // Enable Keyboard Controls
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls

    // Setup Dear ImGui style
    ImGui::StyleColorsDark();
    //ImGui::StyleColorsLight();

    // Setup scaling
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(main_scale);        // Bake a fixed style scale. (until we have a solution for dynamic style scaling, changing this requires resetting Style + calling this again)
    style.FontScaleDpi = main_scale;        // Set initial font scale. (in docking branch: using io.ConfigDpiScaleFonts=true automatically overrides this for every window depending on the current monitor)

    // Setup Platform/Renderer backends
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    // Load Fonts
    // - If fonts are not explicitly loaded, Dear ImGui will select an embedded font: either AddFontDefaultVector() or AddFontDefaultBitmap().
    //   This selection is based on (style.FontSizeBase * style.FontScaleMain * style.FontScaleDpi) reaching a small threshold.
    // - You can load multiple fonts and use ImGui::PushFont()/PopFont() to select them.
    // - If a file cannot be loaded, AddFont functions will return a nullptr. Please handle those errors in your code (e.g. use an assertion, display an error and quit).
    // - Read 'docs/FONTS.md' for more instructions and details.
    // - Use '#define IMGUI_ENABLE_FREETYPE' in your imconfig file to use FreeType for higher quality font rendering.
    // - Remember that in C/C++ if you want to include a backslash \ in a string literal you need to write a double backslash \\ !
    //style.FontSizeBase = 20.0f;
    //io.Fonts->AddFontDefaultVector();
    //io.Fonts->AddFontDefaultBitmap();
    //io.Fonts->AddFontFromFileTTF("c:\\Windows\\Fonts\\segoeui.ttf");
    //io.Fonts->AddFontFromFileTTF("../../misc/fonts/DroidSans.ttf");
    //io.Fonts->AddFontFromFileTTF("../../misc/fonts/Roboto-Medium.ttf");
    //io.Fonts->AddFontFromFileTTF("../../misc/fonts/Cousine-Regular.ttf");
    //ImFont* font = io.Fonts->AddFontFromFileTTF("c:\\Windows\\Fonts\\ArialUni.ttf");
    //IM_ASSERT(font != nullptr);

	style.FontSizeBase = 24.0f;
	{
		ImFontConfig config; config.Flags |= ImFontFlags_NoLoadError;
		ImFont* newFont = io.Fonts->AddFontFromFileTTF("res/NotoSans-Regular.ttf", 0.0f, &config);
		if (newFont == nullptr) {
			std::cerr << "ERROR: Could not load font\n";
			io.Fonts->AddFontDefaultVector();
		}
	}

	GuiData gdata;
	ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
	bool show_demo_window = false;
	// bool set_startup_tab = false;
	bool rootDirIsLocked = true;
	bool ret;

	bool table_is_archive = true; // true for archive/unpack, false if compression/decompression
	bool table_is_unpack = false; // true for unpack/patch, false otherwise
	bool table_is_decompression = false; // true for decompression, only used for an "auto" compression scheme

	// Window icon
	{
		SDL_Surface* icon = SDL_LoadPNG("res/q4b-favicon.png");
		ret = SDL_SetWindowIcon(window, icon);
		SDL_DestroySurface(icon);
	}

	// Root folder for relative paths
	{
		const std::string root_folder = std::filesystem::current_path().generic_string(); // .generic_string() converts slashes on Windows
		strncpy(root_file_path, root_folder.c_str(), root_folder.size());
	}
	FILE_LIST.push_back({ argv[0], q4b::CompressionScheme::zstd, 3 });
	FILE_LIST[0].data.uncompressed_size = std::filesystem::file_size(argv[0]);

	SDL_Texture *recommended_awful = nullptr, *recommended_okay = nullptr, *recommended_good = nullptr, *recommended_best = nullptr, *recommended_noopinion = nullptr;
	ret = ImGuiHelpers::LoadPNGFromFile("res/cross-mark_274c.png",          renderer, &recommended_awful);
	ret = ImGuiHelpers::LoadPNGFromFile("res/minus_2796.png",               renderer, &recommended_okay);
	ret = ImGuiHelpers::LoadPNGFromFile("res/thumbs-up_1f44d.png",          renderer, &recommended_good);
	ret = ImGuiHelpers::LoadPNGFromFile("res/glowing-star_1f31f.png",       renderer, &recommended_best);
	ret = ImGuiHelpers::LoadPNGFromFile("res/white-question-mark_2754.png", renderer, &recommended_noopinion);

	const std::unordered_map<q4b::CompressionSchemeRecommendedLevel, SDL_Texture*> recommendationStr_toTexId = {
		{ q4b::CompressionSchemeRecommendedLevel::Awful, recommended_awful },
		{ q4b::CompressionSchemeRecommendedLevel::Okay, recommended_okay },
		{ q4b::CompressionSchemeRecommendedLevel::Good, recommended_good },
		{ q4b::CompressionSchemeRecommendedLevel::Best, recommended_best },
		{ q4b::CompressionSchemeRecommendedLevel::No_Opinion, recommended_noopinion },
	};

    // Main loop
    bool done = false;
    while (!done)
    {
		const bool THREAD_IS_WORKING = thread_func_working.load(std::memory_order_acquire);

        // Poll and handle events (inputs, window resize, etc.)
        // You can read the io.WantCaptureMouse, io.WantCaptureKeyboard flags to tell if dear imgui wants to use your inputs.
        // - When io.WantCaptureMouse is true, do not dispatch mouse input data to your main application, or clear/overwrite your copy of the mouse data.
        // - When io.WantCaptureKeyboard is true, do not dispatch keyboard input data to your main application, or clear/overwrite your copy of the keyboard data.
        // Generally you may always pass all inputs to dear imgui, and hide them from your application based on those two flags.
        // [If using SDL_MAIN_USE_CALLBACKS: call ImGui_ImplSDL3_ProcessEvent() from your SDL_AppEvent() function]
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            ImGui_ImplSDL3_ProcessEvent(&event);
			switch (event.type) {
				case SDL_EVENT_QUIT:
					done = true;
					break;
				case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
					if (event.window.windowID == SDL_GetWindowID(window)) {
						done = true;
					}
					break;

				case SDL_EVENT_DROP_FILE:
					if (rootDirIsLocked && !THREAD_IS_WORKING) {
						std::filesystem::path path(event.drop.data);
						FILE_LIST.push_back({ path.lexically_relative(root_file_path).generic_string(), gdata.get_compressionScheme(), gdata.get_compressionLevel() });
						FILE_LIST[FILE_LIST.size()-1].data.uncompressed_size = std::filesystem::file_size(path);
					}
					break;
			}
        }

        // [If using SDL_MAIN_USE_CALLBACKS: all code below would likely be your SDL_AppIterate() function]
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)
        {
            SDL_Delay(10);
            continue;
        }

        // Start the Dear ImGui frame
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        if (show_demo_window)
            ImGui::ShowDemoWindow(&show_demo_window);

		int window_width, window_height;
		SDL_GetWindowSize(window, &window_width, &window_height);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::SetNextWindowPos(ImVec2(0, 0));
		ImGui::SetNextWindowSize(ImVec2(window_width, window_height));
		ImGui::Begin("Main Window", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

		if (ImGui::BeginTable("MainTable", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
			ImGui::TableNextRow();
			ImGui::TableSetColumnIndex(0);

			static ImGui_ExampleSelectionWithDeletion archive_selection;
			archive_selection.UserData = (void*)&FILE_LIST;
			archive_selection.AdapterIndexToStorageId = [](ImGuiSelectionBasicStorage* self, int idx) { return (ImGuiID)idx; };
			const int ARCHIVE_ITEMS_COUNT = FILE_LIST.size();

			static ImGuiSelectionBasicStorage unpack_selection;
			unpack_selection.UserData = (void*)&gdata.viewingArchiveFileList;
			unpack_selection.AdapterIndexToStorageId = [](ImGuiSelectionBasicStorage* self, int idx) { return (ImGuiID)idx; };
			const int UNPACK_ITEMS_COUNT = gdata.viewingArchiveFileList.size();

			constexpr ImGuiTableFlags table_flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_PadOuterX | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
			constexpr ImGuiMultiSelectFlags selection_flags = ImGuiMultiSelectFlags_BoxSelect1d | ImGuiMultiSelectFlags_ClearOnEscape | ImGuiMultiSelectFlags_ClearOnClickVoid;

			if (!table_is_unpack) {
				if (!rootDirIsLocked || THREAD_IS_WORKING) { ImGui::BeginDisabled(); }
				ImGui::TextUnformatted("Drop files here");
				ImGui::Text("Selection: %i/%i", archive_selection.Size, ARCHIVE_ITEMS_COUNT);
				if (ImGui::BeginTable("Archive Selection", table_is_archive ? 5 : 4, table_flags, { 0.0f, ImGui::GetFontSize() * 20 })) {
					ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
					ImGui::TableSetupColumn("Scheme");
					ImGui::TableSetupColumn("Level");
					ImGui::TableSetupColumn("Size");
					if (table_is_archive)
						ImGui::TableSetupColumn("Offset");
					ImGui::TableSetupScrollFreeze(0, 1);
					ImGui::TableHeadersRow();

					ImGuiMultiSelectIO* ms_io = ImGui::BeginMultiSelect(selection_flags, archive_selection.Size, ARCHIVE_ITEMS_COUNT);
					archive_selection.ApplyRequests(ms_io);

					const bool want_delete = ImGui::Shortcut(ImGuiKey_Delete, ImGuiInputFlags_Repeat) && (archive_selection.Size > 0);
					const int item_curr_idx_to_focus = want_delete ? archive_selection.ApplyDeletionPreLoop(ms_io, ARCHIVE_ITEMS_COUNT) : -1;

					for (int n = 0; n < ARCHIVE_ITEMS_COUNT; n++)
					{
						ImGui::TableNextRow();
						ImGui::TableNextColumn();
						ImGui::PushID(n);
						bool item_is_selected = archive_selection.Contains((ImGuiID)n);
						ImGui::SetNextItemSelectionUserData(n);
						ImGui::Selectable(FILE_LIST[n].getFilepath(), &item_is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
						if (item_curr_idx_to_focus == n)
							ImGui::SetKeyboardFocusHere(-1);

						ImGui::TableNextColumn();
						if (table_is_decompression && FILE_LIST[n].data.compression_type == q4b::CompressionScheme::Invalid) {
							ImGui::TextUnformatted("Auto");
						} else {
							ImGui::TextUnformatted(q4b::SchemeToDisplayStr(FILE_LIST[n].data.compression_type));
						}
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(std::to_string(FILE_LIST[n].compression_level).c_str());
						ImGui::TableNextColumn();
						ImGui::TextUnformatted(std::to_string(FILE_LIST[n].data.uncompressed_size).c_str());
						if (table_is_archive) {
							ImGui::TableNextColumn();
							// static constexpr uint64_t min = 0;
							// static constexpr uint64_t max = (uint64_t)-1ll;
							// ImGui::SliderScalar(("##slider" + std::to_string(n)).c_str(), ImGuiDataType_U64, &FILE_LIST[n].data.offset, &min, &max, nullptr, 0);
							ImGui::TextUnformatted(std::to_string(FILE_LIST[n].data.offset).c_str());
						}

						ImGui::PopID();
					}

					ms_io = ImGui::EndMultiSelect();
					archive_selection.ApplyRequests(ms_io);
					if (want_delete)
						archive_selection.ApplyDeletionPostLoop(ms_io, FILE_LIST, item_curr_idx_to_focus);
					ImGui::EndTable();
				}
				if (!rootDirIsLocked || THREAD_IS_WORKING) { ImGui::EndDisabled(); }
			} else {
				if (gdata.viewingArchive) {
					ImGui::Text("Selection: %i/%i", unpack_selection.Size, UNPACK_ITEMS_COUNT);
					if (ImGui::BeginTable("Unpack Selection", 5, table_flags, { 0.0f, 16 * ImGui::GetTextLineHeightWithSpacing() })) {
						ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch);
						ImGui::TableSetupColumn("Scheme");
						ImGui::TableSetupColumn("Offset");
						ImGui::TableSetupColumn("Compressed");
						ImGui::TableSetupColumn("Uncompressed");
						ImGui::TableSetupScrollFreeze(0, 1);
						ImGui::TableHeadersRow();

						ImGuiMultiSelectIO* ms_io = ImGui::BeginMultiSelect(selection_flags, unpack_selection.Size, UNPACK_ITEMS_COUNT);
						unpack_selection.ApplyRequests(ms_io);

						for (int n = 0; n < UNPACK_ITEMS_COUNT; n++)
						{
							const q4b::ArchivedFileHeader& file_header = gdata.viewingArchiveFileList[n];
							ImGui::TableNextRow();
							ImGui::TableNextColumn();
							ImGui::PushID(n);
							bool item_is_selected = unpack_selection.Contains((ImGuiID)n);
							ImGui::SetNextItemSelectionUserData(n);

							if (file_header.pathIsValid()) {
								ImGui::Selectable(file_header.path, &item_is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
							} else {
								ImGui::PushStyleColor(ImGuiCol_Text, { 1.0f, 0.0f, 0.0f, 1.0f });
								ImGui::Selectable("INVALID", &item_is_selected, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
								ImGui::PopStyleColor();
							}

							ImGui::TableNextColumn();
							ImGui::TextUnformatted(q4b::SchemeToDisplayStr(file_header.compression_type));
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(std::to_string(file_header.offset).c_str());
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(std::to_string(file_header.compressed_size).c_str());
							ImGui::TableNextColumn();
							ImGui::TextUnformatted(std::to_string(file_header.uncompressed_size).c_str());
							ImGui::PopID();
						}

						ms_io = ImGui::EndMultiSelect();
						unpack_selection.ApplyRequests(ms_io);
						ImGui::EndTable();
					}
				}
			}

			ImGui::TableSetColumnIndex(1); // Note: columns can be set up in any order due to this, so the table could be on the right if desired

			static auto GuiCompressionFileChange = [&] () -> void {
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);

				if (ImGui::BeginCombo("Compression Scheme", q4b::SCHEME_INFO[gdata.compressionScheme_idx]->displayName)) {
					for (int n = 0; n < std::size(q4b::SCHEME_INFO); n++) {
						if (ImGui::Selectable(q4b::SCHEME_INFO[n]->displayName, gdata.compressionScheme_idx == n)) {
							gdata.set_compressionScheme(n);
						}
					}
					ImGui::EndCombo();
				}
				const q4b::CompressionSchemeInfo* info = q4b::SCHEME_INFO[gdata.compressionScheme_idx];

				ImGui::Indent();

				if (info->clevel_str.size() <= 1) { ImGui::BeginDisabled(); }
				ImGui::Combo("Compression Level", &gdata.compressionLevel_idx, info->clevel_str.data(), info->clevel_str.size());
				if (info->clevel_str.size() <= 1) { ImGui::EndDisabled(); }

				ImGui::TextUnformatted("Recommendation:");
				ImGui::SameLine();
				ImGui::Image(recommendationStr_toTexId.at(info->recommendation), { ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight() });

				ImGui::TextUnformatted("Information:");
				ImGui::SameLine();
				ImGuiHelpers::HelpMarker(info->informationText);
				ImGui::SameLine();
				ImGui::TextUnformatted(info->usableForGenericExport ? "  Metadata (frame) support: Yes" : "  Metadata (frame) support: No");

				if (info->isDictionaryScheme) {
					//TODO
				}

				ImGui::Unindent();

				static bool metadata_for_files = false;
				ImGui::Checkbox("Metadata", &metadata_for_files);

				ImGui::PopItemWidth();

				if (!rootDirIsLocked) { ImGui::BeginDisabled(); }
				if (ImGui::Button("Change Files")) {
					for (int i = 0; i < ARCHIVE_ITEMS_COUNT; i++) {
						if (archive_selection.Contains((ImGuiID)i)) {
							FILE_LIST[i].data.compression_type = gdata.get_compressionScheme();
							FILE_LIST[i].compression_level = gdata.get_compressionLevel();
							if (metadata_for_files) {
								FILE_LIST[i].setFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata);
							} else {
								FILE_LIST[i].unsetFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata);
							}
						}
					}
				}
				if (!rootDirIsLocked) { ImGui::EndDisabled(); }
			};

			static auto GuiCompressionConfiguration = [&] (bool ARCHIVING) -> void {
				if (ImGui::Button(rootDirIsLocked ? "Unlock" : "Lock", { ImGui::CalcTextSize("Unlock").x + 2*style.FramePadding.x, 0.0f })) {
					if (rootDirIsLocked) {
						FILE_LIST.clear();
						archive_selection.Clear();
					}
					rootDirIsLocked = !rootDirIsLocked;
				}
				ImGui::SameLine();
				if (rootDirIsLocked) { ImGui::BeginDisabled(); }
				ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
				ImGui::InputText("Root folder", root_file_path, std::size(root_file_path), ImGuiInputTextFlags_CallbackCharFilter, filepathCleaningFunc);
				ImGui::PopItemWidth();
				if (rootDirIsLocked) { ImGui::EndDisabled(); }

				// static constexpr int32_t threadMin = 1;
				// ImGui::SliderScalar("Main thread count",   ImGuiDataType_S32, &gdata.threadCount, &threadMin, &GuiData::threadCountMax);
				// ImGui::SliderScalar("Helper thread count", ImGuiDataType_S32, &gdata.threadCount, &threadMin, &GuiData::threadCountMax);

				if (!rootDirIsLocked) { ImGui::BeginDisabled(); }
				if (ImGui::Button("Remove nonexistent files")) {
					q4b::ExistencePrune(FILE_LIST);
				}
				if (ImGui::Button(ARCHIVING ? "Remove duplicate filepaths" : "Remove duplicate filenames")) {
					std::vector<std::string> files;
					files.reserve(FILE_LIST.size());
					for (size_t i = 0; i < FILE_LIST.size(); i++) {
						const std::string f = ARCHIVING ? FILE_LIST[i].getFilepath() : std::filesystem::path(FILE_LIST[i].getFilepath()).filename().string();
						if (std::find(files.begin(), files.end(), f) == files.end()) {
							files.push_back(f);
						} else {
							FILE_LIST.erase(FILE_LIST.begin() + i);
							i--;
						}
					}
				}
				if (ImGui::Button("Toggle metadata flag on all")) {
					for (int i = 0; i < ARCHIVE_ITEMS_COUNT; i++) {
						if (FILE_LIST[i].getFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata)) {
							FILE_LIST[i].unsetFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata);
						} else {
							FILE_LIST[i].setFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata);
						}
					}
				}
				if (ARCHIVING) {
					if (ImGui::Button("Disable metadata flag on all")) {
						for (int i = 0; i < ARCHIVE_ITEMS_COUNT; i++) { FILE_LIST[i].unsetFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata); }
					}
				} else {
					if (ImGui::Button("Enable metadata flag on all")) {
						for (int i = 0; i < ARCHIVE_ITEMS_COUNT; i++) { FILE_LIST[i].setFlag(q4b::Q4B_CompressionFileFlags::DoWriteMetadata); }
					}
				}
				if (!rootDirIsLocked) { ImGui::EndDisabled(); }
			};

			static auto GuiCompressionProgressBar = [&] (unsigned int FILE_COUNT) -> void {
				const unsigned int files_completed = thread_files_completed.load(std::memory_order_relaxed);
				const float progress = float(files_completed) / float(FILE_COUNT);
				char buf[32];
				sprintf(buf, "%u/%u", files_completed, FILE_COUNT);
				ImGui::ProgressBar(progress, { 0.0f, 0.0f }, buf);

				const bool EXIT_EARLY = thread_func_exit_early.load(std::memory_order_acquire);
				if (EXIT_EARLY) { ImGui::BeginDisabled(); }
				if (ImGui::Button("Cancel")) {
					thread_func_exit_early.store(true, std::memory_order_release);
				}
				if (EXIT_EARLY) { ImGui::EndDisabled(); }
			};

			if (ImGui::BeginTabBar("MainTabBar", 0)) {
				if (ImGui::BeginTabItem("Q4B Archiving")) {
					table_is_archive = true;
					table_is_unpack = false;
					table_is_decompression = false;
					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }

					ImGui::SeparatorText("Change");
					GuiCompressionFileChange();

					ImGui::SeparatorText("Configuration");
					GuiCompressionConfiguration(true);

					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					ImGui::SeparatorText("Create Archive");

					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }
					ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
					ImGui::InputText("Archive name", archive_file_path, std::size(archive_file_path), ImGuiInputTextFlags_CallbackCharFilter, filepathCleaningFunc);
					ImGui::PopItemWidth();
					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					if (!rootDirIsLocked) { ImGui::BeginDisabled(); }
					if (THREAD_IS_WORKING) {
						GuiCompressionProgressBar(FILE_LIST.size());
					} else {
						if (ImGui::Button("Create Archive")) {
							gdata.messages.clear();
							//TODO: give these a memory order once thread management becomes better
							thread_files_completed.store(0); //this should probably be std::memory_order_acq_rel
							thread_func_exit_early.store(false);
							thread_func_working.store(true);
							std::thread t(q4b::WriteArchive_internal<true>, FILE_LIST, root_file_path, archive_file_path, gdata.threadCount, &gdata.messages, &thread_func_working, &thread_func_exit_early, &thread_files_completed);
							t.detach();
							//TODO: should probably make a global thread instead of re-creating one
						}
					}
					ImGui::Button("Generate list for CLI (TODO)");
					if (!rootDirIsLocked) { ImGui::EndDisabled(); }

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Q4B Unpacking & Inspecting")) {
					table_is_archive = true;
					table_is_unpack = true;
					table_is_decompression = false;
					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }

					ImGui::SeparatorText("Configuration");

					ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
					ImGui::InputText("Archive name", archive_file_path, std::size(archive_file_path), ImGuiInputTextFlags_CallbackCharFilter, filepathCleaningFunc);
					ImGui::PopItemWidth();
					//TODO: thread counts

					ImGui::SeparatorText("Inspect");

					if (ImGui::Button("Read Archive Header")) {
						unpack_selection.Clear();
						gdata.viewingArchiveFileList.clear();
						gdata.selectedArchiveFileList.clear();
						bool success = q4b::ReadArchiveHeader(archive_file_path, gdata.viewingArchiveHeader, gdata.viewingArchiveFileList);
						gdata.viewingArchive = success;
					}

					if (gdata.viewingArchive) {
						if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }
						ImGui::SameLine();
						if (ImGui::Button("Stop Viewing")) {
							gdata.viewingArchive = false;
						}
						if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }

						ImGui::TextUnformatted("Magic:"); ImGui::SameLine();
						ImGui::TextUnformatted(gdata.viewingArchiveHeader.magic);

						ImGui::TextUnformatted("Flags:"); ImGui::SameLine();
						if (gdata.viewingArchiveHeader.flags == 0) {
							ImGui::TextUnformatted("None");
						} else {
							//TODO: create a bitset then stringify?
							ImGui::TextUnformatted(std::to_string(gdata.viewingArchiveHeader.flags).c_str());
						}

						ImGui::TextUnformatted("Archive Version:"); ImGui::SameLine();
						ImGui::TextUnformatted(std::to_string(gdata.viewingArchiveHeader.version).c_str());
						ImGui::TextUnformatted("Number of files:"); ImGui::SameLine();
						ImGui::TextUnformatted(std::to_string(gdata.viewingArchiveHeader.num_files).c_str());
					}
					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					ImGui::SeparatorText("Unpack");

					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }
					ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
					ImGui::InputText("Output folder", output_file_path, std::size(output_file_path), ImGuiInputTextFlags_CallbackCharFilter, filepathCleaningFunc);
					ImGui::PopItemWidth();
					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					if (THREAD_IS_WORKING) {
						GuiCompressionProgressBar(unpack_selection.Size);
					} else {
						if (!gdata.viewingArchive) { ImGui::BeginDisabled(); }
						if (ImGui::Button("Unpack Selected")) {
							gdata.selectedArchiveFileList.clear();
							gdata.selectedArchiveFileList.reserve(unpack_selection.Size);
							void* it = nullptr;
							ImGuiID id;
							while (unpack_selection.GetNextSelectedItem(&it, &id))
								gdata.selectedArchiveFileList.push_back(gdata.viewingArchiveFileList[(int)id]);

							gdata.messages.clear();
							thread_files_completed.store(0);
							thread_func_exit_early.store(false);
							thread_func_working.store(true);
							std::thread t(q4b::UnpackArchive_internal<true>, archive_file_path, gdata.selectedArchiveFileList, output_file_path, &gdata.messages, &thread_func_working, &thread_func_exit_early, &thread_files_completed);
							t.detach();
						}
						ImGui::Button("Unpack Selected without decompressing (TODO)");
						if (!gdata.viewingArchive) { ImGui::EndDisabled(); }
						if (ImGui::Button("Unpack Everything")) {
							gdata.messages.clear();
							thread_files_completed.store(0);
							thread_func_exit_early.store(false);
							thread_func_working.store(true);
							std::thread t(q4b::UnpackArchive_internal<true>, archive_file_path, gdata.viewingArchiveFileList, output_file_path, &gdata.messages, &thread_func_working, &thread_func_exit_early, &thread_files_completed);
							t.detach();
						}
					}
					// ImGui::Button("Generate list for CLI (TODO)");

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Q4B Patching")) {
					ImGui::TextUnformatted("TODO");
					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Compression")) {
					table_is_archive = false;
					table_is_unpack = false;
					table_is_decompression = false;
					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }

					ImGui::SeparatorText("Change");
					GuiCompressionFileChange();

					ImGui::SeparatorText("Configuration");
					GuiCompressionConfiguration(false);

					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					ImGui::SeparatorText("Bulk Compress");

					if (THREAD_IS_WORKING) { ImGui::BeginDisabled(); }
					ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
					ImGui::InputText("Output folder", output_file_path, std::size(output_file_path), ImGuiInputTextFlags_CallbackCharFilter, filepathCleaningFunc);
					ImGui::PopItemWidth();
					if (THREAD_IS_WORKING) { ImGui::EndDisabled(); }

					if (!rootDirIsLocked) { ImGui::BeginDisabled(); }
					if (THREAD_IS_WORKING) {
						GuiCompressionProgressBar(FILE_LIST.size());
					} else {
						if (ImGui::Button("Compress Files")) {
							gdata.messages.clear();
							thread_files_completed.store(0);
							thread_func_exit_early.store(false);
							thread_func_working.store(true);
							std::thread t(q4b::WriteCompressedFiles_internal<true>, FILE_LIST, root_file_path, output_file_path, &gdata.messages, &thread_func_working, &thread_func_exit_early, &thread_files_completed);
							t.detach();
						}
					}
					ImGui::Button("Generate list for CLI (TODO)");
					if (!rootDirIsLocked) { ImGui::EndDisabled(); }

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem("Decompression")) {
					table_is_archive = false;
					table_is_unpack = false;
					table_is_decompression = true;
					ImGui::TextUnformatted("TODO");
					ImGui::EndTabItem();
				}

				/*
				if (ImGui::BeginTabItem("Help")) {
					//TODO: information for each compression format (and q4b)
					ImGui::EndTabItem();
				}
				*/

				if (ImGui::BeginTabItem("About")) {
					ImGui::TextUnformatted("License: GNU General Public License v3.0");
					ImGui::TextUnformatted("SPDX-License-Identifier: GPL-3.0-only");
					ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
					ImGui::TextLinkOpenURL("GitHub link", "https://github.com/khuiqel/q4b-archive");

					// #ifndef NDEBUG
					ImGui::Checkbox("Demo Window", &show_demo_window);
					// #endif

					ImGui::NewLine();
					if (ImGui::TreeNodeEx("Enabled Schemes", ImGuiTreeNodeFlags_FramePadding | ImGuiTreeNodeFlags_DefaultOpen)) {
						for (const q4b::CompressionSchemeInfo* info : q4b::SCHEME_INFO) {
							ImGui::Bullet();
							ImGui::TextUnformatted(info->displayName);
						}
						ImGui::TreePop();
					}

					ImGui::NewLine();
					if (ImGui::TreeNodeEx("Extra Buttons", ImGuiTreeNodeFlags_FramePadding)) {
						if (ImGui::Button("Toggle window decorations (title bar & outline)")) {
							SDL_SetWindowBordered(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_BORDERLESS));
						}
						if (ImGui::Button("Maximize window")) {
							SDL_MaximizeWindow(window);
						}
						if (ImGui::Button("Un-maximize window")) {
							SDL_RestoreWindow(window);
						}
						if (ImGui::Button("Minimize window")) {
							SDL_MinimizeWindow(window);
						}
						ImGui::TreePop();
					}
					if (ImGui::Button("Close Application")) {
						done = true;
					}
					ImGui::EndTabItem();
				}

				ImGui::EndTabBar();
			}

			ImGui::EndTable();
		}
		ImGui::End();
		ImGui::PopStyleVar(); // ImGuiStyleVar_WindowBorderSize

        // Rendering
        ImGui::Render();
        SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColorFloat(renderer, clear_color.x, clear_color.y, clear_color.z, clear_color.w);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

	thread_func_exit_early.store(true, std::memory_order_release);

    // Cleanup
    // [If using SDL_MAIN_USE_CALLBACKS: all code below would likely be your SDL_AppQuit() function]
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return 0;
}
