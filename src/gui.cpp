//================================================================================================
/// @file gui.cpp
///
/// @brief The main file for running the application's GUI
/// @author Adrian Del Grosso
///
/// @copyright 2023 Adrian Del Grosso and the Open-Agriculture developers
//================================================================================================
#include "gui.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include "c_export.hpp"
#include "ddop_validator.hpp"
#include "icon.hpp"
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"
#include "isobus/isobus/can_constants.hpp"
#include "isobus/isobus/isobus_data_dictionary.hpp"
#include "logsink.hpp"
#include "section_layout.hpp"
#include "task_data_import.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

/// @brief Checks if an object is a type that a device element is allowed to reference as a child
/// @param[in] object The object to check, which may be null
/// @returns true if the object is a device process data or device property object
static bool can_be_device_element_child(const std::shared_ptr<isobus::task_controller_object::Object> &object)
{
	return (nullptr != object) &&
	  ((isobus::task_controller_object::ObjectTypes::DeviceProcessData == object->get_object_type()) ||
	   (isobus::task_controller_object::ObjectTypes::DeviceProperty == object->get_object_type()));
}

/// @brief Checks if an object can be added as a child of a device element
/// @param[in] element The device element to add the child to
/// @param[in] object The object to check, which may be null
/// @returns true if the object is a device process data or device property object that the element does not reference yet
static bool can_add_device_element_child(const std::shared_ptr<isobus::task_controller_object::DeviceElementObject> &element,
                                         const std::shared_ptr<isobus::task_controller_object::Object> &object)
{
	if (!can_be_device_element_child(object))
	{
		return false;
	}

	for (std::uint16_t i = 0; i < element->get_number_child_objects(); i++)
	{
		if (element->get_child_object_id(i) == object->get_object_id())
		{
			return false;
		}
	}
	return true;
}

void DDOPGeneratorGUI::start(const std::string &fileToOpen)
{
	isobus::CANStackLogger::set_can_stack_logger_sink(&logger);

	// Setup SDL
	if (false == SDL_Init(SDL_INIT_VIDEO))
	{
		printf("Error: %s\n", SDL_GetError());
		return;
	}

	// Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
	// GL ES 2.0 + GLSL 100
	const char *glsl_version = "#version 100";
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
	// GL 3.2 Core + GLSL 150
	const char *glsl_version = "#version 150";
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG); // Always required on Mac
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
	// GL 3.0 + GLSL 130
	const char *glsl_version = "#version 130";
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif

	// Create window with graphics context
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
	float lMainScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
	if (0.0f >= lMainScale)
	{
		lMainScale = 1.0f;
	}
	int lWindowWidth = static_cast<int>(1280 * lMainScale);
	int lWindowHeight = static_cast<int>(720 * lMainScale);
	SDL_Rect lUsableBounds = { 0, 0, 0, 0 };
	if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &lUsableBounds))
	{
		lWindowWidth = SDL_min(lWindowWidth, lUsableBounds.w * 9 / 10);
		lWindowHeight = SDL_min(lWindowHeight, lUsableBounds.h * 9 / 10);
	}
	SDL_Window *lpWindow = SDL_CreateWindow("AgIsoStack DDOP Generator", lWindowWidth, lWindowHeight, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
	SDL_SetWindowPosition(lpWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	SDL_Surface *lpIconSurface = SDL_CreateSurfaceFrom(ICON_WIDTH, ICON_HEIGHT, SDL_PIXELFORMAT_RGBA32, const_cast<unsigned char *>(ICON_RGBA), ICON_WIDTH * 4);

	if (nullptr != lpIconSurface)
	{
		SDL_SetWindowIcon(lpWindow, lpIconSurface);
		SDL_DestroySurface(lpIconSurface);
	}

	SDL_ShowWindow(lpWindow);
	SDL_GLContext lpGLContext = SDL_GL_CreateContext(lpWindow);
	SDL_GL_MakeCurrent(lpWindow, lpGLContext);
	SDL_GL_SetSwapInterval(1); // Enable vsync

	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO &lIO = ImGui::GetIO();
	lIO.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls

	// Setup Dear ImGui style
	ImGui::StyleColorsDark();
	ImGuiStyle &lStyle = ImGui::GetStyle();
	lStyle.ScaleAllSizes(lMainScale);
	lStyle.FontScaleDpi = lMainScale;

	// Setup Platform/Renderer backends
	ImGui_ImplSDL3_InitForOpenGL(lpWindow, lpGLContext);
	ImGui_ImplOpenGL3_Init(glsl_version);

	// Our state
	ImVec4 lClearColor = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);

	if (!fileToOpen.empty())
	{
		std::error_code pathError;

		fileDialogAction = FileDialogAction::OpenDDOP;
		fileDialogVersion = 4; // render_open_file_menu falls back to 3
		fileDialogHandoff = std::make_shared<FileDialogHandoff>();
		// Absolute, because Save as passes it on to the file dialog
		fileDialogHandoff->path = std::filesystem::absolute(std::filesystem::u8path(fileToOpen), pathError).u8string();
		fileDialogHandoff->done = true;
	}

	// Main loop
	bool shouldExit = false;
	while (false == shouldExit)
	{
		SDL_Event lEvent;
		while (SDL_PollEvent(&lEvent))
		{
			ImGui_ImplSDL3_ProcessEvent(&lEvent);
			if (SDL_EVENT_QUIT == lEvent.type)
			{
				shouldExit = true;
			}
			if ((SDL_EVENT_WINDOW_CLOSE_REQUESTED == lEvent.type) &&
			    (lEvent.window.windowID == SDL_GetWindowID(lpWindow)))
			{
				shouldExit = true;
			}
		}

		// Start the Dear ImGui frame
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();

		// GUI Main Code:
		bool prevSaveModalState = saveModal;
		shouldExit |= render_menu_bar();
		render_open_file_menu();

		if ((saveModal != prevSaveModalState))
		{
			ImGui::OpenPopup("##Save Modal");
		}

		render_save();

		if ((nullptr != currentObjectPool) && currentPoolValid)
		{
			// A pool is being worked on
			ImGui::SetNextWindowSize({ lIO.DisplaySize.x, lIO.DisplaySize.y - 20 * ImGui::GetStyle().FontScaleDpi });
			ImGui::SetNextWindowPos({ 0, 18 * ImGui::GetStyle().FontScaleDpi });
			ImGui::Begin("DDOP", NULL, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus);

			// Tree child windows
			{
				ImGui::BeginChild("ChildL", ImVec2(ImGui::GetContentRegionAvail().x * 0.5f, ImGui::GetContentRegionAvail().y), false);
				ImGui::SeparatorText("Object Tree");
				render_object_tree();
				render_all_objects();
				ImGui::EndChild();

				ImGui::SameLine();

				ImGui::BeginChild("ChildR", ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y), false);
				if (0xFFFF != selectedObjectID)
				{
					ImGui::SeparatorText("Edit Selected Object");
					auto selectedObject = currentObjectPool->get_object_by_id(selectedObjectID);
					if (nullptr != selectedObject)
					{
						ImGui::Text("Object Type: ");
						ImGui::SameLine();
						ImGui::Text("%s", (get_object_type_string(selectedObject->get_object_type()) + " (" + selectedObject->get_table_id() + ") ").c_str());
						render_current_selected_object_settings(selectedObject);
						ImGui::Separator();
						ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.0f, 0.0f, 0.0f, 0.8f));
						ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.0f, 0.0f, 0.0f, 0.7f));
						ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.0f, 0.0f, 0.0f, 0.6f));
						const bool isRootElement = is_undeletable_root_element(selectedObject);

						ImGui::BeginDisabled(isRootElement);
						if ((selectedObject->get_object_type() != isobus::task_controller_object::ObjectTypes::Device) &&
						    ImGui::Button("Delete Object"))
						{
							auto deletedElement = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(selectedObject);
							std::uint16_t idOfDeletedObject = selectedObject->get_object_id();
							std::uint16_t parentOfDeletedObject = (nullptr != deletedElement) ? deletedElement->get_parent_object() : isobus::NULL_OBJECT_ID;

							currentObjectPool->remove_object_by_id(idOfDeletedObject);
							prune_references_to_object(idOfDeletedObject, parentOfDeletedObject);
						}
						ImGui::EndDisabled();

						if (isRootElement && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
						{
							ImGui::SetTooltip("This is the device element of type device, the root of the element hierarchy.\nA pool may only have one, so it cannot be deleted while other elements exist.");
						}
						ImGui::PopStyleColor(3);
					}
				}
				ImGui::EndChild();
			}

			ImGui::End();

			if (showSectionLayout)
			{
				ImGui::SetNextWindowSize({ 720, 420 }, ImGuiCond_FirstUseEver);
				ImGui::SetNextWindowPos({ 80, 80 }, ImGuiCond_FirstUseEver);

				if (ImGui::Begin("Section Layout", &showSectionLayout))
				{
					if (render_section_layout(*currentObjectPool, selectedObjectID))
					{
						auto selectedObject = currentObjectPool->get_object_by_id(selectedObjectID);
						if (nullptr != selectedObject)
						{
							on_selected_object_changed(selectedObject);
						}
					}
				}
				ImGui::End();
			}
		}

		// Rendering
		ImGui::Render();
		glViewport(0, 0, static_cast<int>(lIO.DisplaySize.x), static_cast<int>(lIO.DisplaySize.y));
		glClearColor(lClearColor.x * lClearColor.w, lClearColor.y * lClearColor.w, lClearColor.z * lClearColor.w, lClearColor.w);
		glClear(GL_COLOR_BUFFER_BIT);
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

		SDL_GL_SwapWindow(lpWindow);
	}

	// Cleanup
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplSDL3_Shutdown();
	ImGui::DestroyContext();

	SDL_GL_DestroyContext(lpGLContext);
	SDL_DestroyWindow(lpWindow);
	SDL_Quit();
}

bool DDOPGeneratorGUI::render_menu_bar()
{
	bool retVal = false;
	bool shouldShowValidationResults = false;
	bool shouldShowNewDDOP = false;
	bool shouldShowAbout = false;

	if (true == ImGui::BeginMainMenuBar())
	{
		if (true == ImGui::BeginMenu("File"))
		{
			if (ImGui::MenuItem("Quit", "Exit gracefully"))
			{
				retVal = true;
			}
			if (ImGui::MenuItem("New", "Create a new DDOP", false, nullptr == fileDialogHandoff))
			{
				shouldShowNewDDOP = true;

				lastFileName.clear();
				currentObjectPool.reset();
				currentPoolValid = false;
				currentObjectPool = std::make_unique<isobus::DeviceDescriptorObjectPool>();

				currentObjectPool->add_device("New Device",
				                              "1.0.0",
				                              "0",
				                              "0",
				                              std::array<std::uint8_t, 7>(),
				                              std::vector<std::uint8_t>(),
				                              0);
			}
			if (ImGui::BeginMenu("Open", nullptr == fileDialogHandoff))
			{
				if (ImGui::MenuItem("Version 3", "Load a version 3 DDOP from a file"))
				{
					show_file_dialog(FileDialogAction::OpenDDOP, 3);
				}
				if (ImGui::MenuItem("Version 4", "Load a version 4 DDOP from a file"))
				{
					show_file_dialog(FileDialogAction::OpenDDOP, 4);
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Import ISOXML", nullptr == fileDialogHandoff))
			{
				if (ImGui::MenuItem("Version 3", "Load a device from an ISOXML TASKDATA.XML file as version 3"))
				{
					show_file_dialog(FileDialogAction::ImportTaskData, 3);
				}
				if (ImGui::MenuItem("Version 4", "Load a device from an ISOXML TASKDATA.XML file as version 4"))
				{
					show_file_dialog(FileDialogAction::ImportTaskData, 4);
				}
				ImGui::EndMenu();
			}

			// A dialog result arriving while a save modal is open would swap the pool it saves.
			// Read once per frame, so Save and Close check again for an item that fired above them in the same frame.
			const bool saveDisabled = (!currentPoolValid) || (nullptr != fileDialogHandoff);

			if (saveDisabled)
			{
				ImGui::BeginDisabled();
			}
			if (ImGui::MenuItem("Save", "Overwrite current DDOP file"))
			{
				if (lastFileName.empty())
				{
					show_file_dialog(FileDialogAction::SaveDDOP, currentObjectPool->get_task_controller_compatibility_level());
				}
				else if (nullptr == fileDialogHandoff)
				{
					saveModal = true;
				}
			}
			if (ImGui::BeginMenu("Save as"))
			{
				if (ImGui::MenuItem("Version 3", "Save current DDOP to a file as version 3"))
				{
					show_file_dialog(FileDialogAction::SaveDDOP, 3);
				}
				if (ImGui::MenuItem("Version 4", "Save current DDOP to a file as version 4"))
				{
					show_file_dialog(FileDialogAction::SaveDDOP, 4);
				}
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem("Export as ISOXML", "Export current DDOP to an ISOXML TASKDATA.XML file"))
			{
				show_file_dialog(FileDialogAction::ExportTaskData, currentObjectPool->get_task_controller_compatibility_level());
			}
			if (ImGui::BeginMenu("Export as C/C++"))
			{
				if (ImGui::MenuItem("Version 3", "Export a version 3 C/C++ header"))
				{
					show_file_dialog(FileDialogAction::ExportCHeader, 3);
				}
				if (ImGui::MenuItem("Version 4", "Export a version 4 C/C++ header"))
				{
					show_file_dialog(FileDialogAction::ExportCHeader, 4);
				}
				ImGui::EndMenu();
			}
			if (ImGui::MenuItem("Close", "Closes the active file") && (nullptr == fileDialogHandoff) && (!saveModal))
			{
				lastFileName.clear();
				currentObjectPool.reset();
				currentPoolValid = false;
			}
			if (saveDisabled)
			{
				ImGui::EndDisabled();
			}
			ImGui::EndMenu();
		}

		if (true == ImGui::BeginMenu("View"))
		{
			ImGui::MenuItem("Section Layout", "Draw the sections across the lateral (Y) axis", &showSectionLayout, currentPoolValid);
			ImGui::EndMenu();
		}

		if (true == ImGui::BeginMenu("Edit"))
		{
			if (!currentPoolValid)
			{
				ImGui::BeginDisabled();
			}

			if (true == ImGui::MenuItem("Check for Errors", "Check the DDOP against the ISO 11783-10 rules a TC applies"))
			{
				if ((nullptr != currentObjectPool) && currentPoolValid)
				{
					logger.logHistory.clear();
					validationFindings = validate_ddop(*currentObjectPool);
					shouldShowValidationResults = true;
				}
			}
			else if (!currentPoolValid)
			{
				ImGui::EndDisabled();
			}
			ImGui::EndMenu();
		}

		if ((nullptr == currentObjectPool) || (false == currentPoolValid))
		{
			ImGui::BeginDisabled();
		}

		if (true == ImGui::BeginMenu("Create Object"))
		{
			if (true == ImGui::MenuItem("Device Element"))
			{
				currentObjectPool->add_device_element("Designator", 0, 0xFFFF, isobus::task_controller_object::DeviceElementObject::Type::Function, get_first_unused_id());
				auto newObject = currentObjectPool->get_object_by_index(currentObjectPool->size() - 1);
				on_selected_object_changed(newObject);
				selectedObjectID = newObject->get_object_id();
			}
			if (true == ImGui::MenuItem("Device Process Data"))
			{
				currentObjectPool->add_device_process_data("Designator", 0, 0xFFFF, 0, 0, get_first_unused_id());
				auto newObject = currentObjectPool->get_object_by_index(currentObjectPool->size() - 1);
				on_selected_object_changed(newObject);
				selectedObjectID = newObject->get_object_id();
			}
			if (true == ImGui::MenuItem("Device Property"))
			{
				currentObjectPool->add_device_property("Designator", 0, 0, 0xFFFF, get_first_unused_id());
				auto newObject = currentObjectPool->get_object_by_index(currentObjectPool->size() - 1);
				on_selected_object_changed(newObject);
				selectedObjectID = newObject->get_object_id();
			}
			if (true == ImGui::MenuItem("Device Value Presentation"))
			{
				currentObjectPool->add_device_value_presentation("Designator", 0, 0.0f, 0, get_first_unused_id());
				auto newObject = currentObjectPool->get_object_by_index(currentObjectPool->size() - 1);
				on_selected_object_changed(newObject);
				selectedObjectID = newObject->get_object_id();
			}
			ImGui::EndMenu();
		}

		if ((nullptr == currentObjectPool) || (false == currentPoolValid))
		{
			ImGui::EndDisabled();
		}

		if (true == ImGui::BeginMenu("About"))
		{
			ImGui::EndMenu();
			shouldShowAbout = true;
		}

		ImGui::EndMainMenuBar();
	}

	if (shouldShowValidationResults)
	{
		ImGui::OpenPopup("Check Results");
	}
	else if (shouldShowNewDDOP)
	{
		ImGui::OpenPopup("New DDOP");
	}
	else if (shouldShowAbout)
	{
		ImGui::OpenPopup("About");
	}

	if (ImGui::BeginPopupModal("Check Results", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		render_validation_results();

		ImGui::SetItemDefaultFocus();
		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("New DDOP", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Enter your device information to create a new DDOP");
		ImGui::Separator();

		selectedObjectID = 0;
		on_selected_object_changed(currentObjectPool->get_object_by_index(0));
		render_device_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceObject>(currentObjectPool->get_object_by_index(0)));
		ImGui::Separator();

		ImGui::SetItemDefaultFocus();
		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			currentPoolValid = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
	if (ImGui::BeginPopupModal("About", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("A free Open-Agriculture Project");
		ImGui::Text("MIT Licensed: by acquiring a copy of this software you agree to our license.");
		ImGui::Separator();
		if (ImGui::Button("OK"))
		{
			shouldShowAbout = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	return retVal;
}

void DDOPGeneratorGUI::render_validation_results()
{
	const std::size_t errorCount = static_cast<std::size_t>(std::count_if(validationFindings.begin(), validationFindings.end(), [](const DDOPValidationFinding &finding) {
		return DDOPValidationFinding::Severity::Error == finding.severity;
	}));

	if (validationFindings.empty())
	{
		ImGui::Text("No problems found.");
		ImGui::Text("The DDOP serializes, reads back as the same pool, and passes every ISO 11783-10 check this app makes.");
	}
	else
	{
		ImGui::Text("%zu error(s) and %zu warning(s).", errorCount, validationFindings.size() - errorCount);
		ImGui::Text("An error stops the DDOP from being generated at all.");
		ImGui::Text("A warning means it is generated, but a TC may reject it or read it as something else.");
		ImGui::Separator();

		ImGui::BeginChild("Findings", ImVec2(760.0f * ImGui::GetStyle().FontScaleDpi, 320.0f * ImGui::GetStyle().FontScaleDpi), true);

		for (const auto &finding : validationFindings)
		{
			const bool isError = (DDOPValidationFinding::Severity::Error == finding.severity);

			ImGui::PushStyleColor(ImGuiCol_Text, isError ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(1.0f, 1.0f, 0.0f, 1.0f));
			ImGui::TextWrapped("%s: %s", isError ? "Error" : "Warning", finding.message.c_str());
			ImGui::PopStyleColor();
		}

		if (0 != errorCount)
		{
			for (const auto &logString : logger.logHistory)
			{
				ImGui::TextWrapped("%s", logString.logText.c_str());
			}
		}
		ImGui::EndChild();
	}
}

/// @brief Renders a modal listing the logged errors of the last load attempt
static void render_log_error_popup(const char *title, const char *heading)
{
	if (ImGui::BeginPopupModal(title, NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("%s", heading);
		ImGui::Separator();

		for (auto &logString : logger.logHistory)
		{
			ImGui::Text("%s", logString.logText.c_str());
		}

		ImGui::SetItemDefaultFocus();
		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void DDOPGeneratorGUI::show_file_dialog(FileDialogAction action, std::uint8_t version)
{
	// Two menu items can fire in one frame, before the menu sees the first dialog or save modal
	if ((nullptr != fileDialogHandoff) || saveModal)
	{
		return;
	}
	fileDialogAction = action;
	fileDialogVersion = version;
	fileDialogHandoff = std::make_shared<FileDialogHandoff>();
	auto userdata = new std::shared_ptr<FileDialogHandoff>(fileDialogHandoff);

	// Absolute, because the Linux portal is another process and would resolve a bare name against its own directory
	std::string folder = lastFileName.substr(0, lastFileName.find_last_of("/\\") + 1);

	if (folder.empty())
	{
		char *currentDirectory = SDL_GetCurrentDirectory();

		if (nullptr != currentDirectory)
		{
			folder = currentDirectory;
			SDL_free(currentDirectory);
		}
	}

	if ((FileDialogAction::OpenDDOP == action) || (FileDialogAction::ImportTaskData == action))
	{
		SDL_ShowOpenFileDialog(on_file_dialog_closed, userdata, SDL_GL_GetCurrentWindow(), nullptr, 0, folder.c_str(), false);
	}
	else
	{
		std::string defaultLocation = lastFileName;

		if (FileDialogAction::ExportCHeader == action)
		{
			// Named after the open DDOP, as the file name becomes the prefix of every name in the header
			const std::string stem = std::filesystem::u8path(lastFileName).stem().u8string();
			defaultLocation = folder + (stem.empty() ? "device_descriptor_object_pool" : stem) + ".h";
		}
		else if ((FileDialogAction::ExportTaskData == action) || lastFileName.empty())
		{
			defaultLocation = folder + ((FileDialogAction::SaveDDOP == action) ? "device_descriptor_object_pool.ddop" : "TASKDATA.XML");
		}
		SDL_ShowSaveFileDialog(on_file_dialog_closed, userdata, SDL_GL_GetCurrentWindow(), nullptr, 0, defaultLocation.c_str());
	}
}

void DDOPGeneratorGUI::on_file_dialog_closed(void *userdata, const char *const *filelist, int)
{
	auto handoff = static_cast<std::shared_ptr<FileDialogHandoff> *>(userdata);
	{
		const std::lock_guard<std::mutex> lock((*handoff)->mutex);

		if (nullptr == filelist)
		{
			const char *error = SDL_GetError();
			(*handoff)->error = ('\0' == error[0]) ? "unknown error" : error;
		}
		else if (nullptr != filelist[0])
		{
			// SDL's zenity backend splits a file name containing a newline into several entries
			if (nullptr == filelist[1])
			{
				(*handoff)->path = filelist[0];
			}
			else
			{
				(*handoff)->error = "The file dialog returned more than one file";
			}
		}
		(*handoff)->done = true;
	}
	delete handoff;
}

void DDOPGeneratorGUI::render_open_file_menu()
{
	bool importSelectedDevice = false;

	std::string selectedFileToRead;
	std::string dialogError;
	bool dialogClosed = false;

	if (nullptr != fileDialogHandoff)
	{
		const std::lock_guard<std::mutex> lock(fileDialogHandoff->mutex);
		dialogClosed = fileDialogHandoff->done;
		selectedFileToRead.swap(fileDialogHandoff->path);
		dialogError.swap(fileDialogHandoff->error);
	}

	// Outside the lock, because this may free the mutex it holds
	if (dialogClosed)
	{
		fileDialogHandoff.reset();
	}

	if (!dialogError.empty())
	{
		logger.logHistory.clear();
		LOG_ERROR("[DDOP]: %s", dialogError.c_str());
		ImGui::OpenPopup("Error Opening File Dialog");
	}
	else if (!selectedFileToRead.empty())
	{
		logger.logHistory.clear();

		if (FileDialogAction::SaveDDOP == fileDialogAction)
		{
			currentObjectPool->set_task_controller_compatibility_level(fileDialogVersion);
			ImGui::OpenPopup(save_ddop(selectedFileToRead) ? "Save Success" : "Save Failed");
		}
		else if (FileDialogAction::ExportTaskData == fileDialogAction)
		{
			ImGui::OpenPopup(export_task_data(selectedFileToRead) ? "Save Success" : "Save Failed");
		}
		else if (FileDialogAction::ExportCHeader == fileDialogAction)
		{
			ImGui::OpenPopup(export_c_header(selectedFileToRead, fileDialogVersion) ? "Save Success" : "Save Failed");
		}
		else
		{
			// SDL takes UTF-8 paths on Windows too, where a narrow std::fstream uses the ANSI code page
			SDL_PathInfo pathInfo;
			loadedIopData.clear();
			errorFileName = selectedFileToRead;

			// A fifo or device node would block the read rather than fail it
			if (SDL_GetPathInfo(selectedFileToRead.c_str(), &pathInfo) && (SDL_PATHTYPE_FILE == pathInfo.type))
			{
				std::size_t fileSize = 0;
				auto fileData = static_cast<std::uint8_t *>(SDL_LoadFile(selectedFileToRead.c_str(), &fileSize));

				if (nullptr != fileData)
				{
					loadedIopData.assign(fileData, fileData + fileSize);
					SDL_free(fileData);
				}
			}

			if (loadedIopData.empty())
			{
				if (FileDialogAction::ImportTaskData == fileDialogAction)
				{
					taskDataFileName = selectedFileToRead;
					LOG_ERROR("[DDOP]: The file could not be read, or it is empty.");
					ImGui::OpenPopup("Error Loading XML File");
				}
				else
				{
					ImGui::OpenPopup("Error Loading DDOP");
				}
			}
			else if (FileDialogAction::ImportTaskData == fileDialogAction)
			{
				taskDataFileName = selectedFileToRead;
				pendingTaskData.assign(loadedIopData.begin(), loadedIopData.end());
				taskDataDevices = list_task_data_devices(pendingTaskData);
				selectedTaskDataDevice = 0;

				if (taskDataDevices.empty())
				{
					ImGui::OpenPopup("Error Loading XML File");
				}
				else if (1 == taskDataDevices.size())
				{
					importSelectedDevice = true;
				}
				else
				{
					ImGui::OpenPopup("Select Device");
				}
			}
			else
			{
				bool opened = false;

				for (const std::uint8_t version : { fileDialogVersion, static_cast<std::uint8_t>((3 == fileDialogVersion) ? 4 : 3) })
				{
					auto openedPool = std::make_unique<isobus::DeviceDescriptorObjectPool>(version);

					if (true == openedPool->deserialize_binary_object_pool(loadedIopData, isobus::NAME(0)))
					{
						currentObjectPool = std::move(openedPool);
						selectedObjectID = 0xFFFF;
						currentPoolValid = true;
						lastFileName = selectedFileToRead;
						opened = true;
						break;
					}
				}

				if (!opened)
				{
					ImGui::OpenPopup("Error Loading DDOP");
				}
			}
		}
	}

	if (ImGui::BeginPopupModal("Select Device", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		std::vector<const char *> deviceLabels;
		float listWidth = 0.0f;
		for (const auto &label : taskDataDevices)
		{
			deviceLabels.push_back(label.c_str());
			listWidth = std::max(listWidth, ImGui::CalcTextSize(label.c_str()).x);
		}
		ImGui::SetNextItemWidth(listWidth + ImGui::GetStyle().ScrollbarSize + 2.0f * ImGui::GetStyle().WindowPadding.x);
		ImGui::ListBox("##Devices", &selectedTaskDataDevice, deviceLabels.data(), static_cast<int>(deviceLabels.size()));

		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			importSelectedDevice = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	// After EndPopup, because a popup opened inside another modal never shows.
	if (importSelectedDevice)
	{
		auto importedPool = std::make_unique<isobus::DeviceDescriptorObjectPool>(fileDialogVersion);

		if (import_task_data_device(pendingTaskData, static_cast<std::size_t>(selectedTaskDataDevice), *importedPool))
		{
			currentObjectPool = std::move(importedPool);
			selectedObjectID = 0xFFFF;
			currentPoolValid = true;
			lastFileName.clear();
		}
		else
		{
			ImGui::OpenPopup("Error Loading XML File");
		}
	}

	render_log_error_popup("Error Loading DDOP", (errorFileName + " could not be read, or is not a valid version 3 or version 4 DDOP.").c_str());
	render_log_error_popup("Error Loading XML File", ("There were errors reading " + taskDataFileName + ":").c_str());
	render_log_error_popup("Error Opening File Dialog", "The file dialog could not be shown. On Linux it needs a desktop portal or zenity.");
}

void DDOPGeneratorGUI::parseElementChildrenOfElement(std::uint16_t aObjectID)
{
	// Search device elements for all elements that refer to aObjectID their parent
	for (std::uint32_t k = 0; k < currentObjectPool->size(); k++)
	{
		auto currentObject = currentObjectPool->get_object_by_index(k);

		if ((isobus::task_controller_object::ObjectTypes::DeviceElement == currentObject->get_object_type()) &&
		    (nullptr != std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject)) &&
		    (std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject)->get_parent_object() == aObjectID))
		{
			auto currentElement = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject);
			std::string elementType = get_element_type_string(currentElement->get_type());

			ImGuiTreeNodeFlags rootElementFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
			if (selectedObjectID == currentElement->get_object_id())
			{
				rootElementFlags |= ImGuiTreeNodeFlags_Selected;
			}

			ImGui::Indent();
			bool isElementOpen = ImGui::TreeNodeEx((get_object_display_name(currentElement) + " (" + currentElement->get_table_id() + " " + std::to_string(currentElement->get_object_id()) + ")").c_str(), rootElementFlags);
			ImGui::Unindent();

			if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
			{
				selectedObjectID = currentElement->get_object_id();
				on_selected_object_changed(currentElement);
			}

			if (isElementOpen)
			{
				render_device_element_components(currentElement);

				parseChildren(currentElement);
				ImGui::TreePop();

				ImGui::Indent();
				parseElementChildrenOfElement(currentElement->get_object_id());
				ImGui::Unindent();
			}
		}
	}
}

void DDOPGeneratorGUI::parseChildren(std::shared_ptr<isobus::task_controller_object::DeviceElementObject> element)
{
	for (std::uint32_t c = 0; c < element->get_number_child_objects(); c++)
	{
		ImGuiTreeNodeFlags childFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
		auto currentChild = currentObjectPool->get_object_by_id(element->get_child_object_id(c));

		if (nullptr != currentChild)
		{
			if (selectedObjectID == currentChild->get_object_id())
			{
				childFlags |= ImGuiTreeNodeFlags_Selected;
			}

			bool isChildOpen = false;

			if (currentChild->get_object_type() != isobus::task_controller_object::ObjectTypes::DeviceElement)
			{
				ImGui::Indent();
				isChildOpen = ImGui::TreeNodeEx((get_object_display_name(currentChild) + " (" + currentChild->get_table_id() + " " + std::to_string(currentChild->get_object_id()) + ")").c_str(), childFlags);
				ImGui::Unindent();

				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
				{
					selectedObjectID = currentChild->get_object_id();
					on_selected_object_changed(currentChild);
				}
			}

			if (isChildOpen)
			{
				if (isobus::task_controller_object::ObjectTypes::DeviceProcessData == currentChild->get_object_type())
				{
					auto currentDPD = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(currentChild);

					render_device_process_data_components(currentDPD);
				}
				else if (isobus::task_controller_object::ObjectTypes::DeviceProperty == currentChild->get_object_type())
				{
					auto lpDPT = std::dynamic_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(currentChild);

					render_device_property_components(lpDPT);
				}
				ImGui::TreePop();
			}
		}
	}
}

void DDOPGeneratorGUI::render_object_tree()
{
	for (std::uint32_t j = 0; j < currentObjectPool->size(); j++)
	{
		auto lpObject = currentObjectPool->get_object_by_index(j);

		if (nullptr != lpObject)
		{
			if (isobus::task_controller_object::ObjectTypes::Device == lpObject->get_object_type())
			{
				ImGuiTreeNodeFlags base_flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;

				if (selectedObjectID == lpObject->get_object_id())
				{
					base_flags |= ImGuiTreeNodeFlags_Selected;
				}

				bool isOpen = ImGui::TreeNodeEx((lpObject->get_designator() + "(" + lpObject->get_table_id() + " " + std::to_string(lpObject->get_object_id()) + ")").c_str(), base_flags);

				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
				{
					selectedObjectID = lpObject->get_object_id();
					on_selected_object_changed(lpObject);
				}

				if (isOpen)
				{
					ImGui::Text("%s", ("Serial Number: " + std::dynamic_pointer_cast<isobus::task_controller_object::DeviceObject>(lpObject)->get_serial_number()).c_str());

					// Search for all elements with the device object as their parent and render recursively
					// Search device elements for all elements that refer to aElementNumbers their parent
					for (std::uint32_t k = 0; k < currentObjectPool->size(); k++)
					{
						auto currentObject = currentObjectPool->get_object_by_index(k);

						if ((isobus::task_controller_object::ObjectTypes::DeviceElement == currentObject->get_object_type()) &&
						    (nullptr != std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject)) &&
						    (std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject)->get_parent_object() == lpObject->get_object_id()))
						{
							parseElementChildrenOfElement(lpObject->get_object_id());
							parseChildren(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObject));
						}
					}

					ImGui::TreePop();
					break;
				}
				break;
			}
		}
	}
}

template<typename T>
void DDOPGeneratorGUI::render_ddi_setting(std::shared_ptr<T> object)
{
	ImGui::InputInt("DDI", &ddiBuffer);
	if (ddiBuffer < 0)
	{
		ddiBuffer = 0;
	}
	else if (ddiBuffer > 0xFFFF)
	{
		ddiBuffer = 0xFFFF;
	}

	auto ddi = static_cast<std::uint16_t>(ddiBuffer);
	const auto &entry = isobus::DataDictionary::get_entry(ddi);

	if ((ddi >= PROPRIETARY_DDI_RANGE_START) && (ddi <= PROPRIETARY_DDI_RANGE_END))
	{
		ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "Proprietary DDI");
	}
	else if (entry.ddi == ddi)
	{
		ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "%s", entry.name.c_str());
	}
	else
	{
		ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Not in ISO 11783-11");
	}

	if (ddi != object->get_ddi())
	{
		object->set_ddi(ddi);
	}
}

void DDOPGeneratorGUI::render_designator_setting(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	ImGui::InputText("Designator", designatorBuffer, IM_ARRAYSIZE(designatorBuffer));

	auto designator = std::string(designatorBuffer);
	if (designator != object->get_designator())
	{
		object->set_designator(designator);
	}
}

void DDOPGeneratorGUI::render_object_id_setting(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	ImGui::BeginDisabled();
	ImGui::InputInt("Object ID", &objectIDBuffer);
	if (objectIDBuffer < 0)
	{
		objectIDBuffer = 0;
	}
	else if (objectIDBuffer > 0xFFFF)
	{
		objectIDBuffer = 0xFFFF;
	}

	if ((objectIDBuffer != object->get_object_id()) &&
	    (!currentObjectPool->get_object_by_id(objectIDBuffer)))
	{
		object->set_object_id(objectIDBuffer);
	}
	else
	{
		objectIDBuffer = object->get_object_id();
	}
	ImGui::EndDisabled();
}

void DDOPGeneratorGUI::render_device_settings(std::shared_ptr<isobus::task_controller_object::DeviceObject> object)
{
	render_designator_setting(object);

	ImGui::InputText("Software Version", softwareVersionBuffer, IM_ARRAYSIZE(softwareVersionBuffer));

	auto version = std::string(softwareVersionBuffer);
	if (version != object->get_software_version())
	{
		object->set_software_version(version);
	}

	ImGui::InputText("Serial Number", serialNumberBuffer, IM_ARRAYSIZE(serialNumberBuffer));

	auto serial = std::string(serialNumberBuffer);
	if (serial != object->get_serial_number())
	{
		object->set_serial_number(serial);
	}

	ImGui::InputText("Structure Label", structureLabelBuffer, IM_ARRAYSIZE(structureLabelBuffer));

	auto structureLabel = std::string(structureLabelBuffer);
	if (structureLabel != object->get_structure_label())
	{
		object->set_structure_label(structureLabel);
	}

	ImGui::InputText("Extended Structure Label", extendedStructureLabelBuffer, IM_ARRAYSIZE(extendedStructureLabelBuffer));

	auto extendedStructureLabel = std::string(extendedStructureLabelBuffer);
	std::vector<std::uint8_t> convertedLabel(extendedStructureLabel.begin(), extendedStructureLabel.end());
	if (convertedLabel != object->get_extended_structure_label())
	{
		object->set_extended_structure_label(convertedLabel);
	}

	ImGui::InputText("ISO NAME (hex)", hexIsoNameBuffer, IM_ARRAYSIZE(hexIsoNameBuffer));

	char **nameEnd = nullptr;
	std::string tempNAME(hexIsoNameBuffer);
	auto integerISONAME = strtoull(tempNAME.c_str(), nameEnd, 16);

	if (integerISONAME != object->get_iso_name())
	{
		object->set_iso_name(integerISONAME);
	}

	ImGui::SeparatorText("Localization Label");

	ImGui::InputText("Language Code", languageCodeBuffer, IM_ARRAYSIZE(languageCodeBuffer));
	languageCode = std::string(languageCodeBuffer);

	{
		const char *strings[] = { "24 hour", "12 hour (am/pm)", "Reserved", "N/A" };
		if (ImGui::BeginListBox("Time Format", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(timeFormat) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					timeFormat = static_cast<isobus::LanguageCommandInterface::TimeFormats>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Comma", "Point", "Reserved", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Decimal Symbol", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(decimalSymbol) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					decimalSymbol = static_cast<isobus::LanguageCommandInterface::DecimalSymbols>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "ddmmyyyy", "ddyyyymm", "mmyyyydd", "mmddyyyy", "yyyymmdd", "yyyyddmm" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Date Format", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(dateFormat) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					dateFormat = static_cast<isobus::LanguageCommandInterface::DateFormats>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial/US", "Reserved", "N/A" };
		if (ImGui::BeginListBox("Distance Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(distanceUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					distanceUnitSystem = static_cast<isobus::LanguageCommandInterface::DistanceUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial/US", "Reserved", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Area Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(areaUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					areaUnitSystem = static_cast<isobus::LanguageCommandInterface::AreaUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial", "US", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Volume Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(volumeUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					volumeUnitSystem = static_cast<isobus::LanguageCommandInterface::VolumeUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial", "US", "N/A" };
		if (ImGui::BeginListBox("Mass Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(massUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					massUnitSystem = static_cast<isobus::LanguageCommandInterface::MassUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial/US", "Reserved", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Force Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(forceUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					forceUnitSystem = static_cast<isobus::LanguageCommandInterface::ForceUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial/US", "Reserved", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Temperature Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(temperatureUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					temperatureUnitSystem = static_cast<isobus::LanguageCommandInterface::TemperatureUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial", "US", "N/A" };
		if (ImGui::BeginListBox("Generic Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(genericUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					genericUnitSystem = static_cast<isobus::LanguageCommandInterface::UnitSystem>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	{
		const char *strings[] = { "Metric", "Imperial/US", "Reserved", "N/A" };
		ImGui::SameLine();
		if (ImGui::BeginListBox("Pressure Units", { 110 * ImGui::GetStyle().FontScaleDpi, 100 * ImGui::GetStyle().FontScaleDpi }))
		{
			for (int i = 0; i < IM_ARRAYSIZE(strings); i++)
			{
				const bool is_selected = (static_cast<std::uint8_t>(pressureUnitSystem) == i);
				if (ImGui::Selectable(strings[i], is_selected))
				{
					pressureUnitSystem = static_cast<isobus::LanguageCommandInterface::PressureUnits>(i);
				}

				if (is_selected)
				{
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndListBox();
		}
	}

	auto localizationData = generate_localization_label();
	auto currentLocalization = object->get_localization_label();

	if (localizationData != currentLocalization)
	{
		object->set_localization_label(localizationData);
	}
}

void DDOPGeneratorGUI::render_device_element_settings(std::shared_ptr<isobus::task_controller_object::DeviceElementObject> object)
{
	render_designator_setting(object);

	if (true == ImGui::BeginCombo("Type", get_element_type_string(object->get_type()).c_str()))
	{
		for (std::uint8_t i = static_cast<std::uint8_t>(isobus::task_controller_object::DeviceElementObject::Type::Device); i <= static_cast<std::uint8_t>(isobus::task_controller_object::DeviceElementObject::Type::NavigationReference); i++)
		{
			const auto type = static_cast<isobus::task_controller_object::DeviceElementObject::Type>(i);
			const bool is_selected = (object->get_type() == type);
			if (ImGui::Selectable(get_element_type_string(type).c_str(), is_selected))
			{
				object->set_type(type);
			}

			if (is_selected)
			{
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}

	ImGui::InputInt("Element Number", &elementNumberBuffer);

	if (elementNumberBuffer > 4095)
	{
		// 12 bits is the max element
		elementNumberBuffer = 4095;
	}
	else if (elementNumberBuffer < 0)
	{
		elementNumberBuffer = 0;
	}

	if (object->get_element_number() != elementNumberBuffer)
	{
		object->set_element_number(elementNumberBuffer);
	}

	render_object_id_setting(object);

	ImGui::InputInt("Parent Object ID", &parentObjectBuffer);

	if (parentObjectBuffer < 0)
	{
		parentObjectBuffer = 0xFFFF;
	}

	if (object->get_parent_object() > 0xFFFF)
	{
		parentObjectBuffer = 0xFFFF;
	}

	if (parentObjectBuffer != object->get_parent_object())
	{
		object->set_parent_object(parentObjectBuffer);
	}

	auto parent = currentObjectPool->get_object_by_id(parentObjectBuffer);
	if (nullptr != parent)
	{
		std::string designator = "Parent's designator is \"" + parent->get_designator() + "\"";
		ImGui::Text("%s", designator.c_str());
	}

	if (nullptr != currentObjectPool)
	{
		auto selectedObject = currentObjectPool->get_object_by_index(addChildComboIndex);

		if (!can_add_device_element_child(object, selectedObject))
		{
			selectedObject = nullptr;

			for (std::uint16_t n = 0; n < currentObjectPool->size(); n++)
			{
				if (can_add_device_element_child(object, currentObjectPool->get_object_by_index(n)))
				{
					addChildComboIndex = n;
					selectedObject = currentObjectPool->get_object_by_index(n);
					break;
				}
			}
		}

		if (nullptr != selectedObject)
		{
			if (ImGui::BeginCombo("Add Child Object Reference", selectedObject->get_designator().c_str()))
			{
				for (std::uint16_t n = 0; n < currentObjectPool->size(); n++)
				{
					auto childObject = currentObjectPool->get_object_by_index(n);

					if (can_add_device_element_child(object, childObject))
					{
						const bool is_selected = (addChildComboIndex == n);

						if (ImGui::Selectable((childObject->get_designator() + " (" + std::to_string(childObject->get_object_id()) + ")").c_str(), is_selected))
						{
							addChildComboIndex = n;
						}

						if (is_selected)
						{
							ImGui::SetItemDefaultFocus();
						}
					}
				}
				ImGui::EndCombo();
			}

			if (ImGui::Button("Add Object"))
			{
				object->add_reference_to_child_object(selectedObject->get_object_id());
			}
		}
		else
		{
			ImGui::Text("Add a device process data or device property object that is not a child of this element yet.");
		}
	}
}

void DDOPGeneratorGUI::render_device_process_data_settings(std::shared_ptr<isobus::task_controller_object::DeviceProcessDataObject> object)
{
	render_designator_setting(object);

	render_ddi_setting(object);

	render_object_id_setting(object);

	ImGui::InputInt("Presentation Object ID", &presentationObjectBuffer);
	if (presentationObjectBuffer < 0)
	{
		presentationObjectBuffer = 0;
	}
	else if (presentationObjectBuffer > 0xFFFF)
	{
		presentationObjectBuffer = 0xFFFF;
	}

	if (presentationObjectBuffer != object->get_device_value_presentation_object_id())
	{
		object->set_device_value_presentation_object_id(presentationObjectBuffer);
	}

	ImGui::Text("Properties");
	ImGui::Checkbox("Member of Default Set", &propertiesBitfieldBuffer[0]);
	ImGui::Checkbox("Settable", &propertiesBitfieldBuffer[1]);
	ImGui::Checkbox("Control Source", &propertiesBitfieldBuffer[2]);
	ImGui::SameLine();
	ImGui::TextDisabled("(?)");
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
	{
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
		ImGui::TextUnformatted("Version 4 only, mutually exclusive wth 'Settable'");
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}

	// Mutually exclusive bits
	if (propertiesBitfieldBuffer[1] && propertiesBitfieldBuffer[2])
	{
		propertiesBitfieldBuffer[2] = false;
	}

	std::uint8_t propertiesBitfield = static_cast<std::uint8_t>(propertiesBitfieldBuffer[0]) |
	  (static_cast<std::uint8_t>(propertiesBitfieldBuffer[1]) << 1) |
	  (static_cast<std::uint8_t>(propertiesBitfieldBuffer[2]) << 2);
	if (propertiesBitfield != object->get_properties_bitfield())
	{
		object->set_properties_bitfield(propertiesBitfield);
	}

	ImGui::Text("Trigger Settings");
	ImGui::Checkbox("Time Interval", &triggerBitfieldBuffer[0]);
	ImGui::Checkbox("Distance Interval", &triggerBitfieldBuffer[1]);
	ImGui::Checkbox("Threshold Limits", &triggerBitfieldBuffer[2]);
	ImGui::Checkbox("On Change", &triggerBitfieldBuffer[3]);
	ImGui::Checkbox("Total", &triggerBitfieldBuffer[4]);

	std::uint8_t triggerBitfield = static_cast<std::uint8_t>(triggerBitfieldBuffer[0]) |
	  (static_cast<std::uint8_t>(triggerBitfieldBuffer[1]) << 1) |
	  (static_cast<std::uint8_t>(triggerBitfieldBuffer[2]) << 2) |
	  (static_cast<std::uint8_t>(triggerBitfieldBuffer[3]) << 3) |
	  (static_cast<std::uint8_t>(triggerBitfieldBuffer[4]) << 4);
	if (triggerBitfield != object->get_trigger_methods_bitfield())
	{
		object->set_trigger_methods_bitfield(triggerBitfield);
	}
}

void DDOPGeneratorGUI::render_device_property_settings(std::shared_ptr<isobus::task_controller_object::DevicePropertyObject> object)
{
	render_designator_setting(object);

	render_ddi_setting(object);

	ImGui::InputInt("Value", &valueBuffer);
	if (valueBuffer != object->get_value())
	{
		object->set_value(valueBuffer);
	}

	ImGui::InputInt("Presentation Object ID", &presentationObjectBuffer);
	if (presentationObjectBuffer < 0)
	{
		presentationObjectBuffer = 0;
	}
	else if (presentationObjectBuffer > 0xFFFF)
	{
		presentationObjectBuffer = 0xFFFF;
	}

	if (presentationObjectBuffer != object->get_device_value_presentation_object_id())
	{
		object->set_device_value_presentation_object_id(presentationObjectBuffer);
	}

	render_object_id_setting(object);
}

void DDOPGeneratorGUI::render_device_presentation_settings(std::shared_ptr<isobus::task_controller_object::DeviceValuePresentationObject> object)
{
	render_designator_setting(object);

	ImGui::InputFloat("Scale", &scaleBuffer, 0.0f, 0.0f, "%.9f");
	if (scaleBuffer > 100000000.0f)
	{
		scaleBuffer = 100000000.0f;
	}
	else if (scaleBuffer < 0.000000001f)
	{
		scaleBuffer = 0.000000001f;
	}

	if (object->get_scale() != scaleBuffer)
	{
		object->set_scale(scaleBuffer);
	}

	ImGui::InputInt("Offset", &offsetBuffer);
	if (object->get_offset() != offsetBuffer)
	{
		object->set_offset(offsetBuffer);
	}

	ImGui::InputInt("Number Decimals", &numberDecimalsBuffer);
	if (numberDecimalsBuffer > 7)
	{
		numberDecimalsBuffer = 7;
	}

	if (object->get_number_of_decimals() != numberDecimalsBuffer)
	{
		object->set_number_of_decimals(numberDecimalsBuffer);
	}

	render_object_id_setting(object);
}

void DDOPGeneratorGUI::render_object_components(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	if (nullptr != object)
	{
		switch (object->get_object_type())
		{
			case isobus::task_controller_object::ObjectTypes::DeviceElement:
			{
				render_device_element_components(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceProcessData:
			{
				render_device_process_data_components(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceProperty:
			{
				render_device_property_components(std::dynamic_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceValuePresentation:
			{
				render_device_presentation_components(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceValuePresentationObject>(object));
			}
			break;

			default:
				break;
		}
	}
}

void DDOPGeneratorGUI::render_current_selected_object_settings(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	if (nullptr != object)
	{
		switch (object->get_object_type())
		{
			case isobus::task_controller_object::ObjectTypes::Device:
			{
				render_device_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceElement:
			{
				render_device_element_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceProcessData:
			{
				render_device_process_data_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceProperty:
			{
				render_device_property_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(object));
			}
			break;

			case isobus::task_controller_object::ObjectTypes::DeviceValuePresentation:
			{
				render_device_presentation_settings(std::dynamic_pointer_cast<isobus::task_controller_object::DeviceValuePresentationObject>(object));
			}
			break;
		}
	}
}

void DDOPGeneratorGUI::render_device_element_components(std::shared_ptr<isobus::task_controller_object::DeviceElementObject> object)
{
	ImGui::Text("%s", ("Element Number: " + std::to_string(object->get_element_number())).c_str());
	ImGui::Text("%s", ("Type: " + get_element_type_string(object->get_type())).c_str());
}

void DDOPGeneratorGUI::render_device_process_data_components(std::shared_ptr<isobus::task_controller_object::DeviceProcessDataObject> object)
{
	ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "DDI: %u (%s)", object->get_ddi(), isobus::DataDictionary::get_entry(object->get_ddi()).name.c_str());

	bool areAnyTriggers = false;
	ImGui::Text("Triggers:");
	ImGui::Indent();
	for (std::uint8_t t = 0; t < 5; t++)
	{
		if (0 != ((1 << t) & object->get_trigger_methods_bitfield()))
		{
			switch (static_cast<isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods>(1 << t))
			{
				case isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods::DistanceInterval:
				{
					ImGui::BulletText("Distance Interval");
					areAnyTriggers = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods::OnChange:
				{
					ImGui::BulletText("On Change");
					areAnyTriggers = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods::ThresholdLimits:
				{
					ImGui::BulletText("Threshold Limits");
					areAnyTriggers = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods::TimeInterval:
				{
					ImGui::BulletText("Time Interval");
					areAnyTriggers = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::AvailableTriggerMethods::Total:
				{
					ImGui::BulletText("Total");
					areAnyTriggers = true;
				}
				break;

				default:
				{
					ImGui::BulletText("Proprietary or Reserved");
					areAnyTriggers = true;
				}
				break;
			}

			if (!areAnyTriggers)
			{
				ImGui::BulletText("None");
			}
		}
	}
	ImGui::Unindent();

	bool areAnyProperties = false;
	ImGui::Text("Properties:");
	ImGui::Indent();
	for (std::uint8_t t = 0; t < 3; t++)
	{
		if (0 != ((1 << t) & object->get_properties_bitfield()))
		{
			switch (static_cast<isobus::task_controller_object::DeviceProcessDataObject::PropertiesBit>(1 << t))
			{
				case isobus::task_controller_object::DeviceProcessDataObject::PropertiesBit::Settable:
				{
					ImGui::BulletText("Settable");
					areAnyProperties = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::PropertiesBit::MemberOfDefaultSet:
				{
					ImGui::BulletText("Member of Default Set");
					areAnyProperties = true;
				}
				break;

				case isobus::task_controller_object::DeviceProcessDataObject::PropertiesBit::ControlSource:
				{
					ImGui::BulletText("Control Source");
					areAnyProperties = true;
				}
				break;

				default:
				{
					ImGui::BulletText("Proprietary or Reserved");
					areAnyProperties = true;
				}
				break;
			}

			if (!areAnyProperties)
			{
				ImGui::BulletText("None");
			}
		}
	}
	ImGui::Unindent();

	// Try and get the presentation
	if (0xFFFF != object->get_device_value_presentation_object_id())
	{
		auto currentPresentation = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceValuePresentationObject>(currentObjectPool->get_object_by_id(object->get_device_value_presentation_object_id()));

		if (nullptr != currentPresentation)
		{
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
			if (selectedObjectID == currentPresentation->get_object_id())
			{
				flags |= ImGuiTreeNodeFlags_Selected;
			}

			ImGui::Indent();
			bool isOpen = ImGui::TreeNodeEx(("Presentation: " + currentPresentation->get_designator() + " (" + currentPresentation->get_table_id() + " " + std::to_string(currentPresentation->get_object_id()) + ")").c_str(), flags);
			ImGui::Unindent();

			if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
			{
				selectedObjectID = currentPresentation->get_object_id();
				on_selected_object_changed(currentPresentation);
			}

			if (isOpen)
			{
				ImGui::Indent();
				ImGui::Text("Number of Decimals: %u", currentPresentation->get_number_of_decimals());
				ImGui::Text("Offset: %d", currentPresentation->get_offset());
				ImGui::Text("Scale: %f", currentPresentation->get_scale());
				ImGui::Unindent();
				ImGui::TreePop();
			}
		}
	}
}

void DDOPGeneratorGUI::render_device_property_components(std::shared_ptr<isobus::task_controller_object::DevicePropertyObject> object)
{
	ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "DDI: %u (%s)", object->get_ddi(), isobus::DataDictionary::get_entry(object->get_ddi()).name.c_str());
	ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "Value: %d", object->get_value());

	// Try and get the presentation
	if (0xFFFF != object->get_device_value_presentation_object_id())
	{
		auto currentDVP = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceValuePresentationObject>(currentObjectPool->get_object_by_id(object->get_device_value_presentation_object_id()));

		if (nullptr != currentDVP)
		{
			ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
			if (selectedObjectID == currentDVP->get_object_id())
			{
				flags |= ImGuiTreeNodeFlags_Selected;
			}

			ImGui::Indent();
			bool isOpen = ImGui::TreeNodeEx(("Presentation: " + currentDVP->get_designator() + " (" + currentDVP->get_table_id() + " " + std::to_string(currentDVP->get_object_id()) + ")").c_str(), flags);
			ImGui::Unindent();

			if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
			{
				selectedObjectID = currentDVP->get_object_id();
				on_selected_object_changed(currentDVP);
			}

			if (isOpen)
			{
				render_device_presentation_components(currentDVP);
				ImGui::TreePop();
			}
		}
	}
}

void DDOPGeneratorGUI::render_device_presentation_components(std::shared_ptr<isobus::task_controller_object::DeviceValuePresentationObject> object)
{
	ImGui::Text("Number of Decimals: %u", object->get_number_of_decimals());
	ImGui::Text("Offset: %d", object->get_offset());
	ImGui::Text("Scale: %f", object->get_scale());
}

void DDOPGeneratorGUI::on_selected_object_changed(std::shared_ptr<isobus::task_controller_object::Object> newObject)
{
	memset(designatorBuffer, 0, sizeof(designatorBuffer));
	memcpy(designatorBuffer, newObject->get_designator().c_str(), newObject->get_designator().length() <= 128 ? newObject->get_designator().length() : 128);
	objectIDBuffer = newObject->get_object_id();
	addChildComboIndex = 0;

	switch (newObject->get_object_type())
	{
		case isobus::task_controller_object::ObjectTypes::Device:
		{
			auto object = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceObject>(newObject);
			memset(softwareVersionBuffer, 0, sizeof(softwareVersionBuffer));
			memset(serialNumberBuffer, 0, sizeof(serialNumberBuffer));
			memset(structureLabelBuffer, 0, sizeof(structureLabelBuffer));
			memset(hexIsoNameBuffer, 0, sizeof(hexIsoNameBuffer));
			memset(extendedStructureLabelBuffer, 0, sizeof(extendedStructureLabelBuffer));

			memcpy(softwareVersionBuffer, object->get_software_version().c_str(), object->get_software_version().length() <= 128 ? object->get_software_version().length() : 128);
			memcpy(serialNumberBuffer, object->get_serial_number().c_str(), object->get_serial_number().length() <= 128 ? object->get_serial_number().length() : 128);
			memcpy(structureLabelBuffer, object->get_structure_label().c_str(), object->get_structure_label().length() <= 7 ? object->get_structure_label().length() : 7);
			memcpy(extendedStructureLabelBuffer, object->get_extended_structure_label().data(), object->get_extended_structure_label().size() <= isobus::task_controller_object::DeviceObject::MAX_EXTENDED_STRUCTURE_LABEL_LENGTH ? object->get_extended_structure_label().size() : isobus::task_controller_object::DeviceObject::MAX_EXTENDED_STRUCTURE_LABEL_LENGTH);

			std::ostringstream hexStream;
			hexStream << std::hex << object->get_iso_name();
			std::string hexNAME = hexStream.str();

			for (std::size_t i = 0; (i < sizeof(hexIsoNameBuffer) && i < hexNAME.length()); i++)
			{
				hexIsoNameBuffer[i] = hexNAME[i];
			}

			auto localization = object->get_localization_label();
			languageCode.clear();
			languageCode.push_back(localization.at(0));
			languageCode.push_back(localization.at(1));
			languageCodeBuffer[0] = localization.at(0);
			languageCodeBuffer[1] = localization.at(1);
			timeFormat = static_cast<isobus::LanguageCommandInterface::TimeFormats>((localization.at(2) >> 4) & 0x03);
			decimalSymbol = static_cast<isobus::LanguageCommandInterface::DecimalSymbols>((localization.at(2) >> 6) & 0x03);
			dateFormat = static_cast<isobus::LanguageCommandInterface::DateFormats>(localization.at(3));
			massUnitSystem = static_cast<isobus::LanguageCommandInterface::MassUnits>(localization.at(4) & 0x03);
			volumeUnitSystem = static_cast<isobus::LanguageCommandInterface::VolumeUnits>((localization.at(4) >> 2) & 0x03);
			areaUnitSystem = static_cast<isobus::LanguageCommandInterface::AreaUnits>((localization.at(4) >> 4) & 0x03);
			distanceUnitSystem = static_cast<isobus::LanguageCommandInterface::DistanceUnits>((localization.at(4) >> 6) & 0x03);
			genericUnitSystem = static_cast<isobus::LanguageCommandInterface::UnitSystem>(localization.at(5) & 0x03);
			forceUnitSystem = static_cast<isobus::LanguageCommandInterface::ForceUnits>((localization.at(5) >> 2) & 0x03);
			pressureUnitSystem = static_cast<isobus::LanguageCommandInterface::PressureUnits>((localization.at(5) >> 4) & 0x03);
			temperatureUnitSystem = static_cast<isobus::LanguageCommandInterface::TemperatureUnits>((localization.at(5) >> 6) & 0x03);
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceElement:
		{
			auto object = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(newObject);
			elementNumberBuffer = object->get_element_number();
			parentObjectBuffer = object->get_parent_object();
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceProcessData:
		{
			auto object = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(newObject);
			presentationObjectBuffer = object->get_device_value_presentation_object_id();
			ddiBuffer = object->get_ddi();

			for (std::uint8_t i = 0; i < 8; i++)
			{
				propertiesBitfieldBuffer[i] = false;
				triggerBitfieldBuffer[i] = false;
				propertiesBitfieldBuffer[i] = static_cast<bool>((object->get_properties_bitfield() >> i) & 0x01);
				triggerBitfieldBuffer[i] = static_cast<bool>((object->get_trigger_methods_bitfield() >> i) & 0x01);
			}
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceProperty:
		{
			auto object = std::dynamic_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(newObject);
			ddiBuffer = object->get_ddi();
			presentationObjectBuffer = object->get_device_value_presentation_object_id();
			valueBuffer = object->get_value();
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceValuePresentation:
		{
			auto object = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceValuePresentationObject>(newObject);
			numberDecimalsBuffer = object->get_number_of_decimals();
			offsetBuffer = object->get_offset();
			scaleBuffer = object->get_scale();
		}
		break;

		default:
			break;
	}
}

void DDOPGeneratorGUI::prune_references_to_object(std::uint16_t idOfDeletedObject, std::uint16_t parentOfDeletedObject)
{
	for (std::uint32_t i = 0; i < currentObjectPool->size(); i++)
	{
		auto objectToProcess = currentObjectPool->get_object_by_index(i);

		if (nullptr != objectToProcess)
		{
			switch (objectToProcess->get_object_type())
			{
				case isobus::task_controller_object::ObjectTypes::DeviceElement:
				{
					auto element = std::static_pointer_cast<isobus::task_controller_object::DeviceElementObject>(objectToProcess);

					while (element->remove_reference_to_child_object(idOfDeletedObject))
					{
					}

					// A parent of NULL_OBJECT_ID is rejected as an orphan when the pool is serialized,
					// so the children of a deleted element are adopted by its parent instead
					if (idOfDeletedObject == element->get_parent_object())
					{
						element->set_parent_object(parentOfDeletedObject);
					}
				}
				break;

				case isobus::task_controller_object::ObjectTypes::DeviceProcessData:
				{
					auto processData = std::static_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(objectToProcess);

					if (idOfDeletedObject == processData->get_device_value_presentation_object_id())
					{
						processData->set_device_value_presentation_object_id(isobus::NULL_OBJECT_ID);
					}
				}
				break;

				case isobus::task_controller_object::ObjectTypes::DeviceProperty:
				{
					auto property = std::static_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(objectToProcess);

					if (idOfDeletedObject == property->get_device_value_presentation_object_id())
					{
						property->set_device_value_presentation_object_id(isobus::NULL_OBJECT_ID);
					}
				}
				break;

				default:
					break;
			}
		}
	}
}

// ISO 11783-10 A.3.1 allows exactly one device element of type device per pool. A pool holding a
// second one, or holding nothing else at all, stays deletable so it can be repaired or cleared.
bool DDOPGeneratorGUI::is_undeletable_root_element(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	auto rootCandidate = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(object);

	if ((nullptr == rootCandidate) ||
	    (isobus::task_controller_object::DeviceElementObject::Type::Device != rootCandidate->get_type()))
	{
		return false;
	}

	std::uint32_t numberOfRootElements = 0;
	std::uint32_t numberOfOtherElements = 0;

	for (std::uint32_t i = 0; i < currentObjectPool->size(); i++)
	{
		auto element = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(currentObjectPool->get_object_by_index(i));

		if (nullptr != element)
		{
			if (isobus::task_controller_object::DeviceElementObject::Type::Device == element->get_type())
			{
				numberOfRootElements++;
			}
			else
			{
				numberOfOtherElements++;
			}
		}
	}
	return (1 == numberOfRootElements) && (0 != numberOfOtherElements);
}

std::string DDOPGeneratorGUI::get_element_type_string(isobus::task_controller_object::DeviceElementObject::Type type)
{
	std::string elementType = "Proprietary";

	switch (type)
	{
		case isobus::task_controller_object::DeviceElementObject::Type::Device:
		{
			elementType = "Device";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::Bin:
		{
			elementType = "Bin";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::Connector:
		{
			elementType = "Connector";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::Function:
		{
			elementType = "Function";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::NavigationReference:
		{
			elementType = "Navigation Reference";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::Section:
		{
			elementType = "Section";
		}
		break;

		case isobus::task_controller_object::DeviceElementObject::Type::Unit:
		{
			elementType = "Unit";
		}
		break;

		default:
			break;
	}
	return elementType;
}

std::string DDOPGeneratorGUI::get_object_type_string(isobus::task_controller_object::ObjectTypes type)
{
	std::string retVal = "Unknown";

	switch (type)
	{
		case isobus::task_controller_object::ObjectTypes::Device:
		{
			retVal = "Device Object";
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceElement:
		{
			retVal = "Device Element Object";
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceProcessData:
		{
			retVal = "Device Process Data Object";
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceProperty:
		{
			retVal = "Device Property Object";
		}
		break;

		case isobus::task_controller_object::ObjectTypes::DeviceValuePresentation:
		{
			retVal = "Device Value Presentation Object";
		}
		break;

		default:
			break;
	}
	return retVal;
}

std::string DDOPGeneratorGUI::get_object_display_name(std::shared_ptr<isobus::task_controller_object::Object> object)
{
	std::string displayName = object->get_designator();

	// Early return if designator is not empty and not the default "Designator" text
	if (!displayName.empty() && displayName != "Designator")
	{
		return displayName;
	}

	// If designator is empty or default, use appropriate fallback based on object type
	const auto objectType = object->get_object_type();

	if (objectType == isobus::task_controller_object::ObjectTypes::DeviceProcessData)
	{
		auto dpd = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceProcessDataObject>(object);
		if (dpd != nullptr)
		{
			displayName = isobus::DataDictionary::get_entry(dpd->get_ddi()).name;
		}
	}
	else if (objectType == isobus::task_controller_object::ObjectTypes::DeviceProperty)
	{
		auto dpt = std::dynamic_pointer_cast<isobus::task_controller_object::DevicePropertyObject>(object);
		if (dpt != nullptr)
		{
			displayName = isobus::DataDictionary::get_entry(dpt->get_ddi()).name;
		}
	}
	else if (objectType == isobus::task_controller_object::ObjectTypes::DeviceElement)
	{
		auto det = std::dynamic_pointer_cast<isobus::task_controller_object::DeviceElementObject>(object);
		if (det != nullptr)
		{
			displayName = get_element_type_string(det->get_type()) + " " + std::to_string(det->get_element_number());
		}
	}

	return displayName;
}

void DDOPGeneratorGUI::render_save()
{
	bool shouldShowSaveFailed = false;
	bool shouldShowSaveSucceeded = false;
	if (ImGui::BeginPopupModal("##Save Modal", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("Are you sure you want to overwrite %s?", lastFileName.c_str());
		ImGui::Separator();
		if (ImGui::Button("Save", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
			logger.logHistory.clear();
			shouldShowSaveSucceeded = save_ddop(lastFileName);
			shouldShowSaveFailed = !shouldShowSaveSucceeded;
		}
		ImGui::SameLine();
		if (ImGui::Button("Cancel", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
			saveModal = false;
		}
		ImGui::EndPopup();
	}
	if (shouldShowSaveFailed)
	{
		ImGui::OpenPopup("Save Failed");
	}
	else if (shouldShowSaveSucceeded)
	{
		ImGui::OpenPopup("Save Success");
	}

	if (ImGui::BeginPopupModal("Save Success", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("File was saved.");

		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
			saveModal = false;
		}
		ImGui::EndPopup();
	}

	if (ImGui::BeginPopupModal("Save Failed", NULL, ImGuiWindowFlags_AlwaysAutoResize))
	{
		ImGui::Text("File Saving Failed");
		ImGui::Separator();
		for (auto &logString : logger.logHistory)
		{
			ImGui::Text("%s", logString.logText.c_str());
		}

		if (ImGui::Button("OK", ImVec2(120 * ImGui::GetStyle().FontScaleDpi, 0)))
		{
			ImGui::CloseCurrentPopup();
			saveModal = false;
		}
		ImGui::EndPopup();
	}
}

static bool write_file(const std::string &path, const void *data, std::size_t size)
{
	const bool retVal = SDL_SaveFile(path.c_str(), data, size);

	if (!retVal)
	{
		LOG_ERROR("[DDOP]: Could not write \"%s\": %s", path.c_str(), SDL_GetError());
	}
	return retVal;
}

bool DDOPGeneratorGUI::save_ddop(const std::string &path)
{
	std::vector<std::uint8_t> binaryDDOP;
	const bool retVal = currentObjectPool->generate_binary_object_pool(binaryDDOP) && write_file(path, binaryDDOP.data(), binaryDDOP.size());

	if (retVal)
	{
		lastFileName = path;
	}
	return retVal;
}

bool DDOPGeneratorGUI::export_task_data(const std::string &path)
{
	std::string taskDataXML;
	return currentObjectPool->generate_task_data_iso_xml(taskDataXML) && write_file(path, taskDataXML.data(), taskDataXML.size());
}

bool DDOPGeneratorGUI::export_c_header(const std::string &path, std::uint8_t version)
{
	// Put back below, because File > Save writes the open DDOP at this version
	const std::uint8_t previousVersion = currentObjectPool->get_task_controller_compatibility_level();
	std::string header;

	currentObjectPool->set_task_controller_compatibility_level(version);
	const bool generated = generate_c_header(*currentObjectPool, c_export_prefix_from_path(path), header);
	currentObjectPool->set_task_controller_compatibility_level(previousVersion);

	return generated && write_file(path, header.data(), header.size());
}

void DDOPGeneratorGUI::render_all_objects()
{
	if (ImGui::TreeNode("All Objects"))
	{
		for (std::uint32_t j = 0; j < currentObjectPool->size(); j++)
		{
			auto currentObject = currentObjectPool->get_object_by_index(j);

			if (nullptr != currentObject)
			{
				ImGuiTreeNodeFlags base_flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;

				if (selectedObjectID == currentObject->get_object_id())
				{
					base_flags |= ImGuiTreeNodeFlags_Selected;
				}

				bool isOpen = ImGui::TreeNodeEx((get_object_display_name(currentObject) + " (" + currentObject->get_table_id() + " " + std::to_string(currentObject->get_object_id()) + ")").c_str(), base_flags);

				if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
				{
					selectedObjectID = currentObject->get_object_id();
					on_selected_object_changed(currentObject);
				}

				if (isOpen)
				{
					render_object_components(currentObject);
					ImGui::TreePop();
				}
			}
		}
		ImGui::TreePop();
	}
}

const std::array<std::uint8_t, 7> DDOPGeneratorGUI::generate_localization_label()
{
	std::array<std::uint8_t, 7> retVal = { 0 };

	if (languageCode.size() >= 2)
	{
		retVal[0] = languageCode[0];
		retVal[1] = languageCode[1];
	}
	else
	{
		retVal[0] = ' ';
		retVal[1] = ' ';
	}
	retVal[2] = ((static_cast<std::uint8_t>(timeFormat) << 4) |
	             (static_cast<std::uint8_t>(decimalSymbol) << 6));
	retVal[3] = static_cast<std::uint8_t>(dateFormat);
	retVal[4] = (static_cast<std::uint8_t>(massUnitSystem) |
	             (static_cast<std::uint8_t>(volumeUnitSystem) << 2) |
	             (static_cast<std::uint8_t>(areaUnitSystem) << 4) |
	             (static_cast<std::uint8_t>(distanceUnitSystem) << 6));
	retVal[5] = (static_cast<std::uint8_t>(genericUnitSystem) |
	             (static_cast<std::uint8_t>(forceUnitSystem) << 2) |
	             (static_cast<std::uint8_t>(pressureUnitSystem) << 4) |
	             (static_cast<std::uint8_t>(temperatureUnitSystem) << 6));
	retVal[6] = 0xFF;
	return retVal;
}

std::uint16_t DDOPGeneratorGUI::get_first_unused_id() const
{
	std::uint16_t retVal = 0;

	if (nullptr != currentObjectPool)
	{
		for (std::uint16_t i = 0; i < 0xFFFF; i++)
		{
			if (nullptr == currentObjectPool->get_object_by_id(i))
			{
				retVal = i;
				break;
			}
		}
	}
	else
	{
		retVal = 0xFFFF;
	}
	return retVal;
}
