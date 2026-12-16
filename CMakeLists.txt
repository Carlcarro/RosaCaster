cmake_minimum_required(VERSION 3.22)

project(RosaCaster VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Opciones
# ---------------------------------------------------------------------------
# Ruta a JUCE. Si no existe, se descarga automaticamente (FetchContent).
set(ROSACASTER_JUCE_DIR "" CACHE PATH "Carpeta de JUCE (vacio = descargar)")
# Ruta al ASIO SDK de Steinberg (carpeta que contiene common/iasiodrv.h).
# Si esta vacia, la app se compila sin ASIO (WASAPI y DirectSound siguen disponibles).
set(ROSACASTER_ASIO_SDK_DIR "" CACHE PATH "Carpeta del ASIO SDK (opcional)")
option(ROSACASTER_BUILD_APP "Compilar la aplicacion con interfaz" ON)
option(ROSACASTER_BUILD_CLI "Compilar la herramienta de prueba RosaCasterCli" ON)

if(MSVC)
    # Runtime estatico: el .exe no necesita instalar Visual C++ Redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(ROSACASTER_JUCE_DIR)
    add_subdirectory(${ROSACASTER_JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# ---------------------------------------------------------------------------
# Codigo comun (motor) usado por la app y por la herramienta de prueba
# ---------------------------------------------------------------------------
set(ROSACASTER_CORE_SOURCES
    Source/Core/Config.cpp
    Source/Core/Backup.cpp
    Source/Core/ChildProcessPipe.cpp
    Source/Core/HttpMini.cpp
    Source/Core/Log.cpp
    Source/Audio/AudioEngine.cpp
    Source/Audio/Sources.cpp
    Source/Audio/Monitor.cpp
    Source/Audio/WasapiLoopback.cpp
    Source/Dsp/DspChain.cpp
    Source/Dsp/Vst2Host.cpp
    Source/Dsp/WinampDsp.cpp
    Source/Stream/Codecs.cpp
    Source/Stream/ServerProtocol.cpp
    Source/Stream/EncoderInstance.cpp
    Source/Stream/MetadataReader.cpp
)

set(ROSACASTER_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_VST=0          # VST2 lo maneja nuestro propio host (Source/Dsp/Vst2Host)
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_PLUGINHOST_LV2=0
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=0
    JUCE_MODAL_LOOPS_PERMITTED=1
)

set(ROSACASTER_ASIO_ENABLED OFF)
if(WIN32 AND ROSACASTER_ASIO_SDK_DIR AND EXISTS "${ROSACASTER_ASIO_SDK_DIR}/common/iasiodrv.h")
    set(ROSACASTER_ASIO_ENABLED ON)
    message(STATUS "RosaCaster: ASIO habilitado (${ROSACASTER_ASIO_SDK_DIR})")
else()
    message(STATUS "RosaCaster: ASIO deshabilitado (define ROSACASTER_ASIO_SDK_DIR para activarlo)")
endif()

function(rosacaster_configure target)
    target_include_directories(${target} PRIVATE Source)
    target_compile_definitions(${target} PRIVATE ${ROSACASTER_DEFINITIONS}
        JUCE_APPLICATION_NAME_STRING="RosaCaster"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
        ROSACASTER_VERSION="${PROJECT_VERSION}")
    if(ROSACASTER_ASIO_ENABLED)
        target_compile_definitions(${target} PRIVATE JUCE_ASIO=1)
        target_include_directories(${target} PRIVATE "${ROSACASTER_ASIO_SDK_DIR}/common")
    else()
        target_compile_definitions(${target} PRIVATE JUCE_ASIO=0)
    endif()
    if(WIN32)
        target_compile_definitions(${target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(${target} PRIVATE ole32 uuid avrt)
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /W3 /utf-8 /MP)
    endif()
endfunction()

if(ROSACASTER_BUILD_APP)
# ---------------------------------------------------------------------------
# Imagenes (logo y fondo de Rosa.FM)
# ---------------------------------------------------------------------------
juce_add_binary_data(RosaCasterAssets
    HEADER_NAME RosaAssets.h
    NAMESPACE RosaAssets
    SOURCES
        Resources/logo.png
        Resources/background.jpg)

# ---------------------------------------------------------------------------
# Aplicacion de escritorio
# ---------------------------------------------------------------------------
juce_add_gui_app(RosaCaster
    PRODUCT_NAME "RosaCaster"
    COMPANY_NAME "Rosa.FM"
    ICON_BIG Resources/icon.png
    ICON_SMALL Resources/icon.png
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(RosaCaster PRIVATE
    ${ROSACASTER_CORE_SOURCES}
    Source/Main.cpp
    Source/UI/RosaLookAndFeel.cpp
    Source/UI/MainComponent.cpp
    Source/UI/EncodersPanel.cpp
    Source/UI/SourcePanel.cpp
    Source/UI/DspPanel.cpp
    Source/UI/MetadataPanel.cpp
    Source/UI/SchedulerPanel.cpp
    Source/UI/OptionsPanel.cpp)

rosacaster_configure(RosaCaster)

target_link_libraries(RosaCaster
    PRIVATE
        RosaCasterAssets
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_devices
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# Herramienta de linea de comandos para pruebas (tono de prueba -> servidor)
# ---------------------------------------------------------------------------
if(ROSACASTER_BUILD_CLI)
juce_add_console_app(RosaCasterCli PRODUCT_NAME "RosaCasterCli")
target_sources(RosaCasterCli PRIVATE ${ROSACASTER_CORE_SOURCES} Source/CliMain.cpp)
rosacaster_configure(RosaCasterCli)
target_link_libraries(RosaCasterCli
    PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_devices
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)
endif()
