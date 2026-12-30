message(STATUS "> Build ChatWidgets (pure chat UI without network/DocumentsUI)")

qt_add_library(RedComplexChatWidgets STATIC
	chat_features.h
	chat_entry_builder.h
	chat_entry_builder.cpp
	chat_feed_view.h
	chat_feed_view.cpp
	chat_input.h
	chat_input.cpp
	chat_theme.h
	chat_theme.cpp
	chat_widget.h
	chat_widget.cpp
	collab_chat_message.h
)

set_target_properties(RedComplexChatWidgets PROPERTIES
	CMAKE_AUTOMOC ON
	CMAKE_AUTORCC ON
	CMAKE_AUTOUIC ON
)

target_include_directories(RedComplexChatWidgets PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexChatWidgets
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		RedComplexFeed
		RedComplexBaseWidgets
		yaml-cpp::yaml-cpp
)
