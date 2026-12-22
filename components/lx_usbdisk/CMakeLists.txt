idf_component_register(
    SRCS "lx_usbdisk.c" "udfread/udfread.c" "udfread/ecma167.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "udfread"
    PRIV_REQUIRES usb fatfs vfs esp_timer heap
)

# libudfread (udfread/README.md) is portable upstream C; ESP's RISC-V ABI defines uint32_t as
# unsigned long, while its diagnostic strings use the common hosted-platform %u spelling.
set_source_files_properties(udfread/udfread.c PROPERTIES COMPILE_OPTIONS
    "-Wno-format;-include;${CMAKE_CURRENT_LIST_DIR}/udfread/udf_psram.h")
set_source_files_properties(udfread/ecma167.c PROPERTIES COMPILE_OPTIONS
    "-include;${CMAKE_CURRENT_LIST_DIR}/udfread/udf_psram.h")
