file(READ "${SERIAL_SOURCE}" writer)
file(READ "${AOM_SOURCE}" aom)
if(writer MATCHES "awjUseParallelGridEncode|avifAWJEncodeSimpleGridParallel|AWJ_PARALLEL_GRID" OR
   NOT writer MATCHES "awjLoad[(]encoder->data->awjContext, item->cellIndex[)]" OR
   NOT writer MATCHES "awjLoad[(]encoder->data->awjContext, cellIndex[)]")
    message(FATAL_ERROR "The compiled writer must pull each color/alpha cell synchronously")
endif()
if(NOT aom MATCHES "AOM_CODEC_MEM_ERROR" OR NOT aom MATCHES "aom_codec_destroy[(]&codec->internal->encoder[)]")
    message(FATAL_ERROR "AOM must release completed stills and propagate allocation failures")
endif()
