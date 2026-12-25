idf_component_register(SRCS "gesture.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES esp-dl alert net storage json esp_pm esp_timer camera audio)

idf_build_get_property(component_targets __COMPONENT_TARGETS)
if ("___idf_espressif__esp-dl" IN_LIST component_targets)
    idf_component_get_property(espdl_dir espressif__esp-dl COMPONENT_DIR)
else()
    idf_component_get_property(espdl_dir esp-dl COMPONENT_DIR)
endif()

set(model_file ${COMPONENT_DIR}/models/gesture_yolo11n_320_s8.espdl)
set(packed_model ${BUILD_DIR}/espdl_models/gesture.espdl)
file(MAKE_DIRECTORY ${BUILD_DIR}/espdl_models)

add_custom_command(
    OUTPUT ${packed_model}
    COMMAND python ${espdl_dir}/fbs_loader/pack_espdl_models.py --model_path ${model_file} --out_file ${packed_model}
    DEPENDS ${model_file}
    VERBATIM)
add_custom_target(GESTURE_MODEL ALL DEPENDS ${packed_model})
add_dependencies(flash GESTURE_MODEL)
esptool_py_flash_to_partition(flash "model" ${packed_model})

if (EXISTS "${espdl_dir}/cmake/strip.cmake")
    include(${espdl_dir}/cmake/strip.cmake)
    esp_dl_strip_add(${model_file})
endif()
