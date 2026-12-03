#pragma once
#include <QList>
#include <QString>

/// Кодировка текстового документа: имя кодека QTextCodec и подпись для UI.
struct EditorEncodingInfo {
	QString name;
	QString title;
};

/// Кодировки, которые поддерживает текстовый редактор: сначала Unicode,
/// затем кириллица и остальные популярные. Список общий для диалога выбора
/// кодировки и подписей в панели свойств.
QList<EditorEncodingInfo> availableEditorEncodings();
