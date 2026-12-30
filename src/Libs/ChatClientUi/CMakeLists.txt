message(STATUS "> Build ChatClientUi (portable mobile-like Qt Widgets screens)")

qt_add_library(RedComplexChatClientUi STATIC
	chat_client_ui_controller.h
	chat_client_ui_controller.cpp
	chat_room_feed_storage.h
	chat_room_feed_storage.cpp
	mobile_chat_widget.h
	mobile_chat_widget.cpp
)

set_target_properties(RedComplexChatClientUi PROPERTIES
	CMAKE_AUTOMOC ON
	CMAKE_AUTORCC ON
	CMAKE_AUTOUIC ON
)

target_include_directories(RedComplexChatClientUi PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexChatClientUi
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		RedComplexChatClient
		RedComplexChatWidgets
		RedComplexChatStore
	PRIVATE
		RedComplexUserAuth
		RedComplexIdentity
		RedComplexCollab
)
