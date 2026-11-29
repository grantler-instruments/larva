cmake_minimum_required(VERSION 3.16)

# Pull in larva from the repository root, plus IDF's example Wi-Fi helper.
set(EXTRA_COMPONENT_DIRS
  "${CMAKE_CURRENT_LIST_DIR}/../.."
  "$ENV{IDF_PATH}/examples/common_components/protocol_examples_common"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(larva_idf_example)
