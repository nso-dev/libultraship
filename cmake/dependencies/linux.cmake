#=================== ImGui ===================
find_package(SDL2 REQUIRED)
# Keep SDL2 headers: Context.cpp and other still-compiled LUS files include them.
# Do not PUBLIC-link the SDL2/OpenGL shared libraries under NSO_RLGL: the module has no remaining SDL or GL symbols.
target_include_directories(ImGui PUBLIC $<TARGET_PROPERTY:SDL2::SDL2,INTERFACE_INCLUDE_DIRECTORIES>)
if(NOT CMAKE_CXX_FLAGS MATCHES "NSO_RLGL")
    target_link_libraries(ImGui PUBLIC SDL2::SDL2)

    if (USE_OPENGLES)
        target_link_libraries(ImGui PUBLIC ${OPENGL_GLESv2_LIBRARY})
        add_compile_definitions(IMGUI_IMPL_OPENGL_ES3)
    else()
        target_link_libraries(ImGui PUBLIC ${OPENGL_opengl_LIBRARY})
    endif()
endif()
