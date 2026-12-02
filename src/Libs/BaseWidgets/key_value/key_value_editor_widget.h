#pragma once
#include <QWidget>
#include <functional>
#include <memory>
#include <map>

class LanguageService;

class KeyValueEditorWidget : public QWidget {
	Q_OBJECT
public:
	struct Parameter {
		QString name;
		QString value;
		QString description;
		bool isEnabled;
	};

public:
	explicit KeyValueEditorWidget(QWidget* parent = nullptr);
	~KeyValueEditorWidget() override;

	std::map<QString, QString> parametersMap(bool enabledOnly = true) const;
	std::vector<Parameter> parameters() const;
	void setParameters(const std::vector<Parameter>& params);
	/// Добавляет параметры в конец списка (без очистки).
	void applyParameters(const std::vector<Parameter>& params);
	/// Добавляет один параметр в конец списка.
	void addParameter(const Parameter& parameter);

	void setReadonly(bool set = true);

	/// Сервис подсветки для текстового вида. nullptr — без подсветки.
	void setLanguageService(const LanguageService* service);

	/// Обработчик кнопки «+». Если задан, вместо пустой строки вызывается он:
	/// так владелец (например, FetchApi) показывает диалог известных значений.
	/// true — строки добавлены, нужно сообщить об изменении.
	void setAddHandler(std::function<bool()> handler);

signals:
	/// Содержимое изменилось (правка ячейки, добавление/удаление строки,
	/// переключение флажка, смена табличного/текстового вида).
	void changed();

private slots:
	void onToggleAll();
	void onConvert();
	void onAddRow();
	void onRemoveSelectedRow();

private:
	class Private;
	std::unique_ptr<Private> d;
};
