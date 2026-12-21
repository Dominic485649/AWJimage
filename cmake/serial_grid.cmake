# Keep the pinned patch chain and its before/after hashes reproducible even
# in a reused source cache. Only compile the serial, pull-based variant.
function(awj_serial_grid)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/awj-grid")
    file(MAKE_DIRECTORY "${dir}")
    get_target_property(sources avif_obj SOURCES)
    foreach(unit IN ITEMS write codec_aom)
        set(original "${libavif_SOURCE_DIR}/src/${unit}.c")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
        file(READ "${original}" code)
        if(unit STREQUAL "write")
            foreach(tag IN ITEMS AWJ_PARALLEL_GRID_PATCH AWJ_PARALLEL_GRID_LOOP_PATCH)
                string(FIND "${code}" "// ${tag}_BEGIN" start)
                string(FIND "${code}" "// ${tag}_END" end)
                if(start LESS 0 OR end LESS start)
                    message(FATAL_ERROR "Unexpected libavif grid patch: ${tag}")
                endif()
                string(LENGTH "// ${tag}_END" len)
                math(EXPR end "${end} + ${len}")
                string(SUBSTRING "${code}" 0 ${start} head)
                string(SUBSTRING "${code}" ${end} -1 tail)
                set(code "${head}${tail}")
            endforeach()
            string(REPLACE "avifEncoderItemArray items;" [=[avifEncoderItemArray items;
    avifResult (*awjLoad)(void *, uint32_t);
    void *awjContext;]=] code "${code}")
            string(REPLACE "if (!avifImageIsOpaque(cellImage))" [=[if (encoder->data->awjLoad) {
                    AVIF_CHECKRES(encoder->data->awjLoad(encoder->data->awjContext, cellIndex));
                }
                if (!avifImageIsOpaque(cellImage))]=] code "${code}")
            string(REPLACE "const avifImage * cellImage = cellImages[item->cellIndex];" [=[if (encoder->data->awjLoad && item->itemCategory != AVIF_ITEM_GAIN_MAP) {
                AVIF_CHECKRES(encoder->data->awjLoad(encoder->data->awjContext, item->cellIndex));
            }
            const avifImage * cellImage = cellImages[item->cellIndex];]=] code "${code}")
            if(NOT code MATCHES "awjContext, item->cellIndex" OR NOT code MATCHES "awjContext, cellIndex")
                message(FATAL_ERROR "Missing pinned libavif cell-loading hook")
            endif()
            string(APPEND code [=[

avifResult awjAddGrid(avifEncoder *encoder, uint32_t cols, uint32_t rows,
                      const avifImage *const *cells, avifResult (*load)(void *, uint32_t), void *context)
{
    encoder->data->awjLoad = load;
    encoder->data->awjContext = context;
    avifResult result = avifEncoderAddImageGrid(encoder, cols, rows, cells, AVIF_ADD_IMAGE_FLAG_SINGLE);
    encoder->data->awjLoad = NULL;
    encoder->data->awjContext = NULL;
    return result;
}
]=])
        else()
            foreach(call IN ITEMS aom_codec_enc_init aom_codec_encode)
                set(marker "aomDiagPrintf(codec->diag, \"${call}()\", &codec->internal->encoder);")
                string(FIND "${code}" "${marker}" found)
                if(found EQUAL -1)
                    message(FATAL_ERROR "Missing pinned libavif ${call} diagnostic")
                endif()
                if(call STREQUAL "aom_codec_encode")
                    set(error "encodeErr")
                else()
                    set(error "codec->internal->encoder.err")
                endif()
                string(REPLACE "${marker}" "${marker}\n            if (${error} == AOM_CODEC_MEM_ERROR) return AVIF_RESULT_OUT_OF_MEMORY;" code "${code}")
            endforeach()
        endif()
        list(FILTER sources EXCLUDE REGEX "(^|/)src/${unit}[.]c$")
        file(CONFIGURE OUTPUT "${dir}/${unit}.c" CONTENT "@code@" @ONLY)
        list(APPEND sources "${dir}/${unit}.c")
    endforeach()
    set_property(TARGET avif_obj PROPERTY SOURCES "${sources}")
    if(AOM_LIBRARY MATCHES "[.](a|lib)$" AND NOT AOM_LIBRARY MATCHES "[.]dll[.]a$")
        target_sources(avif_obj PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/awj_grid_budget.c")
        set(AWJ_GRID_STATIC_AOM ON PARENT_SCOPE)
    endif()
    target_include_directories(avif_obj PRIVATE "${libavif_SOURCE_DIR}/src")
endfunction()
awj_serial_grid()
