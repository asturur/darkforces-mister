# The upstream target globs the desktop implementations.
get_target_property(sources tfe SOURCES)
list(FILTER sources EXCLUDE REGEX "/(renderBackend|textureGpu|imgui_impl_opengl3)\\.cpp$")
set_property(TARGET tfe PROPERTY SOURCES "${sources}")
set(port "${CMAKE_CURRENT_LIST_DIR}")
target_sources(tfe PRIVATE "${port}/Renderer.Pinedra.cpp" "${port}/imgui/imgui_impl_sdlrenderer2.cpp")
target_include_directories(tfe PRIVATE "${port}/imgui" TheForceEngine/TFE_Ui/imGUI)
