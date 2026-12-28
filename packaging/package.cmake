# Included by game/CMakeLists.txt with -DTUMBLE_PACKAGED=ON: makes the program
# stand on its own and lays out what a player downloads. See README.md here.
set(PACK ${CMAKE_CURRENT_LIST_DIR})
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
# Where players find the source that belongs to this download (the GPL asks for it).
set(TUMBLE_SOURCE_URL "https://github.com/MadsAndersens/tumbling-game" CACHE STRING "source code address in the read-me")
target_compile_definitions(tumbling_game PRIVATE TUMBLE_PACKAGED=1)

if(APPLE)
  configure_file(${PACK}/macos/Info.plist.in ${CMAKE_BINARY_DIR}/Info.plist)
  set_target_properties(tumbling_game PROPERTIES OUTPUT_NAME "Power Tumbling" MACOSX_BUNDLE ON
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/Info.plist)
  target_link_libraries(tumbling_game PRIVATE "-framework CoreFoundation")
  set(DATA "Power Tumbling.app/Contents/Resources/data")
  install(TARGETS tumbling_game BUNDLE DESTINATION .)
  install(FILES ${PACK}/icon.icns DESTINATION "Power Tumbling.app/Contents/Resources")
  configure_file(${PACK}/macos/readme.txt.in ${CMAKE_BINARY_DIR}/readme.txt @ONLY)
  install(FILES ${CMAKE_BINARY_DIR}/readme.txt DESTINATION . RENAME "Read me first.txt")
elseif(WIN32)
  enable_language(RC)
  configure_file(${PACK}/windows/game.rc.in ${CMAKE_BINARY_DIR}/game.rc)
  target_sources(tumbling_game PRIVATE ${CMAKE_BINARY_DIR}/game.rc)
  set_target_properties(tumbling_game PROPERTIES OUTPUT_NAME "Power Tumbling" WIN32_EXECUTABLE ON)
  if(MINGW)   # no compiler libraries to install or ship beside it
    target_link_options(tumbling_game PRIVATE -static)
  endif()
  set(DATA data)
  install(TARGETS tumbling_game RUNTIME DESTINATION .)
  configure_file(${PACK}/windows/readme.txt.in ${CMAKE_BINARY_DIR}/readme.txt @ONLY)
  install(FILES ${CMAKE_BINARY_DIR}/readme.txt DESTINATION . RENAME "Read me.txt")
else()
  set_target_properties(tumbling_game PROPERTIES OUTPUT_NAME power-tumbling)
  target_link_options(tumbling_game PRIVATE -static-libstdc++ -static-libgcc)
  set(DATA data)
  install(TARGETS tumbling_game RUNTIME DESTINATION .)
  configure_file(${PACK}/linux/readme.txt.in ${CMAKE_BINARY_DIR}/readme.txt @ONLY)
  install(FILES ${CMAKE_BINARY_DIR}/readme.txt DESTINATION . RENAME "README.txt")
  install(FILES ${PACK}/icon.png DESTINATION .)
endif()

# Everything the program reads (platform::gameFile and figureFile). Left out:
# sounds/, cut from a broadcast that is not ours to pass on; the game makes its own.
install(DIRECTORY fonts assets DESTINATION ${DATA})
set(FIGURE ${TUMBLE_FIGURE_DIR}/out)
install(FILES ${FIGURE}/gymnast.glb ${FIGURE}/shoulder_correction.bin DESTINATION ${DATA}/figure)
install(DIRECTORY ${FIGURE}/looks DESTINATION ${DATA}/figure)
install(FILES ${FIGURE}/props/people.bin DESTINATION ${DATA}/figure/props)
set(LEGAL .)
if(APPLE)   # inside the app: only that is dragged to Applications
  set(LEGAL "Power Tumbling.app/Contents/Resources")
endif()
install(FILES ${PACK}/THIRD_PARTY.txt DESTINATION ${LEGAL})
install(FILES ${ROOT}/LICENSE DESTINATION ${LEGAL} RENAME LICENSE.txt)
