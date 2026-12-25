cmake_minimum_required(VERSION 3.24)
# AshDesk 桌面程序：Qt 界面、液态玻璃内核、自动更新器、安装与卸载脚本。
# 远程桌面的引擎（主机、客户端、系统服务）不在这个仓库里：界面只经命令行和控制管道和它打交道（docs/核心接口.md），
# 正式安装包由引擎仓库的发布脚本把引擎、本仓库和驱动拼在一起。不带引擎也能编、能跑界面测试（假核心）。
if(DEFINED CACHE{CMAKE_PROJECT_NAME})
  set(_ashdesk_existing_cache TRUE)
endif()
project(AshDesk VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 版本号只在上面的 project(VERSION) 里改，和引擎的版本号保持一致（发布脚本核对）
configure_file(ui/ashdesk_version.h.in ${PROJECT_BINARY_DIR}/version/ashdesk_version.h @ONLY)
# 构建号：每次构建都跑，内容变了才重写 version/ashdesk_build.h
add_custom_target(ashdesk_build_id
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${PROJECT_BINARY_DIR}/version/ashdesk_build.h
          -P ${CMAKE_SOURCE_DIR}/tools/ashdesk_build_id.cmake
  BYPRODUCTS ${PROJECT_BINARY_DIR}/version/ashdesk_build.h)
# Windows exe 的图标与版本资源（ui/ashdesk.rc），文件名和描述按 exe 分别给
function(ashdesk_add_rc target description)
  target_sources(${target} PRIVATE ${CMAKE_SOURCE_DIR}/ui/ashdesk.rc)
  target_include_directories(${target} PRIVATE ${PROJECT_BINARY_DIR}/version)
  add_dependencies(${target} ashdesk_build_id)
  target_compile_definitions(${target} PRIVATE
    "$<$<COMPILE_LANGUAGE:RC>:ASHDESK_RC_NAME=\"${target}\";ASHDESK_RC_FILE=\"${target}.exe\";ASHDESK_RC_DESCRIPTION=\"${description}\">")
endfunction()

if(MSVC)
  set(ASHDESK_WARN /utf-8 /W4 /WX /fp:precise /GS /D_CRT_SECURE_NO_WARNINGS)
else()
  set(ASHDESK_WARN -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()

# macOS：AshDesk.app 的图标、权限说明的各语言文字；Info.plist 模板是 packaging/macos/Info.plist.in
if(APPLE)
  set(ASHDESK_MAC_RESOURCES ${CMAKE_SOURCE_DIR}/ui/icons/app/ashdesk.icns ${CMAKE_SOURCE_DIR}/packaging/macos/en.lproj/InfoPlist.strings
                            ${CMAKE_SOURCE_DIR}/packaging/macos/zh-Hans.lproj/InfoPlist.strings)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/ui/icons/app/ashdesk.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/packaging/macos/en.lproj/InfoPlist.strings PROPERTIES MACOSX_PACKAGE_LOCATION Resources/en.lproj)
  set_source_files_properties(${CMAKE_SOURCE_DIR}/packaging/macos/zh-Hans.lproj/InfoPlist.strings PROPERTIES MACOSX_PACKAGE_LOCATION Resources/zh-Hans.lproj)
endif()

# ---------------- 液态玻璃像素内核（界面渲染用）：C17 + SSE2 / NEON 汇编，不依赖 Qt ----------------
add_library(ashdesk_glass STATIC glass/ad_glass.c)
target_include_directories(ashdesk_glass PUBLIC glass)
target_compile_options(ashdesk_glass PRIVATE "$<$<COMPILE_LANGUAGE:C>:${ASHDESK_WARN}>")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64")
  enable_language(ASM_NASM)
  if(WIN32)
    set(CMAKE_ASM_NASM_FLAGS "${CMAKE_ASM_NASM_FLAGS} -DAD_WIN64")
  elseif(APPLE)
    set(CMAKE_ASM_NASM_FLAGS "${CMAKE_ASM_NASM_FLAGS} -DAD_MACHO")
  endif()
  target_sources(ashdesk_glass PRIVATE glass/ad_glass_x64.asm)
  target_compile_definitions(ashdesk_glass PRIVATE AD_GLASS_ASM_X64)   # 汇编真的进了库才定义，C 侧按它选行内核
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|ARM64|arm64" AND NOT MSVC)
  enable_language(ASM)
  if(APPLE)
    target_compile_definitions(ashdesk_glass PRIVATE AD_MACHO)
  endif()
  target_sources(ashdesk_glass PRIVATE glass/ad_glass_a64.S)
  target_compile_definitions(ashdesk_glass PRIVATE AD_GLASS_ASM_A64)
endif()

enable_testing()
add_executable(test_glass tests/test_glass.c)
target_link_libraries(test_glass PRIVATE ashdesk_glass)
if(NOT WIN32)
  target_link_libraries(test_glass PRIVATE m)
endif()
target_compile_options(test_glass PRIVATE ${ASHDESK_WARN})
add_test(NAME test_glass COMMAND test_glass)
if(WIN32)
  # 不要管理员权限：脚本用 PowerShell 的解析器把 install.ps1 里的 Write-AshPresetConfig 取出来跑（脚本本身带 #Requires -RunAsAdministrator）
  add_test(NAME install_preset_acl COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass
           -File ${CMAKE_SOURCE_DIR}/tests/install_preset_acl.ps1 -Install ${CMAKE_SOURCE_DIR}/packaging/windows/install.ps1)
endif()

# GoogleTest 1.18（BSD-3，third_party/googletest/README.AshDesk.md）：Windows 用 vcpkg 编出来放进 third_party/googletest，
# 别的平台用系统的包
option(ASHDESK_BUILD_TESTS "Build GoogleTest UI suite and test-only hooks" ON)
if(NOT ASHDESK_BUILD_TESTS)
  set(ASHDESK_HAVE_GTEST OFF)
elseif(WIN32)
  set(ASHDESK_GTEST_DIR ${CMAKE_SOURCE_DIR}/third_party/googletest)
  if(EXISTS ${ASHDESK_GTEST_DIR}/lib/gtest.lib AND EXISTS ${ASHDESK_GTEST_DIR}/lib/gtest_main.lib)
    add_library(GTest::gtest STATIC IMPORTED)
    set_target_properties(GTest::gtest PROPERTIES IMPORTED_LOCATION ${ASHDESK_GTEST_DIR}/lib/gtest.lib
                                                  INTERFACE_INCLUDE_DIRECTORIES ${ASHDESK_GTEST_DIR}/include)
    set(ASHDESK_HAVE_GTEST ON)
  endif()
else()
  find_package(GTest QUIET)
  set(ASHDESK_HAVE_GTEST ${GTest_FOUND})
endif()

# ---------------- 自动更新器（Windows）：单独的进程，验 Ed25519 签名后整目录换新，失败换回 ----------------
if(WIN32)
  # OpenSSL 固定为 3.5 LTS 的 3.5.9（third_party/openssl/README.AshDesk.md）：用 vcpkg 编出来放进 third_party/openssl，
  # 配置时核对哈希与版本号。-DOPENSSL_ROOT_DIR=... 可以换别的 OpenSSL，但那样不校验
  set(ASHDESK_OPENSSL_VERSION 3.5.9)
  set(ASHDESK_OPENSSL_DIR ${CMAKE_SOURCE_DIR}/third_party/openssl)
  if(NOT OPENSSL_ROOT_DIR)
    if(NOT EXISTS ${ASHDESK_OPENSSL_DIR}/include/openssl/evp.h)
      message(FATAL_ERROR "缺 third_party/openssl（OpenSSL ${ASHDESK_OPENSSL_VERSION}），取得方式见 third_party/openssl/README.AshDesk.md")
    endif()
    file(STRINGS ${ASHDESK_OPENSSL_DIR}/SHA256SUMS ossl_sums)
    foreach(line ${ossl_sums})
      string(REGEX MATCH "^([0-9a-f]+)  (.+)$" _ "${line}")
      file(SHA256 ${ASHDESK_OPENSSL_DIR}/${CMAKE_MATCH_2} got)
      if(NOT got STREQUAL CMAKE_MATCH_1)
        message(FATAL_ERROR "third_party/openssl/${CMAKE_MATCH_2} 的哈希和 SHA256SUMS 不符")
      endif()
    endforeach()
    set(OPENSSL_ROOT_DIR ${ASHDESK_OPENSSL_DIR})
  endif()
  find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
  get_filename_component(OPENSSL_BIN_DIR "${OPENSSL_INCLUDE_DIR}/../bin" ABSOLUTE)

  add_executable(ashdesk_update updater/update_main.c updater/upd_core.c)
  ashdesk_add_rc(ashdesk_update "AshDesk Update")
  target_link_libraries(ashdesk_update PRIVATE OpenSSL::Crypto winhttp bcrypt advapi32 version shell32 user32)
  target_compile_definitions(ashdesk_update PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
  target_compile_options(ashdesk_update PRIVATE ${ASHDESK_WARN})
  add_custom_command(TARGET ashdesk_update POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OPENSSL_BIN_DIR}/libcrypto-3-x64.dll" $<TARGET_FILE_DIR:ashdesk_update>)

  add_executable(ashdesk_update_test updater/update_main.c updater/upd_core.c)
  add_dependencies(ashdesk_update_test ashdesk_build_id)
  target_include_directories(ashdesk_update_test PRIVATE ${PROJECT_BINARY_DIR}/version)
  target_link_libraries(ashdesk_update_test PRIVATE OpenSSL::Crypto winhttp bcrypt advapi32 version shell32 user32)
  target_compile_definitions(ashdesk_update_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UPD_USE_TEST_PUBKEY)
  target_compile_options(ashdesk_update_test PRIVATE ${ASHDESK_WARN})

  add_executable(test_upd_host_v1 tests/test_upd_host.c tests/test_upd_host.rc)
  target_compile_definitions(test_upd_host_v1 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    "$<$<COMPILE_LANGUAGE:RC>:TEST_VER_MINOR=1;TEST_VER_STR=\"0.1.0\">")
  target_compile_options(test_upd_host_v1 PRIVATE "$<$<COMPILE_LANGUAGE:C>:${ASHDESK_WARN}>")

  add_executable(test_upd_host_v2 tests/test_upd_host.c tests/test_upd_host.rc)
  target_compile_definitions(test_upd_host_v2 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX
    "$<$<COMPILE_LANGUAGE:RC>:TEST_VER_MINOR=2;TEST_VER_STR=\"0.2.0\">")
  target_compile_options(test_upd_host_v2 PRIVATE "$<$<COMPILE_LANGUAGE:C>:${ASHDESK_WARN}>")

  add_executable(test_update tests/test_update.c updater/upd_core.c)
  add_dependencies(test_update ashdesk_update ashdesk_update_test test_upd_host_v1 test_upd_host_v2)
  target_include_directories(test_update PRIVATE updater)
  target_link_libraries(test_update PRIVATE OpenSSL::Crypto bcrypt ws2_32 version)
  target_compile_definitions(test_update PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX "UPD_PUBKEY_PEM=\"${CMAKE_SOURCE_DIR}/packaging/update_pubkey.pem\"")
  target_compile_options(test_update PRIVATE ${ASHDESK_WARN})
  add_custom_command(TARGET test_update POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OPENSSL_BIN_DIR}/libcrypto-3-x64.dll" $<TARGET_FILE_DIR:test_update>)
  add_test(NAME test_update COMMAND test_update
    $<TARGET_FILE:ashdesk_update> $<TARGET_FILE:ashdesk_update_test> $<TARGET_FILE:test_upd_host_v1> $<TARGET_FILE:test_upd_host_v2>)

  # ---------------- Windows 单文件二合一包与企业 GPO MSI 工具（/MT 零外部运行库依赖） ----------------
  add_executable(ashdesk_bundle_stub WIN32 packaging/windows/ashdesk_bundle_stub.cpp packaging/windows/ashdesk_bundle_stub.manifest)
  ashdesk_add_rc(ashdesk_bundle_stub "AshDesk Bundle Launcher")
  set_property(TARGET ashdesk_bundle_stub PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(ashdesk_bundle_stub PRIVATE cabinet bcrypt shell32 ole32 advapi32)
  target_compile_definitions(ashdesk_bundle_stub PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(ashdesk_bundle_stub PRIVATE ${ASHDESK_WARN})

  add_executable(ashdesk_pack packaging/windows/ashdesk_pack.cpp)
  target_link_libraries(ashdesk_pack PRIVATE cabinet bcrypt)
  target_compile_definitions(ashdesk_pack PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(ashdesk_pack PRIVATE ${ASHDESK_WARN})

  add_library(ashdesk_msica SHARED packaging/windows/ashdesk_msica.cpp packaging/windows/ashdesk_msica.def)
  set_property(TARGET ashdesk_msica PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(ashdesk_msica PRIVATE msi bcrypt advapi32)
  target_compile_definitions(ashdesk_msica PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(ashdesk_msica PRIVATE ${ASHDESK_WARN})

  add_executable(ashdesk_mkmsi packaging/windows/ashdesk_mkmsi.cpp)
  target_link_libraries(ashdesk_mkmsi PRIVATE msi cabinet bcrypt)
  target_compile_definitions(ashdesk_mkmsi PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(ashdesk_mkmsi PRIVATE ${ASHDESK_WARN})

  add_executable(test_installer_payload tests/test_installer_payload.c)
  set_property(TARGET test_installer_payload PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_definitions(test_installer_payload PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(test_installer_payload PRIVATE ${ASHDESK_WARN})

  add_executable(test_installer tests/test_installer.cpp)
  add_dependencies(test_installer ashdesk_bundle_stub ashdesk_pack ashdesk_msica ashdesk_mkmsi test_installer_payload)
  target_link_libraries(test_installer PRIVATE msi cabinet bcrypt)
  target_compile_definitions(test_installer PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
  target_compile_options(test_installer PRIVATE ${ASHDESK_WARN})
  add_test(NAME test_installer COMMAND test_installer
    $<TARGET_FILE:ashdesk_bundle_stub> $<TARGET_FILE:ashdesk_pack> $<TARGET_FILE:ashdesk_msica>
    $<TARGET_FILE:ashdesk_mkmsi> $<TARGET_FILE:test_installer_payload>
    ${CMAKE_SOURCE_DIR}/packaging/windows ${CMAKE_SOURCE_DIR}/LICENSE)
endif()

# ---------------- Qt 界面 ----------------
# 引擎的安装目录（引擎仓库 cmake --install 的前缀）。只有 macOS 打包要它：引擎的 adrd_client.app 套进 AshDesk.app/Contents/Helpers
set(ASHDESK_ENGINE_DIR "" CACHE PATH "引擎的安装目录（macOS 打包时取其中的 adrd_client.app）")
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Svg LinguistTools)
# 离线二维码（Project Nayuki QR-Code-generator，MIT，third_party/qrcodegen/README.AshDesk.md）：
# 单独成库以保持上游源码零修改、免受项目 -Wconversion 严格警告拦截
add_library(ashdesk_qrcodegen STATIC third_party/qrcodegen/qrcodegen.cpp)
target_compile_features(ashdesk_qrcodegen PUBLIC cxx_std_17)
target_include_directories(ashdesk_qrcodegen SYSTEM PUBLIC third_party/qrcodegen)

# 轻量零外部依赖密码学原语（Monocypher 4.0.2，BSD-2-Clause / CC0-1.0，third_party/monocypher/README.AshDesk.md）：
add_library(ashdesk_crypto STATIC third_party/monocypher/monocypher.c)
target_include_directories(ashdesk_crypto SYSTEM PUBLIC third_party/monocypher)

# 已有构建目录若缓存了上线前的空串默认值，首次升级时迁移为 https://ashdesk.com
if(_ashdesk_existing_cache AND NOT DEFINED CACHE{ASHDESK_BUILTIN_ACCOUNT_URL_DEFAULT_V1}
   AND "$CACHE{ASHDESK_BUILTIN_ACCOUNT_URL}" STREQUAL "")
  set(ASHDESK_BUILTIN_ACCOUNT_URL "https://ashdesk.com" CACHE STRING "Built-in AshDesk account service base URL (https://...)" FORCE)
else()
  set(ASHDESK_BUILTIN_ACCOUNT_URL "https://ashdesk.com" CACHE STRING "Built-in AshDesk account service base URL (https://...)")
endif()
set(ASHDESK_BUILTIN_ACCOUNT_URL_DEFAULT_V1 ON CACHE INTERNAL "")

add_library(ashdesk_widgets STATIC ui/account_client.cpp ui/account_page.cpp ui/account_session_store.cpp ui/audio_devices.cpp ui/config_import_dialog.cpp ui/connection_history.cpp ui/credential_vault.cpp ui/desktop_options.cpp ui/core_process.cpp
  ui/device_book.cpp ui/device_collection_view.cpp ui/device_dialogs.cpp ui/device_sync.cpp ui/e2ee_crypto.cpp ui/lan_discovery_controller.cpp
  ui/manage_groups_dialog.cpp ui/liquid_glass.cpp ui/controls.cpp ui/pairing_dialog.cpp ui/secrets_passphrase_dialogs.cpp ui/secrets_sync.cpp ui/security_dialogs.cpp ui/settings_sync.cpp ui/settings_sync_codec.cpp
  ui/probe_controller.cpp ui/single_instance.cpp ui/sync_conflict_dialog.cpp ui/update_controller.cpp ui/wake_controller.cpp ui/main_window.cpp ui/diagnostics.cpp ui/firewall.cpp ui/driver_install.cpp ui/install_dialog.cpp ui/build_id.cpp)
set_target_properties(ashdesk_widgets PROPERTIES AUTOMOC ON)
target_compile_features(ashdesk_widgets PUBLIC cxx_std_17)
target_include_directories(ashdesk_widgets PUBLIC ui PRIVATE ${PROJECT_BINARY_DIR}/version)
add_dependencies(ashdesk_widgets ashdesk_build_id)   # ui/build_id.cpp 要生成的 ashdesk_build.h
target_link_libraries(ashdesk_widgets PUBLIC Qt6::Widgets Qt6::Network ashdesk_glass PRIVATE Qt6::Svg ashdesk_qrcodegen ashdesk_crypto)
if(ASHDESK_BUILTIN_ACCOUNT_URL)
  target_compile_definitions(ashdesk_widgets PRIVATE "ASHDESK_BUILTIN_ACCOUNT_URL=\"${ASHDESK_BUILTIN_ACCOUNT_URL}\"")
endif()
if(WIN32)
  # ui/firewall.cpp 用系统防火墙的 COM 接口（INetFwPolicy2）查规则；ui/driver_install.cpp 用 ShellExecuteEx 提权跑安装脚本；ui/audio_devices.cpp 用 WASAPI COM 枚举；ui/account_session_store.cpp 用 DPAPI (crypt32)
  target_link_libraries(ashdesk_widgets PRIVATE ole32 oleaut32 shell32 crypt32 msi)
elseif(APPLE)
  target_link_libraries(ashdesk_widgets PRIVATE "-framework CoreAudio" "-framework Security" "-framework CoreFoundation")
endif()
# ui/icons/app/* 由 tools/make_app_icon.py 从 Logo 生成，不要手改
set(ASHDESK_APP_ICON_PNGS)
foreach(size 16 20 24 32 40 48 64 128 256)
  list(APPEND ASHDESK_APP_ICON_PNGS ui/icons/app/ashdesk-${size}.png)
endforeach()
qt_add_resources(ashdesk_widgets "ashdesk_icons" PREFIX "/ashdesk" BASE ui/icons
  FILES ui/icons/chevron-up.svg ui/icons/chevron-down.svg ${ASHDESK_APP_ICON_PNGS})
# 界面源文字是中文。translations/*.ts 用 lupdate 更新（cmake --build <dir> --target update_translations），
# 再补译文；.qm 由构建生成并嵌进资源 :/i18n，不入库。不留删掉的源文（-no-obsolete），
# 不记源码行号（-locations none：改别处的代码不会连带改 .ts，几条分支同时改文案也不冲突）
qt_add_translations(TARGETS ashdesk_widgets TS_FILES translations/ashdesk_en.ts RESOURCE_PREFIX /i18n
  LUPDATE_OPTIONS -source-language zh_CN -no-obsolete -locations none)
target_compile_options(ashdesk_widgets PRIVATE ${ASHDESK_WARN})
add_executable(ashdesk WIN32 MACOSX_BUNDLE ui/main.cpp)
target_include_directories(ashdesk PRIVATE ${PROJECT_BINARY_DIR}/version)   # main.cpp 要版本号
if(WIN32)
  ashdesk_add_rc(ashdesk "AshDesk")
  install(TARGETS ashdesk ashdesk_update RUNTIME DESTINATION bin)
  install(FILES "${OPENSSL_BIN_DIR}/libcrypto-3-x64.dll" DESTINATION bin)
  install(FILES third_party/openssl/LICENSE.txt DESTINATION licenses/openssl)
  install(FILES third_party/qrcodegen/LICENSE DESTINATION licenses/qrcodegen)
  install(FILES third_party/monocypher/LICENSE.md DESTINATION licenses/monocypher)
  # windeployqt 把 Qt 的 DLL 和插件装进包；VC 运行库由 InstallRequiredSystemLibraries 装。
  # Widgets 界面纯 CPU 绘制，用不到 OpenGL 软渲染和 D3D / DXC 着色器编译器
  qt_generate_deploy_app_script(TARGET ashdesk OUTPUT_SCRIPT ashdesk_deploy NO_COMPILER_RUNTIME
    DEPLOY_TOOL_OPTIONS --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler)
  install(SCRIPT ${ashdesk_deploy})
  include(InstallRequiredSystemLibraries)
  # 包根目录的安装、卸载脚本：防火墙规则、开始菜单项、系统服务、驱动、OpenH264
  install(FILES packaging/windows/install.ps1 packaging/windows/uninstall.ps1 packaging/windows/openh264.ps1
                packaging/windows/get-openh264.ps1 packaging/windows/get-openh264.cmd DESTINATION .)
  install(FILES packaging/windows/openh264_BINARY_LICENSE.txt DESTINATION licenses/openh264 RENAME BINARY_LICENSE.txt)
  install(FILES LICENSE NOTICE DESTINATION licenses/ashdesk)
elseif(APPLE)
  target_sources(ashdesk PRIVATE ${ASHDESK_MAC_RESOURCES})
  set_target_properties(ashdesk PROPERTIES OUTPUT_NAME AshDesk MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME AshDesk MACOSX_BUNDLE_GUI_IDENTIFIER com.ashdesk.AshDesk MACOSX_BUNDLE_ICON_FILE ashdesk.icns
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION} MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
  # cmake --install <构建目录> --prefix <目录> 装出能拷走的 AshDesk.app：给了 ASHDESK_ENGINE_DIR 就把引擎的客户端套进
  # Contents/Helpers，用外层的 Qt（它自己的 qt.conf 指过去）；macdeployqt 把两个程序要的 Qt 收进外层；最后整包本机临时签名。
  # 分发要 Developer ID 逐个签 + 公证（引擎仓库的发布脚本做）
  find_program(ASHDESK_MACDEPLOYQT macdeployqt HINTS ${Qt6_DIR}/../../../bin REQUIRED)
  install(TARGETS ashdesk BUNDLE DESTINATION .)
  set(ASHDESK_DEPLOY_EXTRA "")
  if(ASHDESK_ENGINE_DIR)
    if(NOT EXISTS ${ASHDESK_ENGINE_DIR}/adrd_client.app)
      message(FATAL_ERROR "ASHDESK_ENGINE_DIR 里没有 adrd_client.app：${ASHDESK_ENGINE_DIR}")
    endif()
    install(DIRECTORY ${ASHDESK_ENGINE_DIR}/adrd_client.app DESTINATION AshDesk.app/Contents/Helpers USE_SOURCE_PERMISSIONS)
    install(FILES packaging/macos/helper_qt.conf RENAME qt.conf DESTINATION AshDesk.app/Contents/Helpers/adrd_client.app/Contents/Resources)
    set(ASHDESK_DEPLOY_EXTRA "\"-executable=\${CMAKE_INSTALL_PREFIX}/AshDesk.app/Contents/Helpers/adrd_client.app/Contents/MacOS/adrd_client\"")
  endif()
  install(CODE "
    set(app \"\${CMAKE_INSTALL_PREFIX}/AshDesk.app\")
    execute_process(COMMAND \"${ASHDESK_MACDEPLOYQT}\" \"\${app}\" ${ASHDESK_DEPLOY_EXTRA} COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND codesign --force --deep --sign - \"\${app}\" COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND codesign --verify --deep --strict \"\${app}\" COMMAND_ERROR_IS_FATAL ANY)")
elseif(UNIX)
  include(GNUInstallDirs)
  install(TARGETS ashdesk RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ui/icons/app/ashdesk.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  foreach(size 16 24 32 48 64 128 256)
    install(FILES ui/icons/app/ashdesk-${size}.png RENAME ashdesk.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
  endforeach()
endif()
target_link_libraries(ashdesk PRIVATE ashdesk_widgets)
target_compile_options(ashdesk PRIVATE ${ASHDESK_WARN})
if(WIN32)
  # 版本资源里的构建号：读 ashdesk.exe、ashdesk_update.exe 的 Comments，和生成的 ashdesk_build.h 对（不运行它们）
  add_executable(test_build_id tests/test_build_id.c)
  add_dependencies(test_build_id ashdesk_build_id ashdesk ashdesk_update)
  target_include_directories(test_build_id PRIVATE ${PROJECT_BINARY_DIR}/version)
  target_link_libraries(test_build_id PRIVATE version)
  target_compile_definitions(test_build_id PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(test_build_id PRIVATE ${ASHDESK_WARN})
  add_test(NAME test_build_id COMMAND test_build_id $<TARGET_FILE:ashdesk> $<TARGET_FILE:ashdesk_update>)
endif()

if(ASHDESK_HAVE_GTEST)
  target_compile_definitions(ashdesk_widgets PUBLIC ASHDESK_BUILD_TESTS)
  include(GoogleTest)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  add_executable(ashdesk_ui_tests tests/gtest/desktop_ui_test.cpp tests/gtest/installer_ui_test.cpp tests/gtest/glass_benchmark_test.cpp)
  target_include_directories(ashdesk_ui_tests PRIVATE ${PROJECT_BINARY_DIR}/version)
  target_compile_definitions(ashdesk_ui_tests PRIVATE "ASHCFG_GOLDEN_PATH=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/ashcfg1.golden\"")
  # 诊断包的用例运行时读生成的构建号头文件对照（不 #include：换一次提交就要重编这个大文件）
  add_dependencies(ashdesk_ui_tests ashdesk_build_id)
  target_compile_definitions(ashdesk_ui_tests PRIVATE "ASHDESK_BUILD_HEADER=\"${PROJECT_BINARY_DIR}/version/ashdesk_build.h\"")
  target_link_libraries(ashdesk_ui_tests PRIVATE ashdesk_widgets GTest::gtest Qt6::Test)
  target_compile_options(ashdesk_ui_tests PRIVATE ${ASHDESK_WARN} $<$<CXX_COMPILER_ID:MSVC>:/bigobj>)
  # 假核心：界面测试把它复制成 adrd_host / adrd_client，由真实的 MainWindow 拉起（见 tests/gtest/fake_core.cpp）
  add_executable(ashdesk_fake_core tests/gtest/fake_core.cpp)
  target_compile_options(ashdesk_fake_core PRIVATE ${ASHDESK_WARN})
  add_dependencies(ashdesk_ui_tests ashdesk_fake_core)
  if(WIN32)
    set(ASHDESK_UI_TEST_PLATFORM windows)
  else()
    set(ASHDESK_UI_TEST_PLATFORM offscreen)
  endif()
  gtest_discover_tests(ashdesk_ui_tests DISCOVERY_MODE PRE_TEST
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=${ASHDESK_UI_TEST_PLATFORM}")
else()
  message(WARNING "没有 GoogleTest：界面测试不编（取得方式见 third_party/googletest/README.AshDesk.md）")
endif()
