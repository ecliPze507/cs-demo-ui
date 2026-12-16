# cs-demo-ui: the Linux counterpart of hud.props, included by the Makefile after SRC_FILES.
#
# The HUD draws its panels with its own copy of ImGui on the Vulkan layer's context (CsdmOverlaySetHudCallbacks), so
# the plugin compiles the same ImGui sources with the same defines as the layer. IM_ASSERT is off like the layer's
# NDEBUG: an ImGui assert would abort the game.

HUD_SHARED = ../../shared
HUD_FONTS = ../../fonts/saira-semi-condensed

# IMGUI_API keeps the plugin's ImGui out of its exports, so no other library in the game binds to it or it to theirs.
CXXFLAGS += -DHUD_MINIMAL=1 \
			-DIMGUI_USE_WCHAR32 \
			'-DIMGUI_API=__attribute__((visibility("hidden")))' \
			-fvisibility-inlines-hidden \
			'-DIM_ASSERT(_EXPR)=((void)0)' \
			-Wa,-I$(HUD_FONTS)

# The layer's half of the HUD: CsdmOverlaySetHudCallbacks.
VULKAN_LAYER_CXXFLAGS += -DHUD_MINIMAL=1

INCLUDE_DIRS += -I./deps/imgui -I$(HUD_SHARED)

SRC_FILES := $(filter-out websocket.cpp ./deps/easywsclient/easywsclient.cpp,$(SRC_FILES))

SRC_FILES += $(filter-out hud_test_%.cpp,$(wildcard hud_*.cpp)) \
			$(HUD_SHARED)/gameinfo_session.cpp \
			$(HUD_SHARED)/text.cpp \
			$(HUD_SHARED)/posix_files.cpp \
			./deps/imgui/imgui.cpp \
			./deps/imgui/imgui_draw.cpp \
			./deps/imgui/imgui_tables.cpp \
			./deps/imgui/imgui_widgets.cpp
