# Writes the C source that holds the assets and the digest of all that decides what a pack holds.
# cmake -DARCHIVE=<assets.zip> -DINPUTS=<file with a path on each line> -DSWITCHES=<text> -DOUT=<file.c> -P embed.cmake
# It runs in the folder that the paths start from.
foreach(name ARCHIVE INPUTS SWITCHES OUT)
    if(NOT ${name})
        message(FATAL_ERROR "embed.cmake needs -D${name}")
    endif()
endforeach()

set(facts "${SWITCHES}\n")
file(STRINGS "${INPUTS}" inputs)
foreach(input IN LISTS inputs)
    file(SHA256 "${input}" digest)
    string(APPEND facts "${digest} ${input}\n")
endforeach()
string(SHA256 build "${facts}")

file(READ "${ARCHIVE}" digits HEX)
string(LENGTH "${digits}" size)
math(EXPR size "${size} / 2")
string(REPEAT "[0-9a-f]" 32 line)
string(REGEX REPLACE "(${line})" "\\1\n" digits "${digits}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," digits "${digits}")
file(WRITE "${OUT}"
    "#include <stddef.h>\n"
    "extern const unsigned char installer_assets[];\nextern const size_t installer_assets_size;\nextern const char installer_build[];\n"
    "const unsigned char installer_assets[] = {\n${digits}\n};\n"
    "const size_t installer_assets_size = ${size};\n"
    "const char installer_build[] = \"${build}\";\n")
