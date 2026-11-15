# Converts the folder of a test map into a package again and compares it
# with the package in the game folder, byte for byte. The converter writes
# the same bytes for the same map, so a difference means that the folder
# changed and the package must be converted anew:
#
#   phantomEdit --convert <map> tests/game/data/maps/<map>.phx
#
# Expects CONVERTER, GAME_FOLDER, MAP and OUTPUT.
execute_process(
    COMMAND "${CONVERTER}" --game "${GAME_FOLDER}" --convert "${MAP}" "${OUTPUT}"
    RESULT_VARIABLE converted)
if(NOT converted EQUAL 0)
    message(FATAL_ERROR "converting ${MAP} failed")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E compare_files "${OUTPUT}" "${GAME_FOLDER}/maps/${MAP}.phx"
    RESULT_VARIABLE different)
if(NOT different EQUAL 0)
    message(FATAL_ERROR "tests/game/data/maps/${MAP}.phx is older than its folder; convert it anew")
endif()
