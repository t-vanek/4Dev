# Check the linked Windows image. Import tables alone miss SDL's runtime DLL probe.
execute_process(COMMAND "${READOBJ}" --file-headers --coff-imports "${EXE}"
    OUTPUT_VARIABLE pe COMMAND_ERROR_IS_FATAL ANY)
if(NOT pe MATCHES "Machine: IMAGE_FILE_MACHINE_AMD64" OR NOT pe MATCHES "Magic: 0x20B")
    message(FATAL_ERROR "Expected an AMD64 PE32+ client: ${EXE}")
endif()
string(TOLOWER "${pe}" imports)
if(imports MATCHES "name: (d3d9|d3dx9[^.]*|d3d9on12)[.]dll")
    message(FATAL_ERROR "Unexpected Direct3D 9 import: ${CMAKE_MATCH_1}")
endif()
# SDL and application code could also use LoadLibraryW.
set(legacyPattern "([dD]3[dD]9([oO][nN]12)?[.][dD][lL][lL]|Direct3DCreate9|[dD]3[dD][xX]9(_[0-9]+)?[.][dD][lL][lL])")
foreach(encoding UTF-8 UTF-16LE)
    file(STRINGS "${EXE}" legacy REGEX "${legacyPattern}" LIMIT_COUNT 1 ENCODING ${encoding})
    if(legacy)
        message(FATAL_ERROR "Found legacy Direct3D 9 loader string in ${EXE}: ${legacy}")
    endif()
endforeach()
message(STATUS "Verified AMD64 PE32+; no D3D9 imports or legacy loader strings in ${EXE}")
