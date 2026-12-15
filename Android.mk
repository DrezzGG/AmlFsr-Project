LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE := SaFsr32

LOCAL_SRC_FILES := \
    loading_diagnostics.cpp \
    main.cpp \
    renderer_config.cpp \
    egl_hook.cpp \
    render_trace.cpp \
    fsr_engine.cpp \
    mod/logger.cpp \
    mod/config.cpp

LOCAL_CPPFLAGS := -std=c++17 -O2 -DNDEBUG -fvisibility=hidden -DAML_FSR_BUILD_ID=\"PRESET_CHANGE_IMMEDIATE_RECOVERY_421\"

LOCAL_C_INCLUDES += \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/.deps/AndroidModLoader/template_of_mod \
    $(LOCAL_PATH)/.deps/SAUtils \
    $(LOCAL_PATH)/.deps/aml-psdk

LOCAL_LDLIBS := -llog -ldl -landroid -lEGL -lGLESv2

include $(BUILD_SHARED_LIBRARY)
