message(STATUS "> Build Feed")

set(Feed-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Feed
)

file(GLOB_RECURSE SRCS ${Feed-Sources}/*.cpp)

# Заголовки с Q_OBJECT перечисляем явно: AUTOMOC не видит их через GLOB .cpp.
set(Feed-Headers
	${Feed-Sources}/feed/feed_block_widget.h
	${Feed-Sources}/feed/feed_card_widget.h
	${Feed-Sources}/feed/feed_entry_widget.h
	${Feed-Sources}/feed/feed_view.h
	${Feed-Sources}/model/feed_model.h
)

qt_add_library(RedComplexFeed STATIC
	${SRCS}
	${Feed-Headers}
)

set_target_properties(RedComplexFeed PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexFeed
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		RedComplexEngineAbstractions
		RedComplexBaseWidgets
	PRIVATE
		yaml-cpp::yaml-cpp
)
