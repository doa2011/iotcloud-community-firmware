file(GLOB sources "*.c" "*.cpp")
if(PHICOMM_G3_BLE_LAB)
  list(APPEND sources "ble_lab/g3_ble_lab.cpp" "ble_lab/g3_miot_sdk.cpp"
    "ble_lab/g3_miot_wire.cpp" "ble_lab/g3_miot_beacon.cpp"
    "../miot_sdk/src/miot_spec.c" "../miot_sdk/src/miot_crypto.c"
    "../miot_sdk/src/miot_beacon.c")
  if(PHICOMM_G3_MIOT_SDK)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/miot_private/port.cpp" OR NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../include/g3_miot_product.local.h")
      message(FATAL_ERROR "Authorized SDK port and MIoT product mapping required")
    endif()
    list(APPEND sources "miot_private/port.cpp")
  endif()
  if(PHICOMM_G3_MIOT_RESEARCH)
    list(APPEND sources "ble_lab/g3_miot_research.cpp"
      "../miot_sdk/src/miot_auth.c" "../miot_sdk/src/miot_ag2.c"
      "../miot_sdk/port/esp32/miot_port_esp32.c")
  endif()
  idf_component_register(SRCS ${sources} PRIV_INCLUDE_DIRS "../miot_sdk/include" PRIV_REQUIRES bt nvs_flash mbedtls)
  if(NOT CONFIG_BT_NIMBLE_ENABLED)
    message(FATAL_ERROR "G3 BLE lab requires NimBLE")
  endif()
  if(NOT PHICOMM_G3_MIOT_SDK AND NOT PHICOMM_G3_MIOT_RESEARCH)
    message(STATUS "G3 public BLE profile: unicore=${CONFIG_FREERTOS_UNICORE}, DRAM=${CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL}, stack=${CONFIG_BT_NIMBLE_TASK_STACK_SIZE}, mtu=${CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU}, bonds=${CONFIG_BT_NIMBLE_MAX_BONDS}, cccd=${CONFIG_BT_NIMBLE_MAX_CCCDS}")
    if(CONFIG_FREERTOS_UNICORE OR CONFIG_ESP32_IRAM_AS_8BIT_ACCESSIBLE_MEMORY OR
       NOT CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL OR NOT CONFIG_BT_NIMBLE_TASK_STACK_SIZE EQUAL 4096 OR
       NOT CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU EQUAL 64 OR NOT CONFIG_BT_NIMBLE_MAX_BONDS EQUAL 1 OR
       NOT CONFIG_BT_NIMBLE_MAX_CCCDS EQUAL 1 OR CONFIG_BT_NIMBLE_NVS_PERSIST OR
       CONFIG_BT_NIMBLE_SM_LEGACY OR CONFIG_BT_NIMBLE_SM_SC OR CONFIG_BTDM_BLE_SCAN_DUPL OR
       CONFIG_BTDM_BLE_ADV_REPORT_FLOW_CTRL_SUPP)
      message(FATAL_ERROR "Public G3 memory experiment requires the exact dual-core/NimBLE profile")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHICOMM_G3_PUBLIC_BLE_MEMORY=1)
  endif()
  target_compile_definitions(${COMPONENT_LIB} PRIVATE PHICOMM_G3_BLE_LAB=1)
  if(PHICOMM_G3_MIOT_RESEARCH)
    if(CONFIG_FREERTOS_UNICORE OR NOT CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL OR
       NOT CONFIG_BT_NIMBLE_MAX_CCCDS EQUAL 3)
      message(FATAL_ERROR "G3 research requires dual-core internal RAM and three CCCD slots")
    endif()
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHICOMM_G3_MIOT_RESEARCH=1 PHICOMM_G3_PUBLIC_BLE_MEMORY=1)
  endif()
  if(PHICOMM_G3_FULL_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHICOMM_G3_FULL_TEST=1)
  endif()
  if(PHICOMM_G3_MIOT_SDK)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE PHICOMM_G3_MIOT_SDK=1)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/miot_private/sdk.cmake")
      include("${CMAKE_CURRENT_SOURCE_DIR}/miot_private/sdk.cmake")
    endif()
  endif()
else()
  idf_component_register(SRCS ${sources})
endif()
# Existing shared wire codecs also build under Arduino without this IDF Werror.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=misleading-indentation -Wno-error=parentheses)
