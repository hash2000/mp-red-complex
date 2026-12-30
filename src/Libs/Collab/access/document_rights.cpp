#include "Libs/Collab/access/document_rights.h"

#include <QStringList>

namespace {

RightDeclaration boolRight(const QString& key, bool defaultValue,
	const QString& title, bool itemScoped = false) {
	RightDeclaration declaration;
	declaration.key = key;
	declaration.type = RightType::Bool;
	declaration.defaultValue = defaultValue;
	declaration.title = title;
	declaration.itemScoped = itemScoped;
	return declaration;
}

RightDeclaration setRight(const QString& key, const QString& title) {
	RightDeclaration declaration;
	declaration.key = key;
	declaration.type = RightType::Set;
	declaration.defaultValue = QStringList();
	declaration.title = title;
	declaration.itemScoped = false;
	return declaration;
}

} // namespace

namespace DocumentRights {

QVector<RightDeclaration> whiteboardDeclarations() {
	return {
		boolRight(QStringLiteral("board.view"), true,
			QStringLiteral("Просмотр доски")),
		boolRight(QStringLiteral("board.card.title.read"), true,
			QStringLiteral("Чтение заголовков карточек"), true),
		boolRight(QStringLiteral("board.card.content.read"), false,
			QStringLiteral("Чтение содержимого карточек"), true),
		boolRight(QStringLiteral("board.card.move"), false,
			QStringLiteral("Перемещение карточек"), true),
		boolRight(QStringLiteral("board.card.resize"), false,
			QStringLiteral("Изменение размера карточек"), true),
		boolRight(QStringLiteral("board.card.title.edit"), false,
			QStringLiteral("Редактирование заголовков карточек"), true),
		boolRight(QStringLiteral("board.card.content.edit"), false,
			QStringLiteral("Редактирование содержимого карточек"), true),
		boolRight(QStringLiteral("board.card.delete"), false,
			QStringLiteral("Удаление карточек"), true),
		setRight(QStringLiteral("board.card.create"),
			QStringLiteral("Создание карточек (text, header, line)")),
		boolRight(QStringLiteral("board.connection.edit"), false,
			QStringLiteral("Редактирование связей")),
		boolRight(QStringLiteral("board.line.edit"), false,
			QStringLiteral("Редактирование линий")),
		boolRight(QStringLiteral("board.lock.steal"), false,
			QStringLiteral("Отбор блокировок")),
		boolRight(QStringLiteral("board.admin"), false,
			QStringLiteral("Администратор доски")),
		boolRight(QStringLiteral("board.undo.others"), false,
			QStringLiteral("Отмена чужих действий")),
	};
}

QVector<RightDeclaration> textDeclarations() {
	return {
		boolRight(QStringLiteral("text.view"), true,
			QStringLiteral("Просмотр документа")),
		boolRight(QStringLiteral("text.edit"), false,
			QStringLiteral("Редактирование документа")),
	};
}

QVector<RightDeclaration> declarationsFor(const QString& documentClass) {
	if (documentClass.contains(QStringLiteral("Chat"), Qt::CaseInsensitive)) {
		return {
			boolRight(QStringLiteral("chat.read"), true,
				QStringLiteral("Чтение чата")),
			boolRight(QStringLiteral("chat.send"), true,
				QStringLiteral("Отправка сообщений в чат")),
		};
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabWhiteboardDocument")
		|| documentClass == QStringLiteral("collab-whiteboard")) {
		return whiteboardDeclarations();
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabTextDocument")
		|| documentClass == QStringLiteral("collab-text")) {
		return textDeclarations();
	}
	return {
		boolRight(QStringLiteral("document.view"), true,
			QStringLiteral("Просмотр документа")),
		boolRight(QStringLiteral("document.edit"), false,
			QStringLiteral("Редактирование документа")),
	};
}

QString viewKey(const QString& documentClass) {
	if (documentClass.contains(QStringLiteral("Chat"), Qt::CaseInsensitive)) {
		return QStringLiteral("chat.read");
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabWhiteboardDocument")
		|| documentClass == QStringLiteral("collab-whiteboard")) {
		return QStringLiteral("board.view");
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabTextDocument")
		|| documentClass == QStringLiteral("collab-text")) {
		return QStringLiteral("text.view");
	}
	return QStringLiteral("document.view");
}

QString editKey(const QString& documentClass) {
	if (documentClass.contains(QStringLiteral("Chat"), Qt::CaseInsensitive)) {
		return QStringLiteral("chat.send");
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabWhiteboardDocument")
		|| documentClass == QStringLiteral("collab-whiteboard")) {
		return QStringLiteral("board.card.content.edit");
	}
	if (documentClass == QStringLiteral("Content.Collab.CollabTextDocument")
		|| documentClass == QStringLiteral("collab-text")) {
		return QStringLiteral("text.edit");
	}
	return QStringLiteral("document.edit");
}

} // namespace DocumentRights

QVector<RightDeclaration> WhiteboardAccessRules::rights() const {
	return DocumentRights::whiteboardDeclarations();
}

bool WhiteboardAccessRules::applyEffective(const EffectiveRights& rights) {
	applied = rights;
	return true;
}

const EffectiveRights& WhiteboardAccessRules::effective() const {
	return applied;
}
