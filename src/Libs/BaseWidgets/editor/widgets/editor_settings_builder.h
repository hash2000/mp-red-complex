#pragma once
#include <QString>
#include <functional>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QWidget;

/// Общие параметры редактора для панели «Свойства»: размер шрифта,
/// перенос строк и номера строк. Одинаково используется редактором кода
/// и просмотрщиком больших файлов.
class EditorSettingsBuilder {
public:
	explicit EditorSettingsBuilder(QWidget* parent);

	QComboBox* addFontSizeRow(QFormLayout* form, int currentSize,
		const std::function<void(int)>& onChange);
	QCheckBox* addLineWrapRow(QFormLayout* form, bool checked,
		const std::function<void(bool)>& onChange);
	QCheckBox* addLineNumbersRow(QFormLayout* form, const QString& objectName,
		bool checked, const std::function<void(bool)>& onChange);

private:
	QWidget* parent = nullptr;
};
