set(srcs
    main.c
    speech_commands_action.c
    )

set(requires
    hardware_driver
    driver
    spi_flash
    )

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS include ../voice
                       REQUIRES ${requires})

component_compile_options(-w)

# Determine whether esp-sr is fetched from component registry or from local path
idf_build_get_property(build_components BUILD_COMPONENTS)
if(esp-sr IN_LIST build_components)
    set(esp-sr_name esp-sr)
else()
    set(esp-sr_name espressif__esp-sr)
endif()

idf_component_get_property(esp-sr_path ${esp-sr_name} COMPONENT_DIR)
set(voice_data_image ${esp-sr_path}/esp-tts/esp_tts_chinese/esp_tts_voice_data_xiaoxin_small.dat)
add_custom_target(voice_data ALL DEPENDS ${voice_data_image})
add_dependencies(flash voice_data)

partition_table_get_partition_info(size "--partition-name voice_data" "size")
partition_table_get_partition_info(offset "--partition-name voice_data" "offset")

if("${size}" AND "${offset}")
    esptool_py_flash_to_partition(flash "voice_data" "${voice_data_image}")
else()
    set(message "Failed to find voice_data partition in partition table"
                "Please add a line (Name=voice_data, Type=data, Size=3890K) to the partition file.")
endif()
