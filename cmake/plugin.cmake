juce_add_binary_data(aq_assets SOURCES ${PROJECT_SOURCE_DIR}/assets/mark.svg ${PROJECT_SOURCE_DIR}/assets/wordmark.svg ${PROJECT_SOURCE_DIR}/assets/Inter-Regular.otf ${PROJECT_SOURCE_DIR}/assets/Inter-SemiBold.otf)

juce_add_plugin(AQOREA
    PRODUCT_NAME "AQOREA"
    COMPANY_NAME "AQOREA"
    BUNDLE_ID com.aqorea.aqorea
    PLUGIN_MANUFACTURER_CODE Aqor
    PLUGIN_CODE Aqr1
    FORMATS VST3
    VST3_CATEGORIES Fx Sampler Tools
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(AQOREA PRIVATE src/plugin/Processor.cpp src/plugin/Session.cpp src/plugin/Editor.cpp src/plugin/WaveView.cpp ${AQ_CORE})
target_include_directories(AQOREA PRIVATE src/core src/plugin)
target_compile_definitions(AQOREA PUBLIC ${AQ_DEFS} JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(AQOREA
    PRIVATE aq_assets juce::juce_audio_utils juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# The tests compile the plugin sources again so that the shipped binary does not
# need the modal event loop the tests use.
if(AQ_BUILD_TESTS)
    juce_add_console_app(aq_plugin_tests PRODUCT_NAME aq_plugin_tests)
    target_sources(aq_plugin_tests PRIVATE ${PROJECT_SOURCE_DIR}/tests/PluginTests.cpp
        src/plugin/Processor.cpp src/plugin/Session.cpp src/plugin/Editor.cpp src/plugin/WaveView.cpp ${AQ_CORE})
    target_include_directories(aq_plugin_tests PRIVATE src/core src/plugin tests)
    target_compile_definitions(aq_plugin_tests PRIVATE ${AQ_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(aq_plugin_tests PRIVATE aq_assets juce::juce_audio_utils juce::juce_audio_formats
        juce::juce_recommended_config_flags)
endif()
