# 大きなバイナリは配列へ変換せず、数値 ID の RCDATA とキー表を生成する。
file(GLOB_RECURSE RS_RUNTIME_ASSETS CONFIGURE_DEPENDS LIST_DIRECTORIES false
    "${CMAKE_SOURCE_DIR}/assets/fonts/*"
    "${CMAKE_SOURCE_DIR}/assets/sky/*"
    "${CMAKE_SOURCE_DIR}/assets/sounds/*"
    "${CMAKE_SOURCE_DIR}/assets/ui/*")
list(FILTER RS_RUNTIME_ASSETS EXCLUDE REGEX "/(OFL\\.txt|CREDITS\\.md)$")
list(SORT RS_RUNTIME_ASSETS)

# 公開リポジトリに含めないアセットが欠けたままの配布物は作らないので、埋め込み対象にあるかを覚えておく。
set(_rs_local_only_list "${CMAKE_SOURCE_DIR}/cmake/LocalOnlyAssets.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_rs_local_only_list}")
# ENCODING を指定しないと、非 ASCII の文字でコメント行が分かれて、断片がパスとして読まれる。
file(STRINGS "${_rs_local_only_list}" _rs_local_only ENCODING UTF-8 REGEX "^assets/")
set(RS_MISSING_LOCAL_ONLY_ASSETS "")
foreach(_rs_asset IN LISTS _rs_local_only)
    if(NOT "${CMAKE_SOURCE_DIR}/${_rs_asset}" IN_LIST RS_RUNTIME_ASSETS)
        list(APPEND RS_MISSING_LOCAL_ONLY_ASSETS "${_rs_asset}")
    endif()
endforeach()

set(RS_EMBEDDED_ASSET_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/assets")
file(MAKE_DIRECTORY "${RS_EMBEDDED_ASSET_DIR}")
set(RS_EMBEDDED_ASSET_RC "${RS_EMBEDDED_ASSET_DIR}/EmbeddedAssets.rc")
set(_rs_asset_rc "#include <windows.h>\n")
set(_rs_asset_table "#pragma once\n#include <string_view>\nnamespace rs::platform_file {\nstruct EmbeddedAssetResource { std::string_view key; int id; };\ninline constexpr EmbeddedAssetResource kEmbeddedAssetResources[] = {\n")
set(_rs_asset_id 1000)
foreach(_rs_asset IN LISTS RS_RUNTIME_ASSETS)
    file(RELATIVE_PATH _rs_asset_key "${CMAKE_SOURCE_DIR}" "${_rs_asset}")
    string(APPEND _rs_asset_rc "${_rs_asset_id} RCDATA \"${_rs_asset}\"\n")
    string(APPEND _rs_asset_table "    {\"${_rs_asset_key}\", ${_rs_asset_id}},\n")
    math(EXPR _rs_asset_id "${_rs_asset_id} + 1")
endforeach()
string(APPEND _rs_asset_table "};\n}\n")
file(CONFIGURE OUTPUT "${RS_EMBEDDED_ASSET_RC}" CONTENT "${_rs_asset_rc}" @ONLY)
file(CONFIGURE OUTPUT "${RS_EMBEDDED_ASSET_DIR}/EmbeddedAssetResources.h" CONTENT "${_rs_asset_table}" @ONLY)
set_source_files_properties("${RS_EMBEDDED_ASSET_RC}" PROPERTIES OBJECT_DEPENDS "${RS_RUNTIME_ASSETS}")

function(rs_link_embedded_assets target)
    target_sources(${target} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:${RS_EMBEDDED_ASSET_RC}>")
endfunction()
